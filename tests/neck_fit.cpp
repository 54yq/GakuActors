#include "../src/Outfit.hpp"
#include "../src/NeckFit.hpp"
#include <cassert>
#include <iostream>
#include <cstring>
using namespace GakuActors;
using namespace GakuActors::NeckFit;
using JsonData=nlohmann::json;
int wmain(int argc,wchar_t** argv){
    if(argc<4)return 2;
    TargetRig target;
    auto data=read(argv[1]);
    for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
    auto center=pivot(target.at("Head").bind);
    auto face=profile(read(argv[2]),center);
    assert(!face.empty());
    for(int arg=3;arg<argc;arg++){
        auto file=std::filesystem::u8path(read(argv[arg]).at("source").get<std::string>());
        auto rig=ReadExternalRig(file);
        auto slots=Outfit::sections(rig);
        int mask=16|Wearables::available(rig);
        auto plan=FitExternalRig(rig,target);
        Outfit::retain(rig,plan,mask,slots);
        auto native=plan;
        native.nativeSkirt="control";
        assert(!Outfit::supportPanels(rig,native,target));
        auto support=Outfit::supportPanels(rig,plan,target);
        std::cout<<"panel corners "<<support<<std::endl;
        auto before=rig;auto plan0=plan;
        assert(!join(rig,plan,target,{}).applied());
        auto result=join(rig,plan,target,face);
        std::cout<<file.parent_path().filename().string()<<" "<<result.report().dump()<<std::endl;
        assert(result.applied()&&result.after<.00005f&&result.samples==7&&result.added>=0);
        assert(plan.panels==plan0.panels&&plan.secondary==plan0.secondary);
        assert(plan.vertices==plan0.vertices-result.trimmed*3+result.added*3);
        if(result.trimmed){
            int removed=0;
            for(auto& part:before.parts){
                auto count=part.vertices.size();
                if(!trimFlare(part,center,plan0))continue;
                removed+=int(count-part.vertices.size())/3;
                assert(!boundary(part,center,&plan0).empty());
            }
            assert(removed==result.trimmed);
        }
        auto original=rig;
        auto again=join(rig,plan,target,face);
        assert(again.status=="intact");
        for(size_t i=0;i<rig.parts.size();i++){
            auto& a=original.parts[i];auto& b=rig.parts[i];
            assert(a.vertices==b.vertices&&a.uv==b.uv&&a.normals==b.normals&&a.triangles==b.triangles);
            assert(a.skin.size()==b.skin.size());
            assert(!std::memcmp(a.skin.data(),b.skin.data(),a.skin.size()*sizeof(RigWeight)));
        }
        int changed=0,reversed=0;
        for(size_t i=0;i<rig.parts.size();i++){
            auto& p=rig.parts[i];auto& b=before.parts[i];
            assert(p.texture==b.texture&&p.meshName==b.meshName&&p.morphs.size()==b.morphs.size());
            assert(p.vertices.size()==p.skin.size()&&p.normals.size()==p.vertices.size()&&p.uv.size()==p.vertices.size());
            for(size_t j=0;j<p.vertices.size();++j){
                auto& w=p.skin[j];float total=0;
                for(int k=0;k<4;k++){assert(w.weight[k]>=0);total+=w.weight[k];}
                assert(std::abs(total-1)<.0001f);
                if(j<b.vertices.size()&&len(sub(b.vertices[j],center))>.095f){
                    assert(b.vertices[j]==p.vertices[j]&&b.normals[j]==p.normals[j]&&b.uv[j]==p.uv[j]);
                    assert(!std::memcmp(&b.skin[j],&w,sizeof(w)));
                }
            }
            for(size_t j=0;j<b.triangles.size();j+=3){
                auto normal=[&](auto& part){
                    auto a=part.vertices[part.triangles[j]],b1=part.vertices[part.triangles[j+1]],c=part.vertices[part.triangles[j+2]];
                    return cross(sub(b1,a),sub(c,a));
                };
                auto now=normal(p),old=normal(b);
                if(now!=old){changed++;if(dot(now,old)<0)reversed++;}
            }
        }
        std::cout<<"changed "<<changed<<" reversed "<<reversed<<std::endl;
        assert(!reversed);
        std::vector<unsigned char> palette(512*512*4,180);
        auto touched=tint(result,palette.data(),512,512,false);
        std::cout<<"tint "<<touched<<std::endl;
        assert(touched>0&&touched<palette.size()/4);
        SplitNeckSurface(rig,plan);
        size_t vertices=0;
        for(auto& p:rig.parts)vertices+=p.vertices.size();
        assert(vertices==plan.vertices);
    }
}
