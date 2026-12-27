#include "PresetStore.hpp"
#include "NativeApi.hpp"
#include "FreeCamera.hpp"
#include "ActorUi.hpp"
#include <cassert>
#include <iostream>
#include <source_location>
#include "native_boundary_tests.hpp"
#include "SceneGate.hpp"
#include "ModelReadiness.hpp"
#include "ResourceOwnership.hpp"
#include "StageLoadHook.hpp"
#include "StageChoiceStore.hpp"
#include "InspectionQueue.hpp"
#include <thread>
#include "DesktopProtocol.hpp"
#include "DesktopTransport.hpp"
#include "ActorModelAssets.hpp"
#include "CatalogStartupRead.hpp"
#include "PmxPreview.hpp"
#include "GripChannels.hpp"

namespace GakuActors {
struct StageLoadHookTestAccess {
    static inline bool failRelease{};static inline int releases{};
    static GakuStatus Release(void*,void*){++releases;return failRelease?GAKU_E_CONFLICT:GAKU_OK;}
    template<class Check> static void Run(Check check) {
        StageLoadHook hook;hook.hooks_.release=Release;hook.target_=reinterpret_cast<void*>(1);
        hook.enabled_=true;hook.choice_=3;releases=0;failRelease=true;
        check(!hook.Select(0)&&hook.enabled_.load()&&hook.choice_.load()==3&&hook.target_!=nullptr);
        failRelease=false;check(hook.Select(0)&&!hook.enabled_.load()&&hook.choice_.load()==0&&hook.target_==nullptr);
        check(releases==2);
    }
};
}

int main() {
    using namespace GakuActors;
    int checks=0;auto check=[&](bool result,std::source_location loc=std::source_location::current()){++checks;if(!result){std::cerr<<"failed check "<<checks<<" at "<<loc.file_name()<<":"<<loc.line()<<"\n";std::abort();}};
    {
        using namespace std::chrono_literals;
        using Round=GripChannels::Discovery;
        auto start=Round::Time{}+5s;
        Round::Time deadline{};
        std::array<Round::Time,5> next{};
        Round deferred(deadline,start);
        check(deadline==Round::Time{}); // no eligible sample in the early tick
        for(int i=0;i<5;++i){
            Round join(deadline,start+i*31ms);
            check(join.due(next[i],false));
            check(deadline==start+250ms);
        }
        Round quiet(deadline,start+190ms);
        for(auto& slot:next)check(!quiet.due(slot,false));
        check(quiet.due(next[4],true)); // lost the stage prop, retry immediately
        check(deadline==start+250ms);
        int scans=0;
        for(int i=1;i<=40;++i){
            Round early(deadline,start+i*250ms);
            Round render(deadline,start+i*250ms);
            bool scan=false;
            for(int j=0;j<5;++j){
                if(j==0&&i==7)continue; // temporarily hidden
                if(j==1&&i==8)continue; // already bound
                auto& slot=next[j];
                check(render.due(slot,false));
                check(slot==start+(i+1)*250ms);
                if(!scan){scan=true;++scans;}
            }
            Round later(deadline,start+i*250ms+1ms);
            check(!later.due(next[3],false));
        }
        check(scans==40);
        check(Round(deadline,start+11s).due(next[0],false));
    }
    {
        SnapshotStorage storage;
        UiSnapshot shown;
        shown.catalog.resources.push_back({"ch","body","same","stage","first"});
        shown.catalog.revision=8;
        auto next=storage.copy(shown);
        next.catalog.resources[0].bundle="second";
        next.notice="added during enrichment";
        check(shown.catalog.resources[0].bundle=="first");
        storage.publish(shown,std::move(next));
        auto fresh=storage.copy(shown);
        check(fresh.catalog.revision==8&&fresh.catalog.resources[0].bundle=="second");
        check(fresh.notice==shown.notice);
        fresh.catalog.resources.clear();
        check(shown.catalog.resources.size()==1);
        storage.publish(shown,std::move(fresh));
        check(storage.copy(shown).catalog.resources.empty());
        shown.catalog.resources.resize(127);
        check(storage.copy(shown).catalog.resources.size()==127);
    }
    {
        using namespace std::chrono_literals;
        InspectionQueue tick,render;
        const auto main=std::this_thread::get_id();
        int pose=1;
        auto read=[&]()->Json{check(std::this_thread::get_id()==main);return pose;};
        auto waitPending=[&](const InspectionQueue& q){
            const auto end=std::chrono::steady_clock::now()+2s;
            while(!q.pending()&&std::chrono::steady_clock::now()<end)std::this_thread::yield();
            check(q.pending());
        };
        auto request=std::async(std::launch::async,[&]{return render.request(read);});
        waitPending(render);
        tick.runOne();
        check(request.wait_for(0ms)==std::future_status::timeout);
        pose=2;
        render.runOne();
        check(request.get()==2&&!render.pending());
        check(render.request(read,0ms)["error"]=="inspection_timeout");
        check(!render.pending());
        auto cancel=std::async(std::launch::async,[&]{return render.request(read);});
        waitPending(render);
        render.stop();
        check(cancel.get()["error"]=="shutting_down");
        check(render.request(read)["error"]=="shutting_down");
    }
    {
        SpawnRigPeers peers;
        int a{},b{};
        peers.Observe(nullptr);
        peers.Observe(&a);
        check(!peers.MissingBinding(nullptr));
        peers.Observe(&a);
        check(peers.MissingBinding(nullptr)==&a);
        check(!peers.MissingBinding(&b));
        peers.Observe(&b);
        peers.Observe(&a);
        check(!peers.MissingBinding(nullptr));
    }
    CatalogStartupRead startup;
    check(startup.Pending()&&!startup.Due(false,false,1000));
    check(!startup.Due(true,true,1100)&&!startup.Due(true,false,1200));
    check(!startup.Due(true,false,1949)&&startup.Due(true,false,1950));
    startup.Begin();
    check(!startup.Pending()&&!startup.Due(true,false,99999));
    check(!startup.Due(false,false,100000)&&!startup.Due(true,false,100751));
    CatalogStartupRead busyStartup;check(!busyStartup.Due(true,false,10));
    check(!busyStartup.Due(true,true,800)&&!busyStartup.Due(true,false,1000));
    check(!busyStartup.Due(true,false,1749)&&busyStartup.Due(true,false,1750));
    check(CatalogStartupRead::NotReady("[MasterManager] not found master db file. masterType:[ Character ]"));
    check(CatalogStartupRead::NotReady("游戏服装目录尚未就绪"));
    check(!CatalogStartupRead::NotReady("游戏目录排序参数不匹配"));
    uint64_t retryTime=1750;
    for(unsigned delay:{1000,2000,4000,8000,8000}){
        busyStartup.Begin();
        busyStartup.Retry(retryTime);
        retryTime+=delay;
        check(!busyStartup.Due(true,false,retryTime-1)&&busyStartup.Due(true,false,retryTime));
    }
    check(!busyStartup.Due(false,false,retryTime)&&!busyStartup.Due(true,false,retryTime+1));
    check(!busyStartup.Due(true,true,retryTime+800)&&!busyStartup.Due(true,false,retryTime+900));
    check(busyStartup.Due(true,false,retryTime+1650));
    busyStartup.Begin();
    check(!busyStartup.Pending()&&!busyStartup.Due(true,false,retryTime+99999));
    check(ShouldObservePreLive(false,1000,2000));
    check(!ShouldObservePreLive(true,1000,2000));
    check(!ShouldObservePreLive(false,0,2000));
    check(!ShouldObservePreLive(false,1000,4001));
    check(!ShouldObservePreLive(false,2000,1000));
    check(PreLiveEffectiveCharacter("hski","")=="hski");
    check(PreLiveEffectiveCharacter("hski","fktn")=="fktn");
    Catalog preLiveCatalog;preLiveCatalog.characters.push_back({"hski","咲季",false});
    std::vector<Preset> preLivePresets(2);preLivePresets[0].character="hski";preLivePresets[1].character="fktn";
    const auto categoryChoices=PreLiveCharacterChoices(preLiveCatalog,preLivePresets);
    check(categoryChoices.size()==2&&categoryChoices[0].name=="咲季"&&categoryChoices[1].id=="fktn");
    const std::vector<std::string> initialAssets{"prop-before","body-a","face-a","prop-between","hair-a"};
    const std::array<std::string,3> originalParts{"body-a","face-a","hair-a"},newParts{"body-b","face-b","hair-b"};
    std::vector<std::string> swapped;
    check(ReplaceActorModelAssets(initialAssets,originalParts,newParts,swapped));
    check(swapped==std::vector<std::string>({"prop-before","body-b","face-b","prop-between","hair-b"}));
    std::vector<std::string> restored;
    check(ReplaceActorModelAssets(swapped,newParts,originalParts,restored)&&restored==initialAssets);
    auto duplicateAssets=initialAssets;duplicateAssets.push_back("body-a");
    restored={"unchanged"};check(!ReplaceActorModelAssets(duplicateAssets,originalParts,newParts,restored)&&restored==std::vector<std::string>({"unchanged"}));
    check(!ReplaceActorModelAssets(initialAssets,{"body-a","body-a","hair-a"},newParts,restored));
    check(!ReplaceActorModelAssets(initialAssets,originalParts,{"body-b","","hair-b"},restored));
    check(!ReplaceActorModelAssets(initialAssets,{"missing","face-a","hair-a"},newParts,restored));
    check(!ReplaceActorModelAssets(initialAssets,originalParts,{"prop-before","face-b","hair-b"},restored));
    check(ModelRecoveryPermitted(true,false,false,true,true));
    check(!ModelRecoveryPermitted(false,false,false,true,true));
    check(!ModelRecoveryPermitted(true,true,false,true,true));
    check(!ModelRecoveryPermitted(true,false,true,true,true));
    check(!ModelRecoveryPermitted(true,false,false,false,true));
    check(!ModelRecoveryPermitted(true,false,false,true,false));
    DesktopTransport transport;std::string transportError;
    check(!transport.Start(L"Z:\\definitely-missing-gakuactors-test.exe",[](const std::string&){return std::string("{}");},transportError));
    check(!transport.Running()&&!transportError.empty());transport.Stop();
    check(!MotionResourceDetected(false,false,false));
    check(MotionResourceDetected(true,false,false));
    check(MotionResourceDetected(false,true,false));
    check(MotionResourceDetected(false,false,true));
    check(!MotionResourceConflict(false,false,false));
    check(MotionResourceConflict(true,false,false));
    check(MotionResourceConflict(true,true,false));
    check(!MotionResourceConflict(true,true,true));
    check(ResourceMayAutoEnable(true,false,false,false));
    check(!ResourceMayAutoEnable(false,false,false,false));
    check(!ResourceMayAutoEnable(true,true,false,false));
    check(!ResourceMayAutoEnable(true,false,true,false));
    check(!ResourceMayAutoEnable(true,false,false,true));
    SceneActor yawActor;check(desktop_protocol::ActorYaw(yawActor)==0.0);
    yawActor.rotation[1]=0.70710678f;yawActor.rotation[3]=0.70710678f;
    check(std::fabs(desktop_protocol::ActorYaw(yawActor).get<double>()-90.0)<0.01);
    yawActor.rotation[1]=-0.70710678f;
    check(std::fabs(desktop_protocol::ActorYaw(yawActor).get<double>()-270.0)<0.01);
    ResourceSession session;session.Reset(-50);
    ResourceIdentity resource{session.generation,-50,-101,-201};
    check(session.Accept(resource));
    ResourceChange hidden{resource,true,false};
    check(hidden.Decide(resource,false)==RestoreDecision::RestoreOriginal);
    check(hidden.Decide(resource,true)==RestoreDecision::AlreadyRestored);
    auto reusedResource=resource;reusedResource.owner=-102;
    check(hidden.Decide(reusedResource,false)==RestoreDecision::RejectIdentity);
    reusedResource=resource;reusedResource.object=-202;
    check(hidden.Decide(reusedResource,false)==RestoreDecision::RejectIdentity);
    reusedResource=resource;reusedResource.property=1;
    check(hidden.Decide(reusedResource,false)==RestoreDecision::RejectIdentity);
    session.Reset(-50);
    check(!session.Accept(resource));
    reusedResource=resource;reusedResource.generation=session.generation;
    check(hidden.Decide(reusedResource,false)==RestoreDecision::RejectIdentity);
    session.Reset(0);check(!session.Accept(reusedResource));
    struct ResourceBackend {
        ResourceIdentity identity;bool value{true},readable{true},failWrite{};
        bool Read(const ResourceIdentity& id,bool& out) {
            if(!readable||!SameResource(identity,id))return false;out=value;return true;
        }
        bool Write(const ResourceIdentity& id,bool v) {
            if(!SameResource(identity,id))return false;
            value=v;return !failWrite; // simulate a setter failing after a partial write
        }
    } backend{resource};
    ResourceChanges changes;backend.failWrite=true;
    check(!changes.Apply(backend,resource,false));
    check(!backend.value&&changes.Size()==1);
    backend.identity.owner=-102;check(!changes.Restore(backend));
    check(changes.Size()==1&&!backend.value);
    backend.identity=resource;backend.failWrite=false;
    check(changes.Restore(backend)&&backend.value&&changes.Size()==0);
    check(changes.Apply(backend,resource,false)&&changes.Size()==1);
    check(!changes.Apply(backend,resource,false));
    check(changes.Restore(backend)&&backend.value);
    check(changes.Apply(backend,resource,true)&&changes.Size()==0);
    check(changes.Apply(backend,resource,false));
    backend.readable=false;check(!changes.Restore(backend)&&changes.Size()==1);
    backend.readable=true;backend.value=true; // game restored the bit itself
    check(changes.Restore(backend)&&changes.Size()==0&&backend.value);
    Preset normal{"user-1","咲季 · 制服","hski","hski-cstm-0000","costume_head_hski-hair-0000"};std::string error;
    UiSnapshot wire;wire.admitted=true;wire.presets.push_back(normal);
    SceneActor observed;observed.instance=-4;observed.bodyAsset="body-a";observed.faceAsset="face-b";observed.hairAsset="hair-c";wire.actors.push_back(observed);
    wire.resources.push_back({SceneResourceKind::Prop,-12,-12,-7,9,"道具",false});
    Command decoded{Action::Reload};
    auto request=[](const Json& value){return value.dump();};
    wire.activeSceneName="LiveStage";check(desktop_protocol::Snapshot(wire)["active_scene_name"]=="LiveStage");
    check(desktop_protocol::Snapshot(wire)["presets"].size()==1);
    check(desktop_protocol::Snapshot(wire)["catalog_auto_pending"]==true);
    wire.catalogAutoPending=false;check(desktop_protocol::Snapshot(wire)["catalog_auto_pending"]==false);
    wire.liveModels.push_back({-4,"人物","body-a","face-a","hair-a","已构建"});
    const auto liveWire=desktop_protocol::Snapshot(wire)["live_models"];
    check(liveWire.size()==1&&liveWire[0]["body"]=="body-a"&&liveWire[0]["face"]=="face-a"&&liveWire[0]["hair"]=="hair-a"&&liveWire[0]["status"]=="已构建");
    const auto actorWire=desktop_protocol::Snapshot(wire)["actors"][0];
    check(actorWire["bodyAsset"]=="body-a"&&actorWire["faceAsset"]=="face-b"&&actorWire["hairAsset"]=="hair-c");
    wire.actors[0].scene=-7;wire.actors[0].uniqueId="actor-one";wire.actors[0].identityValid=true;
    wire.catalog.resources.push_back({"hski","body","body-b","",""});
    wire.catalog.resources.push_back({"hski","face","face-new","",""});
    wire.catalog.resources.push_back({"hski","hair","hair-new","",""});
    check(!desktop_protocol::Decode(request({{"version",1},{"action","apply_actor_model"},{"instance",-4},{"scene",-7},{"unique","actor-one"},{"body","body-b"},{"face","face-new"},{"hair","hair-new"}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","apply_actor_model"},{"instance",-4},{"scene",-7},{"unique","wrong"},{"body","body-b"},{"face","face-new"},{"hair","hair-new"}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","apply_actor_model"},{"instance",-4},{"scene",-7},{"unique","actor-one"},{"body","unknown"},{"face","face-new"},{"hair","hair-new"}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","restore_actor_model"},{"instance",-4},{"scene",-7},{"unique","actor-one"}}),wire,decoded));
    wire.actors[0].modelRestorable=true;
    check(!desktop_protocol::Decode(request({{"version",1},{"action","restore_actor_model"},{"instance",-4},{"scene",-7},{"unique","actor-one"}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","scan"}}),wire,decoded)&&decoded.action==Action::Scan);
    check(desktop_protocol::Decode(request({{"version",1},{"action","read_pre_live_catalog"}}),wire,decoded)&&decoded.action==Action::ReadDesktopCatalog);
    wire.runtime=true;wire.preLiveCatalogStatus="catalog result";wire.preLiveCatalogRevision=7;const auto catalogWire=desktop_protocol::Snapshot(wire);
    check(catalogWire["runtime"]==true&&catalogWire["prelive_catalog_status"]=="catalog result"&&catalogWire["prelive_catalog_revision"]==7);
    check(!desktop_protocol::Decode(request({{"version",2},{"action","scan"}}),wire,decoded));
    check(!desktop_protocol::Decode(std::string(desktop_protocol::kMaxRequestBytes+1,'x'),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","spawn"},{"preset_id",normal.id},{"instance",-4}}),wire,decoded)&&decoded.preset.id==normal.id);
    for(int mask:{-1,0,1,15,16,17,29,31,32}){
        auto apply=request({{"version",1},{"action","wear_outfit"},{"instance",-4},{"scene",100},{"unique","native"},{"external_id","donor"},{"wear_mask",mask}});
        check(desktop_protocol::Decode(apply,wire,decoded)==(mask>=16&&mask<=31));
        auto spawn=request({{"version",1},{"action","spawn_outfit"},{"preset_id",normal.id},{"instance",-4},{"external_id",mask?"donor":""},{"wear_mask",mask}});
        check(desktop_protocol::Decode(spawn,wire,decoded)==(mask>=0&&mask<=31));
        if(mask>=0&&mask<=31)check(decoded.action==Action::Spawn&&decoded.wearMask==mask&&decoded.preset.id==normal.id);
    }
    check(!desktop_protocol::Decode(request({{"version",1},{"action","spawn_outfit"},{"preset_id",normal.id},{"instance",-4},{"external_id","../bad"},{"wear_mask",29}}),wire,decoded));
    auto mixed=Json{{"version",1},{"action","spawn_outfit"},{"preset_id",normal.id},{"instance",-4},
        {"external_id","face"},{"wear_mask",192},{"face_card","face"},{"hair_card","hair"},{"headPermille",1100}};
    check(desktop_protocol::Decode(mixed.dump(),wire,decoded)&&decoded.faceCard=="face"&&decoded.hairCard=="hair"&&decoded.preset.headPermille==1100);
    auto slots=mixed;
    slots["wear_mask"]=207;slots["accessory_cards"]={"hat","glasses","ear","face"};
    check(desktop_protocol::Decode(slots.dump(),wire,decoded)&&decoded.accessoryCards[2]=="ear");
    slots["wear_mask"]=206;check(!desktop_protocol::Decode(slots.dump(),wire,decoded));
    slots["accessory_cards"][0]="";check(desktop_protocol::Decode(slots.dump(),wire,decoded));
    slots["accessory_cards"][1]="../bad";check(!desktop_protocol::Decode(slots.dump(),wire,decoded));
    slots["accessory_cards"]={"","eyes"};check(!desktop_protocol::Decode(slots.dump(),wire,decoded));
    mixed["hair_card"]="../other";check(!desktop_protocol::Decode(mixed.dump(),wire,decoded));
    mixed["hair_card"]="hair";mixed["headPermille"]=1301;check(!desktop_protocol::Decode(mixed.dump(),wire,decoded));
    for(int mask:{-1,0,1,2,4,8,13,15,16}){
        auto wear=request({{"version",1},{"action","wear"},{"instance",-4},{"scene",100},{"unique","native"},{"external_id","donor"},{"wear_mask",mask}});
        bool valid=mask>=1&&mask<=15;
        check(desktop_protocol::Decode(wear,wire,decoded)==valid);
        if(valid)check(decoded.action==Action::Wear&&decoded.wearMask==mask&&decoded.actorUnique=="native");
        check(desktop_protocol::Decode(request({{"version",1},{"action","spawn_wearing"},{"preset_id",normal.id},{"instance",-4},{"external_id","donor"},{"wear_mask",mask}}),wire,decoded)==valid);
    }
    check(desktop_protocol::Decode(request({{"version",1},{"action","take_off"},{"instance",-4},{"scene",100},{"unique","native"}}),wire,decoded)&&decoded.action==Action::TakeOff&&!decoded.wearMask);
    check(!desktop_protocol::Decode(request({{"version",1},{"action","wear"},{"instance",-4},{"scene",100},{"unique","native"},{"external_id","../bad"},{"wear_mask",1}}),wire,decoded));
    for(const auto& id:{"01_SCSP","02_MLTD","03_CGSS","04_UMA"}){
        check(desktop_protocol::Decode(request({{"version",1},{"action","spawn_external"},{"preset_id",normal.id},{"instance",-4},{"external_id",id}}),wire,decoded)&&decoded.externalId==id&&decoded.action==Action::Spawn);
    }
    for(const auto& id:{"","..","../bad","C:\\bad","a/b","x.json"})
        check(!desktop_protocol::Decode(request({{"version",1},{"action","spawn_external"},{"preset_id",normal.id},{"instance",-4},{"external_id",id}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","spawn"},{"preset_id",normal.id},{"instance",-4}}),wire,decoded)&&decoded.externalId.empty());
    check(!desktop_protocol::Decode(request({{"version",1},{"action","spawn"},{"preset_id","unknown"},{"instance",-4}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","load_thumbnail"},{"preset_id",normal.id}}),wire,decoded)&&decoded.action==Action::LoadThumbnail);
    check(!desktop_protocol::Decode(request({{"version",1},{"action","load_thumbnail"},{"preset_id","unknown"}}),wire,decoded));
    wire.catalog.bodies.push_back({"body-1","制服","hski","body-asset",false,"native-body-icon"});
    wire.catalog.heads.push_back({"head-1","发型","hski","hair-asset",true,"native-head-icon","face-asset"});
    check(desktop_protocol::Snapshot(wire)["heads"][0]["face_resource"]=="face-asset");
    check(desktop_protocol::Decode(request({{"version",1},{"action","load_part_thumbnail"},{"kind","body"},{"part_id","body-1"}}),wire,decoded)&&decoded.action==Action::LoadThumbnail&&decoded.preset.body=="body-1"&&decoded.preset.id=="part:body:body-1");
    check(desktop_protocol::Decode(request({{"version",1},{"action","load_part_thumbnail"},{"kind","head"},{"part_id","head-1"}}),wire,decoded)&&decoded.preset.head=="head-1"&&decoded.preset.body.empty());
    check(!desktop_protocol::Decode(request({{"version",1},{"action","load_part_thumbnail"},{"kind","body"},{"part_id","head-1"}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","load_part_thumbnail"},{"kind","texture"},{"part_id","arbitrary-name"}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","load_part_thumbnail"},{"kind","body"},{"part_id",42}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","move"},{"instance",-4},{"position",{1,2,3}}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","reset_yaw"},{"instance",-4}}),wire,decoded)&&decoded.action==Action::ResetYaw);
    check(desktop_protocol::Decode(request({{"version",1},{"action","live_pause"},{"enabled",true}}),wire,decoded)&&decoded.action==Action::SetLivePause&&decoded.instance==1);
    check(!desktop_protocol::Decode(request({{"version",1},{"action","live_pause"},{"enabled",1}}),wire,decoded));
    check(!desktop_protocol::Decode(request({{"version",1},{"action","move"},{"instance",-4},{"position",{1,2,10001}}}),wire,decoded));
    check(desktop_protocol::Decode(request({{"version",1},{"action","hide_resource"},{"kind",1},{"scene",-7},{"instance",-12},{"generation",9},{"hidden",true}}),wire,decoded)&&decoded.resource.name=="道具");
    check(!desktop_protocol::Decode(request({{"version",1},{"action","hide_resource"},{"kind",1},{"scene",-7},{"instance",-12},{"generation",10},{"hidden",true}}),wire,decoded));
    wire.resources[0].locked=true;
    check(!desktop_protocol::Decode(request({{"version",1},{"action","hide_resource"},{"kind",1},{"scene",-7},{"instance",-12},{"generation",9},{"hidden",true}}),wire,decoded));
    check(ValidatePreset(normal,error));
    {
        Preset copy;auto headWire=PresetJson(normal);headWire.erase("headPermille");
        check(ReadPreset(headWire,copy,error)&&copy.headPermille==1000);
        for(int n:{750,985,1127,1300}){
            headWire["headPermille"]=n;
            check(ReadPreset(headWire,copy,error)&&PresetJson(copy)==headWire);
        }
        for(const auto& bad:Json::array({749,1301,1000.1,"1100",nullptr,4294968296ULL})){
            headWire["headPermille"]=bad;check(!ReadPreset(headWire,copy,error));
        }
    }
    Preset special{"user-2","老师","teacher",{}, {},"CreateTeacherDescriptor"};check(ValidatePreset(special,error));
    auto invalid=special;invalid.body="body";check(!ValidatePreset(invalid,error));
    invalid=special;invalid.factory="SomeArbitraryMethod";check(!ValidatePreset(invalid,error));
    invalid=normal;invalid.name="bad\nname";check(!ValidatePreset(invalid,error));
    invalid=normal;invalid.bodyAsset="raw_body";check(!ValidatePreset(invalid,error));
    Preset raw{"raw","原生模型组合","npc",{},{},{},"body","face","hair"};check(ValidatePreset(raw,error));
    auto root=std::filesystem::temp_directory_path()/(L"gakuactors-test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    StageChoiceStore stageStore;stageStore.SetFile(root/L"stage_choice.json");int stageChoice=-1;
    check(stageStore.Load(stageChoice)&&stageChoice==0);check(stageStore.Save(3));
    StageChoiceStore reloadedStage;reloadedStage.SetFile(root/L"stage_choice.json");
    check(reloadedStage.Load(stageChoice)&&stageChoice==3);check(!reloadedStage.Save(4));
    {std::ofstream bad(root/L"stage_bad.json");bad<<"{\"version\":\"bad\",\"choice\":2}";}
    StageChoiceStore badStage;badStage.SetFile(root/L"stage_bad.json");check(!badStage.Load(stageChoice));check(!badStage.Save(1));
    StageLoadHook hook;check(hook.Select(0));check(!hook.Select(1));check(StageLoadHook::Key(4)==nullptr);
    SceneGate firstPhoto;
    firstPhoto.ExpectPhotoReplacement(StageLoadHook::Key(3));
    firstPhoto.Observe("Live",11,StageLoadHook::Key(3),500);
    check(firstPhoto.Mode()!=PerformanceMode::Photography);
    firstPhoto.Observe("Photography",12,StageLoadHook::Key(3),501);
    check(firstPhoto.Mode()==PerformanceMode::Photography&&firstPhoto.Scene()==12);
    firstPhoto.Reset();
    firstPhoto.Observe("Photography",13,StageLoadHook::Key(3),502);
    check(firstPhoto.Mode()==PerformanceMode::None);
    firstPhoto.ExpectPhotoReplacement(StageLoadHook::Key(3));
    firstPhoto.ClearPhotoExpectation();
    firstPhoto.Observe("Photography",13,StageLoadHook::Key(3),503);
    check(firstPhoto.Mode()==PerformanceMode::None);
    StageLoadHookTestAccess::Run(check);
    auto file=root/L"人物预设.json";
    PresetStore store;store.SetFile(file);check(store.Load());check(store.presets.empty());check(store.Writable());
    check(store.Save(normal));check(store.Save(special));check(store.Save(raw));check(store.presets.size()==3);
    PresetStore loaded;loaded.SetFile(file);check(loaded.Load());check(loaded.presets[0].name==normal.name);
    normal.name="改名后的预设";check(loaded.Save(normal));check(loaded.presets.size()==3);check(loaded.presets[0].name==normal.name);
    normal.name="外部更新后的预设";check(store.Save(normal));
    check(loaded.Remove(special.id));check(loaded.presets.size()==2);
    check(loaded.presets[0].name==normal.name);
    auto prior=loaded.presets;
    {std::ofstream corrupt(file,std::ios::binary);corrupt<<"{broken";}
    check(!loaded.Load());check(loaded.presets.size()==prior.size());check(!loaded.Writable());check(!loaded.Save(normal));
    {std::ifstream unchanged(file,std::ios::binary);std::string text((std::istreambuf_iterator<char>(unchanged)),{});check(text=="{broken");}
    {std::ofstream duplicate(file);duplicate<<Json{{"version",1},{"presets",Json::array({PresetJson(normal),PresetJson(normal)})}}.dump();}
    check(!loaded.Load());check(!loaded.Writable());
    Catalog catalog;catalog.characters.push_back({"hski","花海咲季"});catalog.bodies.push_back({normal.body,"制服","hski",{},false});
    catalog.heads.push_back({normal.head,"默认发型","hski",{},true});
    check(CatalogContains(catalog,normal));check(!CatalogContains(catalog,raw));check(!CatalogContains(catalog,special));
    catalog.defaults.push_back(special);check(CatalogContains(catalog,special));
    auto parsed=Preset{};check(ReadPreset(PresetJson(raw),parsed,error));check(parsed.faceAsset=="face");
    check(!ReadPreset(Json{{"id",5}},parsed,error));
    NativeApiTestAccess::Run(check);
    {
        using ActorLighting::Plan;using ActorLighting::Receiver;
        std::vector<Receiver> low{{0,false,true},{14,true,true}};
        check(!Plan(low));
        std::vector<Receiver> protectedNative{{15,false,true},{18,true,true}};
        check(!Plan(protectedNative));
        std::vector<Receiver> dup{{0,true,true},{0,true,false},{15,true,true}};
        check(!Plan(dup));
        std::vector<Receiver> rows{{4,true,true},{15,true,false},{16,true,true},{3,false,true},{64,true,true}};
        check(Plan(rows));
        check(rows[0].slot==4&&rows[1].slot<0&&rows[3].slot==3);
        check(rows[2].slot>=0&&rows[4].slot>=0&&rows[2].slot!=rows[4].slot);
        std::vector<int> indices{4,15,16,3,64};
        auto old=indices;
        auto write=[&](size_t i,int n) noexcept {indices.at(i)=n;};
        bool rolledBack=false;
        try{
            ActorLighting::WithSlots(rows,write,[&]{
                check(indices[0]==4&&indices[1]==15&&indices[2]==rows[2].slot&&indices[3]==3&&indices[4]==rows[4].slot);
                throw 7;
            });
        }catch(int){rolledBack=indices==old;}
        check(rolledBack);
        std::vector<Receiver> full;
        for(int i=0;i<15;i++)full.push_back({i,i>=4,i!=6});
        full.push_back({15,true,true});full.push_back({16,true,true});
        check(Plan(full));
        check(full[6].slot<0&&full[15].slot==6&&full[16].slot<0);
        for(int i=0;i<15;++i)if(i!=6)check(full[i].slot==i);
    }
    check(SelectActorIndex(3,[](int index){return index<3;})==3);
    check(SelectActorIndex(0,[](int index){return index<8;})==8);
    check(SelectActorIndex(0,[](int index){return index<64;})==64);
    check(SelectActorIndex(-1,[](int index){return index<8;})==8);
    check(SelectActorIndex(0,[](int){return true;})==-1);
    ActorIdentity original{-101,0,-50,"game-original",true,true,true};
    ActorIdentity created{-102,1,-50,"gakuactors-owned",false,false,false};
    std::vector<int> originalInstances{-101};
    check(FreshIdentity(created,1,-50,originalInstances));check(!FreshIdentity(original,0,-50,originalInstances));
    check(!FreshIdentity(created,0,-50,originalInstances));check(!FreshIdentity(created,1,-51,originalInstances));
    ActorLease lease{7,created,"preset",originalInstances,true,false};check(LeaseMatches(lease,created));
    auto reused=created;reused.instance=-103;check(!LeaseMatches(lease,reused));
    reused=created;reused.unique="game-reused";check(!LeaseMatches(lease,reused));
    reused=created;reused.index=0;check(!LeaseMatches(lease,reused));
    auto unproven=lease;unproven.fresh=false;check(!LeaseMatches(unproven,created));
    unproven=lease;unproven.preexisting.push_back(created.instance);check(!LeaseMatches(unproven,created));
    check(BaselinePreserved({original},{created,original}));check(!BaselinePreserved({original},{created}));
    reused=original;reused.unique="changed";check(!BaselinePreserved({original},{reused}));
    reused=original;reused.rendered=false;check(!BaselinePreserved({original},{reused}));
    SceneGate stageGate;
    GakuStageStatusSnapshot stageStatus{};
    stageStatus.enabled=true;
    stageStatus.apiVersion=kGakuStageApiVersion;
    stageStatus.sourceKind=GAKU_STAGE_SOURCE_NATIVE_LIVE;
    stageStatus.mountStatus=GAKU_STAGE_STATUS_LOADED;
    const std::string venue="env_3d_live_unit002-00-night";
    venue.copy(stageStatus.activeStageId,venue.size());
    check(!SceneGate::StageMatches(stageStatus,"env_3d_live_unit001-00-night"));
    check(!SceneGate::StageMatches(stageStatus,"env_3d_live_unit002"));
    check(SceneGate::StageMatches(stageStatus,venue));
    stageStatus.mountStatus=GAKU_STAGE_STATUS_LOADING;check(SceneGate::StageMatches(stageStatus,venue));
    stageStatus.mountStatus=GAKU_STAGE_STATUS_FAILED;check(!SceneGate::StageMatches(stageStatus,venue));
    stageStatus.mountStatus=GAKU_STAGE_STATUS_LOADED;
    stageStatus.sourceKind=GAKU_STAGE_SOURCE_EXTERNAL_BUNDLE;check(!SceneGate::StageMatches(stageStatus,venue));
    stageGate.Observe("Photography",-54234,venue,1);check(!stageGate.Fresh(1));
    stageGate.ObserveStage(-54234,venue,10);
    check(SceneGate::KeepCast(-54234,0,true));
    check(SceneGate::KeepCast(-54234,-54234,true));
    check(!SceneGate::KeepCast(-54234,0,false));
    check(!SceneGate::KeepCast(-54234,42,true));
    check(!SceneGate::KeepCast(0,0,true));
    stageGate.Observe("Live",-77730,venue,11);
    check(stageGate.Mode()==PerformanceMode::Photography && stageGate.Scene()==-54234);
    check(stageGate.MatchesActive(venue)&&!stageGate.MatchesActive("Live"));
    stageGate.Observe("Photography",-54234,venue,1400);
    check(stageGate.Fresh(2100)&&!stageGate.Fresh(3100));
    stageGate.ObserveStage(-54234,venue,3200);check(stageGate.Fresh(3200));
    stageGate.Observe("Photography",-54234,"Photography",3300);
    check(!stageGate.InStage()&&stageGate.Scene()==-54234&&stageGate.Fresh(3300));
    stageGate.ObserveStage(-54234,venue,3400);stageGate.LeaveStage();
    check(!stageGate.Fresh(3400)&&!stageGate.MatchesActive(venue));
    stageGate.ObserveStage(0,venue,3500);check(!stageGate.Fresh(3500));
    SceneGate gate;
    check(!gate.Fresh(0));
    gate.Observe("OutGame",1,"OutGame",100);check(!gate.Fresh(100));
    gate.Observe("Photography",7,"Photography",200);check(gate.Fresh(200));check(gate.Scene()==7);
    check(!gate.AuthorizeReplacement(8,"env_3d_live_courtyard-00-00-noon"));
    check(gate.AuthorizeReplacement(7,"env_3d_live_courtyard-00-00-noon"));
    gate.Observe("Photography",7,"env_3d_live_courtyard-00-00-noon",210);
    check(gate.Fresh(210)&&gate.MatchesActive("env_3d_live_courtyard-00-00-noon"));
    check(gate.Mode()==PerformanceMode::Photography);check(gate.MatchesActive("env_3d_adv_rooftop-00-00-noon"));
    check(!gate.MatchesActive("OutGame"));check(!gate.Fresh(1711));
    gate.Observe("Photography",7,"OutGame",300);check(!gate.Fresh(300));
    gate.Observe("Live",8,"env_3d_live_test",400);check(gate.Fresh(400));check(gate.Mode()==PerformanceMode::Live);
    gate.Observe("OutGame",1,"OutGame",500);check(!gate.Fresh(500));
    gate.Observe("Photography",0,"Photography",600);check(!gate.Fresh(600));
    gate.Observe("Live",9,"Photography",700);check(!gate.Fresh(700));
    gate.Observe("Photography",7,"env_3d_dress_dressroom-00-00-noon",800);check(!gate.Fresh(800));
    ModelReadiness emptyActor{};check(!ValidateModelReadiness(emptyActor,error));
    ModelReadiness complete{true,true,true,true,3,2,5000,4,65};complete.hairPart=true;check(ValidateModelReadiness(complete,error));
    auto incomplete=complete;incomplete.facePart=false;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.vertices=0;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.materials=0;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.bones=0;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.rendererActive=false;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.buildSuccess=false;check(!ValidateModelReadiness(incomplete,error));
    incomplete=complete;incomplete.hairPart=false;check(!ValidateModelReadiness(incomplete,error));
    ModelReadiness native{true,true,true,true,3};native.hairPart=true;
    native.nativeBones=387;native.nativeRenderers=3;native.nativeMaterials=4;check(ValidateModelReadiness(native,error));
    native.nativeMaterials=0;check(!ValidateModelReadiness(native,error));
    Catalog models;models.characters={{"hski","花海咲季"},{"nasr","老师"}};
    models.models={{"nasr","teacher_body","teacher_face","hair_a","factory_a"},{"nasr","teacher_body","teacher_face","hair_b","factory_b"},
        {"hski","idol_body","idol_face","idol_hair","outfit"}};
    check(ModelChoices(models,"nasr",false,false).size()==1);
    const auto headChoices=ModelChoices(models,"nasr",true,false);
    check(headChoices.size()==2);check(headChoices[0].label!=headChoices[1].label);
    check(ModelChoices(models,"hski",false,false).size()==1);
    check(ModelChoices(models,"hski",false,true).size()==2);
    Catalog npc;
    for(const auto& asset:{"mdl_chr_krnh-schl-0000_body","mdl_chr_krnh-base-0000_face","mdl_chr_krnh-base-0000_hair",
                          "mdl_chr_hkne-casl-0000_body","mdl_chr_hkne-base-0000_face","mdl_chr_hkne-base-0000_hair"}) {
        auto r=ParseModelResource(asset);check(r.has_value());check(AddModelResource(npc,*r));
    }
    check(npc.defaults.empty()&&npc.models.empty()); // NPC has no wearable costume or pre-paired head.
    check(ResourceChoices(npc,"krnh","body").size()==1);check(ResourceChoices(npc,"krnh","face").size()==1);
    Catalog preLiveParts;
    preLiveParts.bodies.push_back({"b","衣服","krnh","mdl_chr_krnh-base-0000_body",false});
    preLiveParts.heads.push_back({"h","头","krnh","mdl_chr_krnh-base-0000_hair",true,{},"mdl_chr_krnh-base-0000_face"});
    check(PreLiveCharacterFromCostume(preLiveParts,{"","b","h"})=="krnh");
    preLiveParts.heads[0].character="other";
    check(PreLiveCharacterFromCostume(preLiveParts,{"","b","h"}).empty());
    preLiveParts.heads[0].character="krnh";
    check(PreLiveResourceChoices(preLiveParts,"krnh","body").size()==1);
    check(PreLiveResourceChoices(preLiveParts,"krnh","face").size()==1);
    check(PreLiveResourceChoices(preLiveParts,"other","hair").empty());
    Preset preLivePreset{"p","预设","krnh","b","h"};ModelAssets resolved;std::string preLiveError;
    check(ResolvePreLivePreset(preLiveParts,preLivePreset,"krnh",resolved,preLiveError));
    check(resolved.body=="mdl_chr_krnh-base-0000_body"&&resolved.face=="mdl_chr_krnh-base-0000_face"&&resolved.hair=="mdl_chr_krnh-base-0000_hair");
    check(!ResolvePreLivePreset(preLiveParts,preLivePreset,"other",resolved,preLiveError));
    check(resolved.body=="mdl_chr_krnh-base-0000_body");
    check(ResourceChoices(npc,"hkne","hair").size()==1);check(ResourceChoices(npc,"hkne","hair",true).size()==2);
    check(!ParseModelResource("mdl_chr_krnh-base-0000_face_diffuse"));check(!ParseModelResource("../mdl_chr_krnh-base-0000_face"));
    check(ActorNameForFace("mdl_chr_krnh-base-0000_face",2,"我的燐羽")=="krnh | GakuActors[2] | preset:我的燐羽");
    check(ActorNameForFace("mdl_chr_hume-base-0000_face",3,"自定义")=="hume | GakuActors[3] | preset:自定义");
    check(ActorNameForFace("mdl_chr_hume-base-0000_hair",0,"名字")=="gakuactors | GakuActors[0] | preset:名字");
    check(ActorNameForFace("mdl_chr_unknown-base-0000_face",0,"名字")=="unknown | GakuActors[0] | preset:名字");
    check(ActorNameForFace("mdl_chr_myu0-base-0000_face",0,"优")=="myu0 | GakuActors[0] | preset:优");
    check(ActorNameForFace("other-face",0,"自定义")=="gakuactors | GakuActors[0] | preset:自定义");
    check(ActorNameForFace("other-face",0,"").empty());
    check(!ParseModelResource("mdl_chr_krnh-base-0000_face.prefab"));check(!ParseModelResource("mdl_prp_krnh_body"));
    auto part=*ParseModelResource("mdl_chr_krnh-base-0000_face");part.bundle="registered/face";part.source="Octo";
    check(!AddModelResource(npc,part));check(ResourceChoices(npc,"krnh","face")[0].bundle=="registered/face");
    const auto exact=LearnResourcePattern("mdl_chr_krnh-base-0000_face","3d/mdl_chr_krnh-base-0000_face.bundle");check(exact.has_value());
    const auto found=ResourceFromBundle(*exact,"3d/mdl_chr_hkne-base-0000_face.bundle");check(found&&found->character=="hkne");
    check(!ResourceFromBundle(*exact,"texture/mdl_chr_hkne-base-0000_face.bundle"));
    check(!ResourceFromBundle(*exact,"3d/mdl_chr_hkne-base-0000_face_diffuse.bundle"));
    const auto stem=LearnResourcePattern("mdl_chr_krnh-schl-0000_body","3d/model/krnh-schl-0000_body");check(stem.has_value());
    check(ResourceFromBundle(*stem,"3d/model/hkne-casl-0000_body")->resource=="mdl_chr_hkne-casl-0000_body");
    check(!LearnResourcePattern("mdl_chr_krnh-schl-0000_body","unrelated/hash"));
    {
        struct MockAuthHarness {
            int legacyCalls{};
            bool rejectSubmit{};
            bool legacyReady{};
            uint32_t legacyEnabled{};
            bool mainThread{true};
            bool camReady{true};
            void* mainCam{reinterpret_cast<void*>(0x4444)};
            uint32_t enabled{0};
            bool syncAcquire{false};
            uint64_t leaseId{500};
            uint32_t leaseState{GAKU_CAMERA_LEASE_PENDING};
            uint64_t epoch{1};
            int acquireCalls{0}, releaseCalls{0}, submitCalls{0}, seedCalls{0};
            uint32_t lastReleaseMode{999};
            GakuCameraDesiredStateV1 lastDesired{};
            float seededPos[3]{}, seededRot[4]{}, seededFov{0};
        };
        static MockAuthHarness h;
        h = {};
        GakuMainThreadService mainSvc{1, sizeof(mainSvc), &h, nullptr, [](void*) -> uint32_t { return h.mainThread ? 1u : 0u; }};
        GakuHostApi host{
            1, sizeof(host), &h,
            [](void*, const char* name, uint32_t ver, uint32_t size, void* out) -> GakuStatus {
                if (!name || !out) return GAKU_E_INVALID_ARGUMENT;
                if (std::string(name) == GAKU_SERVICE_CAMERA && ver == GAKU_CAMERA_VERSION && size >= sizeof(GakuCameraServiceV1)) {
                    auto* cam = static_cast<GakuCameraServiceV1*>(out);
                    *cam = {};
                    cam->abiVersion = GAKU_CAMERA_VERSION;
                    cam->structSize = sizeof(*cam);
                    cam->context = &h;
                    cam->isReady = [](void*) -> uint32_t { return h.camReady ? 1u : 0u; };
                    cam->getMainCamera = [](void*, void** o) -> GakuStatus { *o = h.mainCam; return GAKU_OK; };
                    cam->readState = [](void*, void*, uint32_t outSize, GakuCameraStateV1* st) -> GakuStatus {
                        if (!st) return GAKU_E_INVALID_ARGUMENT;
                        if (outSize < sizeof(*st)) return GAKU_E_SIZE;
                        st->position[0] = 3.0f; st->position[1] = 4.0f; st->position[2] = 5.0f;
                        st->rotation[3] = 1.0f;
                        st->fov = 52.0f;
                        return GAKU_OK;
                    };
                    return GAKU_OK;
                }
                if (std::string(name) == GAKU_SERVICE_CAMERA_AUTHORITY && ver == GAKU_CAMERA_AUTHORITY_VERSION && size >= sizeof(GakuCameraAuthorityServiceV1)) {
                    auto* auth = static_cast<GakuCameraAuthorityServiceV1*>(out);
                    *auth = {};
                    auth->abiVersion = GAKU_CAMERA_AUTHORITY_VERSION;
                    auth->structSize = sizeof(*auth);
                    auth->context = &h;
                    auth->acquireLease = [](void*, void*, uint32_t mask, uint32_t flags, uint64_t* outId, uint32_t* outSt, uint64_t* outEp) -> GakuStatus {
                        if (!(mask & GAKU_CAMERA_RES_POSE) || !(flags & GAKU_CAMERA_ACQUIRE_REQUEST_HANDOFF)) return GAKU_E_INVALID_ARGUMENT;
                        ++h.acquireCalls;
                        h.leaseState = h.syncAcquire ? GAKU_CAMERA_LEASE_ACTIVE : GAKU_CAMERA_LEASE_PENDING;
                        ++h.epoch;
                        *outId = ++h.leaseId;
                        *outSt = h.leaseState;
                        *outEp = h.epoch;
                        return GAKU_OK;
                    };
                    auth->getLeaseState = [](void*, uint64_t id, uint32_t* outSt, uint64_t* outEp) -> GakuStatus {
                        if (id != h.leaseId) return GAKU_E_CONFLICT;
                        *outSt = h.leaseState;
                        *outEp = h.epoch;
                        return GAKU_OK;
                    };
                    auth->releaseLease = [](void*, uint64_t id, uint32_t mode) -> GakuStatus {
                        if (id != h.leaseId) return GAKU_E_CONFLICT;
                        ++h.releaseCalls;
                        h.lastReleaseMode = mode;
                        h.leaseState = GAKU_CAMERA_LEASE_NONE;
                        return GAKU_OK;
                    };
                    auth->submitState = [](void*, uint64_t id, const GakuCameraDesiredStateV1* d) -> GakuStatus {
                        if (h.rejectSubmit) return GAKU_E_UNAVAILABLE;
                        if (id != h.leaseId || h.leaseState != GAKU_CAMERA_LEASE_ACTIVE) return GAKU_E_CONFLICT;
                        ++h.submitCalls;
                        h.lastDesired = *d;
                        return GAKU_OK;
                    };
                    return GAKU_OK;
                }
                // Localify can register this service even when Loader already owns its camera targets.
                if (std::string(name) == "gakulocalify.free-camera-control" && ver == 1 && size >= sizeof(LocalifyFreeCameraControl)) {
                    auto* ctrl = static_cast<LocalifyFreeCameraControl*>(out);
                    *ctrl = {
                        1, sizeof(*ctrl),
                        [](uint32_t e) -> GakuStatus {
                            ++h.legacyCalls;
                            if (!h.legacyReady) return GAKU_E_UNAVAILABLE;
                            h.legacyEnabled = e;
                            return GAKU_OK;
                        },
                        []() -> uint32_t { return h.legacyEnabled; },
                        []() -> uint32_t { return h.legacyEnabled; },
                        [](uint64_t*, uint64_t*, uint64_t*) {}
                    };
                    return GAKU_OK;
                }
                if (std::string(name) == "gakuactors.camera-core" && ver == 1 && size >= sizeof(LocalifyFreeCameraControl)) {
                    auto* ctrl = static_cast<LocalifyFreeCameraControl*>(out);
                    *ctrl = {
                        1, sizeof(*ctrl),
                        [](uint32_t e) -> GakuStatus { h.enabled = e; return GAKU_OK; },
                        []() -> uint32_t { return h.enabled; },
                        []() -> uint32_t { return h.enabled; },
                        [](uint64_t* k, uint64_t* q, uint64_t* p) { if (k) *k = 0; if (q) *q = 0; if (p) *p = h.submitCalls; }
                    };
                    return GAKU_OK;
                }
                if (std::string(name) == "gakuactors.camera-core-pose" && ver == 1 && size >= sizeof(CameraCorePoseControl)) {
                    auto* pose = static_cast<CameraCorePoseControl*>(out);
                    *pose = {
                        1, sizeof(*pose),
                        [](float outPos[3], float outRot[4], float* outFov, uint32_t* outMode) -> uint32_t {
                            outPos[0] = h.seededPos[0]; outPos[1] = h.seededPos[1]; outPos[2] = h.seededPos[2];
                            outRot[0] = h.seededRot[0]; outRot[1] = h.seededRot[1]; outRot[2] = h.seededRot[2]; outRot[3] = h.seededRot[3];
                            *outFov = h.seededFov;
                            *outMode = 1u; // FIRST_PERSON
                            return 1u;
                        },
                        [](const float pos[3], const float rot[4], float fov) {
                            ++h.seedCalls;
                            for (int i = 0; i < 3; ++i) h.seededPos[i] = pos[i];
                            for (int i = 0; i < 4; ++i) h.seededRot[i] = rot[i];
                            h.seededFov = fov;
                        }
                    };
                    return GAKU_OK;
                }
                return GAKU_E_UNAVAILABLE;
            },
            nullptr
        };
        FreeCamera fc;
        fc.Configure(nullptr, {}, mainSvc);
        h.camReady = false;
        check(!fc.HasAuthority(host));
        h.camReady = true;
        check(fc.HasAuthority(host));
        h.enabled = 1; // Stage uses the same input core with its own Loader lease.
        check(!fc.ProviderActive(host) && fc.DisableFromUser(host) && h.enabled == 1);
        h.enabled = 0;
        bool pending = false;
        check(fc.BeginAuthorityEnable(host, pending) && pending && fc.IsAuthorityPending() && !fc.Active());
        check(fc.PollAuthorityEnable() == 0);
        h.leaseState = GAKU_CAMERA_LEASE_ACTIVE;
        ++h.epoch;
        check(fc.PollAuthorityEnable() == 1 && !fc.IsAuthorityPending() && fc.Active() && fc.UsingAuthority());
        check(h.enabled == 1u && h.seedCalls == 1 && h.submitCalls == 1);
        check(fc.ProviderActive(host) && fc.FrameReady() && h.legacyCalls == 0);
        check(h.seededPos[0] == 3.0f && h.lastDesired.fov == 52.0f && h.lastDesired.nearClipPlane == 0.001f);
        check((h.lastDesired.suppressMask & (GAKU_CAMERA_RES_FOCUS | GAKU_CAMERA_RES_CINEMACHINE)) ==
              (GAKU_CAMERA_RES_FOCUS | GAKU_CAMERA_RES_CINEMACHINE));
        h.seededPos[2] += 1.f;
        fc.TickAuthority();
        check(h.submitCalls == 2 && h.lastDesired.position[2] == 6.f);
        fc.Disable();
        check(!fc.Active() && h.enabled == 0u && h.releaseCalls == 1 && h.lastReleaseMode == GAKU_CAMERA_RELEASE_RESTORE_NATIVE);

        h.syncAcquire = true;
        check(fc.BeginAuthorityEnable(host, pending) && !pending && fc.Active());
        h.leaseState = GAKU_CAMERA_LEASE_REVOKED;
        fc.TickAuthority();
        check(!fc.Active() && h.enabled == 0u);
        h.rejectSubmit = true;
        check(!fc.BeginAuthorityEnable(host, pending) && !fc.Active());
        check(h.enabled == 0 && h.releaseCalls == 2 && !fc.ProviderActive(host));
        h.rejectSubmit = false;
        h.syncAcquire = false;
        check(fc.BeginAuthorityEnable(host, pending) && pending);
        fc.DisableFromUser(host);
        check(!fc.IsAuthorityPending() && h.releaseCalls == 3 && h.legacyCalls == 0);
        h.camReady = false;
        h.legacyReady = true;
        check(!fc.HasAuthority(host) && fc.Enable(host) && fc.ProviderActive(host));
        check(fc.DisableFromUser(host) && h.legacyCalls == 2 && !fc.ProviderActive(host));
    }
    raw.character="hski";raw.bodyAsset="mdl_chr_nasr-casl-0000_body";
    check(ValidatePreset(raw,error)); // classification never restricts model identity

    // PMX preview format, streaming archive, material style and DesktopProtocol checks
    {
        using namespace GakuActors::pmx_preview;
        int texCalls = 0, floatCalls = 0, colorCalls = 0;
        const auto styled = pmx_material_style::ApplyCampusBody(
            "Campus/Actor/Default", reinterpret_cast<void*>(1), reinterpret_cast<void*>(2), true,
            [&](const char*, void*) { ++texCalls; return true; },
            [&](const char*, float) { ++floatCalls; return true; },
            [&](const char*, const std::array<float, 4>&) { ++colorCalls; return true; });
        check(styled.shadeMap && styled.neutralDefinition && styled.cullOverride);
        check(texCalls == 2 && floatCalls == 2 && colorCalls == 2);
        check(!pmx_material_style::ApplyCampusBody(
            "Universal Render Pipeline/Lit", reinterpret_cast<void*>(1), reinterpret_cast<void*>(2), true,
            [&](const char*, void*) { return true; },
            [&](const char*, float) { return true; },
            [&](const char*, const std::array<float, 4>&) { return true; }).shadeMap);

        const auto arpmxPath = root / L"test_preview.arpmx";
        {
            std::ofstream out(arpmxPath, std::ios::binary | std::ios::trunc);
            const std::array<uint32_t, 6> hdr{3, 3, 2, 30, 1, 1};
            const std::array<int32_t, 3> idx{0, 1, 2};
            const std::array<Position, 6> pos{{
                {0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f},
                {2.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 2.f, 0.f},
            }};
            const std::array<PreviewUv, 3> uv{{{0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}}};
            const std::array<PreviewMaterial, 1> mat{{{3, 0, {1.f, 1.f, 1.f, 1.f}, PreviewMaterial::DoubleSided}}};
            const auto& png = pmx_material_style::NeutralDefPng;
            const uint32_t pngLen = static_cast<uint32_t>(png.size());
            const uint32_t uvCount = 1;
            const uint32_t uvIdx = 2;
            const std::array<PreviewUv, 2> uvAnim{{{0.f, 1.f}, {0.5f, 0.5f}}};
            out.write("ARPMX003", 8);
            out.write(reinterpret_cast<const char*>(hdr.data()), sizeof(hdr));
            out.write(reinterpret_cast<const char*>(idx.data()), sizeof(idx));
            out.write(reinterpret_cast<const char*>(pos.data()), sizeof(pos));
            out.write(reinterpret_cast<const char*>(uv.data()), sizeof(uv));
            out.write(reinterpret_cast<const char*>(mat.data()), sizeof(mat));
            out.write(reinterpret_cast<const char*>(&pngLen), sizeof(pngLen));
            out.write(reinterpret_cast<const char*>(png.data()), png.size());
            out.write(reinterpret_cast<const char*>(&uvCount), sizeof(uvCount));
            out.write(reinterpret_cast<const char*>(&uvIdx), sizeof(uvIdx));
            out.write(reinterpret_cast<const char*>(uvAnim.data()), sizeof(uvAnim));
            check(bool(out));
        }
        std::string fmt, err;
        check(InspectPackageFormat(arpmxPath, fmt, err) && fmt == "ARPMX003");
        PreviewStream stream;
        check(stream.Read(arpmxPath, err));
        std::array<Position, 3> sampled{};
        stream.Sample(0.5 / 30.0, sampled.data());
        check(std::abs(sampled[0].x - 1.0f) < 1e-5f && std::abs(sampled[2].y - 1.5f) < 1e-5f);
        const auto midUv = stream.SampleAnimatedUv(stream.TimeAt(0.5 / 30.0), 0);
        check(std::abs(midUv.u - 0.25f) < 1e-5f && std::abs(midUv.v - 0.75f) < 1e-5f);
        std::filesystem::remove(arpmxPath);

        // Build a synthetic YYB4SOS1 streaming archive with dynamic dimensions (4 vertices, 5 frames, width 2, 1 animated UV).
        const auto sosPath = root / L"test_stream.bin";
        {
            auto appendVal = [](std::vector<sos_stream::Byte>& dst, const auto& val) {
                const auto* p = reinterpret_cast<const sos_stream::Byte*>(&val);
                dst.insert(dst.end(), p, p + sizeof(val));
            };
            auto encodeLiteralsLz4 = [](std::span<const sos_stream::Byte> src) {
                std::vector<sos_stream::Byte> out;
                const size_t n = src.size();
                if (n < 15) {
                    out.push_back(static_cast<sos_stream::Byte>(n << 4));
                } else {
                    out.push_back(static_cast<sos_stream::Byte>(15 << 4));
                    size_t rem = n - 15;
                    while (rem >= 255) { out.push_back(255); rem -= 255; }
                    out.push_back(static_cast<sos_stream::Byte>(rem));
                }
                out.insert(out.end(), src.begin(), src.end());
                return out;
            };
            auto shuffleWords = [](std::span<const sos_stream::Byte> src, size_t rowBytes) {
                const size_t words = src.size() / 4, rowWords = rowBytes / 4;
                std::vector<sos_stream::Byte> diff(src.size());
                for (size_t row = 0; row < words; row += rowWords) {
                    for (size_t col = 0; col < rowWords; ++col) {
                        const size_t i = row + col;
                        uint32_t w{};
                        std::memcpy(&w, src.data() + i * 4, 4);
                        if (row) {
                            uint32_t prev{};
                            std::memcpy(&prev, src.data() + (i - rowWords) * 4, 4);
                            w ^= prev;
                        }
                        std::memcpy(diff.data() + i * 4, &w, 4);
                    }
                }
                std::vector<sos_stream::Byte> out(src.size());
                for (size_t i = 0; i < words; ++i) {
                    out[i] = diff[i * 4 + 0];
                    out[words + i] = diff[i * 4 + 1];
                    out[2 * words + i] = diff[i * 4 + 2];
                    out[3 * words + i] = diff[i * 4 + 3];
                }
                return out;
            };

            const uint32_t verts = 4, idxCount = 6, frames = 5, width = 2, blocks = 3, mats = 1, texs = 1, ch = 1;
            std::vector<sos_stream::Byte> staticBlob;
            const char m8[] = "ARPMX003";
            staticBlob.insert(staticBlob.end(), m8, m8 + 8);
            for (uint32_t v : {verts, idxCount, frames, 30u, mats, texs}) appendVal(staticBlob, v);
            for (int32_t t : {0, 1, 2, 0, 2, 3}) appendVal(staticBlob, t);
            for (const PreviewUv u : {PreviewUv{0.f, 0.f}, PreviewUv{1.f, 0.f}, PreviewUv{1.f, 1.f}, PreviewUv{0.f, 1.f}})
                appendVal(staticBlob, u);
            const PreviewMaterial mat{6, 0, {1.f, 1.f, 1.f, 1.f}, 0};
            appendVal(staticBlob, mat);
            const uint32_t pngLen = static_cast<uint32_t>(pmx_material_style::NeutralDefPng.size());
            appendVal(staticBlob, pngLen);
            staticBlob.insert(staticBlob.end(), pmx_material_style::NeutralDefPng.begin(), pmx_material_style::NeutralDefPng.end());
            appendVal(staticBlob, ch);
            const uint32_t chIdx = 3;
            appendVal(staticBlob, chIdx);

            sos_stream::Sha256 sha;
            const auto staticHash = sha.Of(staticBlob);

            std::vector<sos_stream::Byte> bodyBytes;
            std::vector<sos_stream::Entry> dirEntries;
            uint64_t cursor = sos_stream::HeaderBytes + staticBlob.size();
            for (uint32_t b = 0; b < blocks; ++b) {
                const uint32_t rows = (std::min)(width, frames - b * width);
                std::vector<Position> pos(rows * verts);
                std::vector<PreviewUv> uvs(rows * ch);
                for (uint32_t r = 0; r < rows; ++r) {
                    const uint32_t f = b * width + r;
                    for (uint32_t v = 0; v < verts; ++v)
                        pos[r * verts + v] = {float(f) + float(v) * 0.1f, float(v), 0.f};
                    uvs[r] = {float(f) * 0.1f, 1.0f};
                }
                for (int lane = 0; lane < 2; ++lane) {
                    const size_t rowBytes = lane == 0 ? verts * sizeof(Position) : ch * sizeof(PreviewUv);
                    std::span<const sos_stream::Byte> rawSpan = lane == 0
                        ? std::span<const sos_stream::Byte>(reinterpret_cast<const sos_stream::Byte*>(pos.data()), pos.size() * sizeof(Position))
                        : std::span<const sos_stream::Byte>(reinterpret_cast<const sos_stream::Byte*>(uvs.data()), uvs.size() * sizeof(PreviewUv));
                    const auto shuf = shuffleWords(rawSpan, rowBytes);
                    const auto comp = encodeLiteralsLz4(shuf);
                    sos_stream::Entry e{cursor, static_cast<uint32_t>(comp.size()), static_cast<uint32_t>(rawSpan.size()), sha.Of(rawSpan)};
                    dirEntries.push_back(e);
                    bodyBytes.insert(bodyBytes.end(), comp.begin(), comp.end());
                    cursor += comp.size();
                }
            }
            std::vector<sos_stream::Byte> dirBytes;
            for (const auto& e : dirEntries) {
                appendVal(dirBytes, e.offset);
                appendVal(dirBytes, e.compressed);
                appendVal(dirBytes, e.raw);
                dirBytes.insert(dirBytes.end(), e.hash.begin(), e.hash.end());
            }
            const auto dirHash = sha.Of(dirBytes);

            std::ofstream out(sosPath, std::ios::binary | std::ios::trunc);
            out.write("YYB4SOS1", 8);
            const uint32_t ver = 1, fps = 30;
            const uint64_t staticSz = staticBlob.size();
            out.write(reinterpret_cast<const char*>(&ver), 4);
            out.write(reinterpret_cast<const char*>(&width), 4);
            out.write(reinterpret_cast<const char*>(&fps), 4);
            out.write(reinterpret_cast<const char*>(&frames), 4);
            out.write(reinterpret_cast<const char*>(&blocks), 4);
            out.write(reinterpret_cast<const char*>(&staticSz), 8);
            out.write(reinterpret_cast<const char*>(&cursor), 8);
            out.write(reinterpret_cast<const char*>(staticHash.data()), 32);
            out.write(reinterpret_cast<const char*>(staticBlob.data()), staticBlob.size());
            out.write(reinterpret_cast<const char*>(bodyBytes.data()), bodyBytes.size());
            out.write(reinterpret_cast<const char*>(dirBytes.data()), dirBytes.size());
            out.write(reinterpret_cast<const char*>(dirHash.data()), 32);
            check(bool(out));
        }

        check(InspectPackageFormat(sosPath, fmt, err) && fmt == "YYB4SOS1");
        {
            sos_stream::Source source(sosPath);
            const auto deadline = sos_stream::Clock::now() + std::chrono::seconds(5);
            while (!source.Appearance() && sos_stream::Clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            check(source.Appearance() != nullptr && source.Appearance()->vertexCount == 4 && source.Appearance()->frameCount == 5);
            sos_stream::Stamp stamped{};
            sos_stream::Status st = sos_stream::Status::Pending;
            while (st == sos_stream::Status::Pending && sos_stream::Clock::now() < deadline) {
                st = source.Stage({{1, 2, 0.5f}, 1.5 / 30.0}, sos_stream::Clock::now(), stamped);
                if (st == sos_stream::Status::Pending) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            check(st == sos_stream::Status::Ready);
            check(std::abs(source.positions[0].x - 1.5f) < 1e-5f);
            check(std::abs(source.uvs[0].u - 0.15f) < 1e-5f);
            source.Stop();
            source.Join();
        }
        std::filesystem::remove(sosPath);

        // DesktopProtocol PMX command decoding and snapshot serialization
        UiSnapshot pmxSnap;
        pmxSnap.pmxStatus = "PMX 预览已挂载";
        pmxSnap.pmxAttachments.push_back({-100, -200, "C:/models/test.arpmx", "ARPMX003", "playing", "", 1024, 90, 12, 0.4, false});
        const auto pmxJson = desktop_protocol::Snapshot(pmxSnap);
        check(pmxJson["pmx_status"] == "PMX 预览已挂载");
        check(pmxJson["pmx_attachments"].size() == 1 && pmxJson["pmx_attachments"][0]["format"] == "ARPMX003");
        Command pmxCmd{Action::Reload};
        check(desktop_protocol::Decode(R"({"version":1,"action":"pmx_attach","instance":-100,"path":"C:\\models\\test.arpmx","paused":true})", pmxSnap, pmxCmd));
        check(pmxCmd.action == Action::PmxAttach && pmxCmd.instance == -100 && pmxCmd.pmxHasPaused && pmxCmd.pmxPaused);
        check(!desktop_protocol::Decode(R"({"version":1,"action":"pmx_attach","instance":0,"path":"a.arpmx"})", pmxSnap, pmxCmd));
        check(!desktop_protocol::Decode(R"({"version":1,"action":"pmx_attach","instance":-100,"path":""})", pmxSnap, pmxCmd));
        check(desktop_protocol::Decode(R"({"version":1,"action":"pmx_detach","all":true})", pmxSnap, pmxCmd) && pmxCmd.action == Action::PmxDetach && pmxCmd.instance == 0);
        check(!desktop_protocol::Decode(R"({"version":1,"action":"pmx_detach","all":true,"instance":1})", pmxSnap, pmxCmd));
        check(desktop_protocol::Decode(R"({"version":1,"action":"pmx_seek","instance":-100,"frame":45,"paused":false})", pmxSnap, pmxCmd));
        check(pmxCmd.action == Action::PmxSeek && pmxCmd.pmxFrame == 45 && pmxCmd.pmxHasPaused && !pmxCmd.pmxPaused);
        check(!desktop_protocol::Decode(R"({"version":1,"action":"pmx_seek","instance":-100,"frame":10,"seconds":1.0})", pmxSnap, pmxCmd));
        check(!desktop_protocol::Decode(R"({"version":1,"action":"pmx_seek","instance":-100})", pmxSnap, pmxCmd));
    }

    // This test owns exactly these files; no recursive deletion or user paths.
    std::filesystem::remove(file);auto lockFile=file;lockFile+=L".lock";std::filesystem::remove(lockFile);std::filesystem::remove(root/L"stage_choice.json");std::filesystem::remove(root/L"stage_bad.json");std::filesystem::remove(root);
    std::cout<<checks<<" preset validation, Unicode persistence, corruption and catalogue checks passed\n";
}
