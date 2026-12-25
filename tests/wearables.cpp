#include "../src/Outfit.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <cmath>
#include <iostream>
using namespace GakuActors;

static void attachmentProfiles(){
    const nlohmann::json profile={
        {"liveSurfaceGpu",true},{"liveEyeGpu",true},{"hairSurface",true},{"liveFace",true},
        {"irisTrack",true},{"sourceEyeReflection",true},{"eyeFollow",100},{"throatNormal",.88},
        {"reflectionGain",1.2},{"nativeSkirt",true},{"dynamicSkirt",true},{"neckResponse",0},
        {"nativeSkinLight",true},{"nativeThroatSlope",true},{"outlineWeight",154}
    };
    for(int mask=0;mask<32;++mask){
        auto entry=profile;
        Outfit::configureAttachment(entry,mask);
        if(!mask){assert(entry==profile);continue;}
        for(auto key:{"liveSurfaceGpu","liveEyeGpu","hairSurface","liveFace","irisTrack","sourceEyeReflection"})
            assert(entry.at(key)==false);
        for(auto key:{"reflectionGain","nativeSkinLight","nativeThroatSlope","outlineWeight"})
            assert(entry.at(key)==profile.at(key));
        bool body=(mask&Outfit::Body)!=0;
        assert(entry.at("nativeSkirt")==body&&entry.at("dynamicSkirt")==body);
        assert(entry.at("neckResponse")== (body?0:-1));
    }
    nlohmann::json custom={{"nativeSkirt",false},{"dynamicSkirt",false}};
    Outfit::configureAttachment(custom,Outfit::Body);
    assert(custom.at("nativeSkirt")==false&&custom.at("dynamicSkirt")==false);
    assert(!custom.contains("neckResponse"));
}

int wmain(int argc,wchar_t** argv){
    attachmentProfiles();
    assert(Outfit::nativeBody("Geo_Body",true,false));
    assert(!Outfit::nativeBody("Geo_Body",true,true));
    assert(!Outfit::nativeBody("Geo_Face",true,false));
    assert(!Outfit::nativeBody("Geo_Body",false,false));
    {
    RigPlan plan;
    plan.targets={"Neck","Hips","LeftArm","RightArm","LeftLeg","RightLeg","LeftFoot","RightFoot","Head"};
    ExternalRig donor;
    donor.parts.resize(1);
    for(int i=0;i<9;++i){
        auto& w=donor.parts[0].skin.emplace_back();
        w.index[0]=i;w.weight[0]=1;
    }
    assert(!Outfit::complete(donor,plan,{16}));
    donor.parts.resize(2);
    donor.parts[1].skin.push_back(donor.parts[0].skin.back());
    assert(Outfit::complete(donor,plan,{16,0}));
    auto roles=Outfit::retain(donor,plan,16,{16,0});
    assert(roles.size()==1&&donor.parts.size()==1&&donor.parts[0].skin.size()==9);
    donor.parts[0].skin.pop_back();
    donor.parts[0].skin.pop_back();
    assert(!Outfit::complete(donor,plan,{16}));
    }
    ExternalRig synthetic;
    synthetic.profile="Humanoid";
    synthetic.bones={"Head","Hips"};
    ExternalPart p;
    p.meshName="Glasses";
    p.vertices.resize(3);p.triangles={0,1,2};
    p.skin.resize(3);
    for(auto& v:p.skin)v.weight[0]=1;
    assert(Wearables::classify(synthetic,p)==Wearables::Glasses);
    p.skin.back().index[0]=1;
    assert(!Wearables::classify(synthetic,p));
    p.skin.back().index[0]=0;
    for(auto name:{"Ribbon","Body","FrontHair","opacity","face","dress"}){
        p.meshName=name;
        assert(!Wearables::classify(synthetic,p));
    }
    p.meshName="Body";
    p.authoredName="M_Hairpin.001";
    assert(Wearables::classify(synthetic,p)==Wearables::Headwear);
    p.meshName="Glasses";
    assert(!Wearables::classify(synthetic,p));
    p.authoredName.clear();
    synthetic.parents={"","", "Head"};
    synthetic.bones.push_back("Glasses");
    p.skin.front().index[0]=2;
    assert(Wearables::classify(synthetic,p)==Wearables::Glasses);
    if(argc<3)return 0;
    auto data=nlohmann::json::parse(std::ifstream(argv[1]));
    TargetRig target;
    for(auto& [key,m]:data.items())target[key].bind=m.get<RigMatrix>();
    auto donor=ReadExternalRig(argv[2]);
    auto full=donor;
    Wearables::prepareFace(full,argv[2],true);
    Wearables::prepareFace(donor,argv[2],false);
    if(donor.parts.size()>full.parts.size()){
        assert(donor.parts.size()==full.parts.size()+1);
        assert(Wearables::classify(donor,donor.parts.back())==Wearables::Facewear);
        bool changed=false;
        for(size_t i=0;i<full.parts.size();++i){
            auto &a=full.parts[i],&b=donor.parts[i];
            assert(a.vertices==b.vertices&&a.uv==b.uv&&a.morphs.size()==b.morphs.size());
            if(a.texture!=b.texture){
                assert(a.texture.filename()==b.texture.filename());
                changed|=a.meshName=="face";
            }
        }
        assert(changed);
    }
    const int available=Wearables::available(donor);
    std::vector<int> slots;
    for(auto& part:donor.parts){
        slots.push_back(Wearables::classify(donor,part));
        if(slots.back())std::cout<<part.meshName<<" "<<slots.back()<<"\n";
    }
    std::cout<<"mask="<<available<<" donor="<<slots.size()<<"\n";
    if(argc==4)assert(available==_wtoi(argv[3]));
    auto plan=FitExternalRig(donor,target);
    assert(donor.parts.size()==slots.size());
    for(int mask=1;mask<=15;++mask){
        auto copy=donor;
        auto fit=plan;
        try{Wearables::retain(copy,fit,mask,slots);}
        catch(const std::runtime_error&){assert(mask&~available);continue;}
        assert(!(mask&~available));
        assert(fit.vertices&&!fit.morphs&&fit.panels.empty()&&fit.secondary.empty());
        size_t count=0;
        for(int s:slots)if(s&mask)++count;
        assert(copy.parts.size()==count);
        for(auto& part:copy.parts){
            for(auto& v:part.skin){
                assert(v.weight[0]==1&&fit.targets.at(v.index[0])=="Head");
                assert(!v.weight[1]&&!v.weight[2]&&!v.weight[3]);
            }
            for(auto& xyz:part.vertices)for(float c:xyz)assert(std::isfinite(c));
        }
        std::cout<<"selection="<<mask<<" sections="<<count<<" vertices="<<fit.vertices<<"\n";
    }
}
