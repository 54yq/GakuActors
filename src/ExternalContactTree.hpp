#pragma once
#include "ExternalFacet.hpp"
#if defined(_WIN32) && defined(_M_X64)
#include <windows.h>
#include <immintrin.h>
#include <algorithm>
#include <bit>
#include <vector>

namespace GakuActors::ContactSearch {
// An optional broad phase for many queries against one refitted surface.
// Bounds are unquantized. Low bits are visited first, so the receiver and
// penetration depth stay identical to a left-to-right binary traversal.
template<class Box> struct FacetTree {
    struct alignas(32) Group {
        float lo[3][8],hi[3][8];
        void set(unsigned i,const Box& b){
            for(int k=0;k<3;k++){lo[k][i]=b.lo[k];hi[k][i]=b.hi[k];}
        }
    };
    struct Query {__m256 lo[3],hi[3];};
    unsigned depth{},rootMask{};
    void clear() noexcept {depth=0;}
    std::vector<Group> level[5];
    std::vector<Box> tmp;
    std::vector<unsigned> start;
    // Follow the original median splits. Each leaf owns 4 to 8 consecutive
    // faces. Repeating the first box supplies defined padding. Masks remove
    // padding even if the query overlaps that box.
    void partition(const std::vector<Box>& b,unsigned first,unsigned end,unsigned pos,unsigned count){
        if(count>1){
            unsigned mid=(first+end)/2;
            partition(b,first,mid,pos,count/2);
            partition(b,mid,end,pos+count/2,count/2);
            return;
        }
        start[pos]=first;
        auto& group=level[0][pos];auto& box=tmp[pos];box=b[first];
        for(unsigned i=first;i<end;++i){
            group.set(i-first,b[i]);
            box.include(b[i].lo);box.include(b[i].hi);
        }
        for(unsigned j=end-first;j<8;++j)group.set(j,b[first]);
    }
    static bool available(){
        static const bool supported=IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE)!=0;
        return supported;
    }
    void build(const std::vector<Box>& b){
        if(depth||b.size()<=64||b.size()>32768)return;
        if(!available())return;
        unsigned count=unsigned(std::bit_ceil(b.size()))/8;
        start.resize(count+1);tmp.resize(count);level[0].resize(count);
        partition(b,0,unsigned(b.size()),0,count);
        start[count]=unsigned(b.size());
        // Every level except the last has a power-of-two number of groups.
        // Thus only leaves and the root need a partial valid-lane mask.
        unsigned layers=1;
        while(count>1){
            auto n=(count+7)/8;
            auto& out=level[layers++];out.resize(n);
            for(unsigned i=0;i<n;++i){
                auto& group=out[i];const auto left=i*8,end=std::min(count,left+8);
                Box box=tmp[left];
                for(unsigned j=left;j<end;++j){
                    group.set(j-left,tmp[j]);
                    box.include(tmp[j].lo);box.include(tmp[j].hi);
                }
                for(unsigned j=end-left;j<8;++j)group.set(j,tmp[left]);
                tmp[i]=box;
            }
            if(n==1)rootMask=(1u<<count)-1;
            count=n;
        }
        depth=layers;
    }
    template<unsigned Layer>
    __forceinline size_t search(unsigned index,unsigned mask,const Query& q,const Facet& lock,const Facet* data)const{
        const auto& g=level[Layer][index];
        auto a=_mm256_cmp_ps(q.hi[0],_mm256_load_ps(g.lo[0]),_CMP_LT_OQ);
        auto b=_mm256_cmp_ps(_mm256_load_ps(g.hi[0]),q.lo[0],_CMP_LT_OQ);
        for(int j=1;j<3;++j){
            a=_mm256_or_ps(a,_mm256_cmp_ps(q.hi[j],_mm256_load_ps(g.lo[j]),_CMP_LT_OQ));
            b=_mm256_or_ps(b,_mm256_cmp_ps(_mm256_load_ps(g.hi[j]),q.lo[j],_CMP_LT_OQ));
        }
        mask&=~_mm256_movemask_ps(_mm256_or_ps(a,b));
        if constexpr(!Layer)mask&=(1u<<(start[index+1]-start[index]))-1;
        while(mask){
            unsigned j=std::countr_zero(mask);
            mask&=mask-1;
            if constexpr(!Layer){
                auto i=start[index]+j;
                if(data[i].intersects(lock))return i;
            }else{
                auto hit=search<Layer-1>(index*8+j,255,q,lock,data);
                if(hit!=SIZE_MAX)return hit;
            }
        }
        return SIZE_MAX;
    }
    // Entry point for AVX. Called only after build succeeded on this CPU.
    // Keep the plugin's default instruction set for all other paths.
    __declspec(noinline) size_t first(const Box& b,const Facet& lock,const Facet* data)const{
        Query q;
        for(int i=0;i<3;++i){
            q.lo[i]=_mm256_set1_ps(b.lo[i]);
            q.hi[i]=_mm256_set1_ps(b.hi[i]);
        }
        switch(depth){
            case 3:return search<2>(0,rootMask,q,lock,data);
            case 4:return search<3>(0,rootMask,q,lock,data);
            default:return search<4>(0,rootMask,q,lock,data);
        }
    }
};
}
#endif
