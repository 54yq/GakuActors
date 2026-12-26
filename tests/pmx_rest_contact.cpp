#include "../src/ExternalPanelFit.hpp"
#include <iostream>

using namespace GakuActors;
namespace {
using P=RigPoint;
using M=RigMatrix;
void require(bool ok,const char* what){
    if(!ok)throw std::runtime_error(what);
}
M shift(float x=0,float y=0,float z=0){
    return {1,0,0,0,0,1,0,0,0,0,1,0,x,y,z,1};
}
const M turn{0,0,-1,0,0,1,0,0,1,0,0,0,2,-.4f,.5f,1};
RigPlan makePlan(){
    RigPlan plan;
    plan.pmxSource=true;
    auto joint=[&](std::string name,float x,float y){
        plan.targets.push_back(name);
        plan.bones.push_back({shift(-x,-y)});
    };
    joint("Hips",0,.8f);joint("LeftUpLeg",-.07f,.8f);joint("RightUpLeg",.07f,.8f);
    joint("Skirt1_S",0,.8f);joint("Head",0,1.26f);
    joint("LeftArm",-.112f,1.12f);joint("RightArm",.112f,1.12f);
    joint("LeftForeArm",-.35f,1.12f);joint("Spine2",0,1.f);
    joint("LeftLeg",-.07f,.4f);joint("RightLeg",.07f,.4f);joint("Skirt2_S",.1f,.8f);
    return plan;
}
ExternalPart triangle(int joint,P a,P b,P c){
    ExternalPart p;
    p.vertices={a,b,c};p.skin.resize(3,RigWeight{{1},{joint}});
    p.normals.resize(3,P{0,0,1});p.triangles={0,1,2};
    return p;
}
float maximum(const ExternalCloth& solver){
    float v=0;
    for(auto p:solver.offset)for(auto x:p){
        require(std::isfinite(x),"invalid displacement");
        v=std::max(v,std::abs(x));
    }
    return v;
}
template<class T> void pose(T& solver,const M& m){
    std::fill(solver.skin.begin(),solver.skin.end(),m);
}
template<class T> void reset(T& solver){
    pose(solver,turn);solver.solve();
    require(maximum(solver)==0&&solver.contacts==0,"rigid motion left a correction");
    for(auto& part:solver.parts){
        part.stage(solver.cloth,solver.offset);
        for(auto [j,i]:part.links)
            require(part.stagedPositions[j]==solver.cloth[i].rest,"stale staged contact");
    }
    pose(solver,shift());solver.solve();
    require(maximum(solver)==0&&solver.contacts==0,"rest pose left a correction");
}
template<class T> void upperBody(T& solver,const ExternalRig& rig,const RigPlan& plan){
    solver.prepare(rig,plan);
    require(!solver.used.empty()&&!solver.offset.empty(),"missing skirt");
    pose(solver,shift());
    solver.skin[4]=shift(0,.07f);solver.skin[5]=shift(.025f);solver.skin[7]=shift(.05f);
    solver.offset[0]={.02f,0,0};
    solver.solve();
    require(solver.rigidRest()&&maximum(solver)==0,"upper-body motion disturbed the skirt");
}
void skirt(){
    auto plan=makePlan();
    ExternalRig rig;rig.profile="PMX";
    auto skirt=triangle(3,{-.07f,.68f,.05f},{.07f,.68f,.05f},{0,.78f,.05f});
    skirt.skin[1].index[0]=11;
    // A two millimetre authored gap. The raised tip later crosses the panel.
    auto leg=triangle(1,{-.04f,.72f,.025f},{.04f,.72f,.025f},{0,.71f,.048f});
    rig.parts={skirt,leg};
    ExternalCloth cloth;upperBody(cloth,rig,plan);
    cloth.skin[1]=shift(0,0,.010f);cloth.solve();
    require(maximum(cloth)>0,"leg contact was not solved");
    std::cout<<"leg contact "<<maximum(cloth)<<'\n';
    {
        // Real-time smoothing must release at rest. Scrubbing back to the
        // same first contact must not inherit a previous squat.
        ExternalCloth live=cloth;
        live.continuous=true;
        live.solve();
        auto first=live.offset;
        require(maximum(live)>0&&!live.lastField.empty()&&!live.lastBody.empty(),
                "continuous skirt lost leg contact");
        live.skin[1]=shift(0,0,.019f);
        live.solve();
        require(maximum(live)>0,"continuous skirt lost approaching contact");
        reset(live);
        require(live.lastField.empty()&&live.lastBody.empty(),"stale collision field at rest");
        live.skin=cloth.skin;
        live.solve();
        require(live.offset==first,"skirt correction depends on a previous run");
        require(cloth.lastField.empty()&&cloth.lastBody.empty(),"single pose retained history");
    }
    plan.pmxSource=false;
    ExternalCloth legacy;legacy.prepare(rig,plan);
    legacy.skin=cloth.skin;legacy.solve();
    require(legacy.offset==cloth.offset,"new contact differs from previous leg protection");
    pose(legacy,shift());legacy.solve();
    require(!legacy.rigidRest()&&maximum(legacy)>0,"fixture must reproduce prior rest push");
    std::cout<<"legacy gap push "<<maximum(legacy)<<'\n';
    reset(cloth);
    plan.pmxSource=true;
    ExternalPanelFit panel;upperBody(panel,rig,plan);
    panel.skin[11]=shift(.20f);panel.solve();
    require(maximum(panel)>0,"stretched skirt was not relaxed");
    std::cout<<"panel tension "<<maximum(panel)<<'\n';
    reset(panel);
    rig.profile="FBX";
    ExternalCloth fbx;fbx.prepare(rig,plan);pose(fbx,shift());
    require(!fbx.rigidRest(),"non-PMX solver changed");
}
void hair(){
    auto plan=makePlan();
    ExternalRig rig;rig.profile="PMX";
    auto hair=triangle(4,{-.21f,1.12f,.06f},{-.22f,1.13f,.06f},{-.23f,1.08f,.06f});
    hair.pmxSurface=ExternalPart::PmxSurface::Hair;
    auto body=triangle(8,{-.08f,1.1f,-.08f},{.08f,1.1f,-.08f},{0,.91f,-.08f});
    body.vertices.insert(body.vertices.end(),12,P{-.21f,1.12f,.02f});
    body.skin.insert(body.skin.end(),12,RigWeight{{1},{5}});
    body.normals.resize(body.vertices.size(),{0,0,1});
    rig.parts={hair,body};
    ExternalStrands strands;strands.prepare(rig,plan);
    require(!strands.arms.empty()&&strands.offset.size()==3,"missing hair or arm");
    reset(strands);
    strands.skin[5]=strands.skin[7]=shift(0,0,.002f);strands.solve();
    require(!strands.rigidRest()&&maximum(strands)==0,"distant arm moved hair");
    strands.skin[5]=strands.skin[7]=shift(0,0,.054f);strands.solve();
    require(maximum(strands)>0,"arm did not displace long hair");
    std::cout<<"hair arm contact "<<maximum(strands)<<'\n';
    reset(strands);
    // A bind-pose intersection should not impose a permanent safety offset.
    auto rear=triangle(4,{-.02f,1.f,-.07f},{.02f,1.f,-.09f},{0,1.04f,-.09f});
    rear.pmxSurface=ExternalPart::PmxSurface::Hair;
    rig.parts={rear,body};
    ExternalStrands back;back.prepare(rig,plan);
    require(!back.rearClearance.empty()&&back.rearClearance[0]>0,"rear lock fixture");
    reset(back);
    back.skin[5]=back.skin[7]=shift(0,.04f);back.solve();
    require(!back.rigidRest()&&maximum(back)==0,"unrelated motion pushed an authored overlap");
    back.skin[8]=shift(0,0,.04f);back.solve();
    require(!back.rigidRest()&&maximum(back)==0,"rear clearance pushed through open air");
    back.skin[8]=shift(0,0,-.005f);back.solve();
    require(maximum(back)>0&&back.torso.crossings(back,back.scale)==0,"torso contact unresolved");
    std::cout<<"hair torso contact "<<maximum(back)<<'\n';
    reset(back);
}
}
int main(){
    try{skirt();hair();std::cout<<"PMX rest contact passed\n";}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
