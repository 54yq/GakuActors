#include "ExternalPause.hpp"
#include <cassert>
#include <iostream>

namespace motion=GakuMotion::control::v1;
using GakuActors::ExternalPause;
using motion::Error;
static motion::State state;
static motion::FormationState formation;
static motion::FormationSlot slots[3];
static int fail=-1;
static motion::Api provider(){
    motion::Api api;
    api.getState=[](uint32_t size,motion::State* s){
        assert(size==sizeof(*s));*s=state;return Error::Ok;
    };
    api.getFormation=[](uint32_t size,motion::FormationState* f){
        assert(size==sizeof(*f));*f=formation;return Error::Ok;
    };
    api.getFormationSlot=[](uint64_t rev,uint32_t i,uint32_t size,motion::FormationSlot* a){
        assert(size==sizeof(*a)&&rev==formation.revision&&i<3);
        if(int(i)==fail)return Error::StaleMotion;
        *a=slots[i];return Error::Ok;
    };
    return api;
}
int main(){
    using Gate=GakuActors::ExternalVisibility;
    using Draw=Gate::Draw;
    Gate::Offscreen lease;
    bool enabled=false,failWrite=false;
    unsigned writes=0;
    auto sync=[&](bool sleep){
        lease.sync(sleep,[&]{return enabled;},[&](bool on){
            if(failWrite)throw 1;
            ++writes;enabled=on;
        });
    };
    sync(true);sync(false);
    assert(!enabled&&!lease.changed&&!writes);
    enabled=true;
    sync(true);sync(true);
    assert(!enabled&&lease.changed&&writes==1);
    failWrite=true;
    try{sync(false);assert(false);}catch(int){}
    assert(lease.changed);
    failWrite=false;
    sync(false);sync(false);
    assert(enabled&&!lease.changed&&writes==2);
    Gate gate;
    std::array draws{Draw::Disabled,Draw::Forced,Draw::Disabled};
    auto check=[&](bool diagnostic=false){
        return gate.skip(draws.size(),diagnostic,[&](size_t i){return draws.at(i);});
    };
    assert(!gate.skip(0,false,[](size_t){return Draw::Disabled;}));
    assert(check()&&check()&&gate.skips==2);
    // Reveal just one draw or start an audit: solve on that same call.
    draws.back()=Draw::Unmasked;assert(!check()&&gate.wakes==1);
    draws.back()=Draw::Disabled;assert(check()&&!check(true));
    assert(gate.wakes==2&&!gate.asleep&&check());
    draws[1]=Draw::Unknown;assert(!check()&&!check()&&gate.wakes==3);
    draws.fill(Draw::Forced);assert(!check());
    draws.fill(Draw::Disabled);assert(check());
    draws[0]=Draw::Unmasked;assert(!check()&&gate.wakes==4);
    auto api=provider();
    state.session=1;state.formationActive=state.available=1;state.playback=2;state.time=181.f;
    state.formationRevision=formation.revision=12;state.actorEpoch=formation.actorEpoch=7;
    formation.active=formation.available=1;formation.slotCount=3;
    for(int i=0;i<3;++i){
        auto& a=slots[i];a.occupied=1;a.actorToken=1+i;a.actorInstanceId=-701-i;
        a.reserved=i==1?0:1;a.slotIndex=i;
    }
    const auto sample=[&](){return ExternalPause::read(api);};
    const auto frame=sample();
    assert(frame.find(-701)&&!frame.find(-702)&&frame.find(-703)&&!frame.find(-704));
    assert(ExternalPause::read({}).actors.empty());
    fail=2;assert(sample().actors.empty());fail=-1;
    ++formation.actorEpoch;assert(sample().actors.empty());--formation.actorEpoch;
    ++formation.revision;assert(sample().actors.empty());--formation.revision;
    slots[2].actorInstanceId=-701;assert(sample().actors.empty());slots[2].actorInstanceId=-703;
    slots[0].reserved=0;assert(!sample().find(-701));slots[0].reserved=1;
    for(auto p:{0,1,3}){state.playback=p;assert(sample().actors.empty());}
    state.playback=2;
    for(auto v:{&state.captureSuspended,&state.protectedContext}){*v=1;assert(sample().actors.empty());*v=0;}
    state.available=0;assert(sample().actors.empty());state.available=1;
    ExternalPause::Pose pose;
    std::array<ExternalPause::Pose::Matrix,3> bones{};
    std::array<float,2> grip{};
    auto attempt=[&](){
        auto now=sample();auto key=now.find(-701);
        if(!key){pose.release();return false;}
        return pose.reuse(*key,grip,bones.size(),[&](size_t i){return bones.at(i);});
    };
    assert(!attempt());
    for(int i=0;i<600;++i)assert(attempt());
    assert(pose.captures==1&&pose.reused==600);
    bones[1][12]=1.6e-6f;assert(attempt());
    bones[1][12]=3.1e-6f;assert(!attempt()&&attempt());
    ++state.boneRevision;assert(!attempt()&&attempt());
    ++state.motionGeneration;assert(!attempt()&&attempt());
    ++state.session;assert(!attempt()&&attempt());
    ++slots[0].actorToken;assert(!attempt()&&attempt());
    ++slots[0].reserved;assert(!attempt()&&attempt());
    state.time+=.001f;assert(!attempt()&&attempt());
    grip[1]=90;assert(!attempt()&&attempt());
    state.playback=1;assert(!attempt()&&!pose.held&&!pose.key);
    state.playback=2;assert(!attempt()&&attempt());
    fail=1;assert(!attempt()&&!pose.held);
    std::cout<<"External pause binding, seek, pose edits, grip, lifecycle and fallback passed\n";
}
