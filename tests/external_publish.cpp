#include "ExternalCloth.hpp"
#include <cassert>
#include <bit>
#include <random>
using namespace GakuActors;

int main(){
    using Panel=ExternalCloth::Panel;
    using P=RigPoint;
    using T=Panel::T;
    std::mt19937 rng(421);
    auto bits=[&](){return std::bit_cast<float>(uint32_t(rng()));};
    for(int mode=0;mode<4;++mode){
        Panel p;p.count=303;
        p.stagedPositions.resize(p.count);
        p.stagedNormals.resize(p.count);p.stagedTangents.resize(p.count);
        if(mode){
            p.normalBuffer=&p;p.patches.resize(1);
            if(mode>=2)p.tangentBuffer=&p;
        }
        std::vector<P> pos(p.count),norm(p.count);
        std::vector<T> tang(p.count);
        for(size_t j=0;j<p.count;++j){
            pos[j]={bits(),-0.f,bits()};norm[j]={bits(),bits(),bits()};
            tang[j]={bits(),bits(),bits(),bits()};
            if(mode!=3&&j>=4&&j<298&&rng()%3==0)continue;
            p.links.emplace_back(j,rng()%10);
            if(mode){
                p.corners.push_back({int(j)});
                if(j%4==0)p.corners.push_back({int(j)});
            }
        }
        std::shuffle(p.links.begin(),p.links.end(),rng);
        assert(p.publish.prepare(p)&&p.publish.ready(p));
        if(mode==3)assert(p.publish.spans.size()==1);
        auto observed=pos,observedNorm=norm;
        auto observedT=tang;
        for(int frame=0;frame<40;++frame){
            bool changed=false;
            for(auto [j,k]:p.links){
                auto& v=p.stagedPositions[j];
                if(frame%3==0)v={bits(),bits(),bits()};
                if(frame==4&&j==0)v[1]=-0.f;
                if(frame==5&&j==0)v[1]=0.f;
                if(std::memcmp(&pos[j],&v,sizeof(P))){
                    std::memcpy(&pos[j],&v,sizeof(P));changed=true;
                }
                p.stagedNormals[j]={bits(),bits(),bits()};
                p.stagedTangents[j]={bits(),bits(),bits(),0.f};
            }
            assert(p.publish.positions(reinterpret_cast<char*>(observed.data()),p.stagedPositions.data())==changed);
            if(mode&&changed){
                p.copyFrames(norm.data(),mode>=2?tang.data():nullptr);
                p.publish.directions(p,observedNorm.data(),mode>=2?observedT.data():nullptr);
            }
            assert(!std::memcmp(pos.data(),observed.data(),p.count*sizeof(P)));
            assert(!std::memcmp(norm.data(),observedNorm.data(),p.count*sizeof(P)));
            assert(!std::memcmp(tang.data(),observedT.data(),p.count*sizeof(T)));
        }
        p.stagedPositions.clear();assert(!p.publish.ready(p));
        p.stagedPositions.resize(p.count);
        if(mode){
            p.corners.clear();assert(!p.publish.ready(p));assert(!p.publish.prepare(p));
        }
        p.links.push_back(p.links.front());assert(!p.publish.prepare(p));
        p.links.back().first=p.count;assert(!p.publish.prepare(p));
        p.links.clear();assert(!p.publish.prepare(p));
    }
}
