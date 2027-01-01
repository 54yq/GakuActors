#include "GakuActorsVersion.h"
#include "CatalogStartupRead.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <GakuPlugin.h>
#include <GakuActorsCamera.h>
#include <GakuActorsModelScale.h>
#include <GakuAutoToolsRegistry.h>
#include <cstring>
#include <GakuPaths.h>
#include "PresetStore.hpp"
#include "ExternalCarrier.hpp"
#include "NativeApi.hpp"
#include "ActorUi.hpp"
#include "FaceTuningPanel.hpp"
#include "SceneGate.hpp"
#include <GakuStageSceneOwnership.h>
#include "StageLoadHook.hpp"
#include "PreLiveLoadHook.hpp"
#include "DesktopProtocol.hpp"
#include "DesktopListener.hpp"
#include "FreeCamera.hpp"
#include "PmxPreview.hpp"
#include "GakuDiagnostics.hpp"
#include "ResourceOwnership.hpp"
#include <atomic>
#include <mutex>
#include <optional>
#include <memory>
#include <cmath>
#include <filesystem>

#ifdef GKMS_ACTORS_INTEGRATED
extern "C" GakuStatus GakuActors_CameraCoreQuery(uint32_t,uint32_t,GakuPluginDescriptor*);
#endif

#include "MotionAssetPanel.hpp"
#include "MotionActorRelease.hpp"
#include "InspectionQueue.hpp"
namespace GakuActors {
// Optional Loader v1 interfaces, also usable with the older bundled SDK.
struct PoseRenderService {
    using Callback=void(*)(void*,int);
    struct Binding {uint32_t version,size;const char* name;Callback before,after;void* user;};
    uint32_t abiVersion,structSize;
    void* context;
    GakuStatus (*attach)(void*,const Binding*);
    GakuStatus (*detach)(void*);
};
struct PoseRenderStatus {uint32_t abiVersion,structSize;uint32_t (*status)();};
struct State {
    PoseRenderService poseService{};
    PoseRenderStatus poseStatus{};
    InspectionQueue tickInspections,renderInspections;
    bool poseBound{},inPose{};
    ExternalPause::Api motionControl{};
    bool LatePose()const{return poseBound&&poseStatus.status&&poseStatus.status()==1;}
    GakuHostApi host{};GakuLogService log{};GakuRuntimeService runtime{};
    GakuDesktopUiService desktop{};GakuDesktopWindowService window{};GakuHotkeyService hotkeys{};
    GakuHookService hooks{};GakuMainThreadService mainThread{};StageLoadHook stageHook;PreLiveLoadHook preLiveHook;
    GakuPathsV1 paths{};NativeApi native;PresetStore store;ActorUi ui;UiSnapshot snapshot;FreeCamera freeCamera;pmx_preview::PmxPreviewManager pmx;int pmxScene{};
    SnapshotStorage tickStorage;
    FaceTuning::Channel faceTuning;
    FaceTuning::Panel facePanel;
    DesktopListener desktopListener,musicListener;
    std::filesystem::path gripAudit;
    std::chrono::steady_clock::time_point gripPoll{},gripDeadline{};
    uint64_t gripToken{};
    std::string thumbnailId,thumbnailData,thumbnailStatus,thumbnailHeadData,thumbnailHeadStatus;
    std::string legacyThumbnailId,legacyThumbnailData,legacyThumbnailStatus,legacyHeadData,legacyHeadStatus;
    uint64_t legacyThumbnailRevision{};
    std::mutex mutex;std::deque<Command> commands;
    struct MusicRequest {
        uint64_t ticket{};
        std::string song,status,error;
        std::chrono::steady_clock::time_point started;
        bool deleteMp3{};
    };
    std::deque<MusicRequest> musicRequests;
    uint64_t nextMusicTicket{};
    std::optional<bool> panelCameraRequest;
    bool panelCameraProcessing{};
    std::atomic<uint64_t> motionAssetRequest{};
    uint64_t motionAssetStarted{},motionAssetCaptured{};
    Json motionAssetOwner,motionAssetSession;
    std::chrono::steady_clock::time_point nextMotionAssetPoll{},motionAssetReadyAt{};
    Json motionAssetSnapshot;
    std::string motionAssetScene;
    std::atomic<bool> ready{},stopped{};bool sceneRequested{},wasAdmitted{},diagnostics{};
    SceneGate gate;
    GakuStageSceneOwnershipV1 stageOwner{};
    int photoCastScene{};
    uint64_t nextCastRetentionCheck{};
    GakuStageServiceV1 stage{};
    uint64_t nextCastProbe{};
    int livePauseScene{},livePauseOwner{};bool ownsLivePause{};std::chrono::steady_clock::time_point nextLivePauseObserve{};
    CatalogStartupRead catalogStartup;
    bool catalogEnrichmentPending{},liveResourceScanned{};
    int previewScene{};
    int resourceScene{};uint64_t photoPreparationSeen{},nextPhotoObservation{},photoHandoffDeadline{};bool photoHandoff{};int pendingPhotoChoice{};std::string resourceActiveScene;
    std::vector<Preset> modelQueue;size_t modelCursor{},modelFailures{};
    bool dialogOpen{false},preLiveDialogOpen{false},preLiveLogged{false},desktopResourceScan{false};
    std::string desktopLaunchStatus;
    std::atomic<uint64_t> preLiveUiSeenMs{},desktopUiSeenMs{};
    std::chrono::steady_clock::time_point nextScan{};
    std::chrono::steady_clock::time_point nextPreLiveProbe{},lastPreLiveSlowLog{},nextPreLiveModelMonitor{};
    std::string lastPreLiveModelLog;
    struct Playback {uint32_t abiVersion,structSize;uint32_t(*isPlaying)();} playback{};
    struct VisualHandoff {uint32_t abiVersion,structSize;uint32_t(*request)(uint32_t);uint32_t(*isReleased)();} handoff{};
    VisualHandoff cameraHandoff{};
    bool handoffRequested{},resourceEnablePending{};
    std::chrono::steady_clock::time_point resourceEnableDeadline{};
    bool cameraHandoffRequested{},freeCameraPending{};
    bool cameraPerformanceScene{};
    int cameraScene{};
    std::chrono::steady_clock::time_point nextCameraProbe{};
    std::chrono::steady_clock::time_point freeCameraDeadline{};
    struct PoseCheck {SceneActor actor;float position[3]{},rotation[4]{};std::chrono::steady_clock::time_point due;std::string operation;};
    std::vector<PoseCheck> poseChecks;
    std::chrono::steady_clock::time_point lastMoveLog{},lastFreeCameraLog{};
#ifdef GKMS_ACTORS_INTEGRATED
    GakuPluginDescriptor cameraCore{};void* cameraCoreState{};bool cameraCoreActivated{};
#endif
};
static State state;
// Public Material overloads with an integer property id. The Unity x64 ABI
// passes each of Vector4, Matrix4x4 and Color by implicit reference.
static void *uniformTargets[3]{},*uniformOriginals[3]{};
static thread_local bool forwardingUniform=false;
template<int K> static void LiveUniform(void* mat,int key,const float* value,const void* method){
    using Fn=void(*)(void*,int,const float*,const void*);
    reinterpret_cast<Fn>(uniformOriginals[K])(mat,key,value,method);
    if(forwardingUniform||state.stopped||!state.ready||!state.mainThread.isMainThread||
       !state.mainThread.isMainThread(state.mainThread.context))return;
    forwardingUniform=true;
    try{state.native.ForwardLiveUniform(K,mat,key,value);}catch(...){}
    forwardingUniform=false;
}
static void EnsureLiveUniforms(State& s){
    static bool attempted=false;
    if(attempted||!s.native.HasExternalSurfaces()||!s.hooks.acquire||!s.hooks.release)return;
    attempted=true;
    void* detours[]={reinterpret_cast<void*>(LiveUniform<0>),reinterpret_cast<void*>(LiveUniform<1>),
                     reinterpret_cast<void*>(LiveUniform<2>)};
    for(int k=0;k<3;++k){
        auto fn=s.native.LiveSetterAddress(k);
        if(fn&&s.hooks.acquire(s.hooks.context,fn,detours[k],&uniformOriginals[k])==GAKU_OK)
            uniformTargets[k]=fn;
    }
}
template<class T> bool Query(State& s,const char* name,T& value) {
    T candidate{};if(s.host.queryService(s.host.hostContext,name,1,sizeof(candidate),&candidate)!=GAKU_OK||
        candidate.abiVersion!=1||candidate.structSize<sizeof(candidate))return false;
    value=candidate;return true;
}
static void Log(State& s,const std::string& message,GakuLogLevel level=GAKU_LOG_INFO) {
    if(level==GAKU_LOG_INFO&&!s.diagnostics)return;
    if(s.log.write)s.log.write(s.log.context,level,("[GakuActors] "+message).c_str());
}
// Unity x64 passes the NativeArray<VisibleLight> value indirectly. The two
// bool outputs are native references. Validate all five parameters first.
static void* setupTarget{};
static void* setupOriginal{};
static void LightPass(void* self,void* pipeline,void* list,void* lights,bool* enable,bool* cookie,const void* method){
    using Fn=decltype(&LightPass);
    bool called=false;
    auto run=[&](void* selected){
        called=true;
        reinterpret_cast<Fn>(setupOriginal)(self,pipeline,selected,lights,enable,cookie,method);
    };
    if(list&&!state.stopped&&state.ready&&state.mainThread.isMainThread&&
       state.mainThread.isMainThread(state.mainThread.context)){
        try{state.native.RunActorLights(list,run);}catch(...){}
    }
    if(!called)run(list);
}
static void EnsureActorLights(State& s){
    static bool attempted=false;
    if(attempted||!s.native.NeedsLightSlots()||!s.hooks.acquire||!s.hooks.release)return;
    attempted=true;
    auto fn=s.native.ActorLightingAddress();
    if(fn&&s.hooks.acquire(s.hooks.context,fn,reinterpret_cast<void*>(&LightPass),&setupOriginal)==GAKU_OK){
        setupTarget=fn;
        Log(s,"External actor lighting slots active",GAKU_LOG_INFO);
    }else Log(s,"Actor lighting slots unavailable, keeping native pass",GAKU_LOG_WARNING);
}
// Only adjacent placement or yaw updates for the same actor may coalesce. A reset,
// actor change, or any other command remains an ordering barrier.
static void QueueCommand(State& s,Command&& command) {
    if((command.action==Action::Move||command.action==Action::SetYaw)&&!s.commands.empty()&&s.commands.back().action==command.action&&
       s.commands.back().instance==command.instance) s.commands.back()=std::move(command);
    else s.commands.push_back(std::move(command));
}
static GakuStatus PanelCameraState(void* context, GakuActorsFreeCameraStateV1* output) noexcept {
    if(!output)return GAKU_E_INVALID_ARGUMENT;
    auto& s=*static_cast<State*>(context);
    try {
        std::lock_guard<std::mutex> lock(s.mutex);
        if(s.stopped)return GAKU_E_SHUTTING_DOWN;
        const auto& snapshot=s.snapshot;
        *output={};
        output->canEnable=snapshot.freeCameraCanEnable;
        output->enabled=snapshot.freeCameraActive&&!snapshot.freeCameraHandoffPending;
        output->handoffPending=snapshot.freeCameraHandoffPending;
        output->commandQueued=s.panelCameraRequest.has_value()||s.panelCameraProcessing;
        const auto& message=snapshot.freeCameraStatus;
        if(message.size()<sizeof(output->message))
            std::copy(message.begin(),message.end(),output->message);
        return GAKU_OK;
    }catch(...){return GAKU_E_INTERNAL;}
}
static float ReadModelBaseScale(void* context,int controllerId) noexcept {
    if(!context||!controllerId)return 0;
    auto& s=*static_cast<State*>(context);
    try{
        if(s.stopped||!s.ready||!s.mainThread.isMainThread||
           !s.mainThread.isMainThread(s.mainThread.context))return 0;
        return s.native.ExternalModelBaseScale(controllerId);
    }catch(...){return 0;}
}
static GakuStatus PanelCameraSetEnabled(void* context, uint32_t enabled) noexcept {
    if(enabled>1)return GAKU_E_INVALID_ARGUMENT;
    auto& s=*static_cast<State*>(context);
    try {
        std::lock_guard<std::mutex> lock(s.mutex);
        if(s.stopped)return GAKU_E_SHUTTING_DOWN;
        if(enabled&&!s.snapshot.freeCameraCanEnable)return GAKU_E_UNAVAILABLE;
        if(s.panelCameraRequest.has_value()||s.panelCameraProcessing)return GAKU_E_CONFLICT;
        s.panelCameraRequest=enabled!=0;
        return GAKU_OK;
    }catch(...){return GAKU_E_INTERNAL;}
}

static GakuStatus ActorsMcpJson(const Json& value,uint32_t capacity,char* output,uint32_t* required) {
    const auto bytes=value.dump();
    const auto size=static_cast<uint32_t>(bytes.size()+1);
    if(required)*required=size;
    if(!output||capacity<size)return GAKU_E_SIZE;
    std::memcpy(output,bytes.c_str(),size);
    return GAKU_OK;
}

template<int Tool>
static GakuStatus ActorsMcp(void* ctx,const char* input,uint32_t capacity,char* output,uint32_t* required) noexcept {
    try {
        const auto reply=[&](const Json& value){return ActorsMcpJson(value,capacity,output,required);};
        const auto fail=[&](const char* reason){return reply(Json{{"ok",false},{"error",reason}});};
        if(!ctx||!input)return fail("invalid_arguments");
        // Calibrated finger joints can need a distinct matrix for every
        // phalanx. Only isolated pose inspection needs the larger payload.
        const auto bytesIn=std::strlen(input);
        if(bytesIn>(Tool==3?16384:4096))return fail("invalid_arguments");
        const auto args=Json::parse(input,nullptr,false);
        if(!args.is_object())return fail("invalid_arguments");
        if(bytesIn>4096&&(!args.contains("inspect")||!args.contains("bake_pose")))
            return fail("invalid_arguments");
        auto& s=*static_cast<State*>(ctx);
        std::unique_lock<std::mutex> lock(s.mutex);
        if(s.stopped)return fail("shutting_down");
        const auto& snap=s.snapshot;
        if constexpr(Tool==0) {
            if(args.size()>3)return fail("invalid_arguments");
            for(auto it=args.begin();it!=args.end();++it)
                if(it.key()!="character"&&it.key()!="offset"&&it.key()!="limit")return fail("invalid_arguments");
            std::string character;
            if(args.contains("character")){
                if(!args["character"].is_string())return fail("invalid_character");
                character=args["character"].get<std::string>();
                if(!TextValid(character,96))return fail("invalid_character");
            }
            int offset=0,limit=20;
            if((args.contains("offset")&&!desktop_protocol::IntField(args,"offset",offset))||
               (args.contains("limit")&&!desktop_protocol::IntField(args,"limit",limit))||
               offset<0||limit<1||limit>40)return fail("invalid_page");
            Json rows=Json::array();int total=0;
            const auto add=[&](const auto& presets,bool builtin){
                for(const auto& p:presets){
                    if(!character.empty()&&p.character!=character)continue;
                    if(total++<offset||rows.size()>=static_cast<size_t>(limit))continue;
                    auto row=PresetJson(p);row["builtin"]=builtin;rows.push_back(std::move(row));
                }
            };
            add(snap.presets,false);add(snap.catalog.defaults,true);
            return reply(Json{{"ok",true},{"catalog_pending",snap.catalogAutoPending},{"total",total},
                {"next_offset",offset<total&&total-offset>limit?Json(offset+limit):Json(nullptr)},
                {"presets",std::move(rows)}});
        } else if constexpr(Tool==5) {
            int instance=0,scene=0;
            if(args.size()!=3||!desktop_protocol::IntField(args,"instance",instance)||!instance||
               !desktop_protocol::IntField(args,"scene",scene)||!scene||
               !args.contains("external_id")||!args["external_id"].is_string())return fail("invalid_arguments");
            auto id=args["external_id"].get<std::string>();
            if(id.empty()||!TextValid(id,64))return fail("invalid_external_id");
            if(!snap.admitted||!snap.runtime||!snap.mutationsEnabled||snap.playing||snap.faulted||
               snap.busy||s.native.Busy()||!s.commands.empty())return fail("scene_not_ready_for_removal");
            auto actor=std::find_if(snap.actors.begin(),snap.actors.end(),[&](const auto& a){
                return a.instance==instance&&a.scene==scene&&a.identityValid&&a.owned;
            });
            if(actor==snap.actors.end()||!MatchesExternal(s.native.ExternalStatus(),instance,id))
                return fail("external_instance_mismatch");
            Command remove{Action::Remove,{},instance};
            remove.actorScene=scene;remove.actorUnique=actor->uniqueId;remove.externalId=id;
            auto result=reply(Json{{"ok",true},{"state","queued"},{"instance",instance},{"verify_with","actors.scene_status"}});
            if(result==GAKU_OK&&output)QueueCommand(s,std::move(remove));
            return result;
        } else if constexpr(Tool==3) {
            // Registry workers may wait for a phase, Unity itself must never wait.
            // Validate against the snapshot under lock, then pass only owned data.
            auto dispatch=[&](bool live,auto read){
                lock.unlock();
                if(!s.mainThread.isMainThread)return fail("main_thread_unavailable");
                if(s.mainThread.isMainThread(s.mainThread.context)){
                    if(live)return fail("render_wait_on_main_thread");
                    return reply(read());
                }
                auto& queue=live?s.renderInspections:s.tickInspections;
                return reply(queue.request(std::move(read)));
            };
            if(args.contains("inspect")){
                for(auto& [key,value]:args.items()){
                    if(key=="geometry"){if(!value.is_boolean())return fail("invalid_arguments");}
                    else if(key=="bake_pose"){
                        if(!value.is_object()||!args.contains("bake_indices"))return fail("invalid_arguments");
                        if(value.contains("liveFull")&&(value.size()!=1||!value.at("liveFull").is_boolean()||
                           !value.at("liveFull").get<bool>()))return fail("invalid_arguments");
                    }
                    else if(key=="bake_indices"){
                        if(!value.is_array()||value.empty()||value.size()>1024)return fail("invalid_arguments");
                        for(const auto& i:value)if(!i.is_number_integer()||i.get<double>()<0||i.get<double>()>=250000)
                            return fail("invalid_range");
                    }
                    else if((key!="inspect"&&key!="offset"&&key!="limit"&&key!="mesh_id")||!value.is_number_integer()||
                            value.get<double>()<-2147483648.||value.get<double>()>2147483647.)return fail("invalid_arguments");
                }
                int id=args.at("inspect").get<int>(),offset=args.value("offset",0),limit=args.value("limit",4);
                if(!id||offset<0||offset>4096||limit<1||limit>8)return fail("invalid_range");
                if(std::none_of(snap.actors.begin(),snap.actors.end(),[&](const auto& a){return a.instance==id;}))
                    return fail("actor_not_in_scene");
                if(args.contains("bake_indices")||args.contains("mesh_id")){
                    if(!args.contains("bake_indices")||!args.value("mesh_id",0)||!args.contains("offset")||
                       args.value("limit",1)!=1||args.value("geometry",false))return fail("invalid_arguments");
                    const bool live=!args.contains("bake_pose")||args.at("bake_pose").contains("liveFull");
                    return dispatch(live,[&s,id,offset,mesh=args.at("mesh_id").get<int>(),
                                   indices=args.at("bake_indices"),pose=args.value("bake_pose",Json{})]{
                        return Json{{"ok",true},{"inspection",s.native.InspectActorRender(id,offset,1,false,mesh,indices,pose)}};
                    });
                }
                return dispatch(false,[&s,id,offset,limit,geometry=args.value("geometry",false)]{
                    return Json{{"ok",true},{"inspection",s.native.InspectActorRender(id,offset,limit,geometry)}};
                });
            }
            if(!args.empty())return fail("invalid_arguments");
            return dispatch(false,[&s]{return Json{{"ok",true},{"rigs",s.native.ExternalStatus()}};});
        } else if constexpr(Tool==1) {
            if(!args.empty())return fail("invalid_arguments");
            Json actors=Json::array();
            for(const auto& a:snap.actors)
                actors.push_back({{"instance",a.instance},{"scene",a.scene},{"name",a.name},
                    {"preset_id",a.preset},{"imported",a.owned},{"bodyAsset",a.bodyAsset},
                    {"faceAsset",a.faceAsset},{"hairAsset",a.hairAsset}});
            const bool queued=std::any_of(s.commands.begin(),s.commands.end(),[](const auto& c){return c.action==Action::Spawn||c.action==Action::Remove;});
            return reply(Json{{"ok",true},{"admitted",snap.admitted},{"scene",snap.activeSceneName},
                {"busy",snap.busy||queued},{"playing",snap.playing},{"creation_enabled",snap.mutationsEnabled},
                {"notice",snap.notice},{"actors",std::move(actors)}});
        } else {
            if(args.size()!=(Tool==4?4:3)||!args.contains("preset_id")||!args["preset_id"].is_string())return fail("invalid_arguments");
            const auto id=args["preset_id"].get<std::string>();
            int reference=0,scene=0;
            if(!TextValid(id,96)||!desktop_protocol::IntField(args,"reference_actor",reference)||!reference||
                !desktop_protocol::IntField(args,"reference_scene",scene)||!scene)return fail("invalid_arguments");
            if(!snap.admitted||!snap.runtime||!snap.mutationsEnabled||snap.playing||snap.faulted)
                return fail("scene_not_ready_for_import");
            if(snap.busy||s.native.Busy()||s.commands.size()>=128||
                std::any_of(s.commands.begin(),s.commands.end(),[](const auto& c){return c.action==Action::Spawn;}))
                return fail("import_busy");
            const auto actor=std::find_if(snap.actors.begin(),snap.actors.end(),[&](const auto& a){
                return a.instance==reference&&a.scene==scene&&a.identityValid;
            });
            if(actor==snap.actors.end())return fail("stale_reference_actor");
            Command command{Action::Spawn};
            const Json request{{"version",desktop_protocol::kVersion},{"action","spawn"},{"preset_id",id},{"instance",reference}};
            if(!desktop_protocol::Decode(request.dump(),snap,command))return fail("preset_not_found");
            if constexpr(Tool==4){
                if(!args.contains("external_id")||!args["external_id"].is_string())return fail("invalid_external_id");
                Json external=request;external["action"]="spawn_external";external["external_id"]=args["external_id"];
                if(!desktop_protocol::Decode(external.dump(),snap,command))return fail("invalid_external_id");
            }
            command.actorScene=scene;command.actorUnique=actor->uniqueId;
            // Registry may repeat the call with a larger buffer. Do not enqueue on a size probe.
            const Json accepted{{"ok",true},{"state","queued"},{"preset_id",id},{"reference_actor",reference},
                {"reference_scene",scene},{"verify_with","actors.scene_status"}};
            const auto bytes=accepted.dump();
            const auto size=static_cast<uint32_t>(bytes.size()+1);
            if(required)*required=size;
            if(!output||capacity<size)return GAKU_E_SIZE;
            QueueCommand(s,std::move(command));
            std::memcpy(output,bytes.c_str(),size);
            return GAKU_OK;
        }
    }catch(...){return GAKU_E_INTERNAL;}
}

static void RegisterActorsMcp(State& s) {
    GakuAutoToolsRegistryV1 registry{};
    if(!Query(s,GAKU_SERVICE_AUTOTOOLS_REGISTRY,registry)||!registry.registerTool)return;
    const GakuAutoToolsToolDescV1 tools[]={
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.list_presets","List saved and built-in actor presets by exact character ID.",
         R"json({"type":"object","properties":{"character":{"type":"string"},"offset":{"type":"integer","minimum":0},"limit":{"type":"integer","minimum":1,"maximum":40}},"additionalProperties":false})json",
         GAKU_AUTOTOOLS_THREAD_MAIN,0,ActorsMcp<0>,&s},
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.scene_status","Read the current cast and exact loaded costume assets; queued import is not proof of a new actor.",
         R"json({"type":"object","properties":{},"additionalProperties":false})json",
         GAKU_AUTOTOOLS_THREAD_MAIN,0,ActorsMcp<1>,&s},
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.import_preset","Queue one non-destructive GakuActors import in a supported paused scene. Read scene_status and verify a new imported instance with the matching preset and costume.",
         R"json({"type":"object","properties":{"preset_id":{"type":"string","maxLength":96},"reference_actor":{"type":"integer"},"reference_scene":{"type":"integer"}},"required":["preset_id","reference_actor","reference_scene"],"additionalProperties":false})json",
         GAKU_AUTOTOOLS_THREAD_MAIN,0,ActorsMcp<2>,&s},
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.external_status","Read imported skin and face diagnostics.",
         R"json({"type":"object","properties":{"inspect":{"type":"integer"},"offset":{"type":"integer","minimum":0,"maximum":4096},"limit":{"type":"integer","minimum":1,"maximum":8},"geometry":{"type":"boolean"},"mesh_id":{"type":"integer"},"bake_pose":{"type":"object","description":"Optional isolated skin matrices and morphs. Supply only liveFull=true for an actual pre-render PMX bake with local float32 xyz positions."},"bake_indices":{"type":"array","description":"Sample final world-space vertices before render after pose updates, or supply bake_pose for an isolated bake. Requires inspect, renderer offset and matching mesh_id. Single renderer, no geometry flag.","minItems":1,"maxItems":1024,"items":{"type":"integer","minimum":0,"maximum":249999}}},"additionalProperties":false})json",GAKU_AUTOTOOLS_THREAD_ANY,0,ActorsMcp<3>,&s},
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.import_external","Import an indexed FBX using a specific preset and paused reference actor.",
         R"json({"type":"object","properties":{"external_id":{"type":"string","maxLength":64},"preset_id":{"type":"string","maxLength":96},"reference_actor":{"type":"integer"},"reference_scene":{"type":"integer"}},"required":["external_id","preset_id","reference_actor","reference_scene"],"additionalProperties":false})json",
         GAKU_AUTOTOOLS_THREAD_MAIN,0,ActorsMcp<4>,&s},
        {1,sizeof(GakuAutoToolsToolDescV1),"gakuactors","actors.remove_external","After pausing Stage and unbinding the performer, queue removal of one owned external instance. Verify absence with actors.scene_status. Keeps files and presets.",
         R"json({"type":"object","properties":{"instance":{"type":"integer"},"scene":{"type":"integer"},"external_id":{"type":"string","maxLength":64}},"required":["instance","scene","external_id"],"additionalProperties":false})json",
         GAKU_AUTOTOOLS_THREAD_MAIN,0,ActorsMcp<5>,&s},
    };
    for(const auto& tool:tools)
        if(registry.registerTool(registry.context,&tool)!=GAKU_OK)
            Log(s,std::string("Unable to register MCP tool: ")+tool.name,GAKU_LOG_WARNING);
}

static std::string DesktopMessage(State& s,const std::string& request) {
    try {
        if(request.size()>desktop_protocol::kMaxRequestBytes)return {};
        const auto payload=Json::parse(request,nullptr,false);
        if(!payload.is_object()||!payload.contains("version")||payload["version"]!=desktop_protocol::kVersion||
           !payload.contains("action")||!payload["action"].is_string())return {};
        s.desktopUiSeenMs.store(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()),std::memory_order_release);
        UiSnapshot snapshot;Json motionAssets;std::string thumbnailId,thumbnailData,thumbnailStatus,thumbnailHeadData,thumbnailHeadStatus;
        const bool thumbnailRequest=payload["action"]=="thumbnail_status";
        const bool pmxStatusRequest=payload["action"]=="pmx_status";
        const bool faceRequest=payload["action"]=="face_tune";
        bool faceAvailable=false;
        bool accepted=payload["action"]=="snapshot"||thumbnailRequest||pmxStatusRequest;
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            faceAvailable=!s.stopped&&s.snapshot.admitted&&s.snapshot.runtime&&!s.snapshot.faulted;
            if(!accepted&&!faceRequest&&!s.stopped&&s.commands.size()<128) {
                Command command{Action::Reload};
                if(desktop_protocol::Decode(request,s.snapshot,command)){
                    if(command.action==Action::LoadThumbnail){s.thumbnailId=command.preset.id;s.thumbnailData.clear();s.thumbnailStatus="读取中";s.thumbnailHeadData.clear();s.thumbnailHeadStatus="读取中";}
                    QueueCommand(s,std::move(command));accepted=true;
                }
            }
            snapshot=s.snapshot;
            if(snapshot.inLive&&snapshot.activeSceneName==s.motionAssetScene&&s.motionAssetCaptured==s.motionAssetRequest.load())motionAssets=s.motionAssetSnapshot;
            if(thumbnailRequest){thumbnailId=s.thumbnailId;thumbnailData=s.thumbnailData;thumbnailStatus=s.thumbnailStatus;thumbnailHeadData=s.thumbnailHeadData;thumbnailHeadStatus=s.thumbnailHeadStatus;}
        }
        Json result{{"version",desktop_protocol::kVersion},{"accepted",accepted},{"snapshot",desktop_protocol::Snapshot(snapshot)}};
        if(faceAvailable&&(faceRequest||!snapshot.actors.empty())){
            const bool applied=FaceTuning::desktop(s.faceTuning,payload,result["snapshot"]);
            if(faceRequest)result["accepted"]=applied;
        }
        if(motionAssets.is_object())result["snapshot"]["motion_assets"]=std::move(motionAssets);
        if(thumbnailRequest)result["thumbnail"]={{"id",thumbnailId},{"status",thumbnailStatus},{"data",thumbnailData},{"head_status",thumbnailHeadStatus},{"head_data",thumbnailHeadData}};
        if(pmxStatusRequest)result["pmx"]={{"status",snapshot.pmxStatus},{"attachments",result["snapshot"]["pmx_attachments"]}};
        return result.dump();
    } catch(...) {return {};}
}
static bool IsMusicResource(const std::string& name) {
    if(name.empty()||name.size()>160)return false;
    const bool characters=std::all_of(name.begin(),name.end(),[](unsigned char c){
        return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.';
    });
    if(!characters||name.find("..")!=std::string::npos)return false;
    if(name.starts_with("sud_music_live_"))return name.find('.')==std::string::npos;
    return (name.starts_with("sud_music")||name.starts_with("sud_bgm_"))&&(name.ends_with(".awb")||name.ends_with(".mp3"))&&
           name.find('.')==name.size()-4;
}
static std::string DesktopMusicMessage(State& s,const std::string& input) {
    try {
        const auto request=Json::parse(input,nullptr,false);
        if(!request.is_object()||request.value("version",0)!=1)return {};
        const auto action=request.value("action",std::string{});
        auto failure=[](const char* error){return Json{{"version",1},{"error",error}}.dump();};
        auto reply=[](const State::MusicRequest& value){
            return Json{{"version",1},{"ticket",value.ticket},{"status",value.status},{"error",value.error}}.dump();
        };
        std::lock_guard<std::mutex> lock(s.mutex);
        if(s.stopped)return failure("游戏插件正在退出");
        if(action=="status"){
            if(!request.contains("ticket")||!request["ticket"].is_number_unsigned())return failure("音乐下载请求编号无效");
            const auto ticket=request["ticket"].get<uint64_t>();
            for(const auto& job:s.musicRequests)if(job.ticket==ticket)return reply(job);
            return failure("原生音频下载请求已过期");
        }
        const bool deleteMp3=action=="delete-mp3";
        if(action!="download"&&!deleteMp3)return failure("未知音乐缓存操作");
        const auto song=request.value("song",std::string{});
        if(!IsMusicResource(song)||(deleteMp3&&!song.ends_with(".mp3")))return failure("音频资源名无效");
        if(!s.musicRequests.empty()){
            const auto& previous=s.musicRequests.back();
            if(previous.status=="queued"||previous.status=="running"){
                if(previous.song==song&&previous.deleteMp3==deleteMp3)return reply(previous);
                return failure("游戏正在处理另一项音频缓存操作，请稍后重试");
            }
        }
        if(s.musicRequests.size()>=16)s.musicRequests.pop_front();
        s.musicRequests.push_back({++s.nextMusicTicket,song,"queued",{},std::chrono::steady_clock::now(),deleteMp3});
        return reply(s.musicRequests.back());
    }catch(...){return {};}
}

static void TickMusicDownload(State& s) {
    State::MusicRequest job;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if(s.musicRequests.empty())return;
        const auto& current=s.musicRequests.back();
        if(current.status!="queued"&&current.status!="running")return;
        job=current;
    }
    const auto age=std::chrono::steady_clock::now()-job.started;
    try {
        if(job.status=="queued"){
            if(!s.ready.load(std::memory_order_acquire)||!s.native.MusicDownloadReady()){
                if(age<std::chrono::seconds(24))return;
                throw std::runtime_error("游戏 Octo 尚未就绪，请先进入游戏主页");
            }
            if(job.deleteMp3){
                s.native.DeleteMusicMp3(job.song);
                job.status="complete";
            }else{
                job.status=s.native.BeginMusicDownload(job.song)?"complete":"running";
            }
        }else if(s.native.PollMusicDownload()){
            job.status="complete";
        }else if(age>std::chrono::seconds(150)){
            throw std::runtime_error("等待游戏 Octo 下载超时");
        }else return;
    }catch(const std::exception& error){
        s.native.StopMusicDownload();job.status="failed";job.error=error.what();
        Log(s,"Octo music cache operation failed: "+job.song+" "+job.error,GAKU_LOG_WARNING);
    }
    std::lock_guard<std::mutex> lock(s.mutex);
    if(!s.musicRequests.empty()&&s.musicRequests.back().ticket==job.ticket)
        s.musicRequests.back()=std::move(job);
}
static std::string DesktopSessionMessage(State& s,bool& resourceSession,const std::string& input) {
    auto result=DesktopMessage(s,input);
    const auto request=Json::parse(input,nullptr,false),reply=Json::parse(result,nullptr,false);
    if(request.is_object()&&reply.is_object()&&reply.value("accepted",false)) {
        const auto action=request.value("action",std::string{});
        if((action=="enable_resources"&&request.value("enabled",false))||action=="hide_resource"||action=="camera_color")resourceSession=true;
    }
    return result;
}
static void DesktopSessionDisconnected(State& s,bool& resourceSession) {
    if(!resourceSession)return;
    resourceSession=false;
    std::lock_guard<std::mutex> lock(s.mutex);
    if(!s.stopped)QueueCommand(s,Command{Action::EnableResourceControls,{},0});
}
static std::filesystem::path ConfigRoot(State& s) {
    if(s.paths.getRoot&&s.paths.ensureRoot) {
        uint32_t count{};const auto result=s.paths.getRoot(s.paths.context,GAKU_PATH_CONFIGS,nullptr,0,&count);
        if(result!=GAKU_E_SIZE||!count||count>32768)return {};
        std::wstring path(count,L'\0');
        if(s.paths.getRoot(s.paths.context,GAKU_PATH_CONFIGS,path.data(),count,&count)!=GAKU_OK)return {};
        path.resize(count-1);return path;
    }
    return s.runtime.localRoot?std::filesystem::path(s.runtime.localRoot)/L"Configs"/L"gakuactors":std::filesystem::path{};
}
static void Show(void*) {
    if(!state.stopped&&state.window.requestShow)state.window.requestShow(state.window.context);
}
static GakuStatus ActivateImpl(const GakuHostApi* host,void** output) {
    if(!host||!output||host->abiVersion!=1||host->structSize<sizeof(*host)||!host->queryService)return GAKU_E_INVALID_ARGUMENT;
    auto& s=state;s.host=*host;
    if(!Query(s,GAKU_SERVICE_LOG,s.log)||!Query(s,GAKU_SERVICE_RUNTIME,s.runtime)||!s.runtime.getGameAssembly)return GAKU_E_UNAVAILABLE;
    s.diagnostics=GakuDiagnostics::Enabled(s.runtime.gameRoot);
    Query(s,GAKU_SERVICE_DESKTOP_UI,s.desktop);Query(s,GAKU_SERVICE_DESKTOP_WINDOW,s.window);
    Query(s,GAKU_SERVICE_HOTKEYS,s.hotkeys);Query(s,GAKU_SERVICE_PATHS,s.paths);
    Query(s,GAKU_SERVICE_HOOKS,s.hooks);Query(s,GAKU_SERVICE_MAIN_THREAD,s.mainThread);
#ifdef GKMS_ACTORS_INTEGRATED
    VertexStream::hooks=s.hooks;
#endif
    s.stageHook.Configure(&s.native,&s.gate,s.hooks,s.mainThread);
    s.preLiveHook.Configure(&s.native,s.hooks,s.mainThread);
    s.freeCamera.Configure(&s.native,s.hooks,s.mainThread);
    s.pmx.Configure(
        [&s]{return s.mainThread.isMainThread&&s.mainThread.isMainThread(s.mainThread.context)!=0;},
        [&s](const std::string& msg,bool warning){Log(s,msg,warning?GAKU_LOG_WARNING:GAKU_LOG_INFO);});
    s.freeCamera.PrewarmAuthority(s.host);
    s.native.trace=s.diagnostics?+[](const char* text){Log(state,text);}:nullptr;
    s.native.beforeDestroy=[](int scene,int instance,bool manual) {
        auto& s=state;
        const bool motion=MotionResourceDetected(s.playback.isPlaying!=nullptr,s.handoff.request!=nullptr,s.handoff.isReleased!=nullptr);
        const auto result=ReleaseMotionActor(s.host,motion,scene,instance);
        if(result!=GAKU_OK){
            s.native.notice="Motion 未能释放人物绑定，已保留人物。请停止播放并检查配套版本";
            Log(s,"Actor release refused, instance="+std::to_string(instance)+" status="+std::to_string(result),GAKU_LOG_WARNING);
            return false;
        }
        if(manual){
            s.pmx.Detach(instance,scene);
            if(!s.native.RestoreResources()){s.native.notice="资源状态未能恢复，已取消移除人物";return false;}
        }
        return true;
    };
    if(s.runtime.gameRoot)s.native.externalBundle=std::filesystem::path(s.runtime.gameRoot)/L"GakuActors"/L"External"/L"actor.bundle";
    if(s.runtime.gameRoot){
        auto folder=s.native.externalBundle.parent_path()/"Audit"/"GripProbe";
        std::error_code ec;
        if(std::filesystem::is_regular_file(folder/"enable",ec)){
            s.gripAudit=folder;
            // Do not replay the last session's camera command.
            std::ifstream input(folder/"request.json");
            if(input){
                auto j=Json::parse(input,nullptr,false);
                if(j.is_object()&&j["token"].is_number_unsigned())s.gripToken=j["token"].get<uint64_t>();
            }
        }
    }
    const auto root=ConfigRoot(s);if(!root.empty())s.store.SetFile(root/L"actor_presets.json");
    s.store.Load();s.snapshot.writable=s.store.Writable();s.snapshot.presets=s.store.presets;s.snapshot.storeNotice=s.store.notice;
    if(s.hotkeys.registerHotkey) {
        const GakuHotkeyBinding key{1,sizeof(key),"show-actors","场景人物管理",'J',GAKU_HOTKEY_MOD_CTRL,Show,nullptr};
        s.hotkeys.registerHotkey(s.hotkeys.context,&key);
    }
#ifdef GKMS_ACTORS_INTEGRATED
    if(GakuActors_CameraCoreQuery(GAKU_ABI_VERSION,sizeof(s.cameraCore),&s.cameraCore)==GAKU_OK&&s.cameraCore.activate){
        try{s.cameraCoreActivated=s.cameraCore.activate(host,&s.cameraCoreState)==GAKU_OK;}catch(...){s.cameraCoreActivated=false;}
    }
    Log(s,s.cameraCoreActivated?"Integrated camera core activated":"Integrated camera core unavailable; other resource controls remain available",s.cameraCoreActivated?GAKU_LOG_INFO:GAKU_LOG_WARNING);
#endif
    // The listener is single-client. Record resource mutations on its thread;
    // enqueue cleanup on disconnect so Unity and handoff calls stay on the game thread.
    auto desktopResources=std::make_shared<bool>(false);
    if(!s.desktopListener.Start([&s,desktopResources](const std::string& input){return DesktopSessionMessage(s,*desktopResources,input);},
        [&s,desktopResources]{DesktopSessionDisconnected(s,*desktopResources);}))Log(s,"独立窗口连接服务不可用",GAKU_LOG_WARNING);
    if(!s.musicListener.Start([&s](const std::string& input){return DesktopMusicMessage(s,input);},{},L"GakuActors-Music-v1-"))
        Log(s,"乐库原生下载连接服务不可用",GAKU_LOG_WARNING);
    if(host->registerService){
#ifdef GKMS_ACTORS_INTEGRATED
        if(VertexStream::enabled()){
            const GakuIndexedDrawV1 draws{1,sizeof(draws),VertexStream::attach,VertexStream::detach};
            auto rc=host->registerService(host->hostContext,GAKU_SERVICE_INDEXED_DRAW,sizeof(draws),&draws);
            Log(s,rc==GAKU_OK?"Indexed draw service ready":"Indexed draw service unavailable",
                rc==GAKU_OK?GAKU_LOG_INFO:GAKU_LOG_WARNING);
        }
#endif
        const GakuActorsModelScaleV1 scale{1,sizeof(scale),&s,ReadModelBaseScale};
        if(host->registerService(host->hostContext,GAKU_SERVICE_ACTORS_MODEL_SCALE,sizeof(scale),&scale)!=GAKU_OK)
            Log(s,"无法注册外部人物大小查询",GAKU_LOG_WARNING);
        const GakuActorsFreeCameraV1 camera{1,sizeof(camera),&s,PanelCameraState,PanelCameraSetEnabled};
        if(host->registerService(host->hostContext,GAKU_SERVICE_ACTORS_FREE_CAMERA,sizeof(camera),&camera)!=GAKU_OK)
            Log(s,"无法注册 Stage 自由视角入口",GAKU_LOG_WARNING);
    }
    *output=&s;Log(s,"独立人物插件已激活；不依赖 GakuMotion，不接管角色帧更新");return GAKU_OK;
}
static void BoundaryError(const char* message) noexcept;
static void BeforeActorRender(void* context,int outer) noexcept {
    auto& s=*static_cast<State*>(context);
    if(!outer||s.stopped||!s.ready.load(std::memory_order_acquire)||s.inPose||!s.LatePose()||
       (!s.native.HasExternalSurfaces()&&!s.renderInspections.pending()))return;
    s.inPose=true;
    try{
        if(s.native.HasExternalSurfaces())s.native.TickExternalFaces(s.motionControl,true,true);
        s.renderInspections.runOne();
    }
    catch(...){BoundaryError("[GakuActors] external render pose failed");}
    s.native.EndFrame();
    s.inPose=false;
}
static void RuntimeReadyImpl(void* context) {
    auto& s=*static_cast<State*>(context);if(s.stopped)return;
#ifdef GKMS_ACTORS_INTEGRATED
    if(s.cameraCoreActivated&&s.cameraCore.onRuntimeReady){
        try{s.cameraCore.onRuntimeReady(s.cameraCoreState);}catch(...){Log(s,"Integrated camera startup failed",GAKU_LOG_ERROR);}
    }
#endif
    // Stage is activated after Actors. Resolve the optional services only
    // after Loader has registered all plugins, outside actor callbacks.
    if(s.host.queryService && Query(s,kGakuStageSceneOwnershipService,s.stageOwner)){
        GakuStageServiceV1 api{};
        if(s.host.queryService(s.host.hostContext,"gakustage.service/v1",1,sizeof(api),&api)==GAKU_OK &&
           api.apiVersion==kGakuStageApiVersion)s.stage=api;
    }
    const bool ready=s.native.Resolve(s.runtime.getGameAssembly());s.ready.store(ready,std::memory_order_release);
    if(ready&&s.host.queryService&&!s.poseBound&&
        Query(s,"gakuloader.render-frame",s.poseService)&&Query(s,"gakuloader.render-frame-status",s.poseStatus)&&
        s.poseService.attach&&s.poseService.detach&&s.poseStatus.status){
        const PoseRenderService::Binding binding{1,sizeof(PoseRenderService::Binding),"SCSP pose",BeforeActorRender,nullptr,&s};
        s.poseBound=s.poseService.attach(s.poseService.context,&binding)==GAKU_OK;
    }
    Log(s,s.poseBound?"SCSP pre-render observer attached":"SCSP pose using tick fallback");
    RegisterActorsMcp(s);
    Log(s,ready?"IL2CPP exports resolved; catalog available on desktop connection":"IL2CPP exports unavailable",ready?GAKU_LOG_INFO:GAKU_LOG_WARNING);
}
static uint64_t MonotonicMs(){return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
static void ActorTickImpl(void* context,void* actor,float) {
    auto& s=*static_cast<State*>(context);if(s.stopped||!s.ready.load(std::memory_order_acquire)||!actor)return;
    // Read only this actual callback actor's Unity owner/active scene. Never
    // enumerate models, request Master data or create game objects here.
    const auto scene=s.native.ObserveActorScene(actor);
    s.gate.Observe(scene.owner,scene.handle,scene.active,MonotonicMs());
}
static void RefreshStageCast(State& s,uint64_t now) {
    GakuStageStatusSnapshot status{};
    if(!s.stageOwner.ownsPhotographyBackground || !s.stage.GetStatus ||
        !s.stageOwner.ownsPhotographyBackground() || !s.stage.GetStatus(&status)) {
        s.gate.LeaveStage();
        return;
    }
    const auto active=s.native.ActiveSceneName();
    if(!SceneGate::StageMatches(status,active)){
        s.gate.LeaveStage();
        return;
    }
    if(s.gate.InStage() && s.gate.MatchesActive(active) && s.gate.Fresh(now))return;
    // A paused director may stop actor callbacks. Revalidate the owner from
    // real active controllers, never by enumerating the venue's VirtualActors.
    if(now<s.nextCastProbe)return;
    s.nextCastProbe=now+250;
    const int previous=s.gate.Scene();
    const bool entered=!s.gate.InStage() || !s.gate.MatchesActive(active);
    const int owner=s.native.PhotographyCastOwner();
    s.gate.ObserveStage(owner,active,now);
    if(owner && (entered || previous!=owner)){
        s.sceneRequested=true;s.nextScan={};
        if(s.log.write){
            const auto message="[GakuActors] Stage cast owner="+std::to_string(owner)+" active="+active;
            s.log.write(s.log.context,GAKU_LOG_INFO,message.c_str());
        }
    }
}
static void TickImpl(void* context,float) {
    auto& s=*static_cast<State*>(context);if(s.stopped)return;
    s.tickInspections.runOne();
    TickMusicDownload(s);
    std::deque<Command> commands;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if(s.panelCameraRequest.has_value()){
            QueueCommand(s,Command{Action::FreeCamera,{},*s.panelCameraRequest?1:0});
            s.panelCameraRequest.reset();
            s.panelCameraProcessing=true;
        }
        commands.swap(s.commands);
    }
    UiSnapshot next;
    {std::lock_guard<std::mutex> lock(s.mutex);next=s.tickStorage.copy(s.snapshot);}
    if(!s.ready.load(std::memory_order_acquire)) {
        // Storage is independent of IL2CPP. Never defer scene commands to a later scene.
        for(const auto& command:commands) {
            switch(command.action) {
            case Action::Reload:s.store.Load();break;
            case Action::Save:s.store.Save(command.preset);break;
            case Action::DeletePreset:s.store.Remove(command.preset.id);break;
            case Action::PmxAttach:case Action::PmxDetach:case Action::PmxSeek:
                next.notice="游戏尚未就绪，场景操作未执行";next.pmxStatus=next.notice;break;
            default:next.notice="游戏尚未就绪，场景操作未执行";break;
            }
        }
        next.runtime=false;next.admitted=false;next.freeCameraCanEnable=false;next.activeSceneName.clear();next.presets=s.store.presets;
        next.storeNotice=s.store.notice;next.writable=s.store.Writable();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.panelCameraProcessing=false;s.tickStorage.publish(s.snapshot,std::move(next));return;
    }
    next.runtime=true;
    const auto now=std::chrono::steady_clock::now();
    auto publish=[&]{
        next.busy=s.native.Busy();next.mutationsEnabled=s.native.MutationsEnabled();next.faulted=s.native.Faulted();next.notice=s.native.notice;
        next.catalogAutoPending=s.catalogStartup.Pending();
        next.freeCameraHandoffPending=s.freeCameraPending;
        const bool providerActive=s.freeCamera.ProviderActive(s.host);
        next.freeCameraActive=providerActive||s.freeCameraPending;
        next.freeCameraStatus=s.freeCamera.Active()&&!s.freeCamera.FrameReady()?"正在等待快捷键屏蔽就绪":
            providerActive&&!s.freeCamera.Active()&&!s.freeCameraPending?"自由视角已由相机组件开启":s.freeCamera.status;
        next.presets=s.store.presets;next.storeNotice=s.store.notice;next.writable=s.store.Writable();
        next.pmxAttachments.clear();
        for(const auto& item:s.pmx.Snapshots()) {
            next.pmxAttachments.push_back({item.instance,item.scene,item.path,item.format,item.state,item.error,item.vertexCount,item.frameCount,item.currentFrame,item.elapsed,item.paused});
        }
        std::lock_guard<std::mutex> lock(s.mutex);
        s.panelCameraProcessing=false;s.tickStorage.publish(s.snapshot,std::move(next));
    };
    try {
        // Ordinary startup still performs no scene enumeration. Stage can
        // request a cast probe only while it owns a native photo venue.
        const auto gateNow=MonotonicMs();
        RefreshStageCast(s,gateNow);
        next.admitted=s.gate.Fresh(gateNow);
        // A paused Live can stop the actor callback used to refresh the gate.
        // Keep it admitted only while our own pause still belongs to the same
        // active scene and a freshly re-discovered presenter confirms it.
        if(!next.admitted&&s.ownsLivePause&&s.gate.Mode()==PerformanceMode::Live&&s.livePauseScene==s.gate.Scene()) {
            try {
                const auto active=s.native.ActiveSceneName();
                if(s.gate.MatchesActive(active)) {
                    s.native.SetAdmittedScene(s.livePauseScene);
                    NativeApi::LivePlaybackObservation observed;
                    next.admitted=s.native.ObserveLivePlayback(observed)&&observed.presenter==s.livePauseOwner&&observed.paused;
                }
            }catch(const std::exception&){}
        }
        const std::string activeScene=next.admitted?s.native.ActiveSceneName():std::string{};
        if(next.admitted&&!s.gate.MatchesActive(activeScene)){s.gate.Reset();next.admitted=false;}
        if(next.admitted||!s.previewScene)next.activeSceneName=next.admitted?activeScene:std::string{};
        next.inLive=next.admitted&&s.gate.Mode()==PerformanceMode::Live;
        if(!next.inLive){next.liveModels.clear();next.preLiveModelStatus.clear();}
        // Explicit local audit session. Never acquire another owner's lease
        // by writing camera properties directly. Release on timeout or exit.
        if(!s.gripAudit.empty()&&now>=s.gripPoll){
            s.gripPoll=now+std::chrono::milliseconds(90);
            auto& cam=s.freeCamera;
            auto release=[&]{
                if(cam.auditView)commands.push_back(Command{Action::FreeCamera,{},0});
                cam.auditView=false;
            };
            std::error_code gripError;
            if(!std::filesystem::is_regular_file(s.gripAudit/"enable",gripError)){
                release();
                s.gripAudit.clear();
            }
            if(cam.auditView&&(!next.admitted||now>s.gripDeadline))release();
            try{
                std::ifstream input;
                if(!s.gripAudit.empty())input.open(s.gripAudit/"request.json");
                if(input.is_open()){
                    auto j=Json::parse(input);
                    auto token=j.at("token").get<uint64_t>();
                    if(token&&token!=s.gripToken){
                        s.gripToken=token;
                        Json reply={{"token",token},{"active",cam.Active()}};
                        auto op=j.at("op").get<std::string>();
                        if(op=="off")release();
                        if(op=="inspect"&&next.admitted)reply["data"]=s.native.GripObjects();
                        if(op=="memory"&&next.admitted)reply["data"]=s.native.MemorySample();
                        if(op=="pose"&&next.admitted&&cam.HasAuthority(s.host)&&
                           (cam.auditView||(!cam.Active()&&!s.freeCameraPending))){
                            auto pose=j.at("pose").get<std::array<float,8>>();
                            float norm=0;
                            for(int i=3;i<7;++i)norm+=pose[i]*pose[i];
                            if(std::abs(norm-1)<.001f&&pose[7]>=5&&pose[7]<=90&&
                               std::all_of(pose.begin(),pose.end(),[](float v){return std::isfinite(v)&&std::abs(v)<1000;})){
                                cam.auditPose=pose;cam.auditView=true;
                                s.gripDeadline=now+std::chrono::seconds(45);
                                if(!cam.Active()&&!s.freeCameraPending)commands.push_back(Command{Action::FreeCamera,{},1});
                            }
                        }
                        reply["requested"]=cam.auditView;
                        reply["message"]=cam.status;
                        std::ofstream(s.gripAudit/"response.json")<<reply.dump();
                    }
                }
            }catch(const std::exception& e){Log(s,std::string("Grip audit: ")+e.what(),GAKU_LOG_WARNING);}
        }
        const bool cameraRequested=std::any_of(commands.begin(),commands.end(),[](const Command& command){
            return command.action==Action::FreeCamera;
        });
        const bool cameraOwned=s.freeCamera.Active()||s.freeCameraPending;
        if(cameraRequested||cameraOwned||now>=s.nextCameraProbe){
            s.nextCameraProbe=now+std::chrono::milliseconds(250);
            int cameraScene=0;
            try {cameraScene=s.native.ActiveSceneHandle();}catch(const std::exception&){}
            next.freeCameraCanEnable=cameraScene!=0&&s.freeCamera.Available(s.host);
            if(cameraOwned&&(cameraScene!=s.cameraScene||next.admitted!=s.cameraPerformanceScene)){
                s.freeCameraPending=false;
                s.freeCamera.Disable();
                s.freeCamera.status="场景发生变化，自由视角已关闭";
            }
            s.cameraScene=cameraScene;
            s.cameraPerformanceScene=next.admitted;
        }
        s.freeCamera.Scene(next.freeCameraCanEnable);
        if(s.freeCameraPending){
            if(s.freeCamera.IsAuthorityPending()){
                const int poll=s.freeCamera.PollAuthorityEnable();
                if(poll>0){
                    s.freeCameraPending=false;
                    Log(s,std::string("Free camera authority handoff completed (lease=")+std::to_string(s.freeCamera.LeaseId())+", epoch="+std::to_string(s.freeCamera.LeaseEpoch())+"): "+s.freeCamera.status);
                }else if(poll<0){
                    s.freeCameraPending=false;s.freeCamera.Disable();
                    Log(s,std::string("Free camera authority handoff failed: ")+s.freeCamera.status,GAKU_LOG_WARNING);
                }else if(now>=s.freeCameraDeadline){
                    s.freeCameraPending=false;s.freeCamera.Disable();
                    s.freeCamera.status="等待 Camera Authority 释放相机超时，自由视角未启用";
                    Log(s,s.freeCamera.status,GAKU_LOG_WARNING);
                }
            }else if(s.cameraHandoffRequested){
                if(s.cameraHandoff.isReleased&&s.cameraHandoff.isReleased()){
                    s.freeCameraPending=false;
                    if(!s.freeCamera.Enable(s.host)){if(s.cameraHandoff.request)s.cameraHandoff.request(0);s.cameraHandoffRequested=false;}
                    Log(s,std::string("Free camera handoff completed: ")+s.freeCamera.status);
                }else if(now>=s.freeCameraDeadline){
                    s.freeCameraPending=false;if(s.cameraHandoff.request)s.cameraHandoff.request(0);s.cameraHandoffRequested=false;
                    s.freeCamera.status="等待 Motion 释放相机超时，自由视角未启用";
                    Log(s,s.freeCamera.status,GAKU_LOG_WARNING);
                }
            }else{
                s.freeCameraPending=false;
            }
        }
        s.freeCamera.TickAuthority();
        if(s.cameraHandoffRequested&&!s.freeCameraPending&&!s.freeCamera.Active()){
            if(s.cameraHandoff.request)s.cameraHandoff.request(0);
            s.cameraHandoffRequested=false;
            Log(s,"Free camera ended; Motion camera handoff released");
        }
        if(s.diagnostics&&s.freeCamera.Active()&&now-s.lastFreeCameraLog>=std::chrono::seconds(5)){Log(s,s.freeCamera.Diagnostics());s.lastFreeCameraLog=now;}
        const int currentScene=next.admitted?s.gate.Scene():0;
        if(s.resourceScene!=currentScene||s.resourceActiveScene!=(next.admitted?activeScene:std::string{})){
            ++s.motionAssetRequest;
            s.liveResourceScanned=false;s.previewScene=0;next.resourceStatus.clear();
            if(s.resourceScene)s.native.EndResourceSession();s.resourceScene=currentScene;s.resourceActiveScene=next.admitted?activeScene:std::string{};next.resources.clear();next.resourceControls=false;next.cameraColorEnabled=false;
        }
        if(s.previewScene&&s.native.ActiveSceneHandle()!=s.previewScene){
            s.previewScene=0;next.resources.clear();next.activeSceneName.clear();next.resourceStatus.clear();
        }
        if(s.photoCastScene && currentScene!=s.photoCastScene &&
           (currentScene || s.wasAdmitted || gateNow>=s.nextCastRetentionCheck)){
            s.nextCastRetentionCheck=gateNow+250;
            const bool keep=SceneGate::KeepCast(s.photoCastScene,currentScene,
                !currentScene && s.native.HasReadyCast(s.photoCastScene) && s.native.CastSceneLoaded(s.photoCastScene));
            if(!keep){
                if(currentScene || !s.wasAdmitted)s.native.ReleaseReadyCast();
                s.photoCastScene=0;
            }else if(s.wasAdmitted)Log(s,"Photography background transition; retaining independent cast");
        }
        if(currentScene)s.photoCastScene=next.inLive?0:currentScene;
        s.native.SetAdmittedScene(currentScene);
        if(!next.admitted||currentScene!=s.pmxScene){s.pmx.DetachAll();s.pmxScene=currentScene;}
        if(!next.inLive||s.livePauseScene!=currentScene){s.ownsLivePause=false;s.livePauseOwner=0;s.livePauseScene=currentScene;next.livePauseAvailable=false;next.livePaused=false;next.livePauseOwned=false;s.nextLivePauseObserve={};}
        const auto desktopSeen=s.desktopUiSeenMs.load(std::memory_order_acquire),desktopNow=MonotonicMs();
        const bool observingDesktop=desktopSeen&&desktopNow>=desktopSeen&&desktopNow-desktopSeen<=3000;
        if(next.inLive&&(observingDesktop||s.dialogOpen||s.ownsLivePause)&&now>=s.nextLivePauseObserve){
            s.nextLivePauseObserve=now+std::chrono::seconds(2);
            try{NativeApi::LivePlaybackObservation obs;next.livePauseAvailable=s.native.ObserveLivePlayback(obs);if(next.livePauseAvailable){next.livePaused=obs.paused;if(s.ownsLivePause&&(s.livePauseOwner!=obs.presenter||!obs.paused)){s.ownsLivePause=false;next.livePauseStatus=obs.paused?"Live 场景已变化，已释放暂停记录":"Live 已在游戏中恢复播放";}next.livePauseOwned=s.ownsLivePause;}else{next.livePauseOwned=false;}}
            catch(const std::exception&){next.livePauseAvailable=false;next.livePauseOwned=false;}
        }

        next.admissionNotice=next.admitted?(s.gate.Mode()==PerformanceMode::Live?"Live 场景已确认":"拍摄场景已确认"):"当前页面休眠；仅在拍摄或 Live 场景启用";
        if(!next.admitted) {
            next.preLiveModelStatus.clear();
            s.sceneRequested=false;next.actors.clear();next.playing=false;
            s.resourceEnablePending=false;next.resourceEnablePending=false;s.poseChecks.clear();
            if(s.wasAdmitted){s.native.SuspendScene(s.desktopResourceScan,s.photoCastScene!=0);Log(s,"Performance admission suspended; roster scanning paused");}
            s.wasAdmitted=false;
        } else {
            if(!s.wasAdmitted){s.sceneRequested=true;s.nextScan={};s.native.notice="场景已就绪";}
            s.wasAdmitted=true;
            if(!s.playback.isPlaying)Query(s,"gakumotion.playback-state",s.playback);
            next.playing=s.playback.isPlaying&&s.playback.isPlaying();
            if(!s.cameraHandoff.request||!s.cameraHandoff.isReleased)Query(s,"gakumotion.camera-handoff",s.cameraHandoff);
            if(!s.handoff.request||!s.handoff.isReleased)Query(s,"gakumotion.visual-handoff",s.handoff);
            next.motionHandoffAvailable=s.handoff.request&&s.handoff.isReleased;
            next.motionHandoffRequested=s.handoffRequested;
            next.motionHandoffReleased=next.motionHandoffAvailable&&s.handoff.isReleased()!=0;
            const bool motionDetected=MotionResourceDetected(s.playback.isPlaying!=nullptr,s.handoff.request!=nullptr,s.handoff.isReleased!=nullptr);
            next.motionConflict=MotionResourceConflict(motionDetected,next.motionHandoffAvailable,next.motionHandoffReleased);
            // No controller means our resource operations are available by
            // default. Do not enumerate scene objects until the user scans.
            if(ResourceMayAutoEnable(next.admitted,motionDetected,s.resourceEnablePending,next.resourceControls)) {
                next.resourceControls=true;next.resourceStatus="资源控制已就绪（未检测到 Motion）";
            }
            next.resourceEnablePending=s.resourceEnablePending;
            if(s.resourceEnablePending&&now>=s.resourceEnableDeadline&&!next.motionHandoffReleased) {
                if(s.handoff.request)s.handoff.request(0);
                s.handoffRequested=false;s.resourceEnablePending=false;next.motionHandoffRequested=false;next.resourceEnablePending=false;
                next.resourceStatus="等待 Motion 释放超时，未启用资源控制；请检查日志";
                Log(s,"Resource enable timed out waiting for Motion handoff",GAKU_LOG_WARNING);
            } else if(s.resourceEnablePending&&(!motionDetected||next.motionHandoffReleased)) {
                try {
                    next.resources=s.native.ScanResources();
                    if(next.inLive)s.liveResourceScanned=true;
                    s.resourceEnablePending=false;next.resourceEnablePending=false;next.resourceControls=true;
                    s.sceneRequested=true;s.nextScan={};
                    next.resourceStatus="资源控制已启用；Motion 交接完成";Log(s,"Resource control enabled after Motion handoff");
                } catch(const std::exception& e) {
                    s.resourceEnablePending=false;next.resourceEnablePending=false;next.resourceControls=false;
                    if(s.handoffRequested&&s.handoff.request)s.handoff.request(0);
                    s.handoffRequested=false;next.motionHandoffRequested=false;
                    next.resourceStatus=std::string("资源扫描失败，未启用控制：")+e.what();
                    Log(s,next.resourceStatus,GAKU_LOG_WARNING);
                }
            }
            if(next.motionConflict&&next.resourceControls) {
                const bool cameraRestored=s.native.RestoreCamera(),resourcesRestored=s.native.RestoreResources();
                if(cameraRestored&&resourcesRestored){next.resourceControls=false;next.cameraColorEnabled=false;next.resources.clear();}
                next.resourceStatus=cameraRestored&&resourcesRestored?"检测到动作插件，已恢复并停用资源显隐":"检测到动作插件，但资源恢复未完成；已停止新的显隐操作";
            }
        }
        const auto photoNow=MonotonicMs();
        bool photoPreparationCancelled=false;
        const bool observePhoto=!next.admitted&&(observingDesktop||s.dialogOpen||next.stageChoice||s.pendingPhotoChoice);
        const bool selectingPhoto=std::any_of(commands.begin(),commands.end(),[](const Command& command){return command.action==Action::SelectStage;});
        if(!observePhoto)next.stageAvailable=false;
        else if(selectingPhoto||photoNow>=s.nextPhotoObservation){
            s.nextPhotoObservation=photoNow+250;
            next.stageAvailable=false;
            try {
                next.stageAvailable=s.native.PhotoPreparationActive();
                photoPreparationCancelled=next.stageChoice&&!next.stageAvailable&&
                    s.native.ActivePhotoObject("Campus.OutGame","PhotographyPrepareTopScreenView");
            }catch(const std::exception&){}
        }
        if(next.stageAvailable)s.photoPreparationSeen=photoNow;
        auto releasePhotoHandoff=[&]{
            if(s.photoHandoff&&!s.handoffRequested&&s.handoff.request)s.handoff.request(0);
            s.photoHandoff=false;
        };
        auto selectPhotoStage=[&](int choice){
            if(!s.stageHook.Select(choice)){
                next.stageStatus="无法设置摄影舞台：游戏接口不可用或载入钩子已被占用";
                if(!next.stageChoice)releasePhotoHandoff();
                return;
            }
            next.stageChoice=choice;
            if(!choice){s.gate.ClearPhotoExpectation();releasePhotoHandoff();}
            next.stageStatus=choice?"已选择舞台，进入本次摄影时生效":"本次摄影使用游戏原生背景";
        };
        if(s.pendingPhotoChoice){
            if(!next.stageAvailable){
                s.pendingPhotoChoice=0;
                releasePhotoHandoff();
                next.stageStatus="摄影准备页已关闭，舞台选择已取消";
            } else if(s.handoff.isReleased&&s.handoff.isReleased()){
                const int choice=s.pendingPhotoChoice;
                s.pendingPhotoChoice=0;
                selectPhotoStage(choice);
            } else if(photoNow>=s.photoHandoffDeadline){
                s.pendingPhotoChoice=0;
                releasePhotoHandoff();
                next.stageStatus="等待 Motion 交接超时，本次摄影使用游戏原生背景";
            }
        }
        const bool photoStageLoaded=next.admitted&&s.gate.Mode()==PerformanceMode::Photography&&activeScene.rfind("env_3d_",0)==0;
        const bool photoSelectionExpired=!next.stageAvailable&&photoNow-s.photoPreparationSeen>10000;
        if(s.photoHandoff&&!s.pendingPhotoChoice&&!next.stageChoice&&s.stageHook.Select(0))releasePhotoHandoff();
        if(next.stageChoice&&(photoStageLoaded||s.gate.Mode()==PerformanceMode::Live||photoPreparationCancelled||photoSelectionExpired)){
            const bool applied=s.stageHook.Applied();
            s.stageHook.Disarm();
            if(s.stageHook.Select(0))releasePhotoHandoff();
            s.gate.ClearPhotoExpectation();
            next.stageStatus=applied&&photoStageLoaded&&activeScene==StageLoadHook::Key(next.stageChoice)?"本次摄影已使用选定舞台":"本次摄影舞台选择已清除";
            next.stageChoice=0;
        }
        auto inspectPreLive=[&](bool verbose) {
            const auto before=next.preLiveStatus+"|"+next.preLiveCharacter+"|"+next.preLiveBody+"|"+next.preLiveHead;
            const auto previousCostumes=next.preLiveCostumes;
            next.preLiveDetected=false;next.preLiveScene=0;next.preLiveCharacter.clear();next.preLiveBody.clear();next.preLiveHead.clear();next.preLiveCostumes.clear();
            if(next.admitted){next.preLiveStatus="请在进入演出前打开游戏的服装选择页面";return;}
            try{const auto observed=s.native.InspectPreLiveSelection(verbose);next.preLiveDetected=observed.found;next.preLiveScene=observed.scene;
                next.preLiveCharacter=observed.character;next.preLiveBody=observed.body;next.preLiveHead=observed.head;next.preLiveCostumes=observed.costumes;next.preLiveStatus=observed.status;}
            catch(const std::exception& e){next.preLiveStatus=std::string("服装页面检测失败：")+e.what();if(verbose)Log(s,next.preLiveStatus,GAKU_LOG_WARNING);}
            const auto after=next.preLiveStatus+"|"+next.preLiveCharacter+"|"+next.preLiveBody+"|"+next.preLiveHead;
            if(!verbose&&(before!=after||previousCostumes!=next.preLiveCostumes))Log(s,"PreLive observation changed: uptime_ms="+std::to_string(MonotonicMs())+" "+after+" confirmed_count="+std::to_string(next.preLiveCostumes.size()));
        };
        auto readCatalog=[&](bool manual) {
            if(s.native.Busy()){next.preLiveCatalogStatus="游戏资源操作进行中，请稍后读取目录";return;}
            s.catalogStartup.Begin();
            ++next.preLiveCatalogRevision;
            try {
                if(!s.native.Ready())throw std::runtime_error("游戏运行时尚未就绪");
                // Read Master data only. Optional descriptor factories and
                // scene enumeration remain restricted to admitted scenes.
                auto catalog=s.native.ScanCatalog(false);
                if(catalog.characters.empty()||catalog.bodies.empty()||catalog.heads.empty())throw std::runtime_error("游戏人物或服装数据尚未就绪");
                for(const auto& resource:next.catalog.resources)AddModelResource(catalog,resource);
                for(const auto& model:next.catalog.models)catalog.models.push_back(model);
                // Preserve previously verified special characters and
                // factory presets without invoking factories outside scenes.
                for(const auto& c:next.catalog.characters)if(c.special&&!FindCharacter(catalog,c.id))catalog.characters.push_back(c);
                for(const auto& p:next.catalog.defaults)if(!p.factory.empty())catalog.defaults.push_back(p);
                catalog.revision=next.catalog.revision+1;next.catalog=std::move(catalog);
                next.preLiveCatalogStatus=manual?"人物目录已重新读取":"人物目录已自动读取";
                s.catalogEnrichmentPending=std::none_of(next.catalog.defaults.begin(),next.catalog.defaults.end(),[](const auto& p){return !p.factory.empty();});
                s.modelQueue.clear();s.modelCursor=0;s.modelFailures=0;
                for(const auto& p:next.catalog.defaults)if(p.factory.empty()&&std::none_of(next.catalog.models.begin(),next.catalog.models.end(),[&](const auto& model){return model.costumeId==p.body&&model.headId==p.head;}))s.modelQueue.push_back(p);
                // Read-only bounded Octo index; independent of photo/Live.
                // No bundles are loaded and no actor is instantiated.
                s.desktopResourceScan=s.native.StartResourceScan(next.catalog,true);
            } catch(const std::exception& e){
                if(CatalogStartupRead::NotReady(e.what())){
                    s.catalogStartup.Retry(MonotonicMs());
                    next.preLiveCatalogStatus=std::string(!s.native.Ready()?"游戏运行时尚未就绪":"人物和服装数据库尚未就绪")+"，将自动重试";
                }else{
                    next.preLiveCatalogStatus=std::string("目录读取失败：")+e.what();
                    Log(s,next.preLiveCatalogStatus,GAKU_LOG_WARNING);
                }
            }
        };
        auto scanSceneResources=[&]{
            if(next.inLive)++s.motionAssetRequest;
            try{
                if(!s.native.Ready())throw std::runtime_error("游戏运行时尚未就绪");
                if(!next.admitted){
                    s.previewScene=s.native.ActiveSceneHandle();
                    if(!s.previewScene)throw std::runtime_error("当前场景尚未就绪");
                    next.activeSceneName=s.native.ActiveSceneName();
                }
                next.resources=s.native.ScanResources(!next.admitted);
                next.resourceStatus="已扫描 "+next.activeSceneName+" · "+std::to_string(next.resources.size())+" 项"+(next.admitted?"":" · 只读");
            }catch(const std::exception& e){
                next.resources.clear();next.resourceStatus=std::string("场景扫描失败：")+e.what();
                Log(s,next.resourceStatus,GAKU_LOG_WARNING);
            }
        };
        for(const auto& command:commands) {
            switch(command.action) {
            case Action::Scan:
                if(next.admitted&&s.diagnostics){
                    try{s.native.DiagnoseContracts();s.native.DiagnoseActorManagerRelations();s.native.DiagnoseLiveBindings();s.native.DiagnoseActors();}
                    catch(const std::exception& e){Log(s,std::string("Catalog diagnostics unavailable: ")+e.what(),GAKU_LOG_WARNING);}
                }
                readCatalog(true);
                [[fallthrough]];
            case Action::ScanScene:
                if(next.admitted){s.sceneRequested=true;s.nextScan={};}
                break;
            case Action::InspectPreLive: {
                inspectPreLive(true);s.nextPreLiveProbe=now+std::chrono::milliseconds(500);
                break;
            }
            case Action::ReadDesktopCatalog:
                readCatalog(true);break;
            case Action::ReadPreLiveCharacters: {
                if(next.admitted){next.preLiveCatalogStatus="请先回到 Live 入场前的播放确认页";break;}
                try {
                    const auto observed=s.native.InspectPreLiveSelection(false);
                    if(!observed.found){next.preLiveCatalogStatus="请先打开 Live 现场播放确认页";break;}
                    readCatalog(true);
                } catch(const std::exception& e) {next.preLiveCatalogStatus=std::string("人物和服装目录读取失败：")+e.what();Log(s,next.preLiveCatalogStatus,GAKU_LOG_WARNING);}
                break;
            }
            case Action::ArmPreLive: {
                s.preLiveHook.Cancel();
                try {
                    if(next.admitted)throw std::runtime_error("请在进入 Live 前操作");
                    const auto observed=s.native.InspectPreLiveSelection(false);
                    if(!observed.found||observed.scene!=command.actorScene||command.instance<0||static_cast<size_t>(command.instance)>=observed.costumes.size())throw std::runtime_error("确认页面或人物位置已经改变");
                    const auto& slot=observed.costumes[command.instance];
                    if(slot.body!=command.preset.body||slot.head!=command.preset.head||PreLiveCharacterFromCostume(next.catalog,slot)!=command.preset.character)throw std::runtime_error("确认页人物或服装已经改变");
                    if(observed.costumes.size()!=1||command.instance!=0)throw std::runtime_error("当前实验版仅支持单人 Live");
                    for(const auto& [asset,kind]:std::vector<std::pair<std::string,std::string>>{{command.preset.bodyAsset,"body"},{command.preset.faceAsset,"face"},{command.preset.hairAsset,"hair"}}){auto parsed=ParseModelResource(asset);if(!parsed||parsed->kind!=kind)throw std::runtime_error("请选择完整有效的身体、脸和头发");}
                    Preset original;original.character=command.preset.character;original.body=slot.body;original.head=slot.head;
                    const auto model=s.native.ResolveModelAssets(original);
                    const std::array<std::string,3> before{model.body,model.face,model.hair},after{command.preset.bodyAsset,command.preset.faceAsset,command.preset.hairAsset};
                    s.preLiveHook.Arm(command.preset.character,before,after);s.lastPreLiveModelLog.clear();
                } catch(const std::exception& e){s.preLiveHook.status=std::string("无法准备换装：")+e.what();Log(s,s.preLiveHook.status,GAKU_LOG_WARNING);}
                next.preLiveApplyStatus=s.preLiveHook.status;break;
            }
            case Action::CancelPreLive:s.preLiveHook.Cancel();next.preLiveApplyStatus=s.preLiveHook.status;break;
            case Action::Reload:s.store.Load();break;
            case Action::FreeCamera:
                if(command.instance) {
                    if(!next.freeCameraCanEnable){s.freeCamera.status="当前场景的相机组件尚未就绪";break;}
                    if(s.freeCamera.Active()||s.freeCameraPending||s.freeCamera.ProviderActive(s.host))break;
                    if(s.freeCamera.HasAuthority(s.host)){
                        bool pending=false;
                        if(!s.freeCamera.BeginAuthorityEnable(s.host,pending)){
                            Log(s,std::string("Free camera authority enable failed: ")+s.freeCamera.status,GAKU_LOG_WARNING);
                        } else if(pending){
                            s.freeCameraPending=true;s.freeCameraDeadline=now+std::chrono::seconds(15);
                            Log(s,"Free camera authority handoff requested (pending lease)");
                        } else {
                            Log(s,std::string("Free camera authority enabled synchronously (lease=")+std::to_string(s.freeCamera.LeaseId())+", epoch="+std::to_string(s.freeCamera.LeaseEpoch())+")");
                        }
                    } else if(next.admitted&&(s.playback.isPlaying||s.cameraHandoff.request)){
                        if(!s.cameraHandoff.request||!s.cameraHandoff.isReleased){s.freeCamera.status="Motion 版本不支持相机交接，请更新配套版本";break;}
                        if(!s.cameraHandoff.request(1)){s.freeCamera.status="Motion 拒绝释放相机";break;}
                        s.cameraHandoffRequested=true;s.freeCameraPending=true;s.freeCameraDeadline=now+std::chrono::seconds(15);
                        s.freeCamera.status="正在等待 Motion 释放相机";
                    } else s.freeCamera.Enable(s.host);
                } else {
                    s.freeCameraPending=false;s.freeCamera.DisableFromUser(s.host);
                    if(s.cameraHandoffRequested&&s.cameraHandoff.request)s.cameraHandoff.request(0);s.cameraHandoffRequested=false;
                }
                Log(s,std::string("Free camera: ")+s.freeCamera.status);break;
            case Action::Save:if(s.store.Save(command.preset)&&next.admitted)s.native.SyncPresetActorNames(command.preset);break;
            case Action::DeletePreset:s.store.Remove(command.preset.id);break;
            case Action::Spawn:
                if(command.actorScene&&(command.actorScene!=currentScene||
                    std::none_of(next.actors.begin(),next.actors.end(),[&](const auto& a){
                        return a.instance==command.instance&&a.scene==command.actorScene&&
                            a.identityValid&&a.uniqueId==command.actorUnique;
                    }))){
                    s.native.notice="MCP 参考人物或场景已变化，未执行导入";
                    break;
                }
                Log(s,"Spawn command: preset="+command.preset.id+" category="+command.preset.character+" body="+command.preset.bodyAsset+" face="+command.preset.faceAsset+" hair="+command.preset.hairAsset);
                if(!next.admitted){s.native.notice="当前页面不支持加入人物";break;}
                if(next.playing){s.native.notice="请先在动作插件中停止播放";break;}
                {
                    auto carrier=command.wearMask?command.preset:ExternalCarrier(command.preset,command.externalId,s.native.externalBundle,next.presets);
                    if(carrier.id!=command.preset.id)Log(s,"External native skirt carrier: "+carrier.body);
                    if(!s.native.StartSpawn(carrier,command.instance))Log(s,s.native.notice,GAKU_LOG_WARNING);
                    else s.native.SetExternalSelection(command.externalId,command.wearMask,command.faceCard,command.hairCard,command.accessoryCards);
                }
                s.nextScan={};break;
            case Action::Wear:
            case Action::TakeOff:{
                auto actor=std::find_if(next.actors.begin(),next.actors.end(),[&](const SceneActor& a){
                    return a.instance==command.instance&&a.scene==currentScene&&a.scene==command.actorScene&&a.uniqueId==command.actorUnique;
                });
                if(!next.admitted||next.playing||s.native.Busy()||actor==next.actors.end()){
                    s.native.notice="请停止播放并确认当前场景人物";break;
                }
                s.native.WearOnActor(*actor,command.externalId,command.wearMask,command.faceCard,command.hairCard,command.headSize,command.accessoryCards);
                s.nextScan={};break;
            }
            case Action::Remove:
                if(!next.admitted)break;
                if(!command.externalId.empty()&&(command.actorScene!=currentScene||s.native.Busy()||
                   !MatchesExternal(s.native.ExternalStatus(),command.instance,command.externalId)||
                   std::none_of(next.actors.begin(),next.actors.end(),[&](const auto& a){
                       return a.owned&&a.identityValid&&a.instance==command.instance&&a.scene==currentScene&&a.uniqueId==command.actorUnique;
                   }))){s.native.notice="外置人物身份或场景已变化，取消移除";break;}
                if(next.playing){s.native.notice="请先在动作插件中停止播放";break;}
                s.native.RemoveActor(command.instance);s.nextScan={};break;
            case Action::Move:
            case Action::ResetPosition:
            case Action::Turn:
            case Action::SetYaw:
            case Action::ResetYaw: {
                const char* operation=command.action==Action::Move?"move":command.action==Action::ResetPosition?"reset-position":command.action==Action::Turn?"turn-relative":command.action==Action::ResetYaw?"reset-yaw":"set-yaw";
                const bool logMove=command.action!=Action::Move||now-s.lastMoveLog>=std::chrono::milliseconds(250);
                if(logMove){Log(s,std::string("Pose requested op=")+operation+" instance="+std::to_string(command.instance));if(command.action==Action::Move)s.lastMoveLog=now;}
                auto actor=std::find_if(next.actors.begin(),next.actors.end(),[&](const SceneActor& a){return a.instance==command.instance&&a.scene==currentScene;});
                if(!next.admitted||next.playing||actor==next.actors.end()) {
                    s.native.notice=next.playing?"请先停止动作播放":"人物未在当前场景名单中，请扫描";
                    Log(s,std::string("Pose BLOCKED op=")+operation+" instance="+std::to_string(command.instance)+" reason="+s.native.notice,GAKU_LOG_WARNING);break;
                }
                float before[3]{},rotationBefore[4]{};
                if(!s.native.ReadScenePose(*actor,before,rotationBefore)) {s.native.notice="人物身份已变化，请重新扫描";Log(s,std::string("Pose BLOCKED op=")+operation+" instance="+std::to_string(command.instance)+" reason=identity-mismatch",GAKU_LOG_WARNING);break;}
                bool ok=false;float resetTarget[3]{},resetRotation[4]{};
                if(command.action==Action::Move)ok=s.native.MoveSceneActor(*actor,command.position);
                else if(command.action==Action::ResetPosition)ok=s.native.ResetSceneActor(*actor,resetTarget);
                else if(command.action==Action::ResetYaw)ok=s.native.ResetSceneActorRotation(*actor,resetRotation);
                else ok=s.native.TurnSceneActor(*actor,command.degrees,command.action==Action::SetYaw);
                float after[3]{},rotationAfter[4]{};const bool readback=ok&&s.native.ReadScenePose(*actor,after,rotationAfter);
                bool matches=readback;
                if(readback&&(command.action==Action::Move||command.action==Action::ResetPosition)) {
                    const float* target=command.action==Action::Move?command.position:resetTarget;
                    for(int i=0;i<3;++i)if(std::fabs(after[i]-target[i])>0.01f)matches=false;
                } else if(readback&&command.action==Action::ResetYaw) {
                    double dot=0;for(int i=0;i<4;++i)dot+=resetRotation[i]*rotationAfter[i];matches=std::fabs(std::fabs(dot)-1.0)<0.001;
                } else if(readback&&(command.action==Action::Turn||command.action==Action::SetYaw)) {
                    const float* q=rotationBefore;float degrees=command.degrees;
                    if(command.action==Action::SetYaw)degrees-=std::atan2(2.0f*(q[3]*q[1]+q[0]*q[2]),1.0f-2.0f*(q[1]*q[1]+q[2]*q[2]))*57.2957795f;
                    const float half=degrees*0.00872664626f,c=std::cos(half),sn=std::sin(half);
                    const float expected[4]{c*q[0]+sn*q[2],c*q[1]+sn*q[3],c*q[2]-sn*q[0],c*q[3]-sn*q[1]};
                    double dot=0;for(int i=0;i<4;++i)dot+=expected[i]*rotationAfter[i];matches=std::fabs(std::fabs(dot)-1.0)<0.001;
                }
                const float* requestedPosition=command.action==Action::ResetPosition?resetTarget:command.position;
                char buffer[700]{};std::snprintf(buffer,sizeof(buffer),"Pose op=%s instance=%d scene=%d owned=%d requested_pos=(%.3f,%.3f,%.3f) degrees=%.2f before=(%.3f,%.3f,%.3f) after=(%.3f,%.3f,%.3f) quat=(%.4f,%.4f,%.4f,%.4f) submitted=%d readback=%d matched=%d",operation,actor->instance,actor->scene,actor->owned?1:0,requestedPosition[0],requestedPosition[1],requestedPosition[2],command.degrees,before[0],before[1],before[2],after[0],after[1],after[2],rotationAfter[0],rotationAfter[1],rotationAfter[2],rotationAfter[3],ok?1:0,readback?1:0,matches?1:0);
                if(logMove||!ok||!matches)Log(s,buffer,ok&&matches?GAKU_LOG_INFO:GAKU_LOG_WARNING);
                if(ok&&!matches)s.native.notice="人物变换未通过回读，请查看日志";
                if(command.action==Action::ResetPosition&&matches) {
                    next.poseResetActor=actor->instance;
                    std::memcpy(next.poseResetPosition,after,sizeof(after));
                    ++next.poseResetRevision;
                }
                if(command.action==Action::ResetYaw&&matches) {
                    SceneActor resetActor=*actor;std::memcpy(resetActor.rotation,rotationAfter,sizeof(rotationAfter));
                    const auto yaw=desktop_protocol::ActorYaw(resetActor);
                    if(yaw.is_number()){next.poseResetYawActor=actor->instance;next.poseResetYaw=static_cast<float>(yaw.get<double>());++next.poseResetYawRevision;}
                }
                if(readback) {
                    s.poseChecks.erase(std::remove_if(s.poseChecks.begin(),s.poseChecks.end(),[&](const auto& check){return check.actor.instance==actor->instance&&check.actor.scene==actor->scene;}),s.poseChecks.end());
                    State::PoseCheck check;check.actor=*actor;std::memcpy(check.position,after,sizeof(after));std::memcpy(check.rotation,rotationAfter,sizeof(rotationAfter));check.due=now+std::chrono::milliseconds(500);check.operation=operation;s.poseChecks.push_back(std::move(check));
                }
                break;
            }
            case Action::SetLivePause: {
                if(!next.inLive||!next.admitted){next.livePauseStatus="仅在 Live 场景可暂停播放";break;}
                if(next.playing){next.livePauseStatus="Motion 正在播放，请先在 Motion 暂停动作";break;}
                try {
                    NativeApi::LivePlaybackObservation obs;
                    if(!s.native.ObserveLivePlayback(obs)){next.livePauseStatus="无法确认 Live 播放状态";break;}
                    if(command.instance) {
                        if(obs.paused){next.livePauseStatus="Live 原本已暂停；本插件不会接管恢复";break;}
                        s.ownsLivePause=true;s.livePauseOwner=obs.presenter;s.livePauseScene=currentScene;
                        if(!s.native.SetLivePlaybackPaused(obs.presenter,true)){next.livePauseStatus="暂停结果未确认，请等待状态刷新后尝试恢复";next.livePauseOwned=true;s.nextLivePauseObserve={};break;}
                        next.livePauseStatus="Live 已暂停（包含音乐）；可调整人物";
                    } else {
                        if(!s.ownsLivePause||s.livePauseOwner!=obs.presenter||s.livePauseScene!=currentScene){next.livePauseStatus="没有本插件持有的暂停，未改变播放状态";break;}
                        if(!s.native.SetLivePlaybackPaused(obs.presenter,false)){next.livePauseStatus="未能确认 Live 恢复，请检查游戏播放状态";break;}
                        s.ownsLivePause=false;s.livePauseOwner=0;next.livePauseStatus="Live 已从暂停位置继续播放";
                    }
                    next.livePaused=command.instance!=0;next.livePauseOwned=s.ownsLivePause;next.livePauseAvailable=true;s.nextLivePauseObserve={};
                }catch(const std::exception& e){next.livePauseStatus=std::string("Live 播放控制失败：")+e.what();}
                break;
            }
            case Action::SetVisualHandoff:
                if(!next.admitted||!s.handoff.request||!s.handoff.isReleased){next.resourceStatus="动作插件未提供资源交接接口，请更新配套版本";break;}
                if(!command.instance) {
                    s.resourceEnablePending=false;next.resourceEnablePending=false;
                    if(next.resourceControls&&(!s.native.RestoreCamera()||!s.native.RestoreResources())){next.resourceStatus="本插件资源未能恢复，无法交还 Motion";break;}
                    if(!s.stageHook.Select(0)){next.resourceStatus="摄影背景钩子未能释放，无法交还 Motion";break;}
                    next.stageStatus="已释放摄影背景钩子；保存的舞台选择不变";
                    next.resourceControls=false;next.cameraColorEnabled=false;
                }
                if(s.handoff.request(command.instance?1u:0u)){s.handoffRequested=command.instance!=0;next.motionHandoffRequested=s.handoffRequested;
                    next.motionHandoffReleased=false;next.motionConflict=true;
                    next.resourceStatus=s.handoffRequested?"正在等待 Motion 恢复并释放资源控制":"已交还 Motion 资源控制";}
                break;
            case Action::EnableCreation:
                if(next.admitted&&!next.playing)s.native.EnableCreation(command.instance!=0);
                break;
            case Action::ApplyActorModel:case Action::RestoreActorModel:
                Log(s,std::string("Model edit REQUEST: mode=")+(command.action==Action::RestoreActorModel?"restore":"apply")+" instance="+std::to_string(command.instance)+" scene="+std::to_string(command.actorScene));
                if(!next.admitted||next.playing){s.native.notice="请进入场景并停止动作播放";Log(s,"Model edit BLOCKED: unsupported scene or motion playing",GAKU_LOG_WARNING);break;}
                {const auto actor=std::find_if(next.actors.begin(),next.actors.end(),[&](const SceneActor& a){return a.instance==command.instance&&a.scene==command.actorScene&&a.identityValid&&a.uniqueId==command.actorUnique;});
                if(actor==next.actors.end()||(command.action==Action::RestoreActorModel&&!actor->modelRestorable)||(command.action==Action::ApplyActorModel&&!ActorModelChoiceAllowed(next.catalog,*actor,command.preset))){s.native.notice="人物或模型部件已变化，请重新选择";Log(s,"Model edit BLOCKED: stale actor identity or invalid model choice",GAKU_LOG_WARNING);break;}}
                if(!s.native.RestoreResources()){s.native.notice="资源状态未能恢复，已取消人物模型操作";Log(s,"Model edit BLOCKED: failed to restore scene resources",GAKU_LOG_WARNING);break;}
                s.native.StartActorModel(command.instance,command.actorScene,command.actorUnique,
                    {command.preset.bodyAsset,command.preset.faceAsset,command.preset.hairAsset},command.action==Action::RestoreActorModel);
                s.nextScan={};break;
            case Action::ScanResources:
                if(!s.native.Busy()){if(next.inLive)s.liveResourceScanned=true;scanSceneResources();}
                else next.resourceStatus="游戏资源操作进行中，请稍后扫描";
                break;
            case Action::HideResource:
                if(next.admitted&&next.resourceControls&&!next.motionConflict) {
                    const auto found=std::find_if(next.resources.begin(),next.resources.end(),[&](const auto& r){return r.generation==command.resource.generation&&r.instance==command.resource.instance&&r.scene==command.resource.scene&&r.kind==command.resource.kind;});
                    if(found!=next.resources.end()&&s.native.SetResourceHidden(*found,command.hidden))next.resourceStatus="操作完成，已保存可恢复状态";
                    else next.resourceStatus="操作未完成：资源已变化或接口不可用";
                    next.resources=s.native.ScanResources();
                }
                break;
            case Action::EnableResourceControls:
                if(!next.admitted){next.resourceStatus="请进入拍摄或 Live 场景";break;}
                if(command.instance) {
                    if(next.motionConflict) {
                        if(!s.handoff.request||!s.handoff.isReleased){next.resourceStatus="Motion 版本不支持自动交接，请更新配套版本";Log(s,"Resource enable blocked: Motion handoff service unavailable",GAKU_LOG_WARNING);break;}
                        if(!s.handoff.request(1u)){next.resourceStatus="Motion 拒绝交接";Log(s,"Resource enable blocked: handoff request rejected",GAKU_LOG_WARNING);break;}
                    s.handoffRequested=true;s.resourceEnablePending=true;s.resourceEnableDeadline=now+std::chrono::seconds(15);next.motionHandoffRequested=true;next.resourceEnablePending=true;
                        next.resourceStatus="正在等待 Motion 释放资源，完成后自动启用";Log(s,"Resource enable requested: waiting for Motion handoff");
                    } else {
                        try {
                            next.resources=s.native.ScanResources();if(next.inLive)s.liveResourceScanned=true;next.resourceControls=true;s.sceneRequested=true;s.nextScan={};
                            next.resourceStatus="资源控制已启用";Log(s,"Resource control enabled");
                        } catch(const std::exception& e) {
                            next.resourceControls=false;next.resourceStatus=std::string("资源扫描失败，未启用控制：")+e.what();
                            Log(s,next.resourceStatus,GAKU_LOG_WARNING);
                        }
                    }
                } else {
                    if(!s.native.RestoreCamera()||!s.native.RestoreResources()){next.resourceStatus="资源状态未能恢复，已保留控制权";Log(s,"Resource disable blocked: restore failed",GAKU_LOG_WARNING);break;}
                    if(s.handoffRequested&&!s.stageHook.Select(0)){next.resourceStatus="摄影背景钩子未能释放，无法交还 Motion";Log(s,"Resource disable blocked: stage hook release failed",GAKU_LOG_WARNING);break;}
                    if(s.handoffRequested&&s.handoff.request&&!s.handoff.request(0u)){next.resourceStatus="Motion 未接受交还请求";break;}
                    s.handoffRequested=false;s.resourceEnablePending=false;next.resourceEnablePending=false;next.motionHandoffRequested=false;
                    next.resourceControls=false;next.cameraColorEnabled=false;next.resourceStatus="资源已恢复并交还 Motion";Log(s,"Resource control disabled and handed back");
                }
                break;
            case Action::CameraColor:
                if(next.admitted&&next.resourceControls&&!next.motionConflict) {
                    const bool ok=command.hidden?s.native.ApplyCameraColor(command.color):s.native.RestoreCamera();
                    if(ok){next.cameraColorEnabled=command.hidden;std::memcpy(next.cameraColor,command.color,sizeof(next.cameraColor));next.resourceStatus="相机状态已更新";}
                    else next.resourceStatus="相机状态未更新：对象或接口不可用，或状态已被其他功能修改";
                }
                break;
            case Action::SelectStage:
                if(!next.stageAvailable){
                    next.stageStatus="请在游戏中打开摄影准备页后选择舞台";
                    break;
                }
                if(!StageLoadHook::Key(command.instance))break;
                if(!command.instance){
                    s.pendingPhotoChoice=0;
                    selectPhotoStage(0);
                    break;
                }
                if(!s.handoff.request||!s.handoff.isReleased)Query(s,"gakumotion.visual-handoff",s.handoff);
                if(s.handoff.request&&s.handoff.isReleased&&!s.handoff.isReleased()){
                    if(!s.handoff.request(1)){
                        next.stageStatus="Motion 未接受摄影舞台交接";
                        break;
                    }
                    s.pendingPhotoChoice=command.instance;
                    s.photoHandoffDeadline=photoNow+15000;
                    s.photoHandoff=true;
                    next.stageStatus="正在等待 Motion 交接摄影舞台";
                } else selectPhotoStage(command.instance);
                break;
            case Action::LoadThumbnail: {
                std::string data,status="没有可确认的服装图",headData,headStatus="没有可确认的头部组合图";
                if(next.admitted) {
                    const Part* part=FindPart(next.catalog.bodies,command.preset.body);
                    if(!part&&!command.preset.bodyAsset.empty()) {
                        for(const auto& candidate:next.catalog.bodies)if(candidate.resource==command.preset.bodyAsset) {
                            if(part){part=nullptr;break;} // Ambiguous image association fails closed.
                            part=&candidate;
                        }
                    }
                    if(part&&!part->thumbnail.empty())data=s.native.ReadLoadedThumbnail(part->thumbnail,status);
                    const Part* head=FindPart(next.catalog.heads,command.preset.head);
                    if(!head&&!command.preset.faceAsset.empty()&&!command.preset.hairAsset.empty()) {
                        for(const auto& candidate:next.catalog.heads)if(candidate.resource==command.preset.hairAsset&&candidate.faceResource==command.preset.faceAsset) {
                            if(head){head=nullptr;break;}
                            head=&candidate;
                        }
                    }
                    if(head&&!head->thumbnail.empty())headData=s.native.ReadLoadedThumbnail(head->thumbnail,headStatus);
                } else {status="请先进入拍摄或 Live 场景";headStatus=status;}
                std::lock_guard<std::mutex> lock(s.mutex);
                if(s.legacyThumbnailId==command.preset.id){s.legacyThumbnailData=data;s.legacyThumbnailStatus=status;s.legacyHeadData=headData;s.legacyHeadStatus=headStatus;++s.legacyThumbnailRevision;}
                if(s.thumbnailId==command.preset.id){s.thumbnailData=std::move(data);s.thumbnailStatus=std::move(status);s.thumbnailHeadData=std::move(headData);s.thumbnailHeadStatus=std::move(headStatus);}
                break;
            }
            case Action::PmxAttach: {
                if(!next.admitted||s.native.Faulted()){next.pmxStatus="请先进入拍摄或 Live 场景";break;}
                if(s.native.ResourceHidden(command.instance,SceneResourceKind::ActorModel)){next.pmxStatus="请先恢复该人物的模型显隐后再挂载 PMX";break;}
                try {
                    void* actor=s.native.FindActor(command.instance,currentScene);
                    if(!actor||!s.native.Bool(actor,"get_IsBuildSuccess")){next.pmxStatus="未找到已构建的目标人物";break;}
                    std::string err;
                    const std::optional<bool> paused=command.pmxHasPaused?std::optional<bool>{command.pmxPaused}:std::nullopt;
                    if(s.pmx.Attach(s.native.Module(),command.instance,currentScene,actor,pmx_preview::Utf8ToPath(command.pmxPath),paused,err))
                        next.pmxStatus="PMX 预览已挂载";
                    else next.pmxStatus=std::string("PMX 挂载失败：")+err;
                }catch(const std::exception& e){next.pmxStatus=std::string("PMX 挂载失败：")+e.what();}
                break;
            }
            case Action::PmxDetach: {
                if(!next.admitted){next.pmxStatus="请先进入拍摄或 Live 场景";break;}
                if(command.instance==0){s.pmx.DetachAll();next.pmxStatus="已卸载全部 PMX 预览";}
                else if(s.pmx.Detach(command.instance,currentScene))next.pmxStatus="已卸载 PMX 预览并恢复人物";
                else next.pmxStatus="该人物未挂载 PMX 预览";
                break;
            }
            case Action::PmxSeek: {
                if(!next.admitted){next.pmxStatus="请先进入拍摄或 Live 场景";break;}
                std::string err;
                const std::optional<int> frame=command.pmxFrame>=0?std::optional<int>{command.pmxFrame}:std::nullopt;
                const std::optional<double> seconds=command.pmxSeconds>=0.0?std::optional<double>{command.pmxSeconds}:std::nullopt;
                const std::optional<bool> paused=command.pmxHasPaused?std::optional<bool>{command.pmxPaused}:std::nullopt;
                if(s.pmx.Seek(command.instance,currentScene,frame,seconds,paused,err))next.pmxStatus="PMX 播放状态已更新";
                else next.pmxStatus=std::string("PMX 控制失败：")+err;
                break;
            }
            }
        }
        if(next.admitted)s.pmx.Tick(currentScene,[&](int inst,int sc){return s.native.FindActor(inst,sc);});
        for(auto it=s.poseChecks.begin();it!=s.poseChecks.end();) {
            if(now<it->due||s.native.Busy()){++it;continue;}
            float position[3]{},rotation[4]{};const bool read=s.native.ReadScenePose(it->actor,position,rotation);
            double dist=0,dot=0;for(int i=0;i<3;++i){const double delta=position[i]-it->position[i];dist+=delta*delta;}for(int i=0;i<4;++i)dot+=rotation[i]*it->rotation[i];
            const bool stable=read&&dist<0.0001&&std::fabs(std::fabs(dot)-1.0)<0.001;
            char buffer[420]{};std::snprintf(buffer,sizeof(buffer),"Pose follow-up op=%s instance=%d scene=%d readback=%d stable=%d position=(%.3f,%.3f,%.3f) quat=(%.4f,%.4f,%.4f,%.4f)",it->operation.c_str(),it->actor.instance,it->actor.scene,read?1:0,stable?1:0,position[0],position[1],position[2],rotation[0],rotation[1],rotation[2],rotation[3]);
            Log(s,buffer,stable?GAKU_LOG_INFO:GAKU_LOG_WARNING);it=s.poseChecks.erase(it);
        }
        const auto preLiveUi=s.preLiveUiSeenMs.load(std::memory_order_acquire),tickMs=MonotonicMs();
        if(ShouldObservePreLive(next.admitted,preLiveUi,tickMs)&&now>=s.nextPreLiveProbe){
            const auto started=std::chrono::steady_clock::now();inspectPreLive(false);
            const auto elapsed=std::chrono::steady_clock::now()-started;
            const bool slow=elapsed>std::chrono::milliseconds(50);
            s.nextPreLiveProbe=std::chrono::steady_clock::now()+(slow?std::chrono::milliseconds(2000):std::chrono::milliseconds(500));
            if(slow&&now-s.lastPreLiveSlowLog>std::chrono::seconds(10)){s.lastPreLiveSlowLog=now;Log(s,"PreLive observation exceeded 50 ms; reduced polling frequency",GAKU_LOG_WARNING);}
            if(!next.preLiveDetected){s.preLiveLogged=false;}
            else if(!s.preLiveLogged){s.preLiveLogged=true;inspectPreLive(true);}

        }
        if(next.admitted&&next.preLiveDetected){next.preLiveDetected=false;next.preLiveCharacter.clear();next.preLiveBody.clear();next.preLiveHead.clear();next.preLiveCostumes.clear();next.preLiveStatus="已进入演出，入场前观察已停止";}
        s.preLiveHook.DrainSkip();if(next.admitted&&s.gate.Mode()==PerformanceMode::Live)s.preLiveHook.SceneEntered();
        if(const auto result=s.native.PollPreLiveTask();!result.empty()) {
            s.preLiveHook.status=result;
            if(result.starts_with("预加载失败")||result.starts_with("预加载状态无法确认"))s.preLiveHook.submitted_=false;
        }
        if(!s.preLiveHook.status.empty())next.preLiveApplyStatus=s.preLiveHook.status;
        if(next.admitted&&s.gate.Mode()==PerformanceMode::Live&&now>=s.nextPreLiveModelMonitor) {
            s.nextPreLiveModelMonitor=now+std::chrono::seconds(2);
            try {
                const auto actors=s.native.ScanScene();const auto& wanted=s.preLiveHook.Requested();
                std::vector<LiveModelObservation> observations;std::string summary;
                for(const auto& actor:actors) {
                    LiveModelObservation observed{actor.instance,actor.name,actor.bodyAsset,actor.faceAsset,actor.hairAsset,{}};
                    if(observed.body.empty()||observed.face.empty()||observed.hair.empty())observed.status="模型信息尚未读取完整";
                    else try {
                        void* current=s.native.FindActor(actor.instance,actor.scene);std::string error;
                        if(!current)throw std::runtime_error("人物已离开场景");
                        ModelAssets expected{"",observed.body,observed.face,observed.hair,""};
                        const auto evidence=s.native.InspectBuiltModel(current,expected,false);
                        observed.status=ValidateModelReadiness(evidence,error)?"已构建":!evidence.buildSuccess?"正在构建或尚未就绪":"加载中或未就绪："+error;
                    }catch(const std::exception& e){observed.status=std::string("加载状态暂不可用：")+e.what();}
                    if(s.preLiveHook.submitted_&&!actor.owned&&
                       (observed.body!=wanted[0]||observed.face!=wanted[1]||observed.hair!=wanted[2]))observed.status+="；与目标组合不一致";
                    if(!summary.empty())summary+=" | ";
                    summary+=observed.name+" 身体："+observed.body+"；脸："+observed.face+"；头发："+observed.hair+"；"+observed.status;
                    observations.push_back(std::move(observed));
                }
                next.liveModels=std::move(observations);next.preLiveModelStatus=summary.empty()?"等待场景人物加载":"当前 Live："+summary;
                if(next.preLiveModelStatus!=s.lastPreLiveModelLog){Log(s,"PreLive live monitor: "+next.preLiveModelStatus);s.lastPreLiveModelLog=next.preLiveModelStatus;}
            }catch(const std::exception& e){Log(s,std::string("PreLive live monitor error: ")+e.what(),GAKU_LOG_WARNING);}
        }
        s.native.PollSpawn(); // Only our own pending task; no cache or catalog load.
        s.native.PollModelEdit();
        if(s.native.HasExternalSurfaces()&&!s.motionControl.getState&&s.host.queryService){
            ExternalPause::Api api{};
            if(s.host.queryService(s.host.hostContext,GakuMotion::control::v1::ServiceName,1,sizeof(api),&api)==GAKU_OK)
                s.motionControl=api;
        }
        s.native.UpdateFaceTuning(s.faceTuning,next.actors,currentScene);
        s.native.TickExternalFaces(s.motionControl,s.LatePose());
        EnsureLiveUniforms(s);
        EnsureActorLights(s);
        if(s.catalogStartup.Due(observingDesktop||s.dialogOpen||next.admitted,s.native.Busy(),tickMs))readCatalog(false);
        if(next.inLive&&!s.liveResourceScanned&&!s.native.Busy()){
            s.liveResourceScanned=true;
            scanSceneResources();
        }
        if(next.admitted&&s.catalogEnrichmentPending&&!s.native.Busy()){
            s.catalogEnrichmentPending=false;
            s.native.AddSpecialCatalogEntries(next.catalog);
            ++next.catalog.revision;
        }
        if(next.admitted&&s.modelCursor<s.modelQueue.size()) {
            // Resolve definitions, not assets, at most one outfit per frame.
            // Scheduled after a successful automatic or manual catalog read.
            try{auto model=s.native.ResolveModelAssets(s.modelQueue[s.modelCursor]);model.costumeId=s.modelQueue[s.modelCursor].body;model.headId=s.modelQueue[s.modelCursor].head;AddDescriptorResources(next.catalog,model);next.catalog.models.push_back(std::move(model));}
            catch(const std::exception& e){if(s.modelFailures++<3)Log(s,std::string("Model definition resolve skipped: ")+e.what(),GAKU_LOG_WARNING);}
            ++s.modelCursor;
            next.catalog.notice="目录已读取；模型资源解析 "+std::to_string(s.modelCursor)+"/"+std::to_string(s.modelQueue.size())+"；资源定义不代表已加载人物";
            if(s.modelCursor==s.modelQueue.size())Log(s,"Model definitions complete: resolved="+std::to_string(next.catalog.models.size())+" skipped="+std::to_string(s.modelFailures));
        }
        // Persist the final Octo result once its bounded scan completes.
        if(s.desktopResourceScan&&s.native.ResourceScanActive()&&!s.native.Busy()){
            s.native.StepResourceScan(next.catalog,true);
            if(!s.native.ResourceScanActive()){
                s.desktopResourceScan=false;
                if(next.catalog.resourceNotice.find("底层资源目录完成")==0)++next.catalog.revision;
            }
        }
        if(next.admitted&&s.sceneRequested&&now>=s.nextScan){next.actors=s.native.ScanScene();s.native.PruneWearables(next.actors);s.nextScan=now+std::chrono::milliseconds(500);}
    } catch(const std::exception& e){s.native.notice=e.what();Log(s,e.what(),GAKU_LOG_WARNING);}
    s.native.EndFrame();
    publish();
}
static void RefreshMotionAssetsFromDesktop(State& s,const UiSnapshot& snapshot) {
    const auto request=s.motionAssetRequest.load();
    if(!snapshot.inLive||!request)return;
    const auto now=std::chrono::steady_clock::now();
    if(now<s.nextMotionAssetPoll)return;
    s.nextMotionAssetPoll=now+std::chrono::milliseconds(500);
    {std::lock_guard<std::mutex> lock(s.mutex);if(s.motionAssetCaptured==request)return;}
    MotionWebPanel panel;
    if(!s.host.queryService||!Query(s,"gakumotion.web-panel/v1",panel)||!panel.handleMessage)return;
    const auto fork=MotionWebRequest(panel,"fork.get");
    if(!fork.is_object()||!fork.value("viewing",false)||!fork.contains("session")||!fork.contains("owner"))return;
    if(s.motionAssetStarted!=request||s.motionAssetOwner!=fork["owner"]||s.motionAssetSession!=fork["session"]) {
        const auto props=MotionWebRequest(panel,"fork.command",{{"action","stage.propsScan"},{"session",fork["session"]},{"owner",fork["owner"]}});
        const auto stage=MotionWebRequest(panel,"stage.scan");
        if(!props.is_object()||!stage.is_object())return;
        s.motionAssetStarted=request;s.motionAssetOwner=fork["owner"];s.motionAssetSession=fork["session"];
        s.motionAssetReadyAt=now+std::chrono::milliseconds(1000);
        return;
    }
    if(now<s.motionAssetReadyAt||fork.value("propsScanning",false)||!fork.contains("props")||!fork["props"].is_array())return;
    const auto motion=MotionWebRequest(panel,"state.get");
    if(!motion.is_object()||!motion.contains("stage")||!motion["stage"].is_object()||
        !motion.contains("stageNodes")||!motion["stageNodes"].is_array())return;
    // Motion identifies the presenter's owning scene, Actors displays the
    // active Unity scene (which can be an additive Live environment).
    const auto motionScene=motion["stage"].value("sceneName",std::string{});
    if(motionScene!="Live"&&motionScene!=snapshot.activeSceneName)return;
    std::lock_guard<std::mutex> lock(s.mutex);
    if(s.snapshot.inLive&&s.snapshot.activeSceneName==snapshot.activeSceneName&&s.motionAssetRequest.load()==request){
        s.motionAssetSnapshot={{"nodes",motion["stageNodes"]},{"props",fork["props"]}};
        s.motionAssetScene=snapshot.activeSceneName;
        s.motionAssetCaptured=request;
    }
}
static std::filesystem::path ModuleDirectory(HMODULE module) {
    std::wstring buffer(MAX_PATH,L'\0');
    for(;;) {
        const DWORD length=GetModuleFileNameW(module,buffer.data(),static_cast<DWORD>(buffer.size()));
        if(length==0)return {};
        if(length<buffer.size()){buffer.resize(length);return std::filesystem::path(buffer).parent_path();}
        if(buffer.size()>=32768)return {};
        buffer.resize(buffer.size()*2);
    }
}
static std::filesystem::path ResolveDesktopClientPath() {
    std::vector<std::filesystem::path> candidates;
    HMODULE selfModule{};
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&ResolveDesktopClientPath),&selfModule)) {
        const auto dllDir=ModuleDirectory(selfModule);
        if(!dllDir.empty()) {
            candidates.push_back(dllDir/".."/".."/"GakuActors"/"GakuActors.Desktop.exe");
            candidates.push_back(dllDir/"GakuActors.Desktop.exe");
        }
    }
    const auto hostDir=ModuleDirectory(nullptr);
    if(!hostDir.empty())candidates.push_back(hostDir/"GakuActors"/"GakuActors.Desktop.exe");
    std::error_code ec;
    for(const auto& candidate:candidates) {
        if(std::filesystem::is_regular_file(candidate,ec)) {
            const auto canonical=std::filesystem::weakly_canonical(candidate,ec);
            return ec?candidate:canonical;
        }
        ec.clear();
    }
    return {};
}
static void LaunchDesktopClient(State& s) {
    const auto exePath=ResolveDesktopClientPath();
    if(exePath.empty()) {
        s.desktopLaunchStatus="未找到桌面客户端（GakuActors\\GakuActors.Desktop.exe）。";
        Log(s,"Desktop client executable not found",GAKU_LOG_WARNING);
        return;
    }
    const auto workDir=exePath.parent_path();
    std::wstring commandLine=L"\""+exePath.wstring()+L"\"";
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exePath.c_str(),commandLine.data(),nullptr,nullptr,FALSE,0,nullptr,workDir.c_str(),&si,&pi)) {
        const DWORD error=GetLastError();
        s.desktopLaunchStatus="启动桌面客户端失败（错误码 "+std::to_string(error)+"）。";
        Log(s,"Failed to launch desktop client, error="+std::to_string(error),GAKU_LOG_WARNING);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    s.desktopLaunchStatus="已启动桌面客户端。";
    Log(s,"Launched desktop client");
}
static void DesktopImpl(void* context) {
    auto& s=*static_cast<State*>(context);if(s.stopped||!s.desktop.bind)return;
    const GakuImGuiAbi abi{IMGUI_VERSION_NUM,sizeof(ImGuiIO),sizeof(ImGuiStyle),sizeof(ImDrawVert),sizeof(ImDrawIdx),sizeof(ImWchar)};
    GakuDesktopUiBinding binding{};
    if(s.desktop.bind(&abi,sizeof(binding),&binding)!=GAKU_OK||!binding.imguiContext||!binding.alloc||!binding.free)return;
    ImGui::SetAllocatorFunctions(binding.alloc,binding.free,binding.allocatorUserData);
    auto* previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(static_cast<ImGuiContext*>(binding.imguiContext));
    s.freeCamera.SetTextInput(ImGui::GetIO().WantTextInput);
    struct RestoreContext {ImGuiContext* value;~RestoreContext(){ImGui::SetCurrentContext(value);}} restore{previous};
    UiSnapshot snapshot;std::string legacyId,legacyBody,legacyBodyStatus,legacyHead,legacyHeadStatus;uint64_t legacyRevision{};
    {std::lock_guard<std::mutex> lock(s.mutex);snapshot=s.snapshot;legacyRevision=s.legacyThumbnailRevision;
        if(legacyRevision!=s.ui.ThumbnailRevision()){legacyId=s.legacyThumbnailId;legacyBody=s.legacyThumbnailData;legacyBodyStatus=s.legacyThumbnailStatus;legacyHead=s.legacyHeadData;legacyHeadStatus=s.legacyHeadStatus;}}
    RefreshMotionAssetsFromDesktop(s,snapshot);
    if(legacyRevision!=s.ui.ThumbnailRevision())s.ui.SetThumbnail(legacyRevision,legacyId,legacyBody,legacyBodyStatus,legacyHead,legacyHeadStatus);
    // Render the embedded tools in the loader panel.
    ImGui::TextUnformatted("GakuActors · 场景资源管理");
    ImGui::TextWrapped("%s",snapshot.admissionNotice.c_str());
    s.facePanel.draw(s.faceTuning);
    if(ImGui::Button(s.dialogOpen?"收起模型界面":"模型界面")){s.dialogOpen=!s.dialogOpen;s.preLiveDialogOpen=false;}
    ImGui::SameLine();ImGui::BeginDisabled(!snapshot.runtime);
    if(ImGui::Button(s.preLiveDialogOpen?"收起 Live 入场前换装":"Live 入场前换装")){s.preLiveDialogOpen=!s.preLiveDialogOpen;s.dialogOpen=false;}
    ImGui::EndDisabled();
    ImGui::SameLine();
    if(ImGui::Button("打开桌面客户端")){LaunchDesktopClient(s);}
    if(!s.desktopLaunchStatus.empty())ImGui::TextWrapped("%s",s.desktopLaunchStatus.c_str());
    ImGui::TextWrapped("人物目录与头身预设；独立加载默认关闭，可显式启用实验。");
    if(s.dialogOpen) {
        ImGui::Separator();
        ImGui::TextUnformatted("场景资源管理 · 模型界面");
        s.ui.Draw(snapshot);
    }
    if(s.preLiveDialogOpen) {
        s.preLiveUiSeenMs.store(MonotonicMs(),std::memory_order_release);
        ImGui::Separator();
        ImGui::TextUnformatted("Live 入场前换装");
        s.ui.DrawPreLive(snapshot);
    }
    if(!s.preLiveDialogOpen)s.preLiveUiSeenMs.store(0,std::memory_order_release);
    if(!s.ui.commands.empty()) {
        std::lock_guard<std::mutex> lock(s.mutex);
        for(auto& cmd:s.ui.commands)if(s.commands.size()<128) {
            if(cmd.action==Action::LoadThumbnail){s.legacyThumbnailId=cmd.preset.id;s.legacyThumbnailData.clear();s.legacyHeadData.clear();s.legacyThumbnailStatus="读取中";s.legacyHeadStatus="读取中";++s.legacyThumbnailRevision;}
            QueueCommand(s,std::move(cmd));
        }
        s.ui.commands.clear();
    }
}
static void ShutdownImpl(void* context) {
    auto& s=*static_cast<State*>(context);s.stopped=true;
    s.renderInspections.stop();
    s.tickInspections.stop();
    if(s.poseBound){s.poseService.detach(s.poseService.context);s.poseBound=false;}
    GakuAutoToolsRegistryV1 registry{};
    if(Query(s,GAKU_SERVICE_AUTOTOOLS_REGISTRY,registry)&&registry.unregisterOwner)
        registry.unregisterOwner(registry.context,"gakuactors");
    s.freeCamera.Shutdown();
    if(s.cameraHandoffRequested&&s.cameraHandoff.request)s.cameraHandoff.request(0);
    s.desktopListener.Stop();
    s.musicListener.Stop();
    s.stageHook.Shutdown();
    if(s.photoHandoff&&s.handoff.request)s.handoff.request(0);
    s.preLiveHook.Shutdown();
#ifdef GKMS_ACTORS_INTEGRATED
    VertexStream::shutdown();
#endif
    if(setupTarget&&s.hooks.release&&s.hooks.release(s.hooks.context,setupTarget)==GAKU_OK)setupTarget=nullptr;
    for(auto& target:uniformTargets)if(target&&s.hooks.release&&s.hooks.release(s.hooks.context,target)==GAKU_OK)
        target=nullptr;
    if(s.hotkeys.unregisterHotkey)s.hotkeys.unregisterHotkey(s.hotkeys.context,"show-actors");
    try{s.pmx.Shutdown();}catch(...){}
    try{s.native.Shutdown();}catch(...){}
}
static void BoundaryError(const char* message) noexcept {
    if(state.log.write)state.log.write(state.log.context,GAKU_LOG_ERROR,message);
}
static GakuStatus Activate(const GakuHostApi* host,void** output) noexcept {
    try{return ActivateImpl(host,output);}catch(...){BoundaryError("[GakuActors] Activation failed");return GAKU_E_INTERNAL;}
}
static void RuntimeReady(void* context) noexcept {
    try{RuntimeReadyImpl(context);}catch(...){state.ready=false;BoundaryError("[GakuActors] Runtime resolution failed");}
}
static void Tick(void* context,float delta) noexcept {
    try{
#ifdef GKMS_ACTORS_INTEGRATED
        VertexStream::Writes::boundary();
        if(state.cameraCoreActivated&&state.cameraCore.onTick)state.cameraCore.onTick(state.cameraCoreState,delta);
#endif
        TickImpl(context,delta);
    }catch(...){state.native.EndFrame();BoundaryError("[GakuActors] Unity callback failed");}
}
static void ActorTick(void* context,void* actor,float delta) noexcept {
    try{ActorTickImpl(context,actor,delta);}catch(...){state.gate.Reset();}
}
static void Desktop(void* context) noexcept {
    try{DesktopImpl(context);}catch(...){BoundaryError("[GakuActors] Desktop callback failed");}
}
static void Shutdown(void* context) noexcept {
    try{ShutdownImpl(context);}catch(...){BoundaryError("[GakuActors] Shutdown cleanup failed");}
#ifdef GKMS_ACTORS_INTEGRATED
    try{if(state.cameraCoreActivated&&state.cameraCore.shutdown)state.cameraCore.shutdown(state.cameraCoreState);}catch(...){BoundaryError("[GakuActors] Camera shutdown failed");}
#endif
}
}
extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_Query(uint32_t version,uint32_t bytes,GakuPluginDescriptor* output) {
    if(version!=GAKU_ABI_VERSION)return GAKU_E_VERSION;
    if(!output)return GAKU_E_INVALID_ARGUMENT;if(bytes<sizeof(*output))return GAKU_E_SIZE;
    *output={1,sizeof(*output),"gakuactors","GakuActors · 场景资源管理",GAKUACTORS_VERSION,
        GakuActors::Activate,GakuActors::RuntimeReady,GakuActors::Tick,GakuActors::ActorTick,GakuActors::Desktop,GakuActors::Shutdown};
    return GAKU_OK;
}
