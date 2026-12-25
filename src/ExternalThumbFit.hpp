#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// For straight source thumbs, remove the step caused by applying two
// different pivot displacements on either side of the distal joint.
// Preserve the web and limit movement of the original surface.
struct ThumbBind {
    RigPoint start{},axis{},delta{};
    float invLength2{};
    ThumbBind()=default;
    ThumbBind(RigPoint a,RigPoint b,RigPoint targetA,RigPoint targetB):start(a){
        float len2=0,shift2=0,alignment=0;
        for(int j=0;j<3;++j){
            axis[j]=b[j]-a[j];
            delta[j]=targetB[j]-targetA[j]-axis[j];
            len2+=axis[j]*axis[j];shift2+=delta[j]*delta[j];
            alignment+=axis[j]*(targetB[j]-targetA[j]);
        }
        if(len2>.010f*.010f&&len2<.05f*.05f&&alignment>len2*.65f&&shift2<len2*.16f)
            invLength2=1/len2;
    }
    void apply(RigPoint& point,RigPoint before,float distal)const{
        if(!invLength2)return;
        float t=0;
        for(int j=0;j<3;++j)t+=(before[j]-start[j])*axis[j];
        t=std::clamp(t*invLength2,0.f,1.f);
        for(int j=0;j<3;++j)point[j]+=std::clamp(.65f*(t-distal)*delta[j],-.003f,.003f);
    }
};

// Project along the native thumb in bind space. The thumb crosses the palm
// obliquely, so the four-finger lateral coordinate is not a bend coordinate.
inline void FitThumbCreases(ExternalRig& rig,const std::map<std::string,int>& ids,
                            const std::map<std::string,RigPoint>& pivots){
    for(std::string base:{"LeftHandThumb","RightHandThumb"}){
        int bone[3];RigPoint joint[3];
        bool complete=true;
        for(int j=0;j<3;++j){
            auto name=base+std::to_string(j+1);
            if(!ids.count(name)||!pivots.count(name)){complete=false;break;}
            bone[j]=ids.at(name);joint[j]=pivots.at(name);
        }
        if(!complete||bone[0]==bone[1]||bone[1]==bone[2]||bone[0]==bone[2])continue;
        auto diff=[](RigPoint a,RigPoint b){for(int j=0;j<3;++j)a[j]-=b[j];return a;};
        auto dot=[](RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        auto axis=diff(joint[2],joint[1]),proximal=diff(joint[1],joint[0]);
        float length=std::sqrt(dot(axis,axis));
        if(!(length>.008f&&length<.06f))continue;
        for(auto& x:axis)x/=length;
        if(!(dot(proximal,axis)>.65f*std::sqrt(dot(proximal,proximal))))continue;
        float radius=length*.45f;
        for(auto& part:rig.parts){
            if(part.attachment!=ExternalPart::Attachment::None)continue;
            for(size_t i=0;i<part.skin.size();++i){
                auto& w=part.skin[i];
                // Never reassign webbing, wrist or accessory influences.
                float orig[3]{},sum=0;bool mixed=false;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    int j=0;while(j<3&&bone[j]!=w.index[k])++j;
                    if(j==3){mixed=true;break;}
                    orig[j]+=w.weight[k];sum+=w.weight[k];
                }
                if(mixed||std::abs(sum-1.f)>1.e-5f)continue;
                float t=dot(diff(part.vertices.at(i),joint[1]),axis);
                // The base already follows the palm. Only redistribute
                // the combined mass of the last two segments.
                float free=orig[1]+orig[2];
                if(free<=0)continue;
                float tip=std::clamp(.5f+(t-length)/(2*radius),0.f,1.f);
                float distal=std::lerp(orig[2],free*tip,.9f);
                if(std::abs(distal-orig[2])<1.e-7f)continue;
                std::array<std::pair<float,int>,3> result;
                result[0]={orig[0],bone[0]};
                result[1]={free-distal,bone[1]};
                result[2]={distal,bone[2]};
                std::sort(result.rbegin(),result.rend());
                w={};
                for(int j=0;j<3;++j)if(result[j].first>0){
                    w.weight[j]=result[j].first;w.index[j]=result[j].second;
                }
            }
        }
    }
}
}
