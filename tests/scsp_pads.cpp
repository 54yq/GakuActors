// Synthetic SCSP pad fit and full-grip endpoint tests. No game assets required.
#include "ExternalScspPads.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace GakuActors;
using namespace GakuActors::FingerFit;

static std::pair<ExternalRig,RigPlan> sample(int sign=1,float reach=.0195f){
    ExternalRig rig;rig.profile="SCSP";
    auto& p=rig.parts.emplace_back();p.meshName="bodyskin";
    RigPlan plan;
    for(float x:{.58262f,.60640f,.61776f}){
        plan.targets.push_back(std::string(sign>0?"RightHandPinky":"LeftHandPinky")+char('1'+plan.targets.size()));
        plan.bones.push_back({{1,0,0,0,0,1,0,0,0,0,1,0,-sign*x,0,0,1},nullptr});
    }
    auto add=[&](int joint,float x,float y){
        p.vertices.push_back({sign*x,sign*y,0});
        RigWeight w{};w.index[0]=joint;w.weight[0]=1;
        p.skin.push_back(w);
    };
    add(0,.584f,.003f);
    for(int i=0;i<48;i++){
        add(1,.610f,i%2?.006f:-.006f);
        add(2,.61776f+reach,i%2?.002f:-.002f);
    }
    p.morphs.push_back({GripChannels::names[sign>0],std::vector<RigPoint>(p.vertices.size(),{0,-.002f,0})});
    return {rig,plan};
}
static void seamGrip(){
    for(int sign:{-1,1}){
        auto [rig,plan]=sample(sign);
        rig.bones=plan.targets;
        auto& skin=rig.parts[0];
        const char* tip=GripChannels::names[8+(sign>0)];
        const char* web=GripChannels::names[10+(sign>0)];
        RigPoint curl{.003f,.001f,-.004f};
        skin.morphs.push_back({tip,std::vector<RigPoint>(skin.vertices.size(),curl)});
        ExternalPart sleeve;
        sleeve.meshName="dress";
        sleeve.vertices={skin.vertices[2],skin.vertices[2],skin.vertices[1]};
        sleeve.vertices[0][2]+=.0000002f;
        sleeve.vertices[1][2]+=.00002f; // same cut cell, separate surface
        sleeve.skin={skin.skin[2],skin.skin[2],skin.skin[1]};
        sleeve.normals.resize(3,{0,1,0});
        sleeve.uv.resize(3,{.2f,.6f});
        sleeve.morphs.push_back({web,std::vector<RigPoint>(3,curl)});
        sleeve.morphs.push_back({"Cuff",std::vector<RigPoint>(3,curl)});
        rig.parts.insert(rig.parts.begin(),sleeve); // dress can precede skin
        rig.bones.push_back(rig.bones.at(2));
        rig.parts[0].skin[0].index[0]=3; // independent FBX cluster, same bone
        const auto authored=rig;
        auto seams=scspHandSeams(rig);
        assert(seams.size()==2);
        rig.parts[0].skin[0].index[0]=2; // remapped to the same target
        rig.parts[0].vertices[0][0]-=.002f;
        // Joint offsets must not invent a short edge between fingers.
        matchScspHandSeams(rig,seams,true);
        assert(rig.parts[0].vertices[0]==rig.parts[1].vertices[2]);
        assert(rig.parts[0].vertices[1]==sleeve.vertices[1]);
        assert(rig.parts[0].morphs.size()==2&&rig.parts[0].morphs[0].delta==sleeve.morphs[0].delta);
        fitScspPads(rig,plan);
        auto before=rig.parts[1];
        matchScspHandSeams(rig,seams);
        auto& cloth=rig.parts[0];
        assert(rig.parts[1].vertices==before.vertices);
        assert(cloth.normals==sleeve.normals&&cloth.uv==sleeve.uv&&cloth.morphs[1].delta==sleeve.morphs[1].delta);
        assert(cloth.vertices[1]==sleeve.vertices[1]&&cloth.morphs[0].delta[1]==curl);
        assert(cloth.morphs.size()==4&&cloth.morphs[0].delta[0]==RigPoint{});
        for(auto seam:seams){
            assert(cloth.vertices[seam.corner]==before.vertices[seam.skin]);
            for(auto& m:before.morphs){
                auto got=std::find_if(cloth.morphs.begin(),cloth.morphs.end(),[&](auto& t){return t.name==m.name;});
                assert(got!=cloth.morphs.end()&&got->delta[seam.corner]==m.delta[seam.skin]);
            }
        }
        for(int test=0;test<7;++test){
            auto edited=authored;
            auto& p=edited.parts[0];
            p=sleeve;
            if(test==0)edited.profile="UMA";
            if(test==1)p.attachment=ExternalPart::Attachment::Wings;
            if(test==2)p.meshName="ring";
            if(test==3)p.skin[0].index[0]=0;
            if(test==4)p.morphs[0].delta.clear();
            if(test==5)p.morphs.push_back(p.morphs.front());
            if(test==6)p.skin[0].weight[0]=.75f;
            auto pairs=scspHandSeams(edited);
            p.vertices[0][0]-=.002f;
            auto original=p.vertices[0];
            matchScspHandSeams(edited,pairs);
            assert(p.vertices[0]==original);
        }
    }
}

int main(){
    seamGrip();
    for(int side:{1,-1}){
        auto [rig,plan]=sample(side);auto before=rig.parts[0];
        fitScspPads(rig,plan);
        const auto& after=rig.parts[0];
        assert(after.vertices[0]==before.vertices[0]);
        assert(std::abs(side*after.vertices[2][0]-.63276f)<1.e-6f);
        assert(after.vertices[2]==after.vertices[6]);
        for(size_t j=0;j<after.skin.size();j++){
            for(int c=0;c<3;c++)
                assert(after.vertices[j][c]+after.morphs[0].delta[j][c]==
                       before.vertices[j][c]+before.morphs[0].delta[j][c]);
            assert(after.skin[j].index[0]==before.skin[j].index[0]);
            assert(after.skin[j].weight[0]==before.skin[j].weight[0]);
        }
    }
    for(int test=0;test<9;test++){
        auto [rig,plan]=sample(1,test==0?.015f:.0195f);
        auto& p=rig.parts[0];
        if(test==1)rig.profile="PMX";
        if(test==2)p.meshName="glove";
        if(test==3)p.attachment=ExternalPart::Attachment::Wings;
        if(test==4)plan.bones[1].bind[0]=2;
        if(test==5)plan.targets.pop_back();
        if(test==6)plan.bones[1].bind[13]=.02f;
        if(test==7){p.skin.resize(10);p.vertices.resize(10);}
        if(test==8)p.morphs.clear();
        auto before=p.vertices;
        fitScspPads(rig,plan);
        assert(before==p.vertices);
    }
    std::cout<<"Left/right fit, duplicate corners and nine negative controls passed.\n";
}
