#pragma once
#include "ExternalLiveFace.hpp"
#include <array>
#include <algorithm>
#include <cmath>

namespace GakuActors::ScspTeeth {
// SCSP hides both dental arches by folding them into two tiny strips far
// behind the lips. Only the I viseme unfolds them. Linear interpolation
// through that space exposes the upper strip through the roof of the mouth.
// Add corrections on the teeth renderer alone, with the original I pose
// as the deployed geometry. Units are metres in the fitted head space.
enum Slot { Rest, A, U, E, O, Retract, Count };
using Weights=std::array<float,Count>;
inline constexpr const char* names[Count]={"GakuActors_TeethRest","GakuActors_TeethA",
    "GakuActors_TeethU","GakuActors_TeethE","GakuActors_TeethO","GakuActors_TeethRetract"};

inline Weights weights(const std::map<std::string,float>& current){
    Weights w{};
    float visible=0;
    for(const auto& [role,value]:current){
        const int n=LipTransition::role(role);
        if(!n||!(value>0)||!std::isfinite(value))continue;
        const auto& spec=native_lips::lips[n];
        if(spec.gap<=0)continue;
        switch(spec.basis[0]){
        case 'i':visible+=value;break;
        case 'a':w[A]+=value;break;
        case 'u':w[U]+=value;break;
        case 'e':w[E]+=value;break;
        case 'o':w[O]+=value;break;
        }
    }
    if(visible<=0||visible>=100)return {};
    // Limit corrections to the unoccupied part of the viseme budget.
    const float other=w[A]+w[U]+w[E]+w[O];
    const float room=100-visible;
    w[Rest]=std::max(0.f,room-other);
    const float t=std::min(1.f,visible/22.f);
    const float deploy=t*t*(3-2*t);
    const float scale=deploy*(other>room?room/other:1.f);
    for(float& x:w)x*=scale;
    // Route the initial motion above the opening, then settle onto the gum.
    w[Retract]=400.f*deploy*(1.f-deploy);
    return w;
}

struct Fit {
    const ExternalPart* part{};
    std::array<std::vector<RigPoint>,Count> offsets;
    static const std::vector<RigPoint>* channel(const ExternalPart& p,int n){
        const auto key=NumberedRole("mouth",n);
        for(const auto& m:p.morphs)
            if(m.delta.size()==p.vertices.size()&&FaceKey(m.name)==key)return &m.delta;
        return nullptr;
    }
    bool prepare(const ExternalRig& rig,const LipTransition::Markers& lip){
        part=nullptr;
        if(rig.profile!="SCSP"||!lip.face||FaceKey(lip.face->meshName)!="face")return false;
        const ExternalPart* mesh=nullptr;
        for(const auto& p:rig.parts)if(FaceKey(p.meshName)=="teeth"){
            if(mesh)return false;
            mesh=&p;
        }
        if(!mesh||mesh->vertices.empty())return false;
        const auto& x=mesh->vertices;
        const auto* shape=channel(*mesh,25);
        if(!shape)return false;
        // A model with authored dental poses for other vowels keeps them.
        constexpr int roles[]{0,24,21,27,23};
        const auto* faceI=channel(*lip.face,25);
        if(!faceI)return false;
        const std::vector<RigPoint>* vowel[Retract]{};
        for(int k=A;k<Retract;++k){
            auto* d=channel(*mesh,roles[k]);
            if(!d)return false;
            for(auto p:*d)for(auto v:p)if(std::abs(v)>.00001f)return false;
            vowel[k]=channel(*lip.face,roles[k]);
            if(!vowel[k])return false;
        }
        const auto& face=lip.face->vertices;
        const auto mid=(face[lip.upper][1]+face[lip.lower][1])*.5f;
        float edge[]{-1e5f,1e5f},back[]{-1e5f,-1e5f},front[]{-1e5f,-1e5f};
        float folded=0,spread=0;
        for(size_t j=0;j<x.size();++j){
            auto p=x[j];const auto& d=(*shape)[j];
            const int upper=p[1]>mid;
            // Require two separated, stowed rows and a substantial expansion.
            if(std::abs(p[1]-mid)<.006f)return false;
            folded=std::max(folded,std::abs(p[0]));
            spread=std::max(spread,std::abs(p[0]+d[0]));
            back[upper]=std::max(back[upper],p[2]);
            front[upper]=std::max(front[upper],p[2]+d[2]);
            float y=p[1]+d[1];
            edge[upper]=upper?std::min(edge[upper],y):std::max(edge[upper],y);
        }
        if(spread<.010f||folded>spread*.25f)return false;
        for(int r=0;r<2;++r){
            if(front[r]-back[r]<.006f||std::abs(edge[r]-mid)>.015f)return false;
        }
        for(const auto& m:mesh->morphs)for(auto name:names)if(m.name==name)return false;
        for(auto& d:offsets)d.resize(x.size());
        for(size_t j=0;j<x.size();++j){
            const auto& p=x[j];const auto& d=(*shape)[j];
            const bool upper=p[1]>mid;
            size_t anchor=upper?lip.upper:lip.lower;
            for(int k=Rest;k<Retract;++k){
                const RigPoint path=vowel[k]?(*vowel[k])[anchor]:RigPoint{};
                auto& delta=offsets[k][j];
                delta=d;
                // Centre each row on its own lip. Keep the lower roots inside
                // the jaw even for the deepest open A and U positions.
                delta[0]-=.18f*(p[0]+d[0]);
                delta[1]+=face[anchor][1]+path[1]-edge[upper]+(upper?.0016f:-.0008f);
                delta[2]+=path[2]-(*faceI)[anchor][2];
                if(upper){
                    // Keep the front cutting edge. Tuck the receding sides of
                    // the arch behind the upper lip on mixed open vowels.
                    delta[1]+=std::max(0.f,front[1]-(p[2]+d[2])-.004f);
                }else{
                    delta[1]-=.78f*(p[1]+d[1]-edge[0]);
                    delta[2]-=.003f;
                }
            }
            offsets[Retract][j]={0,upper?.45f*(front[1]-back[1]):0.f,0};
        }
        part=mesh;
        return true;
    }
};
} // namespace GakuActors::ScspTeeth
