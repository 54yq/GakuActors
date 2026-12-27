#pragma once
#include <array>
#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>

namespace GakuActors::ContactSearch {
// Lane j is the directed edge j -> (j+1)%3. The fourth lane is padding.
// Use the same products, sums, strict barycentric limits and division as the
// scalar test. This does not assume that the reverse test has the same answer.
struct Facet {
    using Point=std::array<float,3>;
    struct Corners {
        __m128 x,y,z;
        static Corners make(Point a,Point b,Point c){
            auto coords=[&](int k){return _mm_set_ps(a[k],c[k],b[k],a[k]);};
            return {coords(0),coords(1),coords(2)};
        }
        static __m128 rotate(__m128 v){return _mm_shuffle_ps(v,v,_MM_SHUFFLE(3,0,2,1));}
        static __m128 first(__m128 v){return _mm_shuffle_ps(v,v,_MM_SHUFFLE(0,0,0,0));}
        Corners origin()const{return {first(x),first(y),first(z)};}
        Corners next()const{return {rotate(x),rotate(y),rotate(z)};}
        Corners operator-(Corners b)const{
            return {_mm_sub_ps(x,b.x),_mm_sub_ps(y,b.y),_mm_sub_ps(z,b.z)};
        }
        Corners cross(Corners b)const{
            return {_mm_sub_ps(_mm_mul_ps(y,b.z),_mm_mul_ps(z,b.y)),
                    _mm_sub_ps(_mm_mul_ps(z,b.x),_mm_mul_ps(x,b.z)),
                    _mm_sub_ps(_mm_mul_ps(x,b.y),_mm_mul_ps(y,b.x))};
        }
        Corners scale(__m128 k)const{return {_mm_mul_ps(x,k),_mm_mul_ps(y,k),_mm_mul_ps(z,k)};}
        __m128 dot(Point b)const{
            auto xy=_mm_add_ps(_mm_mul_ps(x,_mm_set1_ps(b[0])),_mm_mul_ps(y,_mm_set1_ps(b[1])));
            return _mm_add_ps(xy,_mm_mul_ps(z,_mm_set1_ps(b[2])));
        }
    };
    Corners p;
    Point u,v,n;
    Facet(Point a,Point b,Point c):p(Corners::make(a,b,c)),
        u{b[0]-a[0],b[1]-a[1],b[2]-a[2]},v{c[0]-a[0],c[1]-a[1],c[2]-a[2]},
        n{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]}{}
    bool piercedBy(const Facet& other)const{
        auto x=other.p-p.origin();
        auto d=x.dot(n),e=Corners::rotate(d);
        auto zero=_mm_setzero_ps();
        auto mask=_mm_cmplt_ps(_mm_mul_ps(d,e),zero);
        if(!(_mm_movemask_ps(mask)&7))return false;
        // Non-crossing edges include coplanar endpoints. Never divide by
        // their depth difference, even in a discarded lane.
        auto one=_mm_set1_ps(1.f);
        auto divisor=_mm_or_ps(_mm_and_ps(mask,_mm_sub_ps(e,d)),_mm_andnot_ps(mask,one));
        auto w=(x.next()-x).cross(x).scale(_mm_div_ps(one,divisor));
        auto f=w.dot(v),g=_mm_sub_ps(zero,w.dot(u));
        auto inside=_mm_and_ps(_mm_and_ps(_mm_cmpgt_ps(f,zero),_mm_cmpgt_ps(g,zero)),
                               _mm_cmplt_ps(_mm_add_ps(f,g),one));
        return (_mm_movemask_ps(_mm_and_ps(mask,inside))&7)!=0;
    }
    bool intersects(const Facet& other)const{return piercedBy(other)||other.piercedBy(*this);}
};
}
#endif
