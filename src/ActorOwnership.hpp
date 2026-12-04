#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace GakuActors {
// DMM 2026-11-08: CampusActorController.InitializeRenderer assigns dedicated
// layer bits to indices 0–9. CampusActorRenderPass.SetupActorLighting can
// suppress additional lighting for the entire visible cast at higher indices.
inline constexpr int NativeActorLayerCount=10;
inline constexpr uint32_t NativeActorLayer(int index) {
    return index>=0&&index<NativeActorLayerCount?0x400000u<<index:0;
}
// DMM 2026-11-08: InitializeRenderer combines the actor-shader bit with
// VLActorGBuffer's rendering and filtering bits for the part.
inline constexpr uint32_t ActorShaderLayer=0x4u;
inline constexpr uint32_t NativeActorRendererMask(uint32_t authored,uint32_t slot,std::string_view part) {
    const uint32_t partLayers=part=="face"?0x2200u:part=="hair"?0x4400u:0x1100u;
    return (authored&~1u)|ActorShaderLayer|partLayers|slot;
}

template<class IsOccupied>
int SelectActorIndex(IsOccupied isOccupied) {
    // Start above the manager's normal cache range (GetFreeActorIndex uses 0–5).
    for(int index=NativeActorLayerCount-1;index>=0;--index)
        if(!isOccupied(index))return index;
    return -1;
}

struct ActorIdentity {
    int instance{},index{},scene{};
    std::string unique;
    bool active{},build{},rendered{};
};
struct ActorLease {
    int manager{};ActorIdentity identity;
    std::string preset;
    std::vector<int> preexisting;
    bool fresh{},ready{};
    float spawnPosition[3]{};
};
inline bool FreshIdentity(const ActorIdentity& actor,int index,int scene,const std::vector<int>& before) {
    // Unity instance IDs and scene handles can be negative; zero is invalid.
    return actor.instance&&actor.scene&&actor.index==index&&actor.scene==scene&&
        std::find(before.begin(),before.end(),actor.instance)==before.end();
}
inline bool LeaseInstanceMatches(const ActorLease& lease,const ActorIdentity& current) {
    const auto& expected=lease.identity;
    return lease.fresh&&lease.manager&&FreshIdentity(expected,expected.index,expected.scene,lease.preexisting)&&
        current.instance==expected.instance&&current.index==expected.index&&current.scene==expected.scene;
}
inline bool LeaseMatches(const ActorLease& lease,const ActorIdentity& current,const std::string* initialUnique=nullptr) {
    return LeaseInstanceMatches(lease,current)&&
        ((!lease.identity.unique.empty()&&current.unique==lease.identity.unique)||
         (initialUnique&&current.unique==*initialUnique));
}
inline bool BaselinePreserved(const std::vector<ActorIdentity>& before,const std::vector<ActorIdentity>& after) {
    for(const auto& a:before) {
        const auto it=std::find_if(after.begin(),after.end(),[&](const auto& b){return a.instance==b.instance;});
        if(it==after.end()||a.index!=it->index||a.scene!=it->scene||a.unique!=it->unique||
            a.active!=it->active||a.build!=it->build||a.rendered!=it->rendered)return false;
    }
    return true;
}
}
