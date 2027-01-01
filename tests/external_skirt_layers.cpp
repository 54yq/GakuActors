#include "cloth_shape_metrics.hpp"
#include "../src/ExternalCloth.hpp"
#include "../src/ExternalJacketHem.hpp"
#include "../src/ExternalStreamer.hpp"
#include "../src/ExternalSwing.hpp"
#include <iostream>
#include <stdexcept>

using namespace GakuActors;
using P=RigPoint;

static void check(bool condition,const char* message){
    if(!condition)throw std::runtime_error(message);
}

struct Dress {
    static constexpr int sectors=24;
    ExternalRig rig;
    ExternalCloth cloth;
    size_t split{};
    void band(float bottom,float radius,bool reverse=false){
        auto& src=rig.parts.front();
        int start=int(src.vertices.size());
        for(int row=0;row<4;++row)for(int i=0;i<sectors;++i){
            float angle=i*6.2831853f/sectors;
            P n{std::cos(angle),0,std::sin(angle)};
            P v=ExternalCloth::mul(n,radius);
            v[1]=bottom+row*.04f;
            size_t j=src.vertices.size();
            src.vertices.push_back(v);
            src.normals.push_back(reverse?ExternalCloth::mul(n,-1):n);
            src.uv.push_back({float(i)/sectors,float(row)/4});
            cloth.parts[0].links.emplace_back(j,j);
            cloth.cloth.push_back({v,{}});
            if(!row)continue;
            int a=start+(row-1)*sectors+i,b=start+(row-1)*sectors+(i+1)%sectors;
            src.triangles.insert(src.triangles.end(),{a,a+sectors,b,b,a+sectors,b+sectors});
        }
    }
    explicit Dress(float radius=.18f,bool reverse=false){
        rig.profile="SCSP";
        rig.parts.resize(1);cloth.parts.resize(1);
        band(-.20f,.165f);
        split=cloth.cloth.size();
        band(-.14f,radius,reverse);
        cloth.posed=rig.parts[0].vertices;
        cloth.offset.resize(cloth.posed.size());
        cloth.scale=1;
        cloth.skirtLayers.prepare(rig,cloth);
    }
};

static void checkEdgeLimit(){
    for(float scale:{.5f,1.f,2.f}){
        ExternalCloth c;
        c.scale=scale;
        c.posed={{0,0,0},{.01f*scale,0,0},{0,.1f*scale,0}};
        c.faces={{0,1,2}};
        c.offset.resize(3);
        c.offset[0]={0,0,.02f*scale};
        auto original=c.offset;
        check(!c.limitStretchedEdges()&&c.offset==original,"changed a valid fitted edge");
        c.offset[0]={0,0,.06f*scale};
        auto contact=c.offset[0];
        check(c.limitStretchedEdges(),"missed a short stretched edge");
        auto d=c.sub(c.add(c.posed[0],c.offset[0]),c.add(c.posed[1],c.offset[1]));
        check(c.dot(d,d)<.000625f*scale*scale,"edge stretch persisted");
        check(c.offset[0]==contact&&c.offset[2]==P{},"changed the contact or distant corner");
        check(!c.limitStretchedEdges(),"repeated stretched edge repair");
    }
}

static void checkCollapsedStrip(){
    using B=ExternalSkirtBend;
    for(float scale:{.5f,1.f,2.f}){
        std::array<size_t,3> f{0,1,2};
        std::array<P,3> v{P{0,0,0},P{.0004f,0,0},P{.009f,.00001f,0}};
        auto distance=[&](size_t i,size_t j){
            auto d=ExternalCloth::sub(v[f[i]],v[f[j]]);
            return scale*scale*ExternalCloth::dot(d,d);
        };
        do{
            std::vector<float> w(3,1);
            B::pinSliver(f,distance(0,1),distance(0,2),distance(1,2),scale,w);
            check(!w[0]&&!w[1]&&w[2]==1,"locked the distant end of a collapsed strip");
            B::pinSliver(f,distance(0,1),distance(0,2),distance(1,2),scale,w);
            check(!w[0]&&!w[1]&&w[2]==1,"overwrote the prior lock");
        }while(std::next_permutation(f.begin(),f.end()));
        for(float length:{.00004f,.01f}){
            std::vector<float> w(3,1);
            float a=length*length*scale*scale;
            B::pinSliver(f,a,.25f*a,.25f*a,scale,w);
            check(!w[0]&&!w[1]&&!w[2],"released a triangle without a stable lever");
        }
    }
}

static void checkNarrowStrip(){
    for(float scale:{.5f,1.f,2.f})for(bool mirrored:{false,true}){
        ExternalCloth c;
        for(P p:{P{0,0,0},P{.16f,0,0},P{.16f,.009f,0},P{0,-.007f,0}})
            c.posed.push_back(c.mul(p,scale));
        for(P v:{P{0,.11f,0},P{0,.14f,-.04f},P{.02f,.14f,-.06f},P{.01f,.11f,0}})
            c.offset.push_back(c.mul(v,scale));
        ExternalSkirtBend::Hinge h{0,1,2,3,0,0};
        if(mirrored)std::swap(h.p,h.q);
        auto top=c.mul(c.add(c.offset[0],c.offset[3]),.5f);
        auto hem=c.mul(c.add(c.offset[1],c.offset[2]),.5f);
        check(ExternalSkirtBend::shareSides(c,h),"missed a long narrow strip");
        check(c.offset[0]==top&&c.offset[3]==top&&c.offset[1]==hem&&c.offset[2]==hem,
              "lost the difference between upper and lower contact");
        auto before=c.offset;
        c.posed[2][0]=.02f*scale;
        check(!ExternalSkirtBend::shareSides(c,h)&&c.offset==before,"coupled two tips at the same end");
        c.posed[2][0]=.16f*scale;c.posed[2][1]=.08f*scale;
        check(!ExternalSkirtBend::shareSides(c,h)&&c.offset==before,"coupled a broad panel");
    }
}

static void checkWideSpans(){
    for(float scale:{.5f,1.f,2.f}){
        ExternalCloth c;c.scale=scale;
        for(P v:{P{0,0,0},P{.12f,0,0},P{.06f,.03f,0},P{.06f,-.03f,0}}){
            c.cloth.push_back({v,{}});
            c.posed.push_back(c.mul(v,scale));
        }
        c.faces={{0,1,2},{1,0,3}};c.offset.resize(4);
        auto& bend=c.skirtLayers.bend;
        c.center[1]=.1f;bend.prepare(c);
        check(bend.wide.empty(),"treated a fixed waist as a free hem");
        c.center[1]=.4f;bend.prepare(c);
        check(!bend.wide.empty(),"missed a wide skirt strip");
        for(auto& p:c.offset)p={0,.08f*scale,.04f*scale};
        auto moved=c.offset;bend.limitSpan(c);
        check(c.offset==moved,"removed a rigid lift");
        c.offset.assign(4,P{});c.offset[0][0]=-.11f*scale;
        auto contact=c.offset[0];bend.limitSpan(c);
        check(c.offset[0]==contact&&c.offset[2]==P{}&&c.offset[3]==P{},
              "pulled the contact back or changed a short edge");
        auto edge=c.sub(c.add(c.posed[0],c.offset[0]),c.add(c.posed[1],c.offset[1]));
        float length=std::sqrt(c.dot(edge,edge))/scale;
        check(length>.12f&&length<.15f,"excessive elongation across the long edge");
    }
}


// Thin hems can fold past a right angle under the input skin alone.
// Test mirrored winding and scale without any game assets.
static void checkSupportedFold(){
    const RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    for(float scale:{.5f,1.f,2.f})for(float sign:{-1.f,1.f})
    for(float a:{135.f,150.f,165.f,174.f,178.f}){
        ExternalCloth c;c.scale=scale;
        for(P v:{P{0,0,0},P{.075f,0,0},P{.035f,.0015f,0},P{.006f,-.024f,0}}){
            c.cloth.push_back({v,{}});
            c.posed.push_back(c.mul(v,scale));
            c.blend.push_back(identity);
        }
        float r=a*.01745329252f;
        c.posed[2][1]=scale*.0015f*std::cos(r);
        c.posed[2][2]=scale*.0015f*sign*std::sin(r);
        c.faces={{0,1,2},{1,0,3}};
        c.offset.resize(4);
        c.skirtLayers.bend.prepare(c);
        c.finishLayers(false);
        auto at=[&](size_t j){return c.add(c.posed[j],c.offset[j]);};
        auto axis=c.sub(at(1),at(0));
        auto n=c.cross(axis,c.sub(at(2),at(0))),m=c.cross(c.sub(at(3),at(0)),axis);
        auto old=c.cross(c.posed[1],c.posed[2]);
        check(c.dot(n,old)>0&&m[2]>0,"hem turned inside out while opening a crease");
        check(c.dot(c.unit(n),c.unit(m))>.35f,"skinned sliver pinned against winding");
    }
}

static void checkHinges(){
    checkSupportedFold();
    for(float scale:{.5f,1.f,2.f}){
        ExternalCloth c;c.scale=scale;
        for(P v:{P{0,0,0},P{.08f,0,0},P{.04f,.06f,0},P{.04f,-.06f,0},P{.25f,.25f,.04f}}){
            c.cloth.push_back({v,{}});
            c.posed.push_back(c.mul(v,scale));
        }
        c.faces={{0,1,2},{1,0,3}};
        c.offset.resize(c.cloth.size());
        auto& bend=c.skirtLayers.bend;
        bend.prepare(c);
        check(bend.hinges.size()==1,"open strip needs exactly one hinge");
        auto rest=c.offset;
        check(!bend.restore(c)&&c.offset==rest,"rest shape changed");
        for(auto& p:c.offset)p={.08f*scale,.02f*scale,-.12f*scale};
        auto translated=c.offset;
        check(!bend.restore(c)&&c.offset==translated,"lifted as one piece");
        c.offset[0][2]+=.06f*scale;c.offset[1][2]+=.06f*scale;
        auto cosine=[&](){
            auto at=[&](size_t j){return c.add(c.posed[j],c.offset[j]);};
            auto axis=c.sub(at(1),at(0));
            auto n=c.cross(axis,c.sub(at(2),at(0))),m=c.cross(c.sub(at(3),at(0)),axis);
            return c.dot(c.unit(n),c.unit(m));
        };
        check(std::abs(cosine())<.001f,"bad right angle fixture");
        check(bend.restore(c)&&cosine()>.82f,"right angle persisted");
        check(c.offset[4]==translated[4],"unconnected panel moved");
        check(!c.orient(),"folded the strip inside out");
        // An edge-on corner still needs the skinned direction to
        // restore its winding, when the pair is already back-folded.
        c.offset.assign(c.offset.size(),P{});
        c.posed[3]=c.mul({.04f,.005f,.005f},scale);
        c.offset[3][2]=-.01f*scale;
        check(cosine()<-.69f,"bad back-fold fixture");
        check(bend.restore(c)&&cosine()>.7f,"failed to restore the reversed corner");

        // With both faces oriented, forcing a back-folded reference
        // through the seam instead launches the opposite vertex.
        c.offset.assign(c.offset.size(),P{});
        c.posed[3]=c.mul({.04f,.04f,.005f},scale);
        c.offset[3][2]=-.045f*scale;
        check(cosine()<-.69f,"bad oriented fold fixture");
        check(bend.restore(c)&&cosine()>.8f&&c.offset[3][2]<0,"amplified a back-folded panel");
        c.faces.push_back({0,1,4});bend.prepare(c);
        check(bend.hinges.empty(),"non-manifold edge linked two layers");
        c.faces.pop_back();
        c.cloth[2].rest[2]=c.cloth[3].rest[2]=.06f;
        bend.prepare(c);
        check(bend.hinges.empty(),"flattened an authored pleat");
    }
}

static void checkSeams(){
    ExternalCloth c;
    RigWeight w{},other{};w.weight[0]=other.weight[0]=1.f;other.index[0]=1;
    c.cloth={{{0,0,0},w},{{0,1.e-8f,0},w},{{.01f,0,0},w},
             {{.01f,1.e-8f,0},other},{{0,0,1.e-8f},w}};
    c.parts.resize(1);
    for(size_t j=0;j<c.cloth.size();++j)c.parts[0].links.emplace_back(j,j);
    c.faces={{0,1,2},{1,2,3}};
    ExternalSkirtBend::sew(c);
    check(c.cloth.size()==4&&c.faces.size()==1,"welded a layer, weight change, or unconnected point");
    auto& links=c.parts[0].links;
    check(links.size()==5&&links[0].second==links[1].second&&links[0].second!=links[4].second,
          "lost a render corner or closed an independent seam");
    check(links[2].second!=links[3].second,"changed skinning across a seam");
}

static void checkThighBlend(){
    // Simulate a leg crossing the fourth-strongest ring influence.
    for(float t:{.039f,.041f}){
        RigWeight w{};
        for(int i=0;i<4;++i){w.index[i]=i+1;w.weight[i]=i==3?.04f:.32f;}
        ExternalSwing::supportPanel(w,5,t);
        float total=0,leg=0;
        for(int i=0;i<4;++i){
            total+=w.weight[i];
            if(w.index[i]==5)leg+=w.weight[i];
        }
        check(std::abs(leg-t)<1.e-6f&&std::abs(total-1)<1.e-6f,"lost a small leg driver");
        auto original=w;
        ExternalSwing::supportPanel(w,5,t*.8f);
        for(int i=0;i<4;++i)
            check(w.index[i]==original.index[i]&&w.weight[i]==original.weight[i],"stacked leg drivers");
    }
    std::array<std::pair<float,int>,6> weights{{{.4f,1},{.3f,2},{.15f,3},{.08f,4},{.04f,5},{.03f,6}}};
    ExternalSwing::retainLegs(weights,6,6,5);
    check(weights[2].second==5&&weights[3].second==6&&weights[2].first==.04f&&
          weights[3].first==.03f&&std::abs(weights[0].first+weights[1].first-.93f)<1.e-6f,
          "lost support on a panel spanning two legs");
}

static void checkNarrowFace(){
    ExternalCloth c;c.scale=1;
    for(P v:{P{0,0,0},P{.02f,0,0},P{0,.0000002f,0},P{0,.04f,0},P{0,-.04f,0}})
        c.cloth.push_back({v,{}});
    for(auto& p:c.cloth)c.posed.push_back(p.rest);
    c.offset.resize(c.posed.size());
    c.faces={{0,1,3},{1,0,4}};
    c.skirtLayers.bend.prepare(c);
    c.faces={{0,1,2}};
    check(!c.orient(),"changed a narrow face at rest");
    // Translation alone leaves the local signed area unchanged. The seam
    // can still invert when transformed out to a distant stage origin.
    for(auto& d:c.offset)d={.001f,0,0};
    check(c.orient(),"missed a displaced seam with full relative area");
    check(c.offset[2][1]-c.offset[0][1]>.000010f,"insufficient displaced seam clearance");
    std::fill(c.offset.begin(),c.offset.end(),P{});
    c.offset[2][1]=-.00000015f;
    check(c.orient(),"missed a nearly collapsed triangle before skinning");
    auto at=[&](size_t j){return c.add(c.posed[j],c.offset[j]);};
    auto n=c.cross(c.sub(at(1),at(0)),c.sub(at(2),at(0)));
    check(n[2]>.000010f*.02f,"too little winding margin after inverse skinning");
}

static void checkLongPanels(){
    const RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    RigPlan plan;
    plan.targets={"Hips","LeftUpLeg","RightUpLeg"};
    plan.bones.resize(3);
    for(auto& b:plan.bones){b.bind=identity;b.bind[13]=-1;}
    plan.bones[1].bind[12]=.075f;
    plan.bones[2].bind[12]=-.075f;
    ExternalRig rig;
    rig.parts.resize(1);auto& part=rig.parts.front();
    part.vertices={{.06f,.41f,.12f},{.06f,.32f,.12f},{.11f,.32f,.12f},
                   {.06f,.3f,.12f},{-.07f,.87f,0},{-.07f,.31f,0}};
    part.skin.resize(6);
    for(int i=0;i<6;++i){
        part.skin[i].weight[0]=1;
        part.skin[i].index[0]=i<4?0:1;
        if(i<3)plan.panels.insert(part.vertices[i]);
    }
    part.triangles={0,1,2};
    for(auto profile:{"SCSP","MLTD","PMX"}){
        rig.profile=profile;ExternalCloth c;c.prepare(rig,plan);
        check(c.legs.size()==1,"extended the body collider below the leg band");
        if(rig.profile=="PMX"){
            check(c.cloth.size()==1&&c.faces.empty(),"changed PMX panel selection");continue;
        }
        check(c.cloth.size()==3&&c.faces.size()==1&&c.parts[0].links.size()==3,
              "cut the hem or collected an unrelated vertex");
    }
}
static void checkSideReach(){
    auto weight=[](const char* profile,float z,bool fixed=false){
        TargetRig t;
        for(auto name:{"Hips","Head","Spine2"})t[name]={};
        std::map<std::string,P> pivots{{"Hips",{0,.92f,0}},{"Head",{0,1.346f,-.016f}},
            {"LeftArm",{-.14f,1.24f,0}}};
        RigPlan plan;std::map<std::string,int> ids;
        ExternalSwing swing(t,pivots,plan,ids,profile,false);
        RigWeight w{};w.index[0]=ids.at("Head");w.weight[0]=1;
        swing.fit({.28f,.93f,z},w,fixed);
        float mass=0;
        for(int i=0;i<4;++i)if(w.index[i]==ids.at("Spine2"))mass+=w.weight[i];
        return mass;
    };
    float a=weight("MLTD",-.052f),b=weight("MLTD",-.032f);
    check(a>.65f&&a<.9f&&std::abs(a-b)<.07f,"split a side lock at the rear support plane");
    check(weight("MLTD",-.052f,true)==0&&weight("MLTD",.16f)==0,"changed fixed or forward hair");
    check(weight("PMX",-.032f)<.25f,"changed PMX hair support");
}

static void checkClosedReturn(){
    ExternalCloth c;
    constexpr size_t n=16;
    c.cloth.push_back({{0,0,0},{}});
    for(int ring=0;ring<3;ring++)for(size_t i=0;i<n;i++){
        float t=6.28318531f*i/n,r=ring==0?.06f:.13f;
        c.cloth.push_back({{r*std::cos(t),ring==2?-.03f:0.f,r*std::sin(t)},{}});
    }
    for(size_t i=0;i<n;i++){
        auto a=i+1,b=(i+1)%n+1;
        c.faces.push_back({0,a,b});
        for(size_t j=0;j<2;j++,a+=n,b+=n){
            c.faces.push_back({a,b,b+n});c.faces.push_back({a,b+n,a+n});
        }
    }
    // An overlapping tab shares just one vertex with the centre patch.
    c.cloth.push_back({{.15f,0,.01f},{}});
    c.cloth.push_back({{.14f,0,.02f},{}});
    c.faces.push_back({1,3*n+1,3*n+2});
    auto old=c;
    ExternalSkirtCap::separate(old,false);
    check(old.caps.size()==n,"changed legacy fan policy");
    ExternalSkirtCap::separate(c,true);
    check(c.caps.size()==3*n&&c.faces.size()==2*n+1,"incorrect closed lining");
    for(auto f:c.caps)for(auto i:f)check(i<=2*n,"removed return wall or loose tab");
}

static void checkJacket(){
    std::map<std::string,P> pivots{{"Hips",{0,1,0}}};
    ExternalJacketHem hem;
    check(!hem.prepare(pivots),"bound a missing jacket");
    int n=0;
    for(auto side:{"Left","Right"}){
        for(auto sector:{"Front","FrontSide","BackSide","Back"}){
            float a=(.5f+n%4)*.78539816f*(n<4?-1.f:1.f);
            pivots[std::string(side)+sector+"Jacket1_S"]={.14f*std::sin(a),.9f,.14f*std::cos(a)};
            ++n;
        }
    }
    check(hem.prepare(pivots),"missed a complete fallback ring");
    n=0;for(auto& x:hem.ring)x.id=++n;
    auto weights=[&](P v){
        std::array<float,9> out{};
        hem.distribute(v,1.f,[&](int i,float u){out.at(i)+=u;});
        float sum=0;int terms=0;
        for(auto x:out){check(x>=0,"negative hem weight");sum+=x;terms+=x>0;}
        check(std::abs(sum-1)<1.e-5f&&terms<=4,"invalid four-bone blend");
        return out;
    };
    auto a=weights({-.00001f,.80f,-.20f}),b=weights({.00001f,.80f,-.20f});
    for(int i=0;i<9;++i)check(std::abs(a[i]-b[i])<.001f,"jacket rear seam split");
    check(a[0]>.05f&&a[0]<.8f,"locked skirt to a single driver");
    check(weights({0,1.10f,.20f})[0]>.9999f,"moved the belt");
    // A free panel near the last row should not lose most of its
    // response to the belt. Coupled decorations retain the old fit.
    const P nearPoint{0,.85f,.10f};
    auto freePanel=weights(nearPoint);
    float belt=0;
    hem.distribute(nearPoint,1.f,[&](int i,float v){if(i==0)belt+=v;},true);
    float reach=(.10f*.10f+.15f*.15f)/(.03f);
    check(std::abs(1-belt-.9f/std::sqrt(1+reach))<1.e-5f,"changed coupled panel response");
    check(belt-freePanel[0]>.09f,"near panel lost swing to the hip");
    for(float distance:{.25f,.5f,1.f,2.f}){
        float span=std::hypot(distance,.20f);
        float arm=(1-weights({distance,.80f,0})[0])*span;
        check(arm<=.9f*std::sqrt(3.f)*.1f+.00001f,"exceeded jacket rotation bound");
    }
    // Limit the lever, not the distance the entire cloth can travel.
    for(float radius:{.2f,.32f,.48f}){
        float swing=1-weights({radius,.80f,0})[0];
        float arm=swing*std::hypot(radius,.20f);
        check(arm>.10f&&arm<.16f,"a long hem magnified jacket rotation or lost its swing");
    }
    pivots.erase("LeftFrontJacket1_S");pivots.erase("RightFrontJacket1_S");
    check(!hem.prepare(pivots),"bridged a hole in the front anchors");
    pivots["LeftFrontJacket1_S"]={-.055f,.99f,.13f};
    pivots["RightFrontJacket1_S"]={.055f,.99f,.13f};
    for(auto [key,p]:std::map<std::string,P>(pivots))if(key.ends_with("Jacket1_S")){
        auto name=key;
        name.replace(name.size()-3,1,"2");p[1]=.95f;pivots[name]=p;
        name.replace(name.size()-3,1,"3");p[1]=.85f;pivots[name]=p;
    }
    check(hem.prepare(pivots)&&hem.rows.size()==2,"missing intermediate row");
    for(int j=0;j<2;j++)for(auto& knot:hem.rows[j])knot.id=j+1;
    auto mid=weights({0,.90f,.14f});
    check(mid[1]>.01f&&std::abs(mid[1]-mid[2])<1.e-5f,"panel no longer follows height");
    check(weights({0,.8f,.14f})[1]==0,"bottom still follows the upper chain");
    ExternalRig rig;rig.profile="SCSP";
    rig.bones={"Bow_L_A","Bow_L_B"};rig.parents={"Hips","Bow_L_A"};
    rig.origins={P{-.12f,1,-.09f},P{-.06f,.56f,-.1f}};
    pivots["LeftBackCloth1_S"]={-.12f,1,-.09f};
    std::map<std::string,size_t> source{{rig.bones[0],0},{rig.bones[1],1}};
    auto pick=[&](size_t i){return WaistOrnamentBinding(rig,i,source,pivots,[](P p){return p;});};
    check(pick(0)=="Hips"&&pick(1)=="LeftBackCloth1_S","belt bow became a thigh collider");
    rig.parents[0]="LeftUpLeg";check(pick(1).empty(),"rebound an authored thigh bow");
    rig.parents[0]="Hips";rig.profile="PMX";check(pick(1).empty(),"overrode a PMX binding");
}

static void checkTwist(){
    using A=LimbAttachments;
    std::map<std::string,RigPoint> target{{"LeftUpLeg",{}},{"LeftUpLeg_Roll_H",{}},{"RightUpLeg",{}}};
    check(A::twist("MOMO_MD_L__twist_x50","MOMO_L","LeftUpLeg",target)=="LeftUpLeg_Roll_H",
          "mid-thigh twist followed the shin");
    check(A::twist("MOMO_RT_L__twist_x0","MOMO_L","LeftUpLeg",target)=="LeftUpLeg",
          "root twist followed a roll driver");
    check(A::twist("MOMO_MD_R__twist_x50","MOMO_R","RightUpLeg",target)=="RightUpLeg",
          "missing roll driver lost the thigh");
    for(const std::string name:{"MOMO_MD_R__twist_x50","MOMO_MD_L__rot_x50","OTHER_MD_L__twist_x50"})
        check(A::twist(name,"MOMO_L","LeftUpLeg",target).empty(),"borrowed an unrelated twist");
}

static void checkCoveredWrist(){
    for(std::string side:{"Left","Right"}){
        const float dir=side=="Left"?-1.f:1.f;
        const std::string hand=side+"Hand",arm=side+"ForeArm";
        ExternalRig rig;
        rig.profile="UMA";
        rig.bones={hand,hand+"Middle1",hand+"Middle3","Cuff","Trim","Pin"};
        rig.parents={arm,hand,hand+"Middle1",arm,"Cuff",arm};
        rig.origins={{0,0,0},{dir*.06f,0,0},{dir*.12f,0,0},{dir*.04f,0,0},{dir*.2f,0,0},{dir*.05f,0,0}};
        auto& part=rig.parts.emplace_back();
        part.vertices={{dir*.04f,.04f,.03f},{dir*.05f,-.04f,-.03f},{dir*.14f,0,0}};
        part.skin.assign(3,RigWeight{{1},{3}});
        std::map<std::string,size_t> index;
        for(size_t i=0;i<rig.bones.size();++i)index.emplace(rig.bones[i],i);
        std::map<std::string,P> target{{hand,{}},{arm,{}}};
        const std::map<std::string,std::string> swing;
        auto role=[](const std::string& name){return name;};
        std::vector<size_t> usage{0,0,0,3,1,1};
        auto pick=[&](size_t i,const std::string& fallback){
            LimbAttachments rules(rig,index,target,role,usage);
            return rules.anchor(rig,i,index,target,role,swing,fallback);
        };
        check(pick(3,hand).empty()&&pick(4,hand).empty(),"covered hand lost its wrist driver");
        check(pick(5,hand)==arm,"unrelated forearm trim also moved to wrist");
        check(pick(3,side=="Left"?"RightHand":"LeftHand")==arm,"opposite hand accepted");
        usage[0]=1;
        check(pick(3,hand)==arm,"weighted hand promoted a sleeve");
        usage[0]=0;usage[2]=1;
        check(pick(4,hand)==arm,"weighted digit promoted a sleeve");
        usage[2]=0;
        part.vertices[2][0]=dir*.1f;
        check(pick(3,hand)==arm,"short sleeve promoted to hand");
        part.vertices[2][0]=dir*.14f;
        part.vertices[1][2]=.03f;
        check(pick(3,hand)==arm,"one-sided decoration promoted to hand");
    }
}

static void checkLimbAttachments(){
    checkTwist();
    ExternalRig rig;
    rig.profile="SCSP";
    rig.bones={"Cord","Pendant","Mid","RightLeg","ArmTrim","Sleeve","Loop","Loop"};
    rig.parents={"RightUpLeg","Cord","RightUpLeg","Mid","Twist","ArmTrim","RightLeg","LeftLeg"};
    std::map<std::string,size_t> index;
    for(size_t i=0;i<rig.bones.size();++i)index.try_emplace(rig.bones[i],i);
    std::map<std::string,P> target;
    for(auto n:{"RightUpLeg","RightLeg","LeftLeg","LeftArm","LeftArm_Roll_H","LeftForeArm","LeftHand","Head"})
        target[n]={};
    auto role=[](const std::string& name){return name=="Twist"?"LeftArm_Roll_H":name;};
    std::map<std::string,std::string> swing;
    LimbAttachments rules(rig,index,target,role);
    auto pick=[&](size_t i,const std::string& fallback="RightLeg"){
        return rules.anchor(rig,i,index,target,role,swing,fallback);
    };
    check(pick(0)=="RightUpLeg"&&pick(1)=="RightUpLeg","pendant crossed the knee");
    check(pick(1,"RightUpLeg").empty(),"same limb fallback was altered");
    check(pick(2).empty(),"intermediate joint on limb collapsed");
    check(pick(4,"LeftForeArm")=="LeftArm"&&pick(5,"Head")=="LeftArm","bow left its upper arm");
    check(pick(6,"LeftLeg").empty()&&pick(7).empty(),"ambiguous parent");
    rig.bones[0]="Knee__rot_Shin__z50";
    check(pick(0).empty(),"joint rotation helper treated as a pendant");
    rig.bones[0]="Thigh__twist_x50";
    check(pick(0).empty(),"joint twist helper treated as a pendant");
    rig.bones[0]="Cord";
    rig.parents[0]="RightLeg";
    check(pick(1,"RightFoot")=="RightLeg","trim crossed the ankle");
    swing["Cord"]="RightLegRibbon_S";
    check(pick(1,"RightFoot").empty(),"simulated trim rebound");
    rig.parents[4]="LeftHand";
    check(pick(5,"LeftForeArm").empty(),"hand child redirected");
    rig.parents[4]="Sleeve";
    check(pick(5,"Head").empty(),"parent cycle was accepted");
    rig.profile="PMX";
    check(pick(0,"RightFoot").empty(),"PMX mount changed");
}

static void checkCollar(){
    ExternalRig rig;rig.profile="SCSP";
    rig.bones={"Root","Side","Tassel","Tip"};
    rig.parents={"","Root","Side","Tassel"};
    rig.origins={{0,1.35f,0},{.10f,1.32f,0},{.11f,1.20f,0},{.11f,1.10f,0}};
    std::map<std::string,size_t> index{{"Root",0},{"Side",1},{"Tassel",2},{"Tip",3}};
    std::map<std::string,P> target{{"Head",{0,1.32f,0}},{"Neck",{0,1.26f,0}},
        {"LeftArm",{-.12f,1.20f,0}},{"RightForeArm",{.3f,1.19f,0}}};
    auto role=[](const std::string& key){return key=="Elbow_R"?"RightForeArm":key;};
    auto fit=[](P p){return p;};
    auto bind=[&](size_t i){return DetachedCollarBinding(rig,i,index,target,role,fit);};
    check(bind(2)=="Neck"&&bind(3)=="Neck","head accessory stretched towards an arm");
    rig.parents[1]="Elbow_R";
    check(bind(2).empty(),"sleeve attached to an unrelated neck");
    LimbAttachments limb(rig,index,target,role);
    check(limb.anchor(rig,3,index,target,role,std::set<std::string>{},"Spine2")=="RightForeArm",
          "cuff ribbon followed chest instead of source elbow");
    rig.parents[1]="Root";rig.origins[0][1]=.91f;
    check(bind(2).empty(),"waist accessory attached to neck");
    rig.origins[0][1]=1.35f;rig.profile="PMX";
    check(bind(2).empty(),"PMX accessory driver changed");
}

static void checkAccessoryChains(){
    checkCollar();
    ExternalRig rig;
    rig.profile="SCSP";
    rig.bones={"Mount","Cord","Pendant"};
    rig.parents={"Spine2","Mount","Cord"};
    rig.origins={{.04f,1.18f,-.06f},{.08f,.84f,-.21f},{.13f,.58f,-.33f}};
    std::map<std::string,size_t> index{{"Mount",0},{"Cord",1},{"Pendant",2}};
    std::map<std::string,P> target{{"Spine2",{0,1.15f,0}},{"Hips",{0,.92f,0}},{"RightUpLeg",{.07f,.85f,0}}};
    auto role=[](const std::string& name){return name;};
    auto fit=[](P p){return p;};
    auto chest=[&](){return TorsoDecorationBinding(rig,2,index,target,role);};
    auto belt=[&](){return DetachedWaistBinding(rig,2,index,target,role,fit);};
    check(chest()=="Spine2"&&belt().empty(),"back ornament became a leg collider");
    rig.parents[0]="RightUpLeg";
    check(chest().empty()&&belt().empty(),"authored leg chain rebound");
    rig.parents[0]="";
    check(belt().empty(),"unparented shoulder item attached to belt");
    rig.origins[0]={.01f,.915f,-.06f};
    check(belt()=="Hips","separate belt armature lost its root");
    rig.profile="PMX";
    check(belt().empty(),"PMX attachment overridden");
    rig.parents[0]="Spine2";
    check(chest().empty(),"PMX back attachment overridden");
    rig.profile="SCSP";rig.parents={"Hips","Streamer_L_A0","Streamer_L_A1"};
    rig.bones={"Streamer_L_A0","Streamer_L_A1","End"};
    index={{"Streamer_L_A0",0},{"Streamer_L_A1",1}};
    check(WaistStreamerBinding(rig,2,index,target,fit)=="Hips","weighted tip lost the waist chain");
    check(ExternalPanelName("skart_l_a1",true)&&!ExternalPanelName("skart_l_a1",false)&&
          !ExternalPanelName("skate",true),"panel aliases");
}

static void checkRadiusAndLining(){
    ExternalCloth c;c.scale=1;
    RigMatrix bind{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    for(P p:{P{0,-.22f,0},P{.08f,-.22f,0},P{.04f,-.16f,0},P{.04f,-.28f,0},
             P{.04f,-.16f,.002f},P{.42f,-.15f,0}}){
        c.posed.push_back(p);c.cloth.push_back({p,{}});
        c.blend.push_back(bind);c.offset.push_back({0,0,.37f});
    }
    c.faces={{0,1,2},{1,0,3}};
    c.layers.push_back({2,4,{0,0,1}});
    c.skirtLayers.bend.prepare(c);
    auto base=c.offset;
    c.foldAfterLimit();
    check(c.offset==base,"changed an admissible pose");
    c.offset[2][2]=.401f;
    c.foldAfterLimit();
    check(c.offset[4][2]+.00201f>=c.offset[2][2],"cap left the lining outside");
    check(c.limited>0&&!c.orient(),"bounded contact inverted the panel");
    check(c.offset.back()==base.back(),"unconnected belt moved");
    for(auto d:c.offset)check(c.dot(d,d)<=.38001f*.38001f,"displacement limit exceeded");
}

static void checkSkirtSupport(){
    using C=ExternalCloth;
    constexpr int B=C::B,N=C::N;
    ExternalSkirtEnvelope<B,N> envelope;
    C c;
    unsigned seed=337;
    auto random=[&](){seed=seed*1664525u+1013904223u;return float(seed>>8)/16777216.f;};
    auto point=[&]()->P{return {random()-.5f,random()-.5f,random()-.5f};};
    // Include missing rings, endpoints at integer heights, ties and rows
    // that round outwards at the last representable interpolation weight.
    for(int pose=0;pose<12;++pose){
        for(auto& r:c.hull){
            r.valid=random()>.12f;
            for(auto& v:r.support)v=r.valid?.01f+.33f*random():-1.e6f;
        }
        for(auto& normal:c.normals)normal=C::unit(point());
        envelope.prepare(c.hull);
#if defined(_M_X64) || defined(__SSE2__)
        ExternalSkirtSupport<N> batch(c.normals);
#endif
        for(int test=0;test<192;++test){
            float lo=random()*(B-1),hi=std::min(float(B-1),lo+random()*10.f);
            if(test%4==0)lo=std::floor(lo);
            if(test%5==0)hi=lo;
            if(test%11==0)hi=std::ceil(hi);
            bool local=test%2!=0;
            float margin=local?.008f:.004f,scale=.55f+random();
            P p[]={point(),point(),point()};
            if(test%7==0)for(auto& v:p)v={};
            P radial=C::unit(point());
            int axis=-1,clear=-1;
            float best=1.e6f,plane=0,sum=0;P gradient{};
            for(int k=0;k<N;++k){
                auto end=[&](float t){
                    int u=int(t),v=std::min(u+1,B-1);
                    float a=c.hull[u].support[k],b=c.hull[v].support[k];
                    if(!c.hull[u].valid||!c.hull[v].valid)return std::max(a,b);
                    float y=a+(t-u)*(b-a);
                    return local?y+.20f*(std::max(a,b)-y):y;
                };
                float h=std::max(end(lo),end(hi));
                for(int j=int(lo)+1;j<hi;++j)h=std::max(h,c.hull[j].support[k]);
                check(!envelope.clear(int(lo),int(hi),k,std::nextafter(h,-INFINITY)),"culled a possible contact");
                if(clear>=0)continue;
                auto n=c.normals[k];float bound=h+margin*scale;
                float gap=bound-std::min({C::dot(p[0],n),C::dot(p[1],n),C::dot(p[2],n)});
                if(gap<=0){clear=k;axis=-1;continue;}
                float align=C::dot(radial,C::directions()[k]);
                if(align<.1f)continue;
                float cost=gap/(.4f+.6f*align);
                if(cost<best){best=cost;axis=k;plane=bound;}
                if(!local){
                    float w=align/(.005f*scale+cost);w*=w;w*=w;
                    gradient=C::add(gradient,C::mul(n,w));sum+=w;
                }
            }
#if defined(_M_X64) || defined(__SSE2__)
            auto hit=local?batch.scan<true>(c.hull,lo,hi,p,radial,C::directions(),margin,scale)
                          :batch.scan<false>(c.hull,lo,hi,p,radial,C::directions(),margin,scale);
            check(hit.axis==axis&&hit.clear==clear,"changed first separation or closest plane");
            if(axis>=0)check(hit.plane==plane&&hit.gradient==gradient&&hit.sum==sum,"changed contact displacement");
#endif
        }
    }
}

static void checkShapeMetrics(){
    using namespace ClothTest;
    Points flat{{0,0,0},{.05f,0,0},{0,.04f,0},{0,-.04f,0}};
    std::vector<Face> panels{{0,1,2},{1,0,3}};
    Shape sheet(flat,panels);
    auto kink=flat;kink[3]={0,0,.04f};
    auto bend=sheet.measure(flat,kink);
    check(sheet.hinges.size()==1&&bend.created==1&&bend.sharp==1,"missed a right angle");
    check(sheet.measure(kink,flat).removed==1,"missed a recovered edge");
    check(Shape(kink,panels).hinges.empty(),"counted an authored pleat");
    auto inverted=flat;inverted[3][1]=.04f;
    check(sheet.measure(flat,inverted).flips==1,"missed an inverted triangle");
    auto tiny=flat;tiny[1][0]=.001f;
    check(Shape(tiny,panels).hinges.empty(),"included a short edge");
    auto invalid=flat;invalid[1][1]=NAN;
    bool rejected=false;
    try{sheet.measure(flat,invalid);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"invalid vertices counted as a clean measurement");
    Triangle plane{flat[0],flat[1],flat[2]};
    Triangle leg{{{.01f,.01f,-.05f},{.01f,.01f,.05f},{.02f,.01f,.05f}}};
    check(intersects(plane,leg)&&!intersects(plane,plane),"contact sample mismatch");
}

int main(){
    checkClosedReturn();
    checkShapeMetrics();
    checkSkirtSupport();checkThighBlend();checkNarrowFace();
    checkCoveredWrist();checkLimbAttachments();checkAccessoryChains();checkRadiusAndLining();
    checkCollapsedStrip();
    checkNarrowStrip();
    checkWideSpans();checkHinges();checkSeams();checkJacket();checkLongPanels();checkSideReach();
    checkEdgeLimit();
    Dress d;
    auto& c=d.cloth;auto& solver=c.skirtLayers;
    check(!solver.pairs.empty(),"missed the two flounces");
    check(!solver.repair(c),"rest pose changed");
    // One sector of the cover passes behind the inner panel. Keep the
    // lower hem and the body solver's displacement unchanged.
    size_t tip=d.split+Dress::sectors;
    for(float scale:{.5f,1.f,2.f}){
        c.scale=scale;
        for(size_t i=0;i<c.posed.size();++i){
            auto p=c.cloth[i].rest;
            if(i==tip)p[0]-=.025f;
            c.posed[i]=ExternalCloth::mul({-p[2],p[1],p[0]},scale);
            c.offset[i]={0,.003f,0};
        }
        auto before=c.offset;
        check(solver.repair(c),"skipped existing crossing");
        check(c.posed[tip][2]+c.offset[tip][2]>.165f*scale,"failed to restore layer order");
        for(size_t i=0;i<d.split;++i)check(c.offset[i]==before[i],"moved the inner tier");
        check(c.offset[tip+Dress::sectors/2]==before[tip+Dress::sectors/2],"moved the opposite side");
        check(!solver.repair(c),"repeated correction on separated panels");
    }
    check(Dress(.18f,true).cloth.skirtLayers.pairs.empty(),"treated a lining as a tier");
    check(Dress(.15f).cloth.skirtLayers.pairs.empty(),"reversed authored layer order");
    check(Dress(.1655f).cloth.skirtLayers.pairs.empty(),"paired nearly coincident shells");
    d.rig.profile="UMA";solver.prepare(d.rig,c);
    check(!solver.pairs.empty(),"limited geometry-based tiers to one source");
    d.rig.profile="PMX";solver.prepare(d.rig,c);
    check(solver.pairs.empty()&&solver.bend.wide.empty()&&!solver.repair(c),"modified another rig profile");
    d.rig.profile="SCSP";d.rig.parts[0].uv.clear();solver.prepare(d.rig,c);
    check(solver.pairs.empty(),"guessed layer order without UV charts");
    std::cout<<"external skirt layer checks passed\n";
}
