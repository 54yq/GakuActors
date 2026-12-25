#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace GakuActors {
// CampusActorRenderPass disables additional lighting for the whole camera
// when any receiver index exceeds 14. This limit is NOT the actor limit.
namespace ActorLighting {
inline constexpr int Slots=15;
struct Receiver {
    int index;
    bool external;
    bool visible;
    int slot{-1};
};

// Preserve native entries and visible low slots. Reclaim a hidden external
// slot only when there is no free slot for a visible import. Do not change
// the input order or the manager's allocation.
inline bool Plan(std::vector<Receiver>& receivers){
    std::array<Receiver*,Slots> table{};
    bool overflow=false;
    for(auto& r:receivers){
        if(r.index<0)return false;
        if(r.index>=Slots){
            if(!r.external)return false;
            overflow=true;
        }else{
            if(table[r.index])return false;
            table[r.index]=&r;
        }
    }
    if(!overflow)return false;
    for(auto& r:receivers)r.slot=r.index<Slots?r.index:-1;
    for(auto& r:receivers){
        if(r.index<Slots||!r.visible)continue;
        for(int pass=0;pass<2&&r.slot<0;++pass)for(int i=0;i<Slots;++i){
            auto& current=table[i];
            if(current){
                if(pass==0||!current->external||current->visible)continue;
                current->slot=-1;
            }
            current=&r;r.slot=i;
            break;
        }
    }
    return true;
}

// Apply the lighting aliases only for the synchronous native calculation.
// Restore before any other actor, animation or scene operations can run.
template<class Set,class Run>
void WithSlots(const std::vector<Receiver>& receivers,Set set,Run run){
    struct Restore {
        const std::vector<Receiver>& rows;
        Set& write;
        std::size_t applied{};
        ~Restore(){
            while(applied){
                const auto& r=rows[--applied];
                if(r.slot>=0&&r.slot!=r.index)write(applied,r.index);
            }
        }
    } restore{receivers,set};
    for(std::size_t i=0;i<receivers.size();++i){
        auto& r=receivers[i];
        if(r.slot>=0&&r.slot!=r.index)set(i,r.slot);
        ++restore.applied;
    }
    run();
}
}
}
