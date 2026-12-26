#pragma once
#include <GakuMotionControlV1.h>
#include "ExternalFrame.hpp"
#include <algorithm>
#include <optional>
#include <vector>

namespace GakuActors {
// An unchanged clock alone is not a pause. A slot must still own a loaded
// track in the same formation. Older providers leave the track word zero.
struct ExternalPause {
    using Api=GakuMotion::control::v1::Api;
    struct Key {
        uint64_t session,generation,epoch,formation,bones,actor;
        uint32_t track;
        int instance;
        float time;
        bool operator==(const Key&)const=default;
    };
    std::vector<Key> actors;
    const Key* find(int id)const{
        for(const auto& key:actors)if(key.instance==id)return &key;
        return nullptr;
    }
    static ExternalPause read(const Api& api){
        using namespace GakuMotion::control::v1;
        if(api.apiVersion!=Version||api.structSize!=sizeof(Api)||
           !api.getState||!api.getFormation||!api.getFormationSlot)return {};
        State state;
        if(api.getState(sizeof(state),&state)!=Error::Ok||!state.available||state.protectedContext||
           state.captureSuspended||!state.formationActive||!std::isfinite(state.time)||
           state.playback!=uint32_t(Playback::Paused))return {};
        FormationState formation;
        if(api.getFormation(sizeof(formation),&formation)!=Error::Ok||!formation.active||!formation.available||
           formation.revision!=state.formationRevision||formation.actorEpoch!=state.actorEpoch||
           formation.slotCount<1||formation.slotCount>64)return {};
        ExternalPause out;
        for(int i=0;i<formation.slotCount;++i){
            FormationSlot slot;
            if(api.getFormationSlot(formation.revision,i,sizeof(slot),&slot)!=Error::Ok)return {};
            if(!slot.occupied||!slot.actorToken||!slot.actorInstanceId||!slot.reserved)continue;
            if(out.find(slot.actorInstanceId))return {};
            out.actors.push_back({state.session,state.motionGeneration,state.actorEpoch,formation.revision,
                state.boneRevision,slot.actorToken,slot.reserved,slot.actorInstanceId,state.time});
        }
        return out;
    }
    struct Pose {
        using Matrix=ExternalFrame::Matrix;
        std::optional<Key> key;
        std::vector<Matrix> saved;
        std::array<float,2> grip{};
        uint64_t reused{},captures{};
        bool held{};
        void release(){key.reset();held=false;}
        template<class Sample>
        bool reuse(const Key& next,std::array<float,2> mix,size_t count,Sample sample){
            bool same=key&&*key==next&&mix==grip&&count==saved.size();
            // Compare to the last solved frame, never accumulate sub-threshold drift.
            if(same){
                for(size_t i=0;i<count;++i)if(!ExternalFrame::same(saved[i],sample(i))){same=false;break;}
            }
            if(same){++reused;return held=true;}
            release();
            saved.resize(count);
            for(size_t i=0;i<count;++i)saved[i]=sample(i);
            key=next;grip=mix;++captures;return false;
        }
    };
};
}
