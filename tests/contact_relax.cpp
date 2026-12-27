#include "ExternalContactRelax.hpp"
#include <cassert>
#include <cstdio>
#include <numeric>
#include <random>

using namespace GakuActors;
using C=ExternalCloth;
using V=C::P;
using Points=std::vector<V>;
struct Link {uint32_t a,b;float cap,squared;};
struct Face {uint32_t a,b,c;V n;float area;};

// Independent serial oracle. Compare object representations including
// negative zeros after every projection and each change to the pinned set.
static void serial(Points& x,const std::vector<Link>& edges,const std::vector<Face>& faces,
                   const std::vector<unsigned char>& taken,int passes,bool trial){
    auto movable=[&](unsigned i){return taken[i]==1;};
    auto project=[&](){
        for(const auto& [i,j,cap,squared]:edges){
            auto v=C::sub(x[i],x[j]);float d=C::dot(v,v);
            if(trial?d<squared:d<=squared)continue;
            auto len=std::sqrt(d);
            if(trial&&len<=cap)continue;
            auto diff=C::mul(v,trial?(len-cap)/len:1.f-cap/len);
            if(movable(i))x[i]=C::sub(x[i],C::mul(diff,movable(j)?.5f:1.f));
            if(movable(j))x[j]=C::add(x[j],C::mul(diff,movable(i)?.5f:1.f));
        }
    };
    auto unfold=[&](){
        for(auto& [a,b,c,n,area]:faces){
            if(trial&&area<1.e-12f)continue;
            auto amount=(trial?.15f*area:area)-C::dot(n,C::cross(C::sub(x[b],x[a]),C::sub(x[c],x[a])));
            if(amount<=0)continue;
            V g[]{C::cross(C::sub(x[b],x[c]),n),C::cross(C::sub(x[c],x[a]),n),C::cross(C::sub(x[a],x[b]),n)};
            uint32_t t[]{a,b,c};
            float d=0;for(int i=0;i<3;++i)if(movable(t[i]))d+=C::dot(g[i],g[i]);
            if(trial?d<1.e-19f:d<=1.e-20f)continue;
            for(int i=0;i<3;++i)if(movable(t[i]))x[t[i]]=C::add(x[t[i]],C::mul(g[i],amount/d));
        }
    };
    for(int i=0;i<passes;++i){project();if(!trial)unfold();}
    if(trial){unfold();unfold();}
}

int main(){
#if defined(_M_X64) || defined(__SSE2__)
    std::mt19937 random(8736);
    std::uniform_real_distribution<float> unit(-1,1);
    auto point=[&](){return V{unit(random),unit(random),unit(random)};};
    unsigned checks=0;
    for(int sample=0;sample<320;++sample){
        uint32_t n=8+random()%113;
        auto choose=[&](){return uint32_t(random()%n);};
        std::vector<size_t> patch(n);
        std::iota(patch.begin(),patch.end(),0);
        std::vector<unsigned char> taken(n,1);
        for(auto& v:taken)v=sample%9?static_cast<unsigned char>(random()%3):1;
        std::vector<Link> edges;
        std::vector<Face> faces;
        std::vector<std::pair<V,float>> normals;
        ExternalTorso h;
        std::vector<size_t> ids;
        for(int i=0;i<sample%137+3;++i){
            float cap=.1f+std::abs(unit(random));
            edges.push_back({choose(),choose(),cap,cap*cap});
        }
        for(int i=0;i<sample%211+5;++i){
            auto a=choose(),b=choose(),c=choose();
            auto normal=i%15?C::mul(point(),.01f):V{};
            float area=C::dot(normal,normal);
            ids.push_back(faces.size());
            faces.push_back({a,b,c,normal,area});
            normals.emplace_back(normal,area);
            h.locks.push_back({a,b,c});
        }
        ContactSearch::PackedRelax schedule(n,edges,faces);
        Points expected(n),actual(n);
        for(auto& p:expected)p=point();
        actual=expected;
        for(int passes:{16,10,1}){
            taken[choose()]=2;
            serial(expected,edges,faces,taken,passes,false);
            schedule.apply(actual,patch,[&](size_t i){return taken[i]==1;},passes);
            assert(!std::memcmp(expected.data(),actual.data(),n*sizeof(V)));
            checks+=n;
        }
        std::array<Points,4> lanes;
        std::vector<ContactSearch::Quad> q(n);
        for(size_t j=0;j<lanes.size();++j){
            auto& lane=lanes[j];lane.resize(n);
            for(size_t i=0;i<n;++i){lane[i]=point();q[i].set(j,lane[i]);}
        }
        int passes=sample%2?6:10;
        ContactSearch::relaxTrials(q.data(),edges,normals,ids,h,taken,passes);
        for(size_t j=0;j<lanes.size();++j){
            serial(lanes[j],edges,faces,taken,passes,true);
            for(size_t i=0;i<n;++i){
                V p=q[i].at(j);
                assert(!std::memcmp(&p,&lanes[j][i],sizeof(V)));
                ++checks;
            }
        }
    }
    std::printf("%u exact vertex checks passed, including repinning, independent directions and repeated corners\n",checks);
#endif
}
