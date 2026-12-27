#include "ExternalCloth.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>

using C=GakuActors::ExternalCloth;
using P=C::P;
using T=C::Panel::T;

static void compare(){
    std::mt19937 rng(29419);
    auto value=[&]{return (int(rng()%20001)-10000)*.0001f;};
    auto point=[&]{return P{value(),value(),value()};};
    C cloth;
    cloth.grid.resize(C::W*C::W*C::W);
    cloth.stencil.resize(1);
    C::Panel panel;
    panel.count=5;
    panel.normalBuffer=&panel;
    panel.corners.resize(4);
    panel.patches.push_back({{1,2,0}});
    panel.corners[0].vertex=4;
    panel.corners[1].vertex=1;
    panel.corners[2].vertex=3;
    panel.corners[3].vertex=0;
    for(unsigned n=0;n<50000;++n){
        auto& s=cloth.stencil.front();
        s.base=n%2?0:int(cloth.grid.size())-1-C::jump[7];
        P expected{};
        for(int i=0;i<8;++i){
            auto& v=cloth.grid[s.base+C::jump[i]];
            v=point();
            if(n%47==0)v={-0.f,0.f,1.e-37f};
            s.weights[i]=n%23==0?float(i==7):std::abs(value());
            expected=C::add(expected,C::mul(v,s.weights[i]));
        }
        auto actual=cloth.field(0);
        assert(!std::memcmp(&expected,&actual,sizeof(P)));

        // Unshared corners, shuffled indices, an unused output, and a
        // boundary vertex. Disable patchBases only on the scalar reference.
        P rest=n%11?point():P{0,0,1};
        for(auto& q:panel.corners){
            q.rest=q.vertex?rest:P{};
            q.normal=point();
            q.tangent=point();
        }
        if(n%43==0)panel.corners[1].normal={-0.f,0.f,1.e-22f};
        std::array<P,5> vertices{point(),point(),point(),point(),point()};
        if(n%11==0){
            vertices[1]={};
            vertices[3]={1,0,0};
            vertices[4]={0,n%22?1.f:-1.f,0};
        }
        if(n%17==0)vertices[1]=vertices[3];
        assert(panel.cacheRenderFrames());
        auto original=panel;
        original.patchBases.clear();
        std::array<P,5> normals{};
        std::array<T,5> tangents{};
        for(int i=0;i<5;++i){
            normals[i]=point();
            tangents[i]={value(),value(),value(),i%2?1.f:-1.f};
        }
        auto normalRef=normals;
        auto tangentRef=tangents;
        bool restore=n%61==0;
        original.updateFrames(vertices.data(),normalRef.data(),n%3?tangentRef.data():nullptr,restore);
        panel.updateFrames(vertices.data(),normals.data(),n%3?tangents.data():nullptr,restore);
        assert(!std::memcmp(normals.data(),normalRef.data(),sizeof(normals)));
        assert(!std::memcmp(tangents.data(),tangentRef.data(),sizeof(tangents)));
        for(size_t i=0;i<panel.corners.size();++i)
            assert(!std::memcmp(&panel.corners[i].now,&original.corners[i].now,sizeof(P)));
    }
    panel.patches.push_back({{2,0,1}});
    assert(!panel.cacheRenderFrames());
}

int main(){
#if defined(_M_X64) || defined(__SSE2__)
    const auto saved=_mm_getcsr();
    _mm_setcsr(saved&~0x8040u);
    compare();
    _mm_setcsr(saved|0x8040u);
    compare();
    _mm_setcsr(saved);
    std::cout<<"100000 exact field and panel comparisons\n";
#else
    compare();
    std::cout<<"50000 field and panel comparisons\n";
#endif
}
