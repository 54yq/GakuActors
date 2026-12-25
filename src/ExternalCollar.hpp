#pragma once
#include "ExternalFbx.hpp"
#include <cctype>
#include <cmath>

namespace GakuActors {
// An auxiliary at the shoulder can be closer to the arm than to its own
// parent. Validate the complete weighted branch, including duplicate FBX
// clusters in other materials, before inheriting the torso transform.
inline std::vector<unsigned char> RearCollarBindings(
        const ExternalRig& rig,const std::vector<size_t>& usage,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& role,const auto& fit){
    std::vector<unsigned char> result(rig.bones.size());
    for(auto key:{"Spine2","LeftArm","RightArm","Neck","Hips"})
        if(!target.contains(key))return result;
    auto named=[](std::string name){
        for(auto& c:name)c=char(std::tolower((unsigned char)c));
        return name.starts_with("collar_")||name.starts_with("backcollar_");
    };
    std::map<size_t,size_t> roots;
    for(size_t i=0;i<rig.bones.size();++i){
        if(!usage.at(i)||!named(rig.bones[i])||target.contains(role(rig.bones[i])))continue;
        size_t j=i;
        for(int d=0;d<32&&j<rig.parents.size();++d){
            const auto& parent=rig.parents[j];
            if(role(parent)=="Spine2"){
                roots.emplace(i,index.at(rig.bones[j]));
                break;
            }
            auto it=index.find(parent);
            if(!named(parent)||it==index.end()||target.contains(role(parent)))break;
            j=it->second;
        }
    }
    if(roots.empty())return result;
    auto chest=target.at("Spine2");
    float span=std::abs(target.at("LeftArm")[0]-target.at("RightArm")[0]);
    std::set<size_t> blocked;
    for(auto [i,root]:roots)result[i]=1;
    for(const auto& part:rig.parts)for(size_t v=0;v<part.skin.size();++v){
        const auto& w=part.skin[v];
        for(int j=0;j<4;++j)if(w.weight[j]>0&&result.at(w.index[j])){
            auto p=fit(part.vertices.at(v));
            if(!(p[2]<chest[2]&&std::abs(p[0]-chest[0])<span*.6f&&
                 p[1]>target.at("Hips")[1]&&p[1]<target.at("Neck")[1]))
                blocked.insert(roots.at(w.index[j]));
        }
    }
    for(auto [i,root]:roots)if(blocked.contains(root))result[i]=0;
    return result;
}
} // namespace GakuActors
