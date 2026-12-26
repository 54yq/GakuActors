#pragma once
#include "ExternalFbx.hpp"
#include <cmath>

namespace GakuActors {
// Maps only the renderer's bone slots. Contact, retargeting, probes and
// authored mesh data retain the full actor space, including unused bones.
struct RenderBonePalette {
    size_t fullCount{};
    std::vector<int> source;

    // 'weights' is a private copy in final render vertex order. Fail without
    // changing it on unsupported streams. Preserve slot order and float bits.
    bool compact(size_t count,std::vector<RigWeight>& weights){
        fullCount=0;
        source.clear();
        if(count<2||count>512||weights.empty())return false;
        std::vector<int> local(count,-1);
        for(const auto& w:weights){
            bool valid=false;
            for(int k=0;k<4;++k){
                const auto x=w.weight[k];
                if(!std::isfinite(x)||x<0)return false;
                if(x==0)continue;
                const int id=w.index[k];
                if(id<0||size_t(id)>=count)return false;
                local[id]=0;
                valid=true;
            }
            if(!valid)return false;
        }
        for(size_t id=0;id<count;++id)if(local[id]==0){
            local[id]=int(source.size());
            source.push_back(int(id));
        }
        if(source.size()==count){source.clear();return false;}
        fullCount=count;
        for(auto& w:weights)for(int k=0;k<4;++k)
            w.index[k]=w.weight[k]>0?local[w.index[k]]:0;
        return true;
    }

    std::vector<RigMatrix> gather(const std::vector<RigMatrix>& full)const{
        if(full.size()!=fullCount||source.empty()||source.size()>=fullCount)
            throw std::runtime_error("Invalid render bone palette");
        std::vector<RigMatrix> selected;
        selected.reserve(source.size());
        for(int i:source)selected.push_back(full.at(i));
        return selected;
    }
};
}
