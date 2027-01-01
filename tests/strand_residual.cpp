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
    panel.shellBounds.resize(2);
    panel.refit(0);
    size_t hint=0;
    assert(panel.anyHit(t,panel.moved,hint)&&hint==0);
    for(auto& p:panel.moved)p[0]+=.04f;
    assert(panel.anyHit(t,panel.moved,hint)&&hint==1);
    auto clear=panel.moved;
    for(auto& p:clear)p[0]+=.1f;
    assert(!panel.anyHit(t,clear,hint));
    auto both=panel.moved;
    both[0][0]=-.01f;
    assert(panel.anyHit(t,both,hint)&&hint==1);
    assert(panel.firstHit(0,t,panel.bounds(both,t),both)==0);
    assert(touches()&&face==1);
    panel.locks={t};
    std::vector<size_t> seeds;
    panel.remember(panel.moved,seeds);
    assert(seeds.size()==1&&seeds[0]==0);
    assert(panel.savedReceiver(0,panel.moved)==1);
    assert(panel.savedReceiver(0,both)==0);
    assert(panel.savedReceiver(0,clear)==SIZE_MAX);
    panel.remember(both,seeds);
    assert(seeds.size()==1&&panel.receivers[0]==0);
    panel.remember(both,seeds);
    assert(seeds.size()==1&&panel.receivers[0]==0);
    panel.remember(clear,seeds);
    assert(seeds.empty()&&panel.savedReceiver(0,clear)==SIZE_MAX);
    assert(panel.savedReceiver(0,panel.moved)==1);
    for(auto& v:panel.points)v[0]+=.1f;
    panel.refit(0);
    assert(panel.savedReceiver(0,clear)==1&&panel.savedReceiver(0,panel.moved)==SIZE_MAX);
#if defined(_WIN32) && defined(_M_X64)
    // Use an immutable pose while a live correction changes a corner.
    // A second pass can reuse the prepared miss only at the original pose.
    Strand body;
    const auto initial=panel.moved;
    ContactShellSample job{panel,body,initial};
    job.start();
    auto current=clear;
    job.join();
    assert(panel.savedReceiver(0,initial)==SIZE_MAX);
    panel.remember(current,seeds);
    assert(seeds.size()==1&&panel.receivers[0]==1);
    {
        ContactShellSample inner{panel,body,initial};
        inner.start(); // early exit must join before the snapshot goes away
    }
    assert(panel.receivers.size()==1&&panel.receivers[0]==SIZE_MAX);
#endif
    assert(!Strand::samePanel(panel.shell[0],panel.shell[1]));
    assert(Strand::samePanel(panel.shell[0],{2,6,7}));
    assert(Strand::samePanel(panel.shell[1],panel.shell[1]));
}
static void testOrderedSearch(){
    constexpr size_t counts[]{8,7,2,2,5,1,5,0,0};
    auto check=[&](size_t lanes,size_t start,size_t end,size_t limit,bool first,size_t expected){
        std::array<size_t,ContactSearch::width> saved{};
        auto pick=ContactSearch::choose(lanes,start,end,limit,first,
            [&](size_t lane,size_t index,size_t cap) noexcept{
                if(counts[index]<cap)saved[lane]=index;
                return std::min(counts[index],cap);
            });
        assert(pick.index==expected);
        assert(pick.count==(expected==end?limit:counts[expected]));
        if(expected!=end)assert(saved[pick.lane]==expected);
    };
    for(auto lanes:{size_t(1),ContactSearch::width})for(int iteration=0;iteration<12;++iteration){
        check(lanes,0,9,8,true,1);  // First improvement changes the next starting pose.
        check(lanes,2,9,2,true,5);
        check(lanes,0,5,8,false,2); // Equal scores retain the earlier direction.
        check(lanes,2,9,3,false,7);
        check(lanes,2,5,2,false,5); // No strict improvement.
    }
}
static void testNewNeighbour(){
    // All copies of the initial face cross x=0. The last face misses until
    // vertex 0 moves to the other side. Visit it on the very next pass,
    // including at both sides of a 64-bit work-list boundary.
    for(size_t count:{1,47,48,63,64,65,127,128,129}){
        auto s=trapped();
        auto& h=s.sleeves;
        s.edges.clear();s.skin={s.blend[0]};
        for(auto i:{3,4})s.cloth[i].rest[0]=s.posed[i][0]=-.002f;
        RigWeight w{};w.weight[0]=1.f;
        for(auto p:h.points)h.samples.push_back({p,w});
        h.locks.assign(count,{0,1,2});h.locks.push_back({0,3,4});
        h.adjacent.assign(6,{});h.shift.resize(6);
        for(size_t i=0;i<h.locks.size();++i)for(auto v:h.locks[i])h.adjacent[v].push_back(i);
        h.rawHits=h.remainingHits=h.contacts=0;
        std::vector<size_t> writes;
        h.solve(s,1.f,[&](size_t i,V delta){
            writes.push_back(i);
            s.offset[i]=s.add(s.offset[i],delta);
            return s.add(s.posed[i],s.offset[i]);
        });
        assert(h.rawHits==count&&h.remainingHits==0&&h.crossings(s,1)==0);
        // The full scan projects 0 again at the rounding boundary on
        // the second pass, then 3 and 4. Keep this last correction too.
        assert((writes==std::vector<size_t>{0,0,3,4}));
    }
}
static void testTrialStorage(){
    for(bool split:{false,true}){
        auto s=trapped();
        auto& h=s.sleeves;
        h.locks.assign(64,{0,1,2});
        h.splitPatches=split;
        assert(h.crossings(s,1)==64);
        const auto initial=h.moved;
        h.best=h.base=s.offset;
        auto step=[&](size_t i,V d,V& value){
            value=s.add(value,d);
            return s.add(s.posed[i],value);
        };
        ContactSearch::ProjectVertex project{step,s.offset};
        std::vector<size_t> faces;
        for(size_t i=0;i<64;++i)faces.push_back(i);
        size_t remaining=64;
        h.search(remaining,{0,1,2},faces,{0,0,0,4,4,4},1.f,project);
        assert(!remaining&&h.moved==initial&&s.offset==h.base);
        const auto delta=s.mul(s.unit({-1,-1,-1}),.010f);
        for(size_t i=0;i<3;++i)assert(h.best[i]==s.add(s.offset[i],delta));
        for(size_t i=3;i<6;++i)assert(h.best[i]==s.offset[i]);
    }
    // Compare a full simultaneous elbow release with a legacy callback.
    auto a=trapped();
    a.sleeves.tree.clear();
    auto& h=a.rollShell;
    slab(h,0);
    h.locks=a.sleeves.locks;
    h.adjacent=a.sleeves.adjacent;
    h.moved.resize(6);h.shift.resize(6);
    a.skin={a.blend[0]};
    a.rollAxes={{0,0,{-.03f,-.08f,0},{-.03f,.1f,0},0}};
    for(int k=0;k<160;++k)a.edges.emplace_back(0,1);
    auto b=a;
    a.releaseRoll([&](size_t i,V d){
        a.offset[i]=a.add(a.offset[i],d);
        return a.add(a.posed[i],a.offset[i]);
    },true);
    auto step=[&](size_t i,V d,V& value){
        value=b.add(value,d);
        return b.add(b.posed[i],value);
    };
    b.releaseRoll(ContactSearch::ProjectVertex{step,b.offset},true);
    assert(a.rollShell.rawHits==1&&a.rollShell.remainingHits==0);
    assert(b.rollShell.rawHits==1&&b.rollShell.remainingHits==0);
    assert(a.offset==b.offset&&a.rollShell.moved==b.rollShell.moved);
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
static void testFollowingContact(){
    // A stationary pose must not advance a contact a second time. A
    // discontinuity discards the warm start, including the larger sleeve
    // displacement. The single-pose path has no persistent state.
    Strand s;
    s.scale=1;s.shoulder=1;
    s.cloth.push_back({{.05f,.90f,-.03f},{}});
    s.cloth[0].w.index[0]=0;s.cloth[0].w.weight[0]=1;
    s.used.insert(0);
    s.skin={{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};
    s.blend.resize(1);s.offset.resize(1);s.posed.resize(1);
    s.correction.resize(1);s.sums.resize(1);s.degree.resize(1);
    s.followContactPose=true;s.continuous=true;s.shoulderLocks={0};
    s.solve();
    assert(s.priorPoints.size()==1&&s.priorOffsets==s.offset);
    s.priorOffsets[0]={.06f,0,0};
    s.skin[0][12]=.002f;
    s.solve();
    assert(s.offset[0][0]>0&&s.offset[0][0]<.06f);
    auto start=s.offset;s.solve();
    assert(s.offset==start);
    s.skin[0][12]=.202f;s.solve();
    assert(s.offset[0]==V{});
    s.resetHistory();
    assert(s.priorOffsets.empty()&&s.priorPoints.empty()&&s.priorSkin.empty());
    s.continuous=false;s.solve();
    assert(s.offset[0]==V{}&&s.priorOffsets.empty());

    s.continuous=true;s.skin[0][12]=0;
    s.skin.push_back(s.skin[0]);s.used.insert(1);
    s.skin[1][12]=.04f;s.skin[1][14]=-.02f;
    s.arms.push_back({1,1,{0,.85f,0},{0,.95f,0},.032f});
    s.solve();
    const auto active=s.skin;
    const auto correction=s.offset;
    auto count=s.contacts;
    assert(count&&s.offset[0]!=V{});
    s.solve();
    assert(s.offset==correction&&s.contacts==count);
    // Simulate a rebind to a rigid source palette, then restore A verbatim.
    s.sourceContact=true;s.skin[1]=s.skin[0];assert(s.rigidRest());s.solve();
    assert(s.offset[0]==V{}&&!s.contacts&&s.priorSkin.empty());
    s.sourceContact=false;s.skin=active;s.solve();
    assert(s.offset==correction&&s.contacts==count);
}
static void testSleeveEscape(){
    for(bool pinned:{false,true}){
        auto s=trapped();
        s.torso.locks=s.sleeves.locks;
        s.torso.adjacent=s.sleeves.adjacent;
        slab(s.torso,.5f);
        s.shoulder=0;
        auto before=s.offset;
        auto step=[&](size_t i,V d,V& current){
            if(!pinned)current=s.add(current,d);
            return s.add(s.posed[i],current);
        };
        ContactSearch::ProjectVertex project{step,s.offset};
        s.freeSleeve(7,0,true,project);
        assert(s.sleeves.crossings(s,1)==size_t(pinned));
        assert(s.sleeves.remainingHits==7+size_t(pinned));
        assert(s.torso.crossings(s,1)==0);
        for(size_t i=3;i<6;i++)assert(s.offset[i]==before[i]);
    }
}
static void testContactStep(){
    // The first lock would hit the receiver at the tempered displacement.
    // The second can move freely and must not inherit that pin.
    for(int shell=0;shell<3;++shell){
        auto s=trapped();s.offset.assign(6,V{.024f,0,0});
        s.torso.adjacent=s.sleeves.adjacent;
        s.rollShell.locks=s.sleeves.locks;s.rollShell.moved.resize(6);
        auto& receiver=shell==0?s.torso:shell==1?s.sleeves:s.rollShell;
        if(shell==1)s.sleeves.tree.clear();
        s.sleeves.locks=s.torso.locks;s.sleeves.moved.resize(6);
        slab(receiver,.0076f);
        auto step=[&](size_t i,V d,V& current){
            current=s.add(current,d);return s.add(s.posed[i],current);
        };
        ContactSearch::ProjectVertex project{step,s.offset};
        std::vector<V> previous(6);
        s.priorOffsets=s.offset;
        s.easeStep(previous,{},true,project);
        assert(s.offset==s.priorOffsets);
        s.easeStep(previous,s.posed,true,project);
        assert(receiver.crossings(s,1)==0);
        assert(s.offset[0][0]>.0046f&&s.offset[0][0]<=.024f);
        assert(s.offset[3][0]>.002f&&s.offset[3][0]<.009f);
        assert(s.priorOffsets[3][0]==.024f);
    }
}
int main(){
    testContactStep();
    testFollowingContact();testSleeveEscape();
    testOrderedSearch();
    testTrialStorage();
    testNewNeighbour();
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
