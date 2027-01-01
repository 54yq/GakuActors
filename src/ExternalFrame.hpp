#pragma once
#include <array>
#include <cstdint>
#include <cmath>

namespace GakuActors {
// A camera's frustum says nothing about another camera, reflections or a cut.
// Only an explicit mask on every draw, with a disabled renderer as evidence
// of the cast handoff, can suspend the private mesh work.
struct ExternalVisibility {
    // Only for renderers created by the external mesh builder. A disabled
    // actor can still have explicit offscreen skinning enabled. Keep the
    // original flag of each renderer and never touch the shared animator.
    struct Offscreen {
        bool changed{};
        template<class Read,class Write>
        void sync(bool sleep,Read read,Write write){
            if(sleep==changed)return;
            if(sleep&&!read())return;
            // Keep ownership until a successful restore, even if the
            // managed call fails after changing the renderer.
            changed=true;
            write(!sleep);
            changed=sleep;
        }
    };
    enum class Draw { Unknown, Unmasked, Forced, Disabled };
    bool asleep{};
    uint64_t skips{},wakes{};
    template<class Inspect>
    bool skip(size_t count,bool diagnostic,Inspect inspect){
        bool disabled=false;
        if(!diagnostic)for(size_t i=0;i<count;++i){
            const auto draw=inspect(i);
            if(draw==Draw::Unknown||draw==Draw::Unmasked){
                disabled=false;
                break;
            }
            disabled|=draw==Draw::Disabled;
        }
        if(disabled)++skips;
        else if(asleep)++wakes;
        asleep=disabled;
        return asleep;
    }
};

// Compare the early observation with the final carrier, never interpolate either.
struct ExternalFrame {
    using Matrix=std::array<float,16>;
    Matrix early{},shown{};
    int tick=-1,frame=-1,renderFrame=-1;
    uint64_t earlyPairs{},renderPairs{},earlyRepeats{},renderRepeats{},advancedLate{},changedAfterTick{},renders{},fallbacks{};
    static bool same(const Matrix& a,const Matrix& b){
        for(size_t i=0;i<a.size();++i)if(std::abs(a[i]-b[i])>0.000002f)return false;
        return true;
    }
    void observe(int id,const Matrix& m){
        if(id<0||tick==id)return;
        if(tick>=0&&id-1==tick){++earlyPairs;earlyRepeats+=same(early,m);}
        tick=id;early=m;
    }
    bool begin(int id,bool render){
        if(id>=0&&frame==id)return false;
        if(render){++renders;renderFrame=id;}else ++fallbacks;
        return true;
    }
    bool rendered(int id)const{return id>=0&&frame==id&&renderFrame==id;}
    void commit(int id,const Matrix& m){
        if(id>=0&&tick==id&&!same(early,m)){
            ++changedAfterTick;
            if(frame>=0&&id-1==frame&&same(early,shown))++advancedLate;
        }
        if(frame>=0&&id>=0&&id-1==frame){++renderPairs;renderRepeats+=same(shown,m);}
        shown=m;frame=id;
    }
};
}
