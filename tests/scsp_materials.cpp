#include <nlohmann/json.hpp>
#include "ExternalScsp.hpp"
#include "ExternalFbx.hpp"
#include <cassert>
#include <iostream>
using namespace GakuActors;

static void checkFaceLight(){
    using FL=Scsp::FaceLight;
    const RigMatrix eye={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,-2,1};
    const RigPoint center{0,0,-2};
    const FL::V global={.3f,1.f,.838f,.2f};
    auto eval=[&](FL::V dir,RigPoint p,bool ortho=false){
        return FL::sample({dir,global},eye,p,ortho,eye);
    };
    assert(eval({0,0,1,0},center)==global);
    assert(eval({1,0,0,0},center)[0]==1.f);
    auto dark=eval({0,0,-1,0},center);
    assert(dark[0]>1.9f);
    for(int i=1;i<4;++i)assert(dark[i]==global[i]);
    assert(eval({0,0,0,1},center)==global);
    assert(eval({1,0,0,0},{})==global);
    assert(eval({0,0,1,0},{0,1,0})==global);
    assert(eval({0,0,NAN,0},center)==global);
    assert(FL::sample({{1,0,0,0},global},eye,center,false,{})==global);
    // Perspective rays change off axis, orthographic and world-space
    // lights do not. Mirror the X and Z axes together for the rear view.
    auto side=eval({1,0,0,0},{2,0,-2});
    assert(side[0]>1.69f&&side[0]<1.72f);
    assert(eval({1,0,0,0},{2,0,-2},true)[0]==1.f);
    assert(eval({1,0,0,1},{2,0,-2})[0]==1.f);
    auto rear=eye;rear[0]=rear[10]=-1;
    assert(FL::sample({{0,0,1,0},global},rear,center,false,eye)==dark);
    assert(FL::sample({{0,0,1,1},global},rear,center,false,eye)==global);
    auto scaled=eye;scaled[10]=.37f;
    assert(FL::sample({{0,0,-1,0},global},eye,center,false,scaled)==dark);
    float last=3;
    for(int i=-1000;i<=1000;++i){
        float c=.001f*i;
        auto value=eval({std::sqrt(std::max(0.f,1-c*c)),0,c,0},center);
        assert(value[0]<=last&&value[0]>=global[0]);
        last=value[0];
    }
}

static void checkFaceShade(){
    checkFaceLight();
    using Json=nlohmann::json;
    const std::string key="face/08_face_00_col";
    auto legacy=Json::object();
    auto card=Json{{"scspFaceShadeOn",{{key,false},{"face/other",true}}}};
    assert(Scsp::maskOnlyFace(card,key,false,false));
    assert(!Scsp::maskOnlyFace(card,key,true,true));
    assert(!Scsp::maskOnlyFace(card,"face/other",true,false));
    assert(!Scsp::maskOnlyFace(card,"face/09_face_00_col",true,false));
    assert(!Scsp::maskOnlyFace(card,"bodyskin/08_face_00_col",true,false));
    assert(Scsp::maskOnlyFace(legacy,key,true,false));
    assert(!Scsp::maskOnlyFace(legacy,key,false,false));
    assert(!Scsp::maskOnlyFace(legacy,key,true,true));
    assert(!Scsp::maskOnlyFace(legacy,"face/_face_00_col",true,false));
    assert(!Scsp::maskOnlyFace(legacy,"face/8_face_01_col",true,false));
    for(auto value:{Json::object(),Json(false),Json(nullptr),Json{{key,0}},Json{{key,"false"}}}){
        card["scspFaceShadeOn"]=value;
        assert(!Scsp::maskOnlyFace(card,key,true,false));
    }
    assert(Scsp::shadowRed(255,0,1)==0);
    assert(Scsp::shadowRed(255,255,1)==255);
    assert(std::abs(Scsp::shadowRed(255,127,1)-127)<.001f);
}

static void checkNeckFill(){
    RigPlan plan;plan.targets={"Neck","Head","Spine2"};
    ExternalPart p;p.neckSurface=true;
    p.vertices.resize(4);p.uv={{0,0},{1,0},{1,1},{0,1}};
    p.triangles={0,1,2,0,2,3};p.skin.resize(4);
    for(auto& w:p.skin){w.weight[0]=.6f;w.weight[1]=.4f;w.index[1]=1;}
    Scsp::Plane tex{16,16,false,false,std::vector<unsigned char>(256,0)};
    auto original=Scsp::missingNeck(p,plan,16,16,&tex);
    assert(original.amount.empty()&&original.authored==256);
    tex.data[0]=254;tex.data[1]=128;tex.data[2]=255;
    auto before=tex.data;
    auto partial=Scsp::missingNeck(p,plan,16,16,&tex);
    assert(before==tex.data&&partial.authored==255&&partial.filled==1);
    assert(partial.amount[0]==0&&partial.amount[1]==0&&partial.red(2,1)==0);
    assert(partial.red(2,0)==127.5f);
    auto absent=Scsp::missingNeck(p,plan,16,16,nullptr);
    assert(absent.filled==256&&absent.authored==0);
    p.neckSurface=false;
    assert(!Scsp::missingNeck(p,plan,16,16,nullptr).filled);
    p.neckSurface=true;
    for(auto& w:p.skin){w.index[0]=2;w.weight[0]=.25f;w.weight[1]=.75f;}
    auto edge=Scsp::missingNeck(p,plan,16,16,nullptr);
    assert(std::abs(edge.red(8,1)-63.75f)<.01f);
    for(auto& w:p.skin){w.weight[0]=.8f;w.weight[1]=.2f;}
    assert(!Scsp::missingNeck(p,plan,16,16,nullptr).filled);
}
int wmain(int argc,wchar_t** argv){
    checkFaceShade();
    checkNeckFill();
    Scsp::Plane test{2,1,true,true,{0,255}};
    assert(test.level({0,0},15)==0&&test.level({1,0},15)==15);
    test.clampU=false;
    assert(test.level({-.25f,0},15)==15&&test.level({.5f,0},15)==8);
    assert(Scsp::rimStep(.72f)==0&&Scsp::rimStep(.85f)==15);
    Scsp::RimVertex v{0,0,153};
    assert(v.alpha(0,0xbc)==12&&v.alpha(15,0xbc)==0x9c);
    for(int step=1;step<=15;step++)
        assert(v.alpha(step,12)>=v.alpha(step-1,12));
    if(argc==1)return 0;
    if(argc==2)return !Scsp::Library::read(argv[1]).bindings.empty();
    assert(argc==3);
    auto rig=ReadExternalRig(argv[1]);
    assert(rig.profile=="SCSP");
    auto lib=Scsp::Library::read(argv[2]);
    int eyes=0,face=0,dynamic=0;
    auto ring=lib.find("@ring")[Scsp::Ring];
    int counts[4]{},lit[4]{},maxima[4]{};
    for(auto& p:rig.parts){
        auto key=p.meshName+"/"+p.texture.stem().string();
        auto binding=lib.find(key);
        if(binding[Scsp::EyeBase]&&binding[Scsp::EyeHigh]){
            auto high=binding[Scsp::EyeHigh];
            int peak=0;
            for(size_t j=3;j<high->data.size();j+=4)peak=std::max(peak,int(high->data[j]));
            if(peak>0&&peak<255)++eyes;
        }
        if(binding[Scsp::Shade]&&p.meshName=="face"){
            for(auto uv:p.uv)if(binding[Scsp::Shade]->level(uv,255)<255)++face;
        }
        if(binding[Scsp::RimGreen]&&binding[Scsp::Rim]){
            for(auto uv:p.uv)if(binding[Scsp::RimGreen]->level(uv,15)!=binding[Scsp::Rim]->level(uv,15))++dynamic;
        }
        for(int i=0;i<4;++i)if(auto map=binding[i]){
            ++counts[i];
            assert(p.uv.size()==p.vertices.size());
            if(i==Scsp::Spec){
                assert(map->data.size()==3ull*map->w*map->h);
                for(size_t j=2;j<map->data.size();j+=3){
                    if(map->data[j])++lit[i];
                    maxima[i]=std::max(maxima[i],int(map->data[j]));
                }
                continue;
            }
            for(auto uv:p.uv){
                auto level=map->level(uv,15);
                if(level)++lit[i];
                maxima[i]=std::max(maxima[i],level);
            }
        }
        if(key.find("hair")!=std::string::npos&&!binding[1])std::cout<<" missing "<<key;
    }
    std::cout<<" eyes="<<eyes<<" face="<<face<<" dynamic="<<dynamic<<" ring="<<(ring?int(ring->data[0]):-1);
    if(ring&&(eyes!=2||!face||!dynamic))return 2;
    std::cout<<" shade/rim/line/spec";
    for(int i=0;i<4;++i)std::cout<<" "<<counts[i]<<"("<<lit[i]<<","<<maxima[i]<<")";
    std::cout<<std::endl;
    return !lit[1]||!lit[2]||(counts[3]&&!lit[3]);
}
