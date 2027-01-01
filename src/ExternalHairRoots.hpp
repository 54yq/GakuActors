#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace GakuActors {
// Some long locks belong to the outfit rather than the hair prefab. Their
// skin can still follow the collar above the ear, while the adjoining scalp
// follows Head. A head turn can then fold the lock against the scalp even
// when all shared boundary vertices coincide in the rest pose.
struct ExternalHairRoots {
    static float share(const RigWeight& w,int id){
        for(int j=0;j<4;++j)if(w.index[j]==id&&w.weight[j]>0)return w.weight[j];
        return 0;
    }
    template<class IsStrand>
    static void fit(ExternalPart& part,const std::map<std::string,int>& ids,
                    float shoulderY,RigPoint pivot,float width,
                    const std::vector<ExternalPart>& parts,IsStrand strand){
        const float headY=pivot[1];
        if(part.skin.size()!=part.vertices.size()||!(headY>shoulderY&&width>0)||
           part.attachment!=ExternalPart::Attachment::None||part.texture.empty()||
           !ids.contains("Head")||!ids.contains("Neck")||!ids.contains("Spine2"))return;
        const int head=ids.at("Head"),neck=ids.at("Neck"),chest=ids.at("Spine2");
        const float minY=headY+.2f*width;
        bool mixed=false,longLock=false;
        for(size_t i=0;i<part.skin.size()&&!(mixed&&longLock);++i){
            longLock|=part.vertices[i][1]<shoulderY;
            mixed|=part.vertices[i][1]>minY&&share(part.skin[i],neck)>.08f&&share(part.skin[i],head)>.1f;
        }
        if(!mixed||!longLock)return;

        // Require a nearby, rigid section of the same hair atlas. A small
        // Neck weight on a single continuous hairstyle is not a split.
        const float reach=.05f*width;
        std::set<RigPoint> scalp;
        for(const auto& other:parts){
            if(&other==&part||other.texture!=part.texture||!strand(other)||
               other.attachment!=ExternalPart::Attachment::None||other.skin.size()!=other.vertices.size())continue;
            for(size_t i=0;i<other.skin.size();++i)
                if(other.vertices[i][1]>minY-reach&&share(other.skin[i],head)>.98f)
                    scalp.insert(other.vertices[i]);
        }
        if(scalp.empty())return;
        bool split=false;
        for(size_t i=0;i<part.skin.size()&&!split;++i){
            const auto& p=part.vertices[i];
            if(p[1]<=minY||share(part.skin[i],neck)<=.08f||share(part.skin[i],head)<=.1f)continue;
            // Conservative differential travel for a 30 degree turn.
            // Only act if the estimated slip exceeds the actual separation.
            float slip=.5f*std::hypot(p[0]-pivot[0],p[2]-pivot[2])*
                       (share(part.skin[i],neck)+share(part.skin[i],chest)-.02f);
            if(slip<=reach)continue;
            auto lo=p;lo[0]-=reach;lo[1]=lo[2]=-std::numeric_limits<float>::infinity();
            for(auto it=scalp.lower_bound(lo);it!=scalp.end()&&(*it)[0]<=p[0]+reach;++it){
                float dx=p[0]-(*it)[0],dy=p[1]-(*it)[1],dz=p[2]-(*it)[2];
                if(dx*dx+dy*dy+dz*dz<=reach*reach){split=true;break;}
            }
        }
        if(!split)return;

        // Spread the change across the entire neck and upper shoulder.
        // A short blend right at the ear merely moves the fold lower down.
        const float start=shoulderY-.15f*width;
        const float span=headY-shoulderY+width;
        for(size_t i=0;i<part.skin.size();++i){
            const float t=std::clamp((part.vertices[i][1]-start)/span,0.f,1.f);
            if(t<=0)continue;
            auto& w=part.skin[i];
            int slot=-1;
            for(int j=0;j<4;++j){
                if(w.weight[j]<=0){if(slot<0)slot=j;}
                else if(w.index[j]==head){slot=j;break;}
            }
            // Never displace an authored Swing/shoulder driver to add Head.
            if(slot<0)continue;
            const float gain=(2.f/3.f)*t*(1.25f-.25f*t);
            float moved=0;
            for(int j=0;j<4;++j)if(w.index[j]==neck||w.index[j]==chest){
                float share=w.weight[j]*gain;
                w.weight[j]-=share;
                moved+=share;
            }
            if(moved<=0)continue;
            w.index[slot]=head;w.weight[slot]+=moved;
            for(int j=1;j<4;++j)
                for(int k=j;k>0&&w.weight[k]>w.weight[k-1];--k){
                    std::swap(w.weight[k],w.weight[k-1]);
                    std::swap(w.index[k],w.index[k-1]);
                }
        }
    }
};
}
