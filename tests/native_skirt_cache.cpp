#include "../src/NativeSkirtSkin.hpp"
#include <iostream>
using namespace GakuActors;

int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 1;
    std::filesystem::path root=argv[1];
    std::ifstream index(root/"index.jsonl");
    size_t count=0,empty=0,shared=0;
    for(std::string line;std::getline(index,line);){
        auto row=nlohmann::json::parse(line);
        if(row.contains("error"))return 2;
        if(row.at("skins").empty())++empty;
        for(auto& info:row.at("skins")){
            auto path=root/info.at(0).get<std::string>();
            auto dir=path.parent_path().filename().string();
            auto bones=std::stoi(dir.substr(dir.find('-')+1));
            std::ifstream file(path,std::ios::binary);
            uint32_t h[3]{};
            if(!file.read(reinterpret_cast<char*>(h),sizeof(h))||h[1]>1024*1024)return 3;
            std::string raw(h[1],0);
            if(!file.read(raw.data(),raw.size()))return 4;
            TargetRig target;
            auto meta=nlohmann::json::parse(raw);
            for(auto& b:meta)target[b[1].get<std::string>()].bind=b[2].get<RigMatrix>();
            NativeSkirtSkin skin;
            if(!skin.find(root,h[0],bones,target,row.at("key").get<std::string>())||
               skin.source!=path.stem().string()){
                std::cerr<<"Mismatch: "<<path<<std::endl;return 5;
            }
            size_t n=0;for(auto& layer:skin.layers)n+=layer.size();
            if(n!=info[2].get<size_t>())return 6;
            if(std::distance(std::filesystem::directory_iterator(path.parent_path()),std::filesystem::directory_iterator{})>1)++shared;
            ++count;
        }
    }
    std::cout<<"Validated "<<count<<" bindings, "<<shared<<" shared count keys, "<<empty<<" without skirt samples"<<std::endl;
    return count?0:7;
}
