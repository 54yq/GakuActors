#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace GakuActors::GripChannels {
inline constexpr const char* names[]{"__GA_GripLeft","__GA_GripRight",
    "__GA_IndexLeft","__GA_IndexRight","__GA_MiddleLeft","__GA_MiddleRight",
    "__GA_RingLeft","__GA_RingRight","__GA_PinkyLeft","__GA_PinkyRight",
    "__GA_WebLeft","__GA_WebRight"};
inline constexpr int count=sizeof(names)/sizeof(*names);
using Values=std::array<float,count>;
using Mix=std::array<float,2>;

// One discovery round per Unity update. Frame roots own the actual objects,
// so only deadlines may survive the end of the update. Never advance the
// shared deadline on a deferred tick that does not sample any driver.
struct Discovery {
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    static constexpr auto interval=std::chrono::milliseconds(250);
    Time& shared;
    Time now;
    bool scheduled;
    explicit Discovery(Time& deadline,Time at=Clock::now()) noexcept
        :shared(deadline),now(at),scheduled(at>=deadline){}
    bool due(Time& individual,bool lostSource) const noexcept {
        if(!scheduled&&!lostSource&&now<individual)return false;
        individual=now+interval;
        // A newly joined driver may need its own initial query. It cannot
        // postpone the next shared search for actors already on stage.
        if(scheduled)shared=individual;
        return true;
    }
};

// Bound the extra fingertip travel in prop space. Piecewise envelope of
// the native handle (metres), with a small clearance for the mesh facets.
inline float clearance(const std::array<float,3>& p){
    float y=p[1];
    float radius=y<.015f?.0155f+.015f*y:
        (y<.035f?.0158f+.065f*(y-.015f):.0171f+.15f*(y-.035f));
    return std::hypot(p[0],p[2])-radius-.00018f;
}
inline float travel(const std::array<float,3>& p,const std::array<float,3>& q){
    if(p[1]<-.105f||p[1]>.043f)return 1.f;
    float a=clearance(p),b=clearance(q);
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
