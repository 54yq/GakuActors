#pragma once
#include "ExternalSekaiSurface.hpp"

namespace GakuActors::SekaiCuff {
// Two-sided cuffs can extend over the thumb. Unlike a glove or the hand,
// neither face follows the other four fingers. Fit only matching layers
// of that construction, in the same T-pose as the finger solver.
inline size_t fit(ExternalRig& rig,const RigPlan& plan,const std::map<std::string,RigPoint>& pivots){
    if(rig.profile!="SEKAI")return 0;
    size_t changed=0;
    for(auto& p:rig.parts){
        if(FaceKey(p.meshName)!="body"||p.attachment!=ExternalPart::Attachment::None||
           p.skin.size()!=p.vertices.size())continue;
        SekaiFace::Charts charts(p);
        for(std::string side:{"Left","Right"}){
            const auto hand=side+"Hand",thumb=hand+"Thumb",arm=side+"ForeArm";
            if(!pivots.contains(hand)||!pivots.contains(hand+"Index1")||
               !pivots.contains(thumb+"2")||!pivots.contains(thumb+"3"))continue;
            auto wrist=pivots.at(hand),tip=pivots.at(thumb+"3"),dir=tip;
            float span=std::abs(pivots.at(hand+"Index1")[0]-wrist[0]);
            float len=0;
            for(int j=0;j<3;j++){dir[j]-=pivots.at(thumb+"2")[j];len+=dir[j]*dir[j];}
            len=std::sqrt(len);
            if(!(span>.04f&&span<.12f&&len>.012f&&len<.045f&&tip[1]<wrist[1]))continue;
            for(auto& f:dir)f/=len;
            auto bone=[&](int i,int slot)->const std::string&{return plan.targets.at(p.skin[i].index[slot]);};
            std::vector<const std::vector<int>*> layers;
            for(auto& [id,ids]:charts.groups){
                if(ids.size()<12)continue;
                bool forearm=false,palm=false,distal=false,other=false;
                for(int i:ids){
                    const auto& w=p.skin[i];
                    for(int j=0;j<4;j++)if(w.weight[j]>.01f){
                        const auto& k=bone(i,j);
                        if(k==arm||k==arm+"_Roll_H")forearm=true;
                        else if(k==hand)palm=true;
                        else if(k==thumb+"3")distal=true;
                        else if(!k.starts_with(thumb))other=true;
                    }
                    if(other)break;
                }
                if(forearm&&palm&&distal&&!other)layers.push_back(&ids);
            }
            if(layers.size()!=2)continue;
            std::set<RigPoint> shell,shared;
            for(int i:*layers[0])shell.insert(p.vertices[i]);
            for(int i:*layers[1])if(shell.contains(p.vertices[i]))shared.insert(p.vertices[i]);
            if(shared.size()<6)continue;
            for(auto layer:layers)for(int i:*layer){
                auto& w=p.skin[i];auto& q=p.vertices[i];
                float distance=std::abs(q[0]-wrist[0])/span;
                float y=q[1]-wrist[1],z=q[2]-wrist[2],r=std::hypot(y,z);
                // Keep the flared end, add clearance only at the fold.
                float pad=span*.11f*std::max(0.f,1-distance/.75f);
                float along=0;
                for(int j=0;j<3;j++)along+=(q[j]-tip[j])*dir[j];
                if(r>1e-5f){q[1]+=pad*y/r;q[2]+=pad*z/r;}
                if(w.weight[0]>0&&bone(i,0).starts_with(thumb)){
                    float t=std::clamp(along/len+.85f,0.f,1.f);
                    for(int j=0;j<3;j++)q[j]-=t*span*.055f*dir[j];
                    q[1]-=t*span*.14f;
                }
                // Bend with the palm before the twisting forearm collapses
                // the cuff. Keep all blend influences normalized and sorted.
                float mass=0;
                for(int j=0;j<4;j++)if(w.weight[j]>0&&bone(i,j)==hand)mass+=w.weight[j];
                if(mass>0&&mass<.999f&&distance<.89f){
                    float gain=.30f*(1-distance/.89f);
                    for(int j=0;j<4;j++)if(w.weight[j]>0)
                        w.weight[j]*=bone(i,j)==hand?1+gain*(1-mass)/mass:1-gain;
                    for(int j=1;j<4;++j)for(int k=j;k>0&&w.weight[k]>w.weight[k-1];--k){
                        std::swap(w.index[k],w.index[k-1]);
                        std::swap(w.weight[k],w.weight[k-1]);
                    }
                }
                ++changed;
            }
        }
    }
    return changed;
}
}
