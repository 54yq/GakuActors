#include "../src/ExternalSurfaceFit.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>
using namespace GakuActors;
int wmain(int argc,wchar_t** argv){
    using namespace SurfaceFit;
    ExternalPart p;
    unsigned char rgba[64]{};
    for(int i=0;i<16;i++)rgba[4*i+3]=i%2?255:0;
    assert(!softAlpha(rgba,16));
    rgba[3]=51;
    assert(!softAlpha(rgba,16));
    for(int i=0;i<16;i++)rgba[4*i+3]=51;
    assert(softAlpha(rgba,16));
    for(auto name:{"Lens_L","sheer_sleeve","Veil","GlassPanel","Transparent_01","skirt_alpha"}){
        p.meshName=name;assert(blendHint(p));
    }
    for(auto name:{"face","opacity1","coat","hair","eyebrow_L"}){
        p.meshName=name;assert(!blendHint(p));
    }
    ExternalPart face;
    face.vertices={{-.1f,-.1f,0},{.1f,-.1f,0},{0,.1f,0}};face.triangles={0,1,2};
    for(float dir:{1.f,-1.f}){
        TargetRig skeleton;
        skeleton["LeftFoot"].bind=skeleton["LeftToeBase"].bind={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        skeleton["LeftToeBase"].bind[14]=-.1f*dir;
        assert(browForward(skeleton)==dir);
        p.vertices={{0,0,.001f*dir}};
        p.morphs.clear();
        assert(browClearance(p,face,dir)==0);
        p.morphs.push_back({"brow_014",{{0,-.01f,-.002f*dir}}});
        assert(browClearance(p,face,dir)>.0006f);
        assert(p.morphs[0].delta[0][1]==-.01f&&p.vertices[0][2]==.001f*dir);
        // Either shape alone clears the face, their combination crosses it.
        p.morphs={{"brow_002",{{.001f,0,-.0009f*dir}}},
                  {"brow_014",{{0,-.001f,-.0009f*dir}}}};
        BrowMix mix;
        assert(browClearance(p,face,dir,&mix)==0);
        assert(mix.update({{"brow_002",100.f},{"eye_003",100.f}})==0);
        assert(mix.update({{"brow_014",70.f},{"brow_002",25.f}})==0);
        std::map<std::string,float> smile{{"brow_002",100.f},{"brow_014",70.f},{"mouth_003",100.f}};
        auto offset=mix.update(smile);
        assert(std::abs(offset-.00043f)<1e-7f&&mix.update(smile)==offset);
        assert(mix.update({{"brow_014",70.f}})==0);
        assert(mix.update(smile)==offset&&mix.update({})==0);
    }
    if(argc<3)return 0;
    TargetRig target;
    auto input=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [name,m]:input.items())target[name].bind=m.get<RigMatrix>();
    for(int i=2;i<argc;++i)try{
        auto rig=ReadExternalRig(argv[i]);
        auto plan=FitExternalRig(rig,target);
        auto f=std::find_if(rig.parts.begin(),rig.parts.end(),[](auto& q){return FaceKey(q.meshName)=="face";});
        std::cout<<std::filesystem::path(argv[i]).parent_path().filename().string()<<" ";
        int count=0,adjusted=0,unchanged=0;
        for(auto& b:rig.parts){
            if(blendHint(b))std::cout<<b.meshName<<" ";
            if(rig.profile!="SCSP"||f==rig.parts.end()||!FaceKey(b.meshName).starts_with("eyebrow_"))continue;
            ++count;
            auto original=b;
            BrowMix mix;
            float forward=browForward(target);
            float peak=browClearance(b,*f,forward,&mix);
            auto baseline=original;
            assert(browClearance(baseline,*f,forward)==peak);
            assert(baseline.vertices==b.vertices&&baseline.morphs.size()==b.morphs.size());
            for(size_t m=0;m<b.morphs.size();++m)assert(baseline.morphs[m].delta==b.morphs[m].delta);
            float neutral=mix.update({});
            for(auto& x:mix.channels){
                auto single=mix.update({{x.name,100.f}});
                assert(single>=0&&single<=BrowMix::range);
                for(auto& y:mix.channels)if(x.name!=y.name){
                    for(float w:{25.f,50.f,70.f,100.f}){
                        if(w==100&&x.name>y.name)continue;
                        float z=mix.update({{x.name,100.f},{y.name,w}});
                        assert(z>=0&&z<=BrowMix::range);
                        if(z>0)++adjusted;else ++unchanged;
                        if(x.name=="brow_002"&&y.name=="brow_014"&&w==70)
                            std::cout<<"smile="<<z*1000<<"mm ";
                        // Independent full scan checks the spatial index, including
                        // transitions back to a pose that needs no correction.
                        float worst=0;
                        for(size_t k=0;k<mix.points.size();k++){
                            auto point=mix.points[k];
                            for(int axis=0;axis<3;++axis){
                                point[axis]+=x.delta[k][axis];
                                point[axis]+=(w*.01f)*y.delta[k][axis];
                            }
                            for(auto& tri:mix.tris)worst=std::max(worst,tri.depth(point,forward));
                        }
                        assert(std::abs(z-std::clamp(worst-.0001f,0.f,BrowMix::range))<2e-6f);
                        if(x.name=="brow_002"&&y.name=="brow_014"&&w==70)assert(worst-z<=.000101f);
                    }
                }
            }
            assert(mix.update({})==neutral);
            std::cout<<b.meshName<<" "<<peak*1000<<"mm ";
            assert(peak<=.002f);
            for(size_t j=0;j<b.vertices.size();j++){
                for(int k=0;k<4;k++)if(b.skin[j].weight[k]>0)assert(plan.targets.at(b.skin[j].index[k])=="Head");
                for(int k:{0,1}){
                    assert(original.vertices[j][k]==b.vertices[j][k]);
                    for(size_t m=0;m<b.morphs.size();++m)assert(b.morphs[m].delta[j][k]==original.morphs[m].delta[j][k]);
                }
            }
        }
        std::cout<<"brows="<<count<<" adjusted="<<adjusted<<" unchanged="<<unchanged<<std::endl;
    }catch(const std::exception& e){
        std::cerr<<"Model argument "<<i<<": "<<e.what()<<std::endl;
        return 1;
    }
}
