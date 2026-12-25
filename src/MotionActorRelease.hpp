#pragma once
#include <GakuMotionActorRelease.h>

namespace GakuActors {
// Called on the Unity thread after validating the owned lease. A missing
// optional provider is different from a provider refusing a live release.
inline GakuStatus ReleaseMotionActor(const GakuHostApi& host,bool motionDetected,int scene,int instance) {
    if(!scene||!instance||!host.queryService)return GAKU_E_INVALID_ARGUMENT;
    GakuMotionActorReleaseServiceV1 api{};
    const auto status=host.queryService(host.hostContext,GAKU_MOTION_ACTOR_RELEASE_SERVICE,
        GAKU_MOTION_ACTOR_RELEASE_VERSION,sizeof(api),&api);
    if(status==GAKU_E_UNAVAILABLE&&!motionDetected)return GAKU_OK;
    if(status!=GAKU_OK)return status;
    if(api.abiVersion!=GAKU_MOTION_ACTOR_RELEASE_VERSION||api.structSize<sizeof(api)||!api.releaseActor)
        return GAKU_E_VERSION;
    return api.releaseActor(scene,instance,0);
}
}
