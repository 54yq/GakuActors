#pragma once
#include "ExternalCloth.hpp"

namespace GakuActors {
// A renderer can be outside the hierarchy scaled by the stage. Follow only
// the scale shared by the body, never a head-size control or limb stretch.
struct ExternalProportion {
    using C=ExternalCloth;
    using M=RigMatrix;
    using V=RigPoint;

    // Bind origins are in actor space with the floor at y=0. Use the head
    // joint used by the camera, not the top of a hat, wings or a raised hand.
    static float fit(V head,V hips,V left,V right,V target){
        const float height=head[1],dest=target[1];
        if(!(height>0 && dest>0 && hips[1]>.3f*height && hips[1]<.9f*height &&
             std::abs(left[1])<.2f*height && std::abs(right[1])<.2f*height &&
             std::abs(left[0]-right[0])>.01f*height))return 1;
        const float factor=dest/height;
        return factor>=.25f && factor<=4.f ? factor : 1.f;
    }
    static float uniform(const M& m){
        auto x=C::col(m,0),y=C::col(m,4),z=C::col(m,8);
        const float a=C::dot(x,x),b=C::dot(y,y),c=C::dot(z,z);
        const float v=(a+b+c)/3.f;
        if(!(v>0 && std::isfinite(v) && C::dot(C::cross(x,y),z)>0 &&
             std::max({std::abs(a-v),std::abs(b-v),std::abs(c-v),
                       std::abs(C::dot(x,y)),std::abs(C::dot(y,z)),std::abs(C::dot(z,x))})<=.002f*v))
            return 0;
        return std::sqrt(v);
    }
    static float inherited(const M& lower,const M& upper,float parent,float previous){
        const float a=uniform(lower),b=uniform(upper);
        if(!(parent>0 && a>0 && b>0 && std::abs(a-b)<=.001f*a))return 1;
        // Lossy matrices can round a valid slider endpoint just outside
        // the allowed interval. Do not snap a 25% or 400% pose back to 100%.
        const float raw=a/parent;
        if(!(raw>=.25f-1e-5f && raw<=4.f+1e-5f))return 1;
        const float f=std::clamp(raw,.25f,4.f);
        if(std::abs(f-1.f)<.00005f)return 1;
        return std::abs(f-previous)<.00005f?previous:f;
    }
    // Undo the stage's single body factor in the actor frame. The private
    // display root will restore it uniformly after local skinning.
    static M local(M m,float factor){
        if(factor!=1)for(int j=0;j<16;j+=4)for(int i=0;i<3;++i)m[j+i]/=factor;
        return m;
    }
};
}
