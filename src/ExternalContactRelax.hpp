#pragma once
#include "ExternalTorso.hpp"
#if defined(_M_X64) || defined(__SSE2__)
#include <immintrin.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace GakuActors::ContactSearch {
struct Quad {
    __m128 x,y,z;
    static Quad splat(P a){return {_mm_set1_ps(a[0]),_mm_set1_ps(a[1]),_mm_set1_ps(a[2])};}
    void set(size_t lane,P v){
        auto put=[lane](__m128& dest,float value){
            std::memcpy(reinterpret_cast<char*>(&dest)+lane*sizeof(float),&value,sizeof(value));
        };
        put(x,v[0]);put(y,v[1]);put(z,v[2]);
    }
    P at(size_t lane)const{
        auto get=[lane](const __m128& src){
            float value;
            std::memcpy(&value,reinterpret_cast<const char*>(&src)+lane*sizeof(float),sizeof(value));
            return value;
        };
        return {get(x),get(y),get(z)};
    }
    Quad operator-(Quad b)const{return {_mm_sub_ps(x,b.x),_mm_sub_ps(y,b.y),_mm_sub_ps(z,b.z)};}
    Quad operator+(Quad b)const{return {_mm_add_ps(x,b.x),_mm_add_ps(y,b.y),_mm_add_ps(z,b.z)};}
    __m128 dot(Quad b)const{
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(x,b.x),_mm_mul_ps(y,b.y)),_mm_mul_ps(z,b.z));
    }
    Quad cross(Quad b)const{
        return {_mm_sub_ps(_mm_mul_ps(y,b.z),_mm_mul_ps(z,b.y)),
                _mm_sub_ps(_mm_mul_ps(z,b.x),_mm_mul_ps(x,b.z)),
                _mm_sub_ps(_mm_mul_ps(x,b.y),_mm_mul_ps(y,b.x))};
    }
    Quad scale(__m128 k)const{return {_mm_mul_ps(x,k),_mm_mul_ps(y,k),_mm_mul_ps(z,k)};}
    static __m128 select(__m128 mask,__m128 a,__m128 b){
        return _mm_or_ps(_mm_and_ps(mask,a),_mm_andnot_ps(mask,b));
    }
    void apply(__m128 mask,Quad a){
        x=select(mask,a.x,x);y=select(mask,a.y,y);z=select(mask,a.z,z);
    }
};
// Each lane holds a different displacement of the same island. The links
// and triangle gradients within one candidate still run in authored order.
template<class Edges,class Normals>
inline void relaxTrials(Quad* q,const Edges& local,const Normals& normals,const std::vector<size_t>& faces,
                        const ExternalTorso& h,const std::vector<unsigned char>& taken,int passes){
    auto one=_mm_set1_ps(1.f),half=_mm_set1_ps(.5f);
    for(int pass=0;pass<passes;++pass){
        bool changed=false;
        for(const auto& [a,b,cap,squared]:local){
            auto diff=q[a]-q[b];
            auto d=diff.dot(diff);
            if(!_mm_movemask_ps(_mm_cmpge_ps(d,_mm_set1_ps(squared))))continue;
            auto len=_mm_sqrt_ps(d),limit=_mm_set1_ps(cap);
            auto mask=_mm_cmpgt_ps(len,limit);
            if(!_mm_movemask_ps(mask))continue;
            changed=true;
            diff=diff.scale(_mm_div_ps(_mm_sub_ps(len,limit),Quad::select(mask,len,one)));
            auto both=taken[a]==1&&taken[b]==1;
            if(both)diff=diff.scale(half);
            if(taken[a]==1)q[a].apply(mask,q[a]-diff);
            if(taken[b]==1)q[b].apply(mask,q[b]+diff);
        }
        if(!changed)break;
    }
    if(normals.empty())return;
    for(int pass=0;pass<2;++pass)for(size_t i=0;i<faces.size();++i){
        auto& tri=h.locks[faces[i]];
        auto [a,b,c]=tri;
        const auto& [normal,area]=normals[i];
        if(area<1.e-12f)continue;
        auto n=Quad::splat(normal);
        auto amount=_mm_sub_ps(_mm_set1_ps(.15f*area),n.dot((q[b]-q[a]).cross(q[c]-q[a])));
        auto mask=_mm_cmpgt_ps(amount,_mm_setzero_ps());
        if(!_mm_movemask_ps(mask))continue;
        Quad g[]{(q[b]-q[c]).cross(n),(q[c]-q[a]).cross(n),(q[a]-q[b]).cross(n)};
        auto d=_mm_setzero_ps();
        for(int k=0;k<3;++k)if(taken[tri[k]]==1)d=_mm_add_ps(d,g[k].dot(g[k]));
        mask=_mm_and_ps(mask,_mm_cmpge_ps(d,_mm_set1_ps(1.e-19f)));
        auto factor=_mm_div_ps(amount,Quad::select(mask,d,one));
        for(int k=0;k<3;++k)if(taken[tri[k]]==1){
            auto& p=q[tri[k]];
            p.apply(mask,p+g[k].scale(factor));
        }
    }
}

// Each lane now holds a different constraint of ONE patch. Construct the
// schedule once, then reuse it for each backoff with fresh pins.
struct PackedRelax {
    using I=std::array<uint32_t,4>;
    struct alignas(16) Position { __m128 value; };
    using Q=Quad;
    struct Link {I a,b;__m128 len,len2;};
    struct Tri {I a,b,c;Q n;__m128 area;};
    std::vector<Position> x;
    std::vector<Link> ls;
    std::vector<Tri> fs;
    struct Node {
        Q q;__m128 free;
        Node(const Position* x,const I& i){
            q.x=x[i[0]].value;q.y=x[i[1]].value;q.z=x[i[2]].value;free=x[i[3]].value;
            _MM_TRANSPOSE4_PS(q.x,q.y,q.z,free);
        }
        void store(Position* x,const I& i,Q v,__m128 mask)const{
            mask=_mm_and_ps(mask,free);
            auto a=Q::select(mask,v.x,q.x),b=Q::select(mask,v.y,q.y),c=Q::select(mask,v.z,q.z),d=free;
            _MM_TRANSPOSE4_PS(a,b,c,d);
            x[i[0]].value=a;x[i[1]].value=b;x[i[2]].value=c;x[i[3]].value=d;
        }
    };
    // Every constraint accessing a vertex must come after its predecessor
    // on that vertex. Only independent constraints may share a level.
    // Repeat the last element for partial groups: all lanes read the same
    // initial values before identical stores to the duplicate indices.
    template<bool Face,class Items,class Emit> void schedule(const Items& items,Emit emit){
        std::vector<uint32_t> frontier(x.size()),level(items.size()),count,rank(items.size());
        count.reserve(items.size());
        for(size_t i=0;i<items.size();++i){
            const auto& t=items[i];
            auto j=std::max(frontier[t.a],frontier[t.b]);
            if constexpr(Face)j=std::max(j,frontier[t.c]);
            if(j>=count.size())count.push_back(0);
            frontier[t.a]=frontier[t.b]=j+1;
            if constexpr(Face)frontier[t.c]=j+1;
            ++count[j];level[i]=j;
        }
        unsigned offset=0;
        for(auto& n:count){auto step=n;n=offset;offset+=step;}
        for(size_t i=0;i<items.size();++i)rank[count[level[i]]++]=uint32_t(i);
        unsigned at=0;
        for(auto end:count)while(at<end){
            auto get=[&](int j)->const auto&{return items[rank[std::min(end-1,at+j)]];};
            auto ints=[&](auto member){return I{get(0).*member,get(1).*member,get(2).*member,get(3).*member};};
            auto vals=[&](auto f){return _mm_set_ps(f(get(3)),f(get(2)),f(get(1)),f(get(0)));};
            emit(ints,vals);
            at=std::min(end,at+4);
        }
    }
    template<class L,class F> PackedRelax(size_t n,const std::vector<L>& edges,const std::vector<F>& faces):x(n){
        ls.reserve(edges.size()/4+512);fs.reserve(faces.size()/4+512);
        schedule<false>(edges,[&](auto ints,auto vals){
            auto cap=vals([](auto& v){return v.cap;});
            ls.push_back({ints(&L::a),ints(&L::b),cap,_mm_mul_ps(cap,cap)});
        });
        schedule<true>(faces,[&](auto ints,auto vals){
            auto read=[&](int k){return vals([&](auto& t){return t.n[k];});};
            fs.push_back({ints(&F::a),ints(&F::b),ints(&F::c),Q{read(0),read(1),read(2)},vals([](auto& v){return v.area;})});
        });
    }
    template<class Free> void apply(std::vector<P>& points,const std::vector<size_t>& patch,Free free,int passes){
        for(size_t i=0;i<x.size();++i){
            auto& v=points[i];
            auto mask=free(i)?_mm_castsi128_ps(_mm_set1_epi32(-1)):_mm_setzero_ps();
            x[i].value=_mm_movelh_ps(_mm_set_ps(0,0,v[1],v[0]),_mm_unpacklo_ps(_mm_set1_ps(v[2]),mask));
        }
        step(passes);
        for(auto i:patch)if(free(i))std::memcpy(points[i].data(),&x[i].value,3*sizeof(float));
    }
    void step(int passes){
        Position* p=x.data();
        auto one=_mm_set1_ps(1.f),half=_mm_set1_ps(.5f);
        for(int pass=0;pass<passes;++pass){
            for(auto& e:ls){
                Node a(p,e.a),b(p,e.b);
                auto v=a.q-b.q;auto d=v.dot(v);
                auto mask=_mm_cmpgt_ps(d,e.len2);
                if(!_mm_movemask_ps(mask))continue;
                auto diff=v.scale(_mm_sub_ps(one,_mm_div_ps(e.len,Q::select(mask,_mm_sqrt_ps(d),one))));
                a.store(p,e.a,a.q-diff.scale(Q::select(b.free,half,one)),mask);
                b.store(p,e.b,b.q+diff.scale(Q::select(a.free,half,one)),mask);
            }
            for(auto& f:fs){
                Node a(p,f.a),b(p,f.b),c(p,f.c);
                auto amount=_mm_sub_ps(f.area,f.n.dot((b.q-a.q).cross(c.q-a.q)));
                auto mask=_mm_cmpgt_ps(amount,_mm_setzero_ps());
                if(!_mm_movemask_ps(mask))continue;
                auto u=(b.q-c.q).cross(f.n),v=(c.q-a.q).cross(f.n),w=(a.q-b.q).cross(f.n);
                auto d=_mm_add_ps(_mm_add_ps(_mm_and_ps(u.dot(u),a.free),_mm_and_ps(v.dot(v),b.free)),_mm_and_ps(w.dot(w),c.free));
                mask=_mm_and_ps(mask,_mm_cmpgt_ps(d,_mm_set1_ps(1.e-20f)));
                auto delta=_mm_div_ps(amount,Q::select(mask,d,one));
                a.store(p,f.a,a.q+u.scale(delta),mask);
                // Gradients use the original corners, but accumulation is
                // sequential. A repeated corner must see the preceding write.
                Node nextB(p,f.b);
                nextB.store(p,f.b,nextB.q+v.scale(delta),mask);
                Node nextC(p,f.c);
                nextC.store(p,f.c,nextC.q+w.scale(delta),mask);
            }
        }
    }
};
}
#endif
