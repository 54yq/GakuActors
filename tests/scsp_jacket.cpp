#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ScspJacket.hpp"
#include <cassert>
#include <iostream>

using namespace GakuActors;
using J=Scsp::Jacket;
using C=ExternalCloth;
static RigMatrix spin(float radians){
    float c=std::cos(radians),s=std::sin(radians);
    return {c,s,0,0,-s,c,0,0,0,0,1,0,0,0,0,1};
}
int main(){
    RigPlan p;TargetRig target;
    target["Hips"].bind=spin(0);
    p.panels.insert(RigPoint{0,-.12f,0});
    for(int k=0;k<8;++k){
        std::string key=std::to_string(k)+"Jacket";
        target[key+"1_S"].bind=spin(0);
        auto b=spin(.7f);b[12]=.12f;
        target[key+"4_S"].bind=b;
        // The intermediate swing bones need not have any skin weights.
        p.targets.push_back(key+"4_S");p.bones.push_back({b});
    }
    J guard;guard.prepare(p,target);assert(guard.chains.size()==8);
    float torso=0,angle=0;
    bool exception=false;
    auto sample=[&](){
        guard.sample([&](const std::string& name,void*){
            auto m=spin(torso);m[12]=torso*.02f;
            if(name.ends_with("4_S")&&!(exception&&name.starts_with("7")))
                m=C::compose(m,spin(angle));
            return C::compose(m,J::inverse(target.at(name).bind));
        });
    };
    for(int k=0;k<10;++k){sample();assert(!guard.active);}
    for(int k=0;k<10;++k){angle=1.7f+k*.01f;sample();assert(!guard.active);}
    exception=true;
    for(int k=0;k<10;++k){sample();assert(!guard.active);}
    exception=false;
    for(int k=0;k<5;++k){torso+=.37f;sample();assert(guard.active==(k==4));}
    for(auto& c:guard.chains)for(auto& l:c.links){
        auto m=C::compose(l.world,l.bind);
        auto expected=spin(torso);expected[12]=torso*.02f;
        for(int k=0;k<16;++k)assert(std::abs(m[k]-expected[k])<1.e-5f);
    }
    angle=0;sample();assert(!guard.active&&guard.recoveries==1);
    auto q=J::rotation(spin(3.14159265f));assert(std::abs(q[2])>.9999f);
    p.nativeSkirt="Skirt";J native;native.prepare(p,target);assert(native.chains.empty());
    std::cout<<"PASS normal, moving, partial, frozen, released, native skirt\n";
}
