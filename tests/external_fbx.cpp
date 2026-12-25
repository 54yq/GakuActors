#include "../src/ExternalFbx.hpp"
#include <iostream>
int wmain(int argc,wchar_t** argv){
    int failed=0;
    for(int i=1;i<argc;++i){
        std::filesystem::path path(argv[i]);std::cout<<path.stem().string()<<" ";
        try{auto parts=GakuActors::ReadExternalFbx(path);size_t tris=0;float low=100,high=-100;
            for(auto& part:parts){
                if(part.uv.size()!=part.vertices.size()||part.vertices.empty())throw std::runtime_error("attribute mismatch");
                tris+=part.triangles.size()/3;
                for(auto v:part.vertices){low=std::min(low,v[1]);high=std::max(high,v[1]);}
            }
            std::cout<<parts.size()<<" parts "<<tris<<" triangles Y="<<low<<".."<<high<<std::endl;
        }catch(const std::exception& e){std::cout<<e.what()<<std::endl;++failed;}
    }return failed;
}
