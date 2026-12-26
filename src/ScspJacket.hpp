#pragma once
#include "ExternalCloth.hpp"

namespace GakuActors::Scsp {
// SCSP skirts can use jacket chains when the carrier has no real skirt.
// A stalled swing graph can leave *every* chain locked past a right angle.
// Compare in the chain root's frame, independent of camera and body motion.
struct Jacket {
    using C=ExternalCloth;
    struct Link {
        size_t index;
        std::string name;
        RigMatrix bind,rest,world{};
        void *native{},*proxy{};
        RigMatrix last{};
    };
    struct Chain {
        std::string root;
        std::vector<Link> links;
        RigMatrix bind,skin{};
        void* native{};
        std::array<float,9> previous{};
    };
    std::vector<Chain> chains;
    RigMatrix hipBind{};
    void* hip{};
    int still{};
    bool active{},failed{};
    size_t recoveries{};
    static RigMatrix inverse(const RigMatrix& b){
        RigMatrix m{};
        for(int k=0;k<3;++k){
            RigPoint e{};e[k]=1;
            auto v=C::inverseVector(b,e);
            for(int i=0;i<3;++i)m[4*k+i]=v[i];
        }
        auto v=C::inverseVector(b,C::mul(C::col(b,12),-1));
        for(int i=0;i<3;++i)m[12+i]=v[i];
        m[15]=1;
        return m;
    }
    void prepare(const RigPlan& plan,const TargetRig& target){
        if(!plan.nativeSkirt.empty()||plan.panels.empty()||!target.count("Hips"))return;
        hipBind=target.at("Hips").bind;
        const auto& names=plan.targets;
        for(const auto& n:names)if(n.ends_with("_S")&&n.find("Skirt")!=n.npos)return;
        for(const auto& [key,bone]:target){
            if(!key.ends_with("Jacket1_S"))continue;
            Chain c{};c.root=key;c.bind=bone.bind;
            for(int level=2;level<=int(names.size());++level){
                auto name=key.substr(0,key.size()-3)+std::to_string(level)+"_S";
                auto it=std::find(names.begin(),names.end(),name);
                if(it==names.end())continue; // Only weighted bones enter the plan.
                size_t k=size_t(it-names.begin());
                auto b=plan.bones.at(k).bind;
                auto rest=inverse(b);
                auto m=C::compose(b,rest);
                for(int j=0;j<16;++j)if(!(std::abs(m[j]-(j%5==0))<.0001f)){chains.clear();return;}
                c.links.push_back({k,name,b,rest});
            }
            if(!c.links.empty())chains.push_back(std::move(c));
        }
        if(chains.size()<4)chains.clear();
    }
    template<class Read> void sample(Read read){
        bool folded=!chains.empty(),unchanged=true;
        for(auto& c:chains){
            c.skin=C::compose(read(c.root,c.native),c.bind);
            for(auto& l:c.links)l.world=read(l.name,l.native);
            auto& end=c.links.back();
            auto tip=C::compose(end.world,end.bind);
            float trace=0;
            for(int i=0;i<3;++i)for(int j=0;j<3;++j){
                float v=C::dot(C::unit(C::col(c.skin,4*i)),C::unit(C::col(tip,4*j)));
                float& last=c.previous[3*i+j];
                if(!(std::abs(v-last)<.0001f))unchanged=false;
                last=v;
                if(i==j)trace+=v;
            }
            // trace(R) = 1 + 2 cos(angle). One swinging chain vetoes recovery.
            if(!(trace<1))folded=false;
        }
        still=folded?(unchanged?std::min(still+1,5):1):0;
        bool restore=still==5;
        if(restore&&!active)++recoveries;
        active=restore;
        if(active){
            // Keep the waist driven by its original roots. Follow the pelvis
            // below it so a bent torso cannot pull the hem across the thighs.
            auto carrier=C::compose(read("Hips",hip),hipBind);
            for(auto& c:chains)for(auto& l:c.links)l.world=C::compose(carrier,l.rest);
        }
    }
    static std::array<float,4> rotation(const RigMatrix& m){
        auto x=C::unit(C::col(m,0)),y=C::unit(C::col(m,4)),z=C::unit(C::col(m,8));
        // Use the largest quaternion component, also stable near 180 degrees.
        std::array<float,4> q{1+x[0]-y[1]-z[2],1-x[0]+y[1]-z[2],1-x[0]-y[1]+z[2],1+x[0]+y[1]+z[2]};
        int k=int(std::max_element(q.begin(),q.end())-q.begin());
        if(k==0)q={q[0],x[1]+y[0],x[2]+z[0],y[2]-z[1]};
        if(k==1)q={x[1]+y[0],q[1],y[2]+z[1],z[0]-x[2]};
        if(k==2)q={x[2]+z[0],y[2]+z[1],q[2],x[1]-y[0]};
        if(k==3)q={y[2]-z[1],z[0]-x[2],x[1]-y[0],q[3]};
        float s=0;for(auto v:q)s+=v*v;
        if(!(s>1.e-6f&&std::isfinite(s)))throw std::runtime_error("Invalid jacket rotation");
        s=1/std::sqrt(s);for(auto& v:q)v*=s;
        return q;
    }
};
}
