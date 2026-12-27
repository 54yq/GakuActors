#include "ExternalStrands.hpp"
#include "ExternalStreamer.hpp"
#include <cassert>
#include <iostream>
using namespace GakuActors;
using Strand=ExternalStrands;
using V=Strand::P;
static void slab(ExternalTorso& target,float x){
    target.points={{x,-.04f,-.04f},{x,.08f,-.04f},{x,-.04f,.08f}};
    target.shell={{0,1,2}};target.build(0,1);
}
static Strand trapped(){
    Strand s;
    s.scale=1.f;
    s.posed={{.003f,-.005f,-.005f},{.004f,.005f,-.005f},{.004f,0,.006f},
             {.028f,-.005f,-.005f},{.028f,.005f,-.005f},{.028f,0,.006f}};
    for(auto p:s.posed)s.cloth.push_back({p,{}});
    s.blend.assign(6,{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1});
    s.offset.resize(6);s.offset[0]={-.004f,0,0};
    s.correction.resize(6);s.sums.resize(6);s.torso.shift.resize(6);
    s.sleeves.locks=s.torso.locks={{0,1,2},{3,4,5}};
    s.sleeves.adjacent={{0},{0},{0},{1},{1},{1}};
    s.edges={{0,1},{0,2},{1,2},{3,4},{3,5},{4,5}};
    s.sleeves.moved.resize(6);s.torso.moved.resize(6);
    slab(s.sleeves,0.f);
    s.sleeves.remainingHits=8;s.torso.remainingHits=5;
    return s;
}
static void resolve(Strand& s,bool pinned=false){
    s.relaxResidual(5,7,[&](size_t i,V d){
        if(!pinned)s.offset[i]=s.add(s.offset[i],d);
        return s.add(s.posed[i],s.offset[i]);
    });
}
static void testRollContact(){
    assert(Strand::acceptRoll(1,0)&&Strand::acceptRoll(30,15));
    assert(!Strand::acceptRoll(31,16)&&!Strand::acceptRoll(12,8)&&!Strand::acceptRoll(1,1));
    for(auto key:{"LeftArm_Roll_H","RightForeArm_Roll_H","LeftForeArm_H","RightArm","LeftHair1_S"}){
        auto s=trapped();
        s.parts.resize(1);
        ExternalRig rig;auto& p=rig.parts.emplace_back();
        p.vertices={{0,-.04f,-.04f},{0,.08f,-.04f},{0,-.04f,.08f}};
        p.triangles={0,1,2};
        RigPlan plan;plan.targets={key};
        RigWeight w{};w.weight[0]=1.f;p.skin.assign(3,w);
        s.skin={s.blend[0]};
        s.rollAxes.push_back({0,0,{-.03f,-.1f,0},{-.03f,.1f,0},0});
        auto& h=s.rollShell;h.locks=s.sleeves.locks;
        h.prepare(rig,plan,s,0,1,true,true);
        if(std::string_view(key)=="RightArm"||std::string_view(key)=="LeftHair1_S"){
            assert(h.shell.empty());
            continue;
        }
        assert(h.shell.size()==1&&s.used.count(0));
        auto before=s.offset;
        auto project=[&](size_t i,V d){
            s.offset[i]=s.add(s.offset[i],d);
            return s.add(s.posed[i],s.offset[i]);
        };
        // The main sleeve already touches this island. Do not trade contacts.
        s.releaseRoll(project,true);
        assert(h.rawHits==1&&h.remainingHits==1&&s.offset==before);
        s.sleeves.tree.clear();
        s.releaseRoll(project,true);
        assert(h.rawHits==2&&h.remainingHits==1&&s.offset!=before);
        assert(h.crossings(s,1)==0);
        for(size_t i=3;i<6;++i)assert(s.offset[i]==before[i]);
        auto fixed=s.offset;
        s.releaseRoll(project,true);
        assert(fixed==s.offset);
        // Moving the native driver away must restore a clean pose.
        s.skin[0][12]=.1f;s.offset=before;
        s.releaseRoll(project,true);
        assert(s.offset==before&&h.rawHits==2);
    }
}
static void testContactRescan(){
    auto s=trapped();
    auto& panel=s.sleeves;
    panel.shellBounds.resize(panel.shell.size());
    panel.refit(0);
    auto check=[&](size_t count){
        assert(panel.crossings(s,1.f)==count);
        assert(panel.crossings(s,1.f)==count);
        size_t full=0;
        for(const auto& t:panel.locks)
            full+=panel.firstHit(0,t,panel.bounds(panel.moved,t))!=SIZE_MAX;
        assert(full==count);
    };
    check(1);
    // A moving receiver invalidates cached hits and misses even at a frozen pose.
    for(auto& p:panel.points)p[0]=.05f;
    panel.refit(0);check(0);
    for(auto& p:panel.points)p[0]=0.f;
    panel.refit(0);check(1);
    // Only the incident strand changes. Both query orders must agree with a
    // fresh traversal even when the updated lock is the second one.
    s.offset[3][0]=-.032f;check(2);
    s.offset[0]={};check(1);
    s.offset[3]={};check(0);
}
static void testSleeveLayers(){
    ExternalTorso panel;
    slab(panel,0);
    panel.moved={{-.01f,0,0},{.02f,.01f,0},{.02f,0,.01f}};
    ExternalTorso::Tri t{0,1,2};
    size_t face=SIZE_MAX;
    auto touches=[&]{return panel.hit(0,t,panel.bounds(panel.moved,t),14,1.f,nullptr,&face);};
    assert(touches()&&face==0);
    // An inner dress and outer coat can overlap in projection but have
    // disjoint vertices. A patch cannot claim success by trading layers.
    panel.points.insert(panel.points.end(),{{.04f,-.04f,-.04f},{.04f,.08f,-.04f},{.04f,-.04f,.08f}});
    panel.shell.push_back({3,4,5});
    panel.tree.clear();panel.build(0,panel.shell.size());
    for(auto& p:panel.moved)p[0]+=.04f;
    assert(touches()&&face==1);
    assert(!Strand::samePanel(panel.shell[0],panel.shell[1]));
    assert(Strand::samePanel(panel.shell[0],{2,6,7}));
    assert(Strand::samePanel(panel.shell[1],panel.shell[1]));
}
static void testBentArm(){
    for(bool pinned:{false,true}){
        auto s=trapped();
        s.sleeves.tree.clear();
        // A bent forearm with a broad panel, further out than the small release.
        auto& panel=s.rollShell;
        slab(panel,0);
        panel.locks=s.sleeves.locks;panel.adjacent=s.sleeves.adjacent;
        panel.moved.resize(6);panel.shift.resize(6);
        s.skin={s.blend[0]};
        s.rollAxes={{0,0,{-.12f,-.08f,0},{-.03f,-.08f,0},0},
                    {0,0,{-.03f,-.08f,0},{-.03f,.1f,0},0}};
        s.offset[0]={-.020f,0,0};
        auto before=s.offset;
        auto project=[&](size_t i,V d){
            // Model the inner arm capsule rejecting inward motion.
            if(!pinned&&d[0]>=0)s.offset[i]=s.add(s.offset[i],d);
            return s.add(s.posed[i],s.offset[i]);
        };
        s.releaseRoll(project,true);
        assert(s.offset==before&&panel.rawHits==1&&panel.remainingHits==1);
        // A main-sleeve triangle and a separate, inner roll layer both
        // intersect the same lock. No other lock may move.
        for(bool checked:{false,true}){
            auto layers=s;
            slab(layers.sleeves,-.001f);
            auto saved=layers.sleeves.remainingHits;
            auto move=[&](size_t i,V d){
                if(!pinned&&d[0]>=0)layers.offset[i]=layers.add(layers.offset[i],d);
                return layers.add(layers.posed[i],layers.offset[i]);
            };
            layers.releaseRoll<true,true>(move,true,checked?1:0);
            const bool clear=checked&&!pinned;
            assert(layers.sleeves.remainingHits==saved-size_t(clear));
            assert(layers.rollShell.remainingHits==size_t(!clear));
            assert(layers.sleeves.crossings(layers,1)==size_t(!clear));
            assert(layers.rollShell.crossings(layers,1)==size_t(!clear));
            assert((layers.offset!=before)==clear);
            for(size_t i=3;i<6;++i)assert(layers.offset[i]==before[i]);
        }
        // A bound rear chain supplies a pose-local weight transfer. With
        // identical matrices or a missing mapping the roll pass must be inert.
        for(int mode=0;mode<3;++mode){
            auto lock=s;
            lock.skin.push_back(lock.skin[0]);
            if(mode==2)lock.skin[1][12]+=.05f;
            if(mode)lock.transfer.assign(lock.cloth.size(),{1,0,.8f});
            int calls=0;
            auto move=[&](size_t i,V d){
                ++calls;
                if(!pinned&&d[0]>=0)lock.offset[i]=lock.add(lock.offset[i],d);
                return lock.add(lock.posed[i],lock.offset[i]);
            };
            lock.releaseRoll<true,true,true>(move,true);
            assert((calls>0)==(mode==2));
            bool clear=mode==2&&!pinned;
            assert(lock.rollShell.remainingHits==size_t(!clear));
            assert(lock.rollShell.crossings(lock,1)==size_t(!clear));
            assert((lock.offset!=before)==clear);
            for(size_t j=3;j<6;++j)assert(lock.offset[j]==before[j]);
        }
        // Exercise the other direction with an isolated outer sleeve.
        {
            auto lock=s;
            std::swap(lock.sleeves,lock.rollShell);
            lock.transfer.assign(lock.cloth.size(),{-1,0,0.f});
            auto move=[&](size_t i,V d){
                if(!pinned&&d[0]>=0)lock.offset[i]=lock.add(lock.offset[i],d);
                return lock.add(lock.posed[i],lock.offset[i]);
            };
            const auto old=lock.rollShell.remainingHits;
            lock.releaseRoll<true,true,true>(move,true,0,true);
            assert(lock.sleeves.remainingHits==size_t(pinned));
            assert(lock.rollShell.remainingHits==old);
            assert((lock.offset==before)==pinned);
        }
        // Directly exercise the sheet-normal pass on a broad hinged panel.
        auto sheet=s;
        sheet.releaseRoll<true,true>([&](size_t i,V d){
            if(!pinned&&d[0]>=0)sheet.offset[i]=sheet.add(sheet.offset[i],d);
            return sheet.add(sheet.posed[i],sheet.offset[i]);
        },true);
        assert(sheet.rollShell.rawHits==1&&sheet.rollShell.remainingHits==size_t(pinned));
        assert(sheet.rollShell.crossings(sheet,1)==size_t(pinned));
        assert((sheet.offset==before)==pinned);
        for(size_t i=3;i<6;++i)assert(sheet.offset[i]==before[i]);
        s.releaseRoll<true>(project,true);
        assert(panel.rawHits==1&&panel.remainingHits==size_t(pinned));
        assert(panel.crossings(s,1)==size_t(pinned));
        assert((s.offset==before)==pinned);
        for(size_t i=3;i<6;++i)assert(s.offset[i]==before[i]);
        auto released=s.offset;
        if(!pinned){
            s.releaseRoll(project,true);
            assert(s.offset==released&&panel.rawHits==1&&panel.remainingHits==0);
        }
    }
}
static void testForearmBows(){
    ExternalRig rig;
    rig.profile="SCSP";
    rig.bones={"ForeArm_Bow_R_A0","ForeArm_Bow_R_A1","ForeArm_Bow_L_B0","Spine2_Bow_R_A0"};
    rig.parents={"RightForeArm_rot",rig.bones[0],"LeftForeArm","Spine2"};
    std::map<std::string,size_t> index{{rig.bones[0],0},{rig.bones[1],1}};
    std::map<std::string,RigPoint> target{{"RightForeArm_Roll_H",{}},{"RightForeArm",{}},{"LeftForeArm",{}}};
    auto bind=[&](size_t i){return ForearmBowBinding(rig,i,index,target);};
    assert(bind(0)=="RightForeArm_Roll_H"&&bind(1)==bind(0));
    assert(bind(2)=="LeftForeArm"&&bind(3).empty());
    target.erase("RightForeArm_Roll_H");
    assert(bind(1)=="RightForeArm");
    rig.profile="UMA";
    assert(bind(1).empty());
    rig.profile="SCSP";
    rig.parents[0]="LeftForeArm_rot";
    assert(bind(1).empty());
    rig.parents[0]=rig.bones[1];
    assert(bind(1).empty());
}
static void testDenseIndependentLocks(){
    auto s=trapped();
    s.sleeves.tree.clear();
    auto& panel=s.rollShell;
    slab(panel,0);
    s.skin={s.blend[0]};
    s.rollAxes={{0,0,{-.03f,-.08f,0},{-.03f,.1f,0},0}};
    // Repeat the pinned face to exercise a dense frame without a large mesh.
    // Only the disconnected first triangle is allowed to move.
    panel.locks.assign(180,{3,4,5});
    panel.locks.push_back({0,1,2});
    panel.adjacent.resize(6);panel.moved.resize(6);panel.shift.resize(6);
    for(size_t f=0;f<panel.locks.size();++f)
        for(auto i:panel.locks[f])panel.adjacent[i].push_back(f);
    for(int i=0;i<3;i++){
        s.posed[i+3]=s.cloth[i+3].rest=s.posed[i];
        s.offset[i+3]=s.offset[i];
    }
    auto before=s.offset;
    auto project=[&](size_t i,V d){
        if(i<3)s.offset[i]=s.add(s.offset[i],d);
        return s.add(s.posed[i],s.offset[i]);
    };
    panel.remainingHits=17;
    s.releaseRoll(project,true);
    assert(panel.rawHits==181&&panel.remainingHits==198&&s.offset==before);
    s.releaseRoll<true,true>(project,true,0,false,true);
    assert(panel.rawHits==181&&panel.remainingHits==197);
    assert(panel.crossings(s,1)==180&&s.offset!=before);
    for(int i=3;i<6;i++)assert(s.offset[i]==before[i]);
}
static void testPosedSurface(){
    for(bool blocked:{false,true}){
        auto s=trapped();
        s.sleeves.tree.clear();
        auto& h=s.rollShell;
        slab(h,0);
        h.locks=s.sleeves.locks;h.adjacent=s.sleeves.adjacent;
        h.moved.resize(6);h.shift.resize(6);h.splitPatches=true;
        s.skin={s.blend[0]};
        RigWeight w{};w.weight[0]=1.f;
        for(auto p:h.points)h.samples.push_back({p,w});
        h.rawHits=23;h.remainingHits=8;
        auto before=s.offset;
        auto project=[&](size_t i,V d){
            if(!blocked)s.offset[i]=s.add(s.offset[i],d);
            return s.add(s.posed[i],s.offset[i]);
        };
        assert(h.crossings(s,1)==1);
        s.separateSurface(7,project);
        assert(h.rawHits==23&&h.remainingHits==7+size_t(blocked));
        assert(h.crossings(s,1)==size_t(blocked));
        assert((s.offset==before)==blocked);
        for(size_t i=3;i<6;++i)assert(s.offset[i]==before[i]);
        auto fixed=s.offset;
        s.separateSurface(h.remainingHits,project);
        assert(s.offset==fixed);
    }
}
int main(){
    testPosedSurface();
    testDenseIndependentLocks();
    testForearmBows();
    testContactRescan();
    testSleeveLayers();
    testBentArm();
    testRollContact();
    auto a=trapped();assert(a.sleeves.crossings(a,1)==1);auto first=a.offset;
    auto b=a;resolve(a);resolve(b);
    assert(a.offset==b.offset&&a.offset!=first);
    assert(a.sleeves.crossings(a,1)==0&&a.sleeves.remainingHits==7&&a.torso.remainingHits==5);
    for(size_t i=3;i<6;++i)assert(a.offset[i]==first[i]);
    auto c=trapped();resolve(c,true);
    assert(c.offset==first&&c.sleeves.remainingHits==8&&c.torso.remainingHits==5);
    auto d=trapped();slab(d.torso,.0041f);
    assert(d.torso.crossings(d,1)==0);resolve(d);
    assert(d.torso.crossings(d,1)==0&&d.torso.remainingHits==5);
    auto e=trapped();e.offset[0]={};e.sleeves.remainingHits=7;
    auto rest=e.offset;resolve(e);assert(e.offset==rest&&e.sleeves.remainingHits==7);
    // An artificial correction that would clear the sleeve by turning a
    // thin triangle inside out must be rolled back, including counters.
    auto thin=trapped();
    thin.posed[0]={.003f,-.001f,0};
    thin.posed[1]={.004f,.001f,-.006f};
    thin.posed[2]={.004f,.001f,.006f};
    for(int i=0;i<3;++i)thin.cloth[i].rest=thin.posed[i];
    assert(thin.sleeves.crossings(thin,1)==1);
    thin.relaxResidual(5,7,[&](size_t i,V){
        if(i==0)thin.offset[i]={0,.003f,0};
        return thin.add(thin.posed[i],thin.offset[i]);
    });
    assert(thin.offset==first&&thin.sleeves.remainingHits==8);
    auto stretched=trapped();
    stretched.relaxResidual(5,7,[&](size_t i,V){
        if(i==0)stretched.offset[i]={0,0,-.004f};
        return stretched.add(stretched.posed[i],stretched.offset[i]);
    });
    assert(stretched.offset==first&&stretched.sleeves.remainingHits==8);
    // Four disconnected crossings, three pinned. One local success is
    // insufficient to justify changing the pose. Restore counters and points.
    auto marginal=trapped();
    for(size_t part=1;part<4;++part){
        const size_t base=3*part;
        for(size_t j=0;j<3;++j){
            auto p=marginal.posed[j];p[1]+=.002f*part;
            if(part==1){
                marginal.posed[base+j]=marginal.cloth[base+j].rest=p;
                marginal.offset[base+j]=first[j];
            }else{
                marginal.posed.push_back(p);marginal.cloth.push_back({p,{}});
                auto mat=marginal.blend[j];marginal.blend.push_back(mat);
                marginal.offset.push_back(first[j]);
                marginal.sleeves.adjacent.push_back({part});
                marginal.edges.emplace_back(base+j,base+(j+1)%3);
            }
        }
        if(part>1)marginal.sleeves.locks.push_back({base,base+1,base+2});
    }
    marginal.torso.locks=marginal.sleeves.locks;
    marginal.correction.resize(12);marginal.sums.resize(12);marginal.torso.shift.resize(12);
    marginal.sleeves.moved.resize(12);marginal.torso.moved.resize(12);
    marginal.sleeves.remainingHits=11;
    assert(marginal.sleeves.crossings(marginal,1)==4);
    auto original=marginal.offset;
    marginal.relaxResidual(5,7,[&](size_t i,V d){
        if(i<3)marginal.offset[i]=marginal.add(marginal.offset[i],d);
        return marginal.add(marginal.posed[i],marginal.offset[i]);
    });
    assert(marginal.offset==original&&marginal.sleeves.remainingHits==11);
    assert(marginal.sleeves.crossings(marginal,1)==4);

    // Re-centering on the posed chain clears a deflected tip without
    // requiring a larger displacement. The second island stays fixed.
    auto shifted=trapped();
    shifted.arms.push_back({0,1,{0,-.03f,0},{0,.03f,0},.02f});
    shifted.skin={shifted.blend[0],shifted.blend[0]};
    shifted.relaxResidual<true>(5,7,[&](size_t i,V d){
        shifted.offset[i]=shifted.add(shifted.offset[i],d);
        return shifted.add(shifted.posed[i],shifted.offset[i]);
    });
    assert(shifted.sleeves.crossings(shifted,1)==0&&shifted.sleeves.remainingHits==7);
    for(size_t i=3;i<6;++i)assert(shifted.offset[i]==first[i]);
    // Never replace a main sleeve crossing with contact on an auxiliary
    // roll panel. Also leave an island already caught on that panel alone.
    for(float x:{.0044f,.001f}){
        auto guarded=trapped();
        slab(guarded.rollShell,x);
        guarded.rollShell.locks=guarded.sleeves.locks;
        guarded.rollShell.moved.resize(6);
        auto prior=guarded.rollShell.crossings(guarded,1);
        assert(prior==size_t(x<.004f));
        size_t calls=0;
        guarded.relaxResidual<true>(5,7,[&](size_t i,V){
            ++calls;
            if(i==0)guarded.offset[i]={.002f,0,0};
            return guarded.add(guarded.posed[i],guarded.offset[i]);
        });
        assert((calls==0)==bool(prior));
        assert(guarded.offset==first&&guarded.sleeves.remainingHits==8);
        assert(guarded.rollShell.crossings(guarded,1)==prior);
    }
    std::cout<<"Residual sleeve tests passed, including pinned, isolated, clean, torso, winding, stretch, determinism marginal rollback, posed chain and roll guards.\n";
}
