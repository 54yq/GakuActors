// Test the actual plugin frame pump with runtime-ready=true and deliberately
// absent IL2CPP pointers. Automatic reads wait for desktop connection or scene admission.
#include "Plugin.cpp"
#include <cassert>
#include <iostream>

namespace GakuActors {
struct PreLiveLoadHookTestAccess {
    static inline int calls{};
    static void* Original(void* out,void* player,void* fixed,void* helper,void* progress,uintptr_t token,const void* method) {
        assert(out==reinterpret_cast<void*>(1)&&player==reinterpret_cast<void*>(2)&&fixed==reinterpret_cast<void*>(3));
        assert(helper==reinterpret_cast<void*>(4)&&progress==reinterpret_cast<void*>(5)&&token==6&&method==reinterpret_cast<void*>(7));
        ++calls;return out;
    }
    static void Forwarding() {
        assert(PreLiveLoadHook::MethodMatches(nullptr,reinterpret_cast<void*>(7)));
        assert(PreLiveLoadHook::MethodMatches(reinterpret_cast<void*>(7),reinterpret_cast<void*>(7)));
        assert(!PreLiveLoadHook::MethodMatches(reinterpret_cast<void*>(8),reinterpret_cast<void*>(7)));
        PreLiveLoadHook hook;hook.original_=Original;PreLiveLoadHook::current_=&hook;
        assert(PreLiveLoadHook::Detour(reinterpret_cast<void*>(1),reinterpret_cast<void*>(2),reinterpret_cast<void*>(3),reinterpret_cast<void*>(4),reinterpret_cast<void*>(5),6,reinterpret_cast<void*>(7))==reinterpret_cast<void*>(1));
        assert(calls==1);PreLiveLoadHook::current_=nullptr;
    }
};
}

int main() {
    using namespace GakuActors;
    PreLiveLoadHookTestAccess::Forwarding();
    // Optional GakuAutoTools entry points use the production queue/guards.
    {
        State session;
        auto call=[&](const auto fn,const Json& request){
            char out[16384]{};uint32_t required{};
            assert(fn(&session,request.dump().c_str(),sizeof(out),out,&required)==GAKU_OK);
            assert(required==std::strlen(out)+1);
            return Json::parse(out);
        };
        auto& snap=session.snapshot;
        snap.presets.push_back(Preset{"sea","Sea outfit","hmsz","body","head"});
        snap.catalog.defaults.push_back(Preset{"other","Other outfit","other","body","head"});
        auto rows=call(ActorsMcp<0>,{{"character","hmsz"},{"limit",1}});
        assert(rows["ok"]==true&&rows["total"]==1&&rows["presets"][0]["id"]=="sea");
        const Json import={{"preset_id","sea"},{"reference_actor",-7},{"reference_scene",-9}};
        assert(call(ActorsMcp<2>,import)["error"]=="scene_not_ready_for_import");
        snap.admitted=snap.runtime=snap.mutationsEnabled=true;
        SceneActor reference;reference.instance=-7;reference.scene=-9;reference.uniqueId="reference";reference.identityValid=true;
        snap.actors.push_back(reference);
        auto stale=import;stale["reference_scene"]=-10;
        assert(call(ActorsMcp<2>,stale)["error"]=="stale_reference_actor");
        uint32_t required{};char tiny[1]{};
        assert(ActorsMcp<2>(&session,import.dump().c_str(),sizeof(tiny),tiny,&required)==GAKU_E_SIZE);
        assert(required>sizeof(tiny)&&session.commands.empty());
        auto ext=import;ext["external_id"]="../bad";
        assert(call(ActorsMcp<4>,ext)["error"]=="invalid_external_id");
        assert(call(ActorsMcp<3>,Json::object())["rigs"].empty());
        ext["external_id"]="01_SCSP";
        assert(ActorsMcp<4>(&session,ext.dump().c_str(),sizeof(tiny),tiny,&required)==GAKU_E_SIZE);
        assert(session.commands.empty());
        assert(call(ActorsMcp<4>,ext)["state"]=="queued");
        assert(session.commands.size()==1&&session.commands.front().externalId=="01_SCSP");
        assert(call(ActorsMcp<4>,ext)["error"]=="import_busy");
        session.commands.clear();
        assert(call(ActorsMcp<2>,import)["state"]=="queued");
        assert(session.commands.size()==1&&session.commands.front().actorScene==-9&&session.commands.front().actorUnique=="reference");
        assert(call(ActorsMcp<2>,import)["error"]=="import_busy");
        const auto status=call(ActorsMcp<1>,Json::object());
        assert(status["busy"]==true&&status["actors"].size()==1&&status["actors"][0]["imported"]==false);
        session.commands.clear();snap.playing=true;
        assert(call(ActorsMcp<2>,import)["error"]=="scene_not_ready_for_import");
    }

    {
        State session;bool used=false;
        DesktopSessionMessage(session,used,R"({"version":1,"action":"snapshot"})");
        DesktopSessionDisconnected(session,used);assert(session.commands.empty());
        auto accepted=Json::parse(DesktopSessionMessage(session,used,R"({"version":1,"action":"enable_resources","enabled":true})"));
        assert(accepted["accepted"]==true&&used&&session.commands.size()==1);
        DesktopSessionDisconnected(session,used);
        assert(!used&&session.commands.size()==2&&session.commands[0].instance==1&&session.commands[1].action==Action::EnableResourceControls&&session.commands[1].instance==0);
        DesktopSessionDisconnected(session,used);assert(session.commands.size()==2);
    }
    State s;s.ready=true;
    assert(!s.dialogOpen&&s.catalogStartup.Pending()&&!s.sceneRequested);
    for(int i=0;i<120;++i)TickImpl(&s,1.0f/60.0f);
    assert(!s.snapshot.admitted&&!s.sceneRequested&&s.catalogStartup.Pending());
    assert(s.snapshot.catalogAutoPending);
    assert(s.snapshot.actors.empty()&&s.snapshot.catalog.characters.empty());
    // The pre-Live page may be opened outside a performance scene; a missing
    // runtime must fail closed without dereferencing any game API pointers.
    s.commands.push_back({Action::InspectPreLive});TickImpl(&s,1.0f/60.0f);
    assert(!s.snapshot.preLiveDetected&&s.snapshot.preLiveStatus=="游戏运行时尚未就绪");
    auto reply=Json::parse(DesktopMessage(s,R"({"version":1,"action":"snapshot"})"));
    assert(reply["accepted"]==true&&reply["snapshot"]["admitted"]==false);
    // A settled desktop connection attempts the catalog outside Live once.
    // The unavailable runtime schedules a retry without blocking manual reads.
    assert(!s.catalogStartup.Due(true,false,MonotonicMs()-1000));
    TickImpl(&s,.016f);
    assert(s.snapshot.preLiveCatalogRevision==1&&!s.snapshot.admitted);
    assert(s.catalogStartup.Pending()&&s.snapshot.catalogAutoPending);
    assert(s.snapshot.preLiveCatalogStatus.find("自动重试")!=std::string::npos);
    TickImpl(&s,.016f);assert(s.snapshot.preLiveCatalogRevision==1);
    reply=Json::parse(DesktopMessage(s,R"({"version":1,"action":"read_pre_live_catalog"})"));
    assert(reply["accepted"]==true&&s.commands.size()==1);
    TickImpl(&s,.016f);
    assert(s.snapshot.preLiveCatalogRevision==2&&!s.snapshot.admitted);
    assert(s.catalogStartup.Pending()&&s.snapshot.catalogAutoPending);
    assert(s.snapshot.preLiveCatalogStatus.find("游戏运行时尚未就绪")!=std::string::npos);
    assert(s.snapshot.catalog.characters.empty()&&s.snapshot.resources.empty()&&!s.desktopResourceScan);
    reply=Json::parse(DesktopMessage(s,R"({"version":1,"action":"scan_resources"})"));
    assert(reply["accepted"]==true&&s.commands.size()==1);
    reply=Json::parse(DesktopMessage(s,R"({"version":1,"action":"unknown"})"));
    assert(reply["accepted"]==false&&s.commands.size()==1);
    TickImpl(&s,.016f);assert(!s.snapshot.admitted&&s.snapshot.resources.empty());
    assert(s.snapshot.resourceStatus.find("场景扫描失败")!=std::string::npos);
    s.commands.push_back({Action::Scan});
    s.commands.push_back({Action::ScanResources});
    s.commands.push_back({Action::EnableResourceControls,{},1});
    s.commands.push_back({Action::HideResource});
    s.commands.push_back({Action::CameraColor});
    s.commands.push_back({Action::SelectStage,{},1});
    s.commands.push_back({Action::EnableCreation,{},1}); // unsupported pages cannot enable loading
    {
        Command attach{Action::PmxAttach,{},-77};attach.pmxPath="missing.arpmx";
        s.commands.push_back(attach);
        Command seek{Action::PmxSeek,{},-77};seek.pmxFrame=10;
        s.commands.push_back(seek);
        s.commands.push_back(Command{Action::PmxDetach,{},-77});
    }
    TickImpl(&s,.016f);
    assert(!s.sceneRequested&&!s.snapshot.admitted);
    assert(!s.snapshot.resourceControls&&s.snapshot.resources.empty());
    assert(s.snapshot.pmxAttachments.empty());
    reply=Json::parse(DesktopMessage(s,R"({"version":1,"action":"pmx_status"})"));
    assert(reply["accepted"]==true&&reply["pmx"]["attachments"].is_array()&&reply["pmx"]["attachments"].empty());
    s.commands.push_back({Action::Spawn,Preset{"id","test","hski","body","head"},1});
    TickImpl(&s,.016f);
    assert(!s.snapshot.mutationsEnabled);
    for(int i=0;i<128;++i) {
        s.commands.push_back({Action::Spawn,Preset{"id","test","hume","body","head"},1});
        s.commands.push_back({Action::Remove,{},1});
        s.commands.push_back({Action::Move,{},1,{1,2,3}});
    }
    TickImpl(&s,.016f);
    // The frame pump rejects spawn earlier at the scene gate; no native
    // mutation entry point is reached on an unsupported page.
    assert(!s.snapshot.admitted&&!s.native.MutationsEnabled());
    s.native.SuspendScene();s.native.Shutdown();
    assert(s.native.PerformanceScene()==0&&!s.snapshot.mutationsEnabled);
    std::cout<<"Actual plugin startup pump: catalog waits for a desktop connection or admission; 120 idle frames and lifecycle passed\n";
}
