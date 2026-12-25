#pragma once
#include "ExternalFbx.hpp"

namespace GakuActors {
// SCSP cuff bows can sit above the neck in the bind pose. Keep the entire
// chain on its authored forearm instead of classifying each tip by height.
inline std::string ForearmBowBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target){
    if(rig.profile!="SCSP"||i>=rig.bones.size())return {};
    for(std::string side:{"Left","Right"}){
        const std::string prefix=side=="Left"?"ForeArm_Bow_L_":"ForeArm_Bow_R_";
        if(!rig.bones[i].starts_with(prefix))continue;
        auto arm=side+"ForeArm";
        for(int depth=0;depth<32&&i<rig.parents.size();++depth){
            const auto& parent=rig.parents[i];
            if(parent==arm+"_rot"&&target.contains(arm+"_Roll_H"))return arm+"_Roll_H";
            if(parent==arm||parent==arm+"_rot")return target.contains(arm)?arm:"";
            if(!parent.starts_with(prefix))break;
            auto it=index.find(parent);
            if(it==index.end()||it->second==i)break;
            i=it->second;
        }
        break;
    }
    return {};
}

// A waist streamer may reach a shin. Its distal pivots must not switch
// leg at the knee or pick a different carrier when the cloth crosses the
// midline. Locate the belt attachment once per source chain, including
// unweighted parents. Only the matching native Cloth drives its motion.
inline std::string WaistStreamerBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& fit){
    if(rig.profile!="SCSP"||!target.contains("Hips"))return {};
    for(int depth=0;depth<32&&i<rig.parents.size();++depth){
        if(!rig.bones.at(i).starts_with("Streamer_"))break;
        const auto& parent=rig.parents[i];
        if(parent=="Hips"){
            auto root=fit(rig.origins.at(i));
            auto hip=target.at("Hips");
            std::string side=root[0]<hip[0]?"Left":"Right";
            auto cloth=side+(root[2]<hip[2]?"Back":"Front")+"Cloth1_S";
            return target.contains(cloth)?cloth:"Hips";
        }
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}
}
