#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::pmx_model {
struct Grant {
    int source=-1;
    float rate{};
    unsigned flags{};
};

// Source joint's local motion in PMX axes, before pivot or parent composition.
// The caller resolves the source index and any upstream grant dependencies.
inline RigMatrix grantDelta(const RigMatrix& m,const Grant& grant){
    RigMatrix out{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    if(grant.source<0||grant.rate==0||!(grant.flags&0x300))return out;
    if(!std::isfinite(grant.rate))throw std::runtime_error("Invalid PMX grant rate");
    if(grant.flags&0x200){
        for(int j=12;j<15;++j){
            out[j]=m[j]*grant.rate;
            if(!std::isfinite(out[j]))throw std::runtime_error("Invalid PMX grant translation");
        }
    }
    if(!(grant.flags&0x100))return out;
    for(int j=0;j<3;++j)for(int k=0;k<3;++k)
        if(!std::isfinite(m[4*j+k]))throw std::runtime_error("Invalid PMX grant rotation");
    if(std::abs(grant.rate)==1.f){
        for(int j=0;j<3;++j)for(int k=0;k<3;++k)
            out[4*j+k]=grant.rate>0?m[4*j+k]:m[4*k+j];
        return out;
    }
    // Extract the quaternion via the largest stable component near a half
    // turn. Keep division in float32 instead of multiplying by a reciprocal.
    float q[3]{},w{};
    float trace=m[0]+m[5]+m[10];
    if(trace>0){
        float d=2.f*std::sqrt(1.f+trace);
        q[0]=(m[6]-m[9])/d;
        q[1]=(m[8]-m[2])/d;
        q[2]=(m[1]-m[4])/d;
        w=.25f*d;
    }else{
        int i=m[0]>=m[5]?0:1;
        if(m[10]>m[i*5])i=2;
        int j=(i+1)%3,k=(i+2)%3;
        float d=2.f*std::sqrt(1.f+m[5*i]-m[5*j]-m[5*k]);
        q[i]=.25f*d;
        q[j]=(m[4*i+j]+m[4*j+i])/d;
        q[k]=(m[4*i+k]+m[4*k+i])/d;
        w=(m[4*j+k]-m[4*k+j])/d;
    }
    if(w<0){
        for(float& x:q)x=-x;
        w=-w;
    }
    // Slerp from identity. Negative and extrapolated ratios are meaningful.
    float sine=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]);
    if(sine==0.f)return out;
    float angle=std::atan2(sine,w),denom=std::sin(angle);
    float a=std::sin((1.f-grant.rate)*angle)/denom;
    float b=std::sin(grant.rate*angle)/denom;
    float x=q[0]*b,y=q[1]*b,z=q[2]*b;
    w=a+w*b;
    out[0]=1.f-2.f*(y*y+z*z);out[1]=2.f*(x*y+z*w);out[2]=2.f*(x*z-y*w);
    out[4]=2.f*(x*y-z*w);out[5]=1.f-2.f*(x*x+z*z);out[6]=2.f*(y*z+x*w);
    out[8]=2.f*(x*z+y*w);out[9]=2.f*(y*z-x*w);out[10]=1.f-2.f*(x*x+y*y);
    for(float value:out)if(!std::isfinite(value))throw std::runtime_error("Invalid PMX grant result");
    return out;
}
} // namespace GakuActors::pmx_model
