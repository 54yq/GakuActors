#include <GakuPlugin.h>
#include "../src/MotionActorRelease.hpp"
#include "GakuActorsVersion.h"
#include <windows.h>
#include <cassert>
#include <iostream>
#include <cstring>

static void CheckActorRelease() {
    using namespace GakuActors;
    static int calls=0;
    static GakuStatus reply=GAKU_OK;
    GakuMotionActorReleaseServiceV1 svc{1,sizeof(svc),[](int32_t scene,int32_t instance,uint32_t flags){
        assert(scene==-25&&instance==-114&&flags==0);++calls;return reply;
    }};
    GakuHostApi host{};
    host.queryService=[](void* context,const char* name,uint32_t version,uint32_t size,void* out){
        assert(!std::strcmp(name,GAKU_MOTION_ACTOR_RELEASE_SERVICE)&&version==1&&size==sizeof(GakuMotionActorReleaseServiceV1));
        if(!context)return GAKU_E_UNAVAILABLE;
        std::memcpy(out,context,size);return GAKU_OK;
    };
    const auto release=[&](bool detected){return ReleaseMotionActor(host,detected,-25,-114);};
    assert(release(false)==GAKU_OK&&release(true)==GAKU_E_UNAVAILABLE);
    host.hostContext=&svc;
    assert(ReleaseMotionActor(host,true,0,-114)==GAKU_E_INVALID_ARGUMENT);
    assert(ReleaseMotionActor(host,true,-25,0)==GAKU_E_INVALID_ARGUMENT);
    svc.abiVersion=2;assert(release(true)==GAKU_E_VERSION);
    svc.abiVersion=1;--svc.structSize;assert(release(true)==GAKU_E_VERSION);
    ++svc.structSize;assert(calls==0);
    for(auto status:{GAKU_E_CONFLICT,GAKU_E_INTERNAL,GAKU_E_UNAVAILABLE,GAKU_OK}){
        reply=status;assert(release(false)==status);
    }
    assert(calls==4);
    svc.releaseActor=nullptr;assert(release(true)==GAKU_E_VERSION);
}

int wmain(int argc,wchar_t** argv) {
    CheckActorRelease();
    assert(argc==2);
    HMODULE dll=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    assert(dll);const auto query=reinterpret_cast<FnGakuPlugin_Query>(GetProcAddress(dll,"GakuPlugin_Query"));assert(query);
    GakuPluginDescriptor d{};std::memset(&d,0x5a,sizeof(d));const auto before=d;
    assert(query(999,sizeof(d),&d)==GAKU_E_VERSION&&std::memcmp(&d,&before,sizeof(d))==0);
    assert(query(1,1,&d)==GAKU_E_SIZE&&std::memcmp(&d,&before,sizeof(d))==0);
    assert(query(1,sizeof(d),nullptr)==GAKU_E_INVALID_ARGUMENT);
    assert(query(1,sizeof(d),&d)==GAKU_OK);
    assert(std::strcmp(d.id,"gakuactors")==0&&d.activate&&d.onTick&&d.onDesktopUi&&d.shutdown);
    assert(std::strcmp(d.version,GAKUACTORS_VERSION)==0);
    assert(d.onActorTick!=nullptr); // read-only scene admission, no private detour
    void* state=nullptr;assert(d.activate(nullptr,&state)==GAKU_E_INVALID_ARGUMENT&&state==nullptr);
    FreeLibrary(dll);std::cout<<"Plugin ABI query and independent lifecycle checks passed\n";
}
