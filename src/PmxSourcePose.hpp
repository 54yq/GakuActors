#pragma once
#include "PmxArmFit.hpp"
#include "ExternalCloth.hpp"

namespace GakuActors {
// PMX source clips only. Never replace the game's native rest skeleton.
// The skin correction is multiplied on the right of the animated matrix
// (Unity column vectors), so an A-pose elbow retains its original lever.
struct PmxSourcePose : private ExternalCloth {
    std::map<std::string,RigMatrix> rest;
    RigPoint headOffset{};
    PmxSourcePose(const ExternalRig& rig,const PmxArmFit::Joints& source,
                  const PmxArmFit::Joints& target){
        PmxArmFit fit(rig,source,target);
        // FitExternalRig holds rigid head geometry at the shoulder's
        // vertical/depth offset. A clip must rotate about that fitted point.
        if(rig.profile=="PMX"&&source.count("Head")&&source.count("LeftArm")&&
           target.count("Head")&&target.count("LeftArm")){
            headOffset=sub(source.at("Head"),target.at("Head"));
            auto shift=sub(target.at("LeftArm"),source.at("LeftArm"));
            for(int j=1;j<3;++j)headOffset[j]+=shift[j];
        }
        for(std::string side:{"Left","Right"}){
            auto arm=side+"Arm";
            // Invert exactly the frame used by PmxArmFit, including each
            // phalanx. Inheriting the palm's rest rotation changes the lever.
            for(const auto& [id,f]:fit.frames){
                auto& key=rig.bones.at(id);
                if(!key.starts_with(side)||!target.count(key)||!source.count(key))continue;
                auto center=add(target.at(arm),sub(f.src,source.at(arm)));
                RigMatrix m{};m[15]=1;
                for(int i=0;i<3;++i){
                    P v{};v[i]=1/f.scale;
                    auto axis=f.unrotate(v);
                    for(int j=0;j<3;++j)m[i*4+j]=axis[j];
                }
                auto delta=sub(center,point(m,f.dst));
                for(int j=0;j<3;++j)m[12+j]=delta[j];
                rest.emplace(key,m);
            }
        }
    }
    RigMatrix initial(const std::string& name)const{
        if(auto it=rest.find(name);it!=rest.end())return it->second;
        for(auto& [key,m]:rest)if(name.starts_with(key))return m;
        return {1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    }
    static RigMatrix repivot(RigMatrix delta,P move){
        auto change=sub(move,sub(point(delta,move),col(delta,12)));
        for(int j=0;j<3;++j)delta[12+j]+=change[j];
        return delta;
    }
    // Each motion is a local delta about its carrier bind pivot in aligned
    // model axes. Apply child deltas first, then the parent chain.
    RigMatrix animate(const std::string& name,const PmxArmFit::Joints& target,
                      const std::map<std::string,RigMatrix>& motion)const{
        auto m=initial(name);
        for(std::string side:{"Left","Right"}){
            bool active=false;
            for(auto suffix:{"Hand","ForeArm","Arm"}){
                auto key=side+suffix;
                active|=name.starts_with(key);
                if(!active||!motion.count(key)||!target.count(key))continue;
                auto center=target.at(key);
                auto move=sub(point(initial(key),center),center);
                m=compose(repivot(motion.at(key),move),m);
            }
            if(active)break;
        }
        return m;
    }
};
}
