#pragma once
#include <array>
#include <cstring>

#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>

namespace GakuActors::ClothMath {
using Point=std::array<float,3>;
static_assert(sizeof(Point)==3*sizeof(float));

// A three-float grid cell can be the last element. Load exactly that cell.
// Keep the eight additions in stencil order, including the initial +0.
template<class Grid,class Stencil>
inline Point field(const Grid& grid,const Stencil& s,const int (&jump)[8]){
    // MSVC can fold add_ps(+0, product) to product even under /fp:precise.
    // A run of negative zeros must start with the same +0 as the scalar sum.
    static const volatile float zero=0.f;
    auto result=_mm_set1_ps(zero);
    for(int k=0;k<8;++k){
        const auto& v=grid[s.base+jump[k]];
        auto point=_mm_set_ps(0,v[2],v[1],v[0]);
        result=_mm_add_ps(result,_mm_mul_ps(point,_mm_set1_ps(s.weights[k])));
    }
    Point out;
    std::memcpy(out.data(),&result,sizeof(out));
    return out;
}

// Each lane is one authored corner of an expanded triangle. The last
// lane duplicates the first. Skinning and tangent handedness stay in Unity.
struct FrameRotation {
    __m128 u,v,w,cosine,divisor;
    FrameRotation(Point axis,float c):
        u(_mm_set1_ps(axis[0])),v(_mm_set1_ps(axis[1])),w(_mm_set1_ps(axis[2])),
        cosine(_mm_set1_ps(c)),divisor(_mm_set1_ps(1.f+c)){}
    static __m128 dot(__m128 a,__m128 x,__m128 b,__m128 y,__m128 c,__m128 z){
        auto xy=_mm_add_ps(_mm_mul_ps(a,x),_mm_mul_ps(b,y));
        return _mm_add_ps(xy,_mm_mul_ps(c,z));
    }
    template<class Corner,class Output>
    void write(Output* dst,const Corner& a,const Corner& b,const Corner& c,Point Corner::* member)const{
        auto load=[&](int j){
            return _mm_set_ps((a.*member)[j],(c.*member)[j],(b.*member)[j],(a.*member)[j]);
        };
        auto x=load(0),y=load(1),z=load(2);
        auto factor=_mm_div_ps(dot(u,x,v,y,w,z),divisor);
        auto coord=[&](__m128 axis,__m128 next,__m128 last,__m128 i,__m128 j,__m128 k){
            auto cross=_mm_sub_ps(_mm_mul_ps(next,k),_mm_mul_ps(last,j));
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(i,cosine),cross),_mm_mul_ps(axis,factor));
        };
        auto p=coord(u,v,w,x,y,z),q=coord(v,w,u,y,z,x),r=coord(w,u,v,z,x,y);
        auto length2=_mm_max_ps(dot(p,p,q,q,r,r),_mm_set1_ps(1.e-12f));
        auto inv=_mm_div_ps(_mm_set1_ps(1.f),_mm_sqrt_ps(length2));
        p=_mm_mul_ps(p,inv);q=_mm_mul_ps(q,inv);r=_mm_mul_ps(r,inv);
        auto pad=_mm_setzero_ps();
        _MM_TRANSPOSE4_PS(p,q,r,pad);
        std::memcpy(dst[a.vertex].data(),&p,sizeof(Point));
        std::memcpy(dst[b.vertex].data(),&q,sizeof(Point));
        std::memcpy(dst[c.vertex].data(),&r,sizeof(Point));
    }
};
} // namespace GakuActors::ClothMath
#endif
