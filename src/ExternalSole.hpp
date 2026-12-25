#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// Extra height is safe to infer only from a footprint, not an isolated
// ankle ornament. Duplicated corners cannot establish width or reach.
struct ExternalSole {
    struct Sample {RigPoint point;bool toe;};
    std::vector<Sample> samples;
    bool supported(float floor,float height)const{
        float left[2]{},right[2]{},z[2]{};
        int count[2]{};
        for(auto [p,toe]:samples){
            if(std::abs(p[1]-floor)>.05f*height)continue;
            if(!count[toe])left[toe]=right[toe]=p[0];
            ++count[toe];
            left[toe]=std::min(left[toe],p[0]);
            right[toe]=std::max(right[toe],p[0]);
            z[toe]+=p[2];
        }
        for(int i=0;i<2;++i)
            if(count[i]<3||right[i]-left[i]<.30f*height)return false;
        return std::abs(z[0]/count[0]-z[1]/count[1])>.75f*height;
    }
    // Lifting a platform shifts the authored ankle above the carrier's
    // pivot. Fade the upper boot toward the shin without moving the sole.
    static float shinShare(float y,float ankle,float lift){
        if(ankle<=0||lift<.6f*ankle)return 0;
        float t=std::clamp((y-.8f*ankle)/(.2f*ankle+1.5f*lift),0.f,1.f);
        return t*t*(3-2*t)*std::min(1.f,lift/ankle);
    }
};
}
