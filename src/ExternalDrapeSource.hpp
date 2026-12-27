#pragma once
#include "ExternalStreamer.hpp"
#include <cctype>
#include <cmath>
#include <algorithm>
namespace GakuActors {
// Preserve the branch before remapping. Independent surfaces such as the
// transparent lace and the fabric often share no vertices, only a root.
struct ExternalDrapeSource {
    using Marks=RigDrapes;
    std::vector<std::pair<size_t,size_t>> hem;
    struct Link {size_t part,corner,branch;float weight;};
    std::vector<Link> links;
    static std::string lower(std::string key){
        for(auto& c:key)c=char(std::tolower(static_cast<unsigned char>(c)));
        return key;
    }
    static bool waist(const std::string& key){
        return key=="hips"||key=="hip"||key=="pelvis"||key=="waist";
    }
    explicit ExternalDrapeSource(const ExternalRig& rig){
        if(rig.profile=="PMX"||rig.bones.size()!=rig.parents.size())return;
        std::map<std::string,size_t> index;
        for(size_t i=0;i<rig.bones.size();++i)index.try_emplace(rig.bones[i],i);
        // Preserve low-weight seam corners separately. They can bridge
        // the driven panels to the rigid waist without themselves taking
        // part in leg collisions.
        std::vector<bool> edge;
        for(auto& n:rig.bones){
            auto label=lower(n);
            edge.push_back(ExternalPanelName(label,true));
        }
        std::vector<size_t> branch(rig.bones.size(),SIZE_MAX);
        for(size_t i=0;i<rig.bones.size();++i){
            auto j=i;
            for(int depth=0;depth<32;++depth){
                auto key=lower(rig.bones[j]);
                auto parent=lower(rig.parents[j]);
                auto has=[&](const char* s){return key.find(s)!=std::string::npos;};
                // A named decoration can include its former support joint.
                // Follow the actual ancestry. A real spine or limb parent
                // terminates the walk on the next iteration.
                bool accessory=has("ribbon")||has("streamer")||has("obi_")||has("sash")||
                               has("belt")||has("_bow")||key.starts_with("bow")||has("帯")||has("リボン");
                if(waist(key)||has("hair")||has("tail")||has("skirt")||has("skart")||has("apron")||
                   has("leg")||has("thigh")||has("arm")||has("tite")||
                   (!accessory&&(has("spine")||has("chest"))))break;
                if(waist(parent)||parent.empty()){
                    // Some formats omit the connection to the pelvis.
                    if(waist(parent)||accessory)branch[i]=index.at(rig.bones[j]);
                    break;
                }
                auto p=index.find(rig.parents[j]);
                if(p==index.end()||p->second==j)break;
                j=p->second;
            }
        }
        if(std::all_of(branch.begin(),branch.end(),[](size_t i){return i==SIZE_MAX;}))return;
        for(size_t p=0;p<rig.parts.size();++p){
            const auto& part=rig.parts[p];
            if(part.attachment!=ExternalPart::Attachment::None)continue;
            for(size_t j=0;j<part.skin.size();++j){
                const auto& w=part.skin[j];
                size_t chosen=SIZE_MAX;float best=0,amount=0;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    if(edge.at(w.index[k]))amount+=w.weight[k];
                    auto id=branch.at(w.index[k]);
                    if(id==SIZE_MAX)continue;
                    float mass=w.weight[k];
                    for(int l=k+1;l<4;++l)if(w.weight[l]>0&&branch.at(w.index[l])==id)mass+=w.weight[l];
                    if(mass>best){chosen=id;best=mass;}
                }
                if(amount>.001f&&amount<.5f)hem.emplace_back(p,j);
                if(best>.001f)links.push_back({p,j,chosen,best});
            }
        }
    }
    Marks fitted(const ExternalRig& rig)const{
        Marks result;
        if(links.empty())return result;
        for(auto [p,j]:hem)result.border.insert(rig.parts.at(p).vertices.at(j));
        for(auto [p,j,i,w]:links){
            auto& value=result.ornaments[rig.parts.at(p).vertices.at(j)];
            if(w>value.second)value={i,w};
        }
        return result;
    }
};
}
