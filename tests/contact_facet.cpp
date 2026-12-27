#include "ExternalTorso.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace GakuActors;
using V=ExternalTorso::P;
using C=ExternalCloth;
static void hierarchy(){
    using H=ExternalTorso;
    const H::Tri lock{0,1,2};
    std::mt19937 random(2747);
    unsigned comparisons=0,packed=0;
    for(unsigned count:{63,64,65,127,128,129,511,512,513,1023,1024,1025,4095,4096,4097,32767,32768,32769}){
        H h;
        // Repeated layers exercise ties and receiver order. The last face
        // occupies its own cell so tail lanes cannot hide out-of-range hits.
        for(unsigned i=0;i<count;++i){
            float x=i+1==count?-2.f:float(i%61),y=float((i/61)%43);
            auto v=h.points.size();
            h.points.insert(h.points.end(),{{x,y,0},{x+.85f,y,0},{x,y+.85f,0}});
            h.shell.push_back({v,v+1,v+2});
        }
        h.build(0,count);h.shellBounds.resize(count);
        auto refit=[&](){for(size_t j=h.tree.size();j-->0;)h.refit(j);};
        refit();
        std::vector<std::vector<V>> queries;
        auto sample=[&](float x,float y){
            queries.push_back({{x,y,-.2f},{x,y,.2f},{x+.2f,y+.3f,.2f}});
        };
        for(int i=0;i<1536;++i){
            auto index=unsigned(random()%count);
            auto v=h.points[3*index];
            float off=i%3?.15f:.93f;
            sample(v[0]+off,v[1]+off);
        }
        sample(-1.9f,float(((count-1)/61)%43)+.1f);
        auto lookup=[&](const auto& p){return h.firstHit(0,lock,H::bounds(p,lock),p);};
        std::vector<size_t> expected;
        for(const auto& p:queries)expected.push_back(lookup(p));
        assert(expected.back()!=SIZE_MAX);
        h.accelerate();
#if defined(_WIN32) && defined(_M_X64)
        bool eligible=decltype(h.wide)::available()&&count>64&&count<=32768;
        assert((h.wide.depth!=0)==eligible);
        packed+=eligible;
#endif
        for(size_t j=0;j<queries.size();++j){
            assert(lookup(queries[j])==expected[j]);
            ++comparisons;
        }
        for(auto& v:h.points)v[2]+=2;
        refit();
#if defined(_WIN32) && defined(_M_X64)
        assert(!h.wide.depth);
#endif
        h.accelerate();
        for(auto& p:queries){
            assert(lookup(p)==SIZE_MAX);
            for(auto& v:p)v[2]+=2;
        }
        for(size_t j=0;j<queries.size();++j){
            assert(lookup(queries[j])==expected[j]);
            ++comparisons;
        }
    }
    std::printf("%u ordered queries, %u packed sizes, refit and tail lanes passed\n",comparisons,packed);
}
int main(){
    hierarchy();
#if defined(_M_X64) || defined(__SSE2__)
    using F=ContactSearch::Facet;
    std::vector<V> a(3),b(3);
    const ExternalTorso::Tri tri{0,1,2};
    unsigned comparisons=0,hits=0;
    auto check=[&](){
        F x(a[0],a[1],a[2]),y(b[0],b[1],b[2]);
        const bool ab=ExternalTorso::pierces(a,tri,b,tri);
        const bool ba=ExternalTorso::pierces(b,tri,a,tri);
        assert(y.piercedBy(x)==ab&&x.piercedBy(y)==ba);
        assert(x.intersects(y)==(ab||ba)&&y.intersects(x)==(ba||ab));
        comparisons+=2;hits+=ab+ba;
        return ab||ba;
    };
    a={{0,0,0},{1,0,0},{0,1,0}};
    b=a;assert(!check());
    b={{0,0,-1},{0,0,1},{0,0,0}};assert(!check());
    b={{.5f,.5f,-1},{.5f,.5f,1},{.5f,.5f,0}};assert(!check());
    for(float size:{1.e-22f,1.e-12f,1.e-6f,.1f,1.f,256.f}){
        b={{.25f,.25f,-size},{.25f,.25f,size},{.25f,.25f,0}};
        check();
        if(size>=1.e-6f)assert(check());
    }
    std::mt19937 random(4181);
    std::uniform_real_distribution<float> f(-1.f,1.f);
    for(unsigned mode:{unsigned(_MM_FLUSH_ZERO_OFF),unsigned(_MM_FLUSH_ZERO_ON)}){
        auto saved=_mm_getcsr();
        _MM_SET_FLUSH_ZERO_MODE(mode);
        for(int j=0;j<250000;++j){
            auto randVec=[&](){return V{f(random),f(random),f(random)};};
            float r=std::ldexp(1.f,int(random()%25)-16);
            auto offset=C::mul(randVec(),j%3?1.f:0.f);
            for(auto p:{&a,&b})for(auto& x:*p)x=C::add(offset,C::mul(randVec(),r));
            switch(j%11){
                case 0:b[0]=a[1];break;
                case 1:a[1]=a[0];break;
                case 2:b[0]=b[2]=a[1];break;
                case 3:b[0]=C::mul(C::add(a[0],a[1]),.5f);break;
                case 4:a[0][1]=a[1][1]=a[2][1]=0.f;b[2][1]=-0.f;break;
                case 5:b=a;b[1][2]=std::nextafter(a[1][2],1.f);break;
                case 6:for(auto& p:b)p[0]=a[0][0];break;
            }
            check();
        }
        _mm_setcsr(saved);
    }
    assert(hits>0&&hits<comparisons);
    std::printf("%u directed triangle tests, %u hits, all scalar and vector results equal\n",comparisons,hits);
#endif
}
