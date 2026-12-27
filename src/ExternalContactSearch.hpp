#pragma once
#include "ExternalCloth.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <vector>
#if defined(_WIN32) && defined(_M_X64)
#include "ContactPair.hpp"
#endif

namespace GakuActors::ContactSearch {
using P=ExternalCloth::P;

// Explicitly opt in to isolated projections. Existing two-argument callbacks
// mutate the live pose and must never be dispatched on a worker.
template<class F> struct ProjectVertex {
    F& step;
    std::vector<P>& offsets;
    P operator()(size_t i,P correction)const{return step(i,correction,offsets[i]);}
    P trial(size_t i,P correction,P& offset)const{return step(i,correction,offset);}
};
template<class F> constexpr bool isolated=requires(F& fn,size_t i,P v){fn.trial(i,v,v);};

#if defined(_WIN32) && defined(_M_X64)
inline constexpr size_t width=4;
#else
inline constexpr size_t width=1;
#endif

// Storage and exceptions stay on the caller. ContactBatch joins its workers
// and propagates the calling solver's floating-point mode.
template<class F> void run(size_t lanes,F fn){
    static_assert(noexcept(fn(size_t{})));
#if defined(_WIN32) && defined(_M_X64)
    if(lanes>1){
        struct Task {
            F* fn;
            size_t lane;
            void operator()() noexcept{(*fn)(lane);}
        };
        std::array<Task,width> tasks{};
        ContactBatch batch;
        batch.tasks.reserve(lanes);
        for(size_t i=0;i<lanes;++i){
            tasks[i]={&fn,i};
            batch.add(tasks[i]);
        }
        batch.solve();
        return;
    }
#endif
    fn(0);
}

struct Choice {size_t count,index,lane;};
inline void lower(std::atomic<size_t>& value,size_t next) noexcept{
    auto prev=value.load(std::memory_order_relaxed);
    while(next<prev&&!value.compare_exchange_weak(prev,next,std::memory_order_relaxed)){}
}

// Reproduce strict improvements in authored order. For a fixed starting
// pose the earliest minimum wins. If an accepted move changes the starting
// pose, only the first improvement may be used. Later proposals are stale.
template<class F>
Choice choose(size_t lanes,size_t begin,size_t end,size_t limit,bool first,F score){
    static_assert(noexcept(score(size_t{},size_t{},size_t{})));
    std::atomic<size_t> next{begin},stop{end},best{limit};
    std::array<Choice,width> results{};
    run(lanes,[&](size_t lane) noexcept{
        auto& result=results[lane];
        result={limit,end,lane};
        for(;;){
            auto trial=next.fetch_add(1,std::memory_order_relaxed);
            if(trial>=stop.load(std::memory_order_relaxed))return;
            // A tie from an earlier direction on another lane must still
            // finish. Trials within one lane are already in ascending order.
            size_t cap=result.count;
            auto shared=best.load(std::memory_order_relaxed);
            if(shared<cap)cap=shared+1;
            auto count=score(lane,trial,cap);
            if(count>=cap)continue;
            result={count,trial,lane};
            if(first||!count){
                lower(stop,trial);
                return;
            }
            lower(best,count);
        }
    });
    auto before=[&](const Choice& a,const Choice& b){
        if(!first&&a.count!=b.count)return a.count<b.count;
        return a.index<b.index;
    };
    return *std::min_element(results.begin(),results.begin()+lanes,before);
}
}
