#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace GakuActors::GripChannels {
inline constexpr const char* names[]{"__GA_GripLeft","__GA_GripRight",
    "__GA_IndexLeft","__GA_IndexRight","__GA_MiddleLeft","__GA_MiddleRight",
    "__GA_RingLeft","__GA_RingRight","__GA_PinkyLeft","__GA_PinkyRight",
    "__GA_WebLeft","__GA_WebRight"};
inline constexpr int count=sizeof(names)/sizeof(*names);
using Values=std::array<float,count>;
using Mix=std::array<float,2>;

// Bound the extra fingertip travel in prop space. Piecewise envelope of
// the native handle (metres), with a small clearance for the mesh facets.
inline float travel(const std::array<float,3>& p,const std::array<float,3>& q){
    if(p[1]<-.105f||p[1]>.043f)return 1.f;
    auto gap=[](const auto& v){
        float y=v[1];
        float radius=y<.015f?.0155f+.015f*y:
            (y<.035f?.0158f+.065f*(y-.015f):.0171f+.15f*(y-.035f));
        return std::hypot(v[0],v[2])-radius-.00018f;
    };
    float a=gap(p),b=gap(q);
    if(!std::isfinite(a)||!std::isfinite(b))return 0.f;
    if(b>=0||b>=a)return 1.f;
    return std::clamp(a/(a-b),0.f,1.f);
}

// Position weights belong to the native constraint. Preserve partial
// release to another target, including the stand, during a handover.
inline Mix resolve(Mix weights,bool visible){
    if(!visible)return {};
    for(auto& w:weights)w=std::isfinite(w)?std::clamp(w,0.f,1.f):0.f;
    float scale=100.f/std::max(1.f,weights[0]+weights[1]);
    return {weights[0]*scale,weights[1]*scale};
}
}
