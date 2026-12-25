#pragma once
#include "ExternalSkinLight.hpp"
#include <cmath>
#include <algorithm>

namespace GakuActors::Scsp {
// Translation needed to rotate around an authored pivot while keeping the
// carrier rotation and bind matrix. Children inherit their parent's correction.
struct Pivots {
    enum Joint { Chest,Neck,Head,LS,RS,LA,RA,N };
    static constexpr const char* names[N]={"Spine2","Neck","Head","LeftShoulder","RightShoulder","LeftArm","RightArm"};
    static constexpr int parent[N]={Chest,Chest,Neck,Chest,Chest,LS,RS};
    std::array<RigPoint,N> delta{};
    std::array<RigMatrix,N> bind{};
    using Frame=std::array<RigMatrix,N>;
    using Offsets=std::array<RigPoint,N>;
    using Rotation=std::array<float,4>;
    static bool sameAxes(const RigMatrix& a,const RigMatrix& b){
        for(int i:{0,1,2,4,5,6,8,9,10})
            if(!(std::abs(a[i]-b[i])<.001f))return false;
        return true;
    }
    // Arm1_rot sits between the carrier's swing helper and full axial
    // twist. Interpolate rotations, never positions or the skin weights.
    static Rotation proximal(Rotation arm,const Rotation& helper){
        float dot=0;
        for(int i=0;i<4;++i)dot+=arm[i]*helper[i];
        // A different swing direction means this is not a twist helper.
        float twist=arm[3]*helper[0]-arm[0]*helper[3]-arm[1]*helper[2]+arm[2]*helper[1];
        if(!(dot*dot+twist*twist>.9999f&&std::abs(dot)>.001f))return arm;
        float norm=0;
        for(int i=0;i<4;++i){
            arm[i]+=dot<0?-helper[i]:helper[i];
            norm+=arm[i]*arm[i];
        }
        float scale=1.f/std::sqrt(norm);
        for(float& v:arm)v*=scale;
        return arm;
    }
    static RigPoint vector(const RigMatrix& m,const RigPoint& v){
        RigPoint p{};
        for(int i=0;i<3;++i)p[i]=m[i]*v[0]+m[4+i]*v[1]+m[8+i]*v[2];
        return p;
    }
    bool prepare(const ExternalRig& rig,const TargetRig& target){
        if(rig.profile!="SCSP"||rig.origins.size()!=rig.bones.size())return false;
        Offsets source{},rest{};
        for(int j=0;j<N;++j){
            auto p=target.find(names[j]);if(p==target.end())return false;
            bind[j]=p->second.bind;
            if(j==Chest)continue;
            auto it=std::find(rig.bones.begin(),rig.bones.end(),names[j]);
            if(it==rig.bones.end())return false;
            source[j]=rig.origins[it-rig.bones.begin()];
            source[j][0]*=rig.x;source[j][2]*=rig.z;
            if(!SkinLight::pivot(target,names[j],rest[j]))return false;
        }
        // Same rigid shoulder alignment as FitExternalRig, no per-axis scaling.
        for(int j=1;j<N;++j)for(int c=0;c<3;++c){
            delta[j][c]=source[j][c]-rest[j][c]+(c?rest[LA][c]-source[LA][c]:0.f);
            if(!(std::abs(delta[j][c])<.16f))return false;
        }
        return source[Head][1]>source[Neck][1];
    }
    Offsets solve(const Frame& world,std::array<float,2> gripPercent={})const{
        Offsets offsets{};
        for(int j=1;j<N;++j){
            const int p=parent[j];
            auto a=vector(world[p],vector(bind[p],delta[j]));
            auto b=vector(world[j],vector(bind[j],delta[j]));
            for(int c=0;c<3;++c)offsets[j][c]=offsets[p][c]+a[c]-b[c];
        }
        // The microphone follows the carrier. Blend the whole chain back
        // together, including the clavicle, before testing fingertip contact.
        for(int side=0;side<2;++side){
            float free=1.f-std::clamp(gripPercent[side]/100.f,0.f,1.f);
            for(int joint:{LS+side,LA+side})
                for(float& c:offsets[joint])c*=free;
        }
        return offsets;
    }
    static int owner(const std::string& key){
        for(int i=1;i<N;++i)if(key==names[i])return i;
        if(key.find("Hair")!=std::string::npos||key=="Head_Face")return Head;
        if(key=="LeftEye"||key=="RightEye")return Head;
        // Each proxy is a sibling, so Unity cannot inherit these shifts.
        // Match the complete limb, including sleeve helpers and digits.
        if(key.starts_with("LeftArm")||key.starts_with("LeftForeArm")||key.starts_with("LeftHand"))return LA;
        if(key.starts_with("RightArm")||key.starts_with("RightForeArm")||key.starts_with("RightHand"))return RA;
        return Chest;
    }
};

inline float shadowRed(float lit,unsigned char mask,float strength){
    return std::clamp(lit*(1.f-strength*(1.f-mask/255.f)),0.f,255.f);
}
inline int faceRim(int peak,int preset,bool overrideLevel){
    // Native face skin uses level 2. Level 1 rounds the intermediate
    // SCSP green/red mix entirely to zero during a medium shot.
    return !overrideLevel&&preset==24&&peak==1?2:peak;
}
} // namespace GakuActors::Scsp
