#pragma once
#include "Catalog.hpp"
#include <array>
#include <string>
#include <utility>
#include <vector>
namespace GakuActors {
inline bool ShouldObservePreLive(bool admitted,uint64_t uiSeen,uint64_t now) {
    return !admitted&&uiSeen&&now>=uiSeen&&now-uiSeen<=3000;
}
enum class Action { Scan, ScanScene, Reload, Save, DeletePreset, Spawn, Remove, Move, ResetPosition, Turn, SetYaw, ResetYaw, SetLivePause, SetVisualHandoff, EnableCreation, ScanResources, HideResource, EnableResourceControls, CameraColor, SelectStage, LoadThumbnail, ApplyActorModel, RestoreActorModel, FreeCamera, InspectPreLive, ReadPreLiveCharacters, ReadDesktopCatalog, ArmPreLive, CancelPreLive, PmxAttach, PmxDetach, PmxSeek, Wear, TakeOff };
struct Command { Action action; Preset preset; int instance{}; float position[3]{}; float degrees{}; SceneResource resource{}; bool hidden{}; float color[4]{}; int actorScene{};std::string actorUnique,externalId; std::string pmxPath; int pmxFrame{-1}; double pmxSeconds{-1.0}; bool pmxPaused{false}; bool pmxHasPaused{false}; int wearMask{}; std::string faceCard,hairCard;int headSize{1000}; std::array<std::string,4> accessoryCards{}; };
struct LiveModelObservation {int instance{};std::string name,body,face,hair,status;bool operator==(const LiveModelObservation&)const=default;};
struct PmxAttachmentInfo {int instance{},scene{};std::string path,format,state,error;uint32_t vertexCount{},frameCount{},currentFrame{};double elapsed{};bool paused{};bool operator==(const PmxAttachmentInfo&)const=default;};
struct UiSnapshot {
    Catalog catalog;std::vector<Preset> presets;std::vector<SceneActor> actors;
    bool catalogAutoPending{true};
    std::vector<SceneResource> resources;std::string resourceStatus;
    bool stageAvailable{};int stageChoice{};std::string stageStatus;
    std::string notice,storeNotice,activeSceneName;bool writable{},busy{},playing{},runtime{};
    uint64_t poseResetRevision{};int poseResetActor{};float poseResetPosition[3]{};
    uint64_t poseResetYawRevision{};int poseResetYawActor{};float poseResetYaw{};
    bool livePauseAvailable{},livePaused{},livePauseOwned{};std::string livePauseStatus;
    bool freeCameraActive{},freeCameraHandoffPending{},freeCameraCanEnable{};std::string freeCameraStatus;
    uint64_t preLiveCatalogRevision{};bool preLiveDetected{};int preLiveScene{};std::string preLiveCharacter,preLiveBody,preLiveHead,preLiveStatus,preLiveCatalogStatus,preLiveApplyStatus,preLiveModelStatus;
    std::vector<PreLiveCostume> preLiveCostumes;
    std::vector<LiveModelObservation> liveModels;bool inLive{};
    std::string pmxStatus;std::vector<PmxAttachmentInfo> pmxAttachments;
    bool admitted{},mutationsEnabled{},faulted{},resourceControls{},cameraColorEnabled{},motionConflict{},motionHandoffAvailable{},motionHandoffRequested{},motionHandoffReleased{},resourceEnablePending{};float cameraColor[4]{0,1,0,1};std::string admissionNotice{"仅在拍摄或 Live 场景启用"};
};
// Both operations run under the existing snapshot mutex. Retain only the
// previous allocation, never treat a revision number as evidence that the
// catalog, resource enrichment or pending UI state has stopped changing.
struct SnapshotStorage {
    UiSnapshot spare;
    UiSnapshot copy(const UiSnapshot& shown){
        UiSnapshot next=std::move(spare);
        next=shown;
        return next;
    }
    void publish(UiSnapshot& shown,UiSnapshot&& next){
        spare=std::move(shown);
        shown=std::move(next);
    }
};
inline bool ActorModelChoiceAllowed(const Catalog& catalog,const SceneActor& actor,const Preset& preset) {
    const std::array<std::pair<const char*,std::string>,3> parts{{{"body",preset.bodyAsset},{"face",preset.faceAsset},{"hair",preset.hairAsset}}};
    for(const auto& part:parts) {
        if(!TextValid(part.second))return false;
        bool found=false;
        for(const auto& resource:catalog.resources)if(resource.kind==part.first&&resource.resource==part.second){found=true;break;}
        if(!found&&!(part.first==std::string("body")&&part.second==actor.bodyAsset)&&!(part.first==std::string("face")&&part.second==actor.faceAsset)&&!(part.first==std::string("hair")&&part.second==actor.hairAsset))return false;
    }
    return true;
}
}
