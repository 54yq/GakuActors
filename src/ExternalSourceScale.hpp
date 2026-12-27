#pragma once
#include "ExternalFbx.hpp"
#include <cmath>

namespace GakuActors::SourceScale {
using Pivots=std::map<std::string,RigPoint>;

// SEKAI exports use a normalized skeleton. A reach-only retarget stretches
// limbs but leaves head size, cross-sections and morph deltas in source units.
// Measure the common unit from two independent spans. Ignore hair, hats,
// heels, skirt length, origin offsets and the sign of the horizontal axis.
inline float factor(const Pivots& source,const Pivots& target){
    auto height=[](const Pivots& p){
        return p.at("Head")[1]-.5f*(p.at("LeftFoot")[1]+p.at("RightFoot")[1]);
    };
    auto span=[](const Pivots& p){
        return std::abs(p.at("LeftHand")[0]-p.at("RightHand")[0]);
    };
    const float h=height(source),s=span(source);
    if(!(h>0&&s>0))return 1.f;
    const float unit=height(target)/h,reach=span(target)/s;
    // Leave nonuniform pose differences to the existing anatomical fit.
    if(!(unit>=.25f&&unit<=4.f&&std::abs(reach-unit)<=.15f*unit))return 1.f;
    return std::abs(unit-1.f)<.00005f?1.f:unit;
}
inline float normalize(ExternalRig& rig,Pivots& source,const Pivots& target){
    if(rig.profile!="SEKAI")return 1.f;
    const float unit=factor(source,target);
    if(unit==1.f)return unit;
    auto scale=[unit](RigPoint& p){for(auto& c:p)c*=unit;};
    for(auto& [_,p]:source)scale(p);
    for(auto& p:rig.origins)scale(p);
    for(auto& part:rig.parts){
        for(auto& p:part.vertices)scale(p);
        for(auto& shape:part.morphs)for(auto& p:shape.delta)scale(p);
    }
    return unit;
}
}
