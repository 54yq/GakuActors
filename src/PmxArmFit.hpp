#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// Work in aligned bind space. A body-height interpolation alone leaves an
// A-pose wrist far below the native rotation center, even at zero flexion.
struct PmxArmFit {
    using P=RigPoint;
    using Joints=std::map<std::string,P>;
    static P add(P a,P b){for(int i=0;i<3;i++)a[i]+=b[i];return a;}
    static P sub(P a,P b){for(int i=0;i<3;i++)a[i]-=b[i];return a;}
    static P mul(P a,float s){for(auto& x:a)x*=s;return a;}
    static float dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
    struct Frame {
        P src,dst,axis;float scale,inv;
        float shoulderBlend{};
        P rotate(P p)const{
            auto v=cross(axis,p);
            return add(add(p,v),mul(cross(axis,v),inv));
        }
        // Inverse rest rotation for source-space clips. Length scaling
        // belongs to fitting only, never to the animated bone matrix.
        P unrotate(P p)const{
            auto v=cross(axis,p);
            return add(sub(p,v),mul(cross(axis,v),inv));
        }
    };
    std::map<int,Frame> frames;
    PmxArmFit(const ExternalRig& rig,const Joints& from,const Joints& to){
        if(rig.profile!="PMX")return;
        for(std::string side:{"Left","Right"}){
            auto arm=side+"Arm",fore=side+"ForeArm",hand=side+"Hand";
            std::map<std::string,Frame> segments;
            auto segment=[&](std::string key,std::string a,std::string b){
                if(!from.count(a)||!from.count(b)||!to.count(a)||!to.count(b))return;
                auto u=sub(from.at(b),from.at(a)),v=sub(to.at(b),to.at(a));
                float x=std::sqrt(dot(u,u)),y=std::sqrt(dot(v,v));
                if(!(x>.001f&&y>.001f))return;
                u=mul(u,1/x);v=mul(v,1/y);
                float denom=1+dot(u,v);
                if(!(denom>.0001f))return;
                segments[key]={from.at(a),to.at(a),cross(u,v),std::clamp(y/x,.5f,2.f),1/denom};
                if(key==arm)segments[key].shoulderBlend=.25f*x;
            };
            segment(arm,arm,fore);segment(fore,fore,hand);
            if(segments.size()!=2)continue;
            segment(hand,hand,hand+"Middle1");
            if(!segments.count(hand)){
                auto f=segments.at(fore);f.src=from.at(hand);f.dst=to.at(hand);segments[hand]=f;
            }
            for(std::string digit:{"Thumb","Index","Middle","Ring","Pinky"}){
                auto base=hand+digit;
                for(int j=1;j<=3;j++){
                    auto key=base+std::to_string(j);
                    if(!from.count(key)||!to.count(key))continue;
                    auto f=segments.at(hand);
                    int k=std::min(j,2);
                    segment(key,base+std::to_string(k),base+std::to_string(k+1));
                    if(segments.count(key))f=segments.at(key);
                    f.src=from.at(key);f.dst=to.at(key);segments[key]=f;
                }
            }
            for(size_t i=0;i<rig.bones.size();i++){
                auto key=rig.bones[i];
                if(key.ends_with("_Roll_H"))key.resize(key.size()-7);
                if(segments.count(key))frames.emplace(int(i),segments.at(key));
            }
        }
    }
    template<class Align>
    bool apply(ExternalPart& part,size_t i,P original,P& body,Align align)const{
        auto& w=part.skin[i];
        auto blend=[&](P p,P fallback,bool position,bool normal){
            P out{};float mass=0;
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                auto it=frames.find(w.index[k]);if(it==frames.end())continue;
                auto& f=it->second;
                auto q=f.rotate(position?sub(p,f.src):p);
                if(!normal)q=mul(q,f.scale);
                if(position)q=add(q,f.dst);
                // A-pose arm weights can extend onto the neck and clavicle.
                // Extend the fade toward the clavicle for authored arm
                // influences. A heavily weighted cap should follow the
                // upper arm even at its pivot, without pulling the neck.
                float weight=w.weight[k];
                if(f.shoulderBlend>0){
                    float lateral=std::abs(original[0])-std::abs(f.src[0]);
                    float reach=std::max(lateral,f.src[1]-original[1]);
                    float cap=std::clamp(1.f+lateral/f.shoulderBlend,0.f,1.f);
                    float t=std::clamp(std::max(reach/f.shoulderBlend,cap*weight),0.f,1.f);
                    weight*=t*t*(3-2*t);
                }
                out=add(out,mul(q,weight));mass+=weight;
            }
            return add(out,mul(fallback,1-mass));
        };
        bool active=false;
        for(int k=0;k<4;k++)active|=w.weight[k]>0&&frames.count(w.index[k]);
        if(!active)return false;
        body=blend(original,body,true,false);
        // The shared fitter still applies axis reflection after this loop.
        auto n=align(part.normals.at(i));auto r=blend(n,n,false,true);
        if(dot(r,r)>1.e-10f)part.normals[i]=align(mul(r,1/std::sqrt(dot(r,r))));
        for(auto& m:part.morphs){
            auto d=align(m.delta.at(i));m.delta[i]=align(blend(d,d,false,false));
        }
        return true;
    }
};
}
