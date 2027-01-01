#include "PmxSkin.hpp"
#include <iostream>
#include <limits>

using namespace GakuActors;
using namespace GakuActors::pmx_model;
using C=ExternalCloth;
using V=RigPoint;
using M=RigMatrix;

static void check(bool ok,const char* reason){
    if(!ok)throw std::runtime_error(reason);
}
static float distance(V a,V b){
    V v=C::sub(a,b);
    return std::sqrt(C::dot(v,v));
}
int main()try{
    Stage stage;
    std::map<std::string,int> keys;
    auto add=[&](const std::string& name,int parent,V rest){
        int i=int(keys.size());
        keys[name]=i;
        stage.order.push_back(i);
        stage.joint.push_back(i);
        stage.parents.push_back(parent);
        stage.pivots.push_back(rest);
        stage.carrierPivots.push_back(C::mul(rest,.8f));
        stage.secondary.push_back(false);
        return i;
    };
    stage.hips=add("Hips",-1,{});
    for(int side=0;side<2;++side){
        std::string s=side?"Right":"Left";
        float sign=side?1.f:-1.f;
        int a=add(s+"Arm",0,{sign*.1f,1,0});
        int b=add(s+"Arm_Roll_H",a,{sign*.25f,1,0});
        int e=add(s+"ForeArm",b,{sign*.4f,1,0});
        int t=add(s+"ForeArm_Roll_H",e,{sign*.53f,1,0});
        int w=add(s+"Hand",t,{sign*.65f,1,0});
        int m=add(s+"HandMiddle1",w,{sign*.72f,1,0});
        int p=add(s+"HandMiddle2",m,{sign*.75f,1,0});
        add(s+"HandMiddle3",p,{sign*.77f,1,0});
    }
    stage.native.resize(keys.size());
    stage.calibrate(keys);
    stage.displayScale=.8f;
    int h=keys.at("LeftHand"),e=keys.at("LeftForeArm"),a=keys.at("LeftArm");
    auto& pivots=stage.pivots;
    std::vector<M> carrier(keys.size(),Stage::eye);
    M bend{0,1,0,0,-1,0,0,0,0,0,1,0,0,0,0,1};
    for(auto& arm:stage.grip.arms){
        check(arm.hand>=0&&arm.fingers.size()==1,"missing arm");
        for(int i:arm.segments[1])carrier[i]=bend;
        V target=C::mul(C::add(pivots[arm.lower],C::point(bend,C::sub(pivots[arm.hand],pivots[arm.lower]))),stage.displayScale);
        V offset=C::sub(C::add(target,{.012f,.021f,-.008f}),stage.carrierPivots[arm.hand]);
        carrier[arm.hand]=Stage::translation(offset);
        for(int i:arm.fingers[0])carrier[i]=carrier[arm.hand];
    }
    auto original=carrier;
    auto evaluate=[&](std::array<float,2> grip,const M* handle=nullptr){
        return stage.evaluate(carrier,Stage::Input::Native,grip,handle);
    };
    auto position=[&](const std::vector<M>& pose,int i){return C::point(pose[i],pivots[i]);};
    auto goal=[&](int i){return C::mul(C::point(carrier[i],stage.carrierPivots[i]),1.f/stage.displayScale);};
    auto free=evaluate({}),left=evaluate({100,0}),both=evaluate({50,50}),half=evaluate({50,0});
    check(distance(position(free,h),goal(h))>.02f,"fixture must have a visible offset");
    check(distance(position(left,h),goal(h))<1.e-5f,"wrist misses held prop");
    check(distance(position(half,h),C::mul(C::add(position(free,h),goal(h)),.5f))<1.e-5f,"partial stand release");
    for(auto& arm:stage.grip.arms)
        check(distance(position(both,arm.hand),goal(arm.hand))<1.e-5f,"two-handed transfer");
    check(left[keys.at("RightHand")]==free[keys.at("RightHand")]&&left[0]==free[0],"free arm or hip changed");
    check(stage.evaluate(carrier,Stage::Input::Source,{100,0})==stage.evaluate(carrier),"authored PMX pose changed");
    check(evaluate({std::numeric_limits<float>::quiet_NaN(),0})==free,"invalid constraint activated");
    check(std::abs(distance(position(left,e),position(left,a))-.3f)<1.e-5f&&
          std::abs(distance(position(left,h),position(left,e))-.25f)<1.e-5f,"arm segment stretched");
    // A distal point with the real PMX palette must approach the handle.
    // No hand blend shape is present, as in the production BDEF path.
    int tip=keys.at("LeftHandMiddle3");
    V pad=C::add(pivots[tip],{-.012f,0,0});
    ExternalRig rig;
    auto& part=rig.parts.emplace_back();
    part.vertices={pad};part.skin={RigWeight{{1},{tip}}};
    stage.grip.capture(rig,pivots,stage.displayScale);
    M handle=Stage::translation(C::sub({0,0,.022f},C::point(left[tip],pad)));
    auto contact=evaluate({100,0},&handle);
    auto gap=[&](const std::vector<M>& pose){
        return GripChannels::clearance(C::point(handle,C::point(pose[tip],pad)));
    };
    check(gap(left)>.005f&&std::abs(gap(contact))<.0003f,"pad contact");
    Skin skin;
    skin.unit=1;skin.axis={1,1,1};skin.tab.parents=stage.parents;skin.tab.pivots=pivots;
    auto frame=skin.motion(stage,contact);
    check(distance(C::point(frame.skin[tip],pad),C::point(contact[tip],pad))<.00001f,"source BDEF disagrees with proxy");
    check(evaluate({},&handle)==free&&carrier==original,"release retained correction or altered native input");
    carrier[h][12]=-10;
    auto far=evaluate({100,0});
    check(distance(position(far,h),position(far,a))<=.55001f,"unreachable handle stretched arm");
    stage.joint[e]=-1;
    stage.grip.prepare(keys,stage.joint,stage.parents);
    check(evaluate({100,0},&handle)==evaluate({}),"missing elbow fallback");
    std::cout<<"PMX grip, handover, release and BDEF passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
