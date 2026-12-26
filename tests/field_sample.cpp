#include "ExternalCloth.hpp"
#include <cassert>
#include <cstring>
#include <limits>
using namespace GakuActors;
int main(){
    ExternalCloth cloth;
    using P=ExternalCloth::P;
    cloth.down={0,-1,0};
    cloth.scale=1;
    cloth.posed={{.004f,.005f,.006f},{.021f,.018f,.001f}};
    cloth.seed({1,0,0},{0,0,1});
    auto compare=[&]{
        for(size_t i=0;i<cloth.posed.size();++i){
            P actual;
            float h=cloth.sampleField(i,actual);
            auto expected=cloth.add(cloth.posed[i],cloth.field(i));
            float level=cloth.level(expected);
            assert(!std::memcmp(&actual,&expected,sizeof(P)));
            assert(!std::memcmp(&h,&level,sizeof(float)));
        }
    };
    cloth.beginFieldSweep();
    compare();compare();
    // Both vertices share grid cells. Pushing one changes the other.
    auto before=cloth.field(1);
    cloth.push(0,{.01f,.025f,-.03f});
    assert(before!=cloth.field(1));
    compare();compare();
    // Relaxation writes directly between sweeps.
    for(auto& p:cloth.grid)p={-.001f,.03f,.02f};
    cloth.beginFieldSweep();
    compare();
    // A wrapped stamp must never resurrect a sample from an old pose.
    cloth.sampleStamp=std::numeric_limits<unsigned>::max();
    for(auto& s:cloth.samples)s.stamp=1;
    cloth.posed[0][0]+=.125f;
    cloth.beginFieldSweep();
    compare();
}
