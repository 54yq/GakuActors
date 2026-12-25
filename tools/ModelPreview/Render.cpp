#include "../../src/ExternalFbx.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include "../ExternalModel/Preview.hpp"

using namespace GakuActors;
namespace fs=std::filesystem;

#include "Orbit.hpp"

static int loadScene(const fs::path& out,ExternalRig& rig,PreviewTextures& textures){
    std::ifstream stream(out/L"scene.bin",std::ios::binary);
    stream.exceptions(std::ios::failbit|std::ios::badbit);
    size_t pixels=0,corners=0;
    for(;;){
        uint32_t h[4];
        stream.read(reinterpret_cast<char*>(h),sizeof(h));
        if(!h[0])break;
        fs::path key=std::to_string(h[1]);
        if(h[0]==1){
            if(!h[2]||!h[3]||h[2]>1024||h[3]>1024||textures.contains(key)||textures.size()>=128)return 3;
            auto& t=textures[key];
            t.w=int(h[2]);t.h=int(h[3]);
            pixels+=t.w*t.h;
            if(pixels>16*1024*1024)return 3;
            t.pixels.resize(t.w*t.h);
            stream.read(reinterpret_cast<char*>(t.pixels.data()),t.pixels.size()*sizeof(UINT));
        }else{
            if(h[0]!=2||!textures.contains(key)||!h[2]||h[2]%3||h[2]>1500000-corners||rig.parts.size()>=256)return 4;
            corners+=h[2];
            auto& p=rig.parts.emplace_back();
            p.texture=key;
            if(h[3]==1)p.meshName="wear";
            std::vector<std::array<float,8>> data(h[2]);
            stream.read(reinterpret_cast<char*>(data.data()),data.size()*sizeof(data[0]));
            p.vertices.reserve(data.size());p.normals.reserve(data.size());p.uv.reserve(data.size());
            for(const auto& v:data){
                for(auto x:v)if(!(std::abs(x)<10000))return 4;
                p.vertices.push_back({v[0],v[1],v[2]});
                p.normals.push_back({v[3],v[4],v[5]});
                p.uv.push_back({v[6],v[7]});
            }
        }
    }
    if(!corners)return 4;
    return 0;
}

int wmain(int argc,wchar_t** argv)try{
    if(argc!=2&&argc!=3)return 2;
    fs::path out(argv[1]);
    PreviewTextures textures;
    ExternalRig rig;
    if(argc==3&&(!wcscmp(argv[2],L"--inline-gpu")||!wcscmp(argv[2],L"--inline-cpu")))
        return orbit::run(rig,textures,out,false,loadScene,!wcscmp(argv[2],L"--inline-cpu")?2:1);
    if(argc==3&&!wcscmp(argv[2],L"--inline"))
        return orbit::run(rig,textures,out,false,loadScene);
    if(int error=loadScene(out,rig,textures))return error;
    if(argc==3){
        bool smoke=!wcscmp(argv[2],L"--smoke");
        if(!smoke&&wcscmp(argv[2],L"--orbit"))return 2;
        return orbit::run(rig,textures,out,smoke);
    }
    const std::vector<int> sections(rig.parts.size());
    // Keep the eight fallback views in the same basis as orbit::Scene.
    for(auto& p:rig.parts){
        for(auto& v:p.vertices)v[0]=-v[0];
        for(auto& n:p.normals)n[0]=-n[0];
    }
    constexpr float c=0.70710678118f;
    auto rotate=[](RigPoint& v){
        auto x=v[0],z=v[2];
        v[0]=c*(x+z);v[2]=c*(z-x);
    };
    for(int view=0;view<8;view++){
        for(int head=0;head<2;head++){
            auto path=out/(std::to_string(view+8*head)+".png");
            if(fs::exists(path)||!RenderExternalCard(rig,textures,path,head!=0,1,&sections))return 5;
        }
        for(auto& p:rig.parts){
            for(auto& v:p.vertices)rotate(v);
            for(auto& v:p.normals)rotate(v);
        }
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}
