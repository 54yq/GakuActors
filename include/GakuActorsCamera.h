#pragma once
#include <GakuPlugin.h>

#define GAKU_SERVICE_ACTORS_FREE_CAMERA "gakuactors.free-camera/v1"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GakuActorsFreeCameraStateV1 {
    uint32_t canEnable;
    uint32_t enabled;
    uint32_t handoffPending;
    uint32_t commandQueued;
    char message[512];
} GakuActorsFreeCameraStateV1;

typedef struct GakuActorsFreeCameraV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    GakuStatus (*getState)(void* context, GakuActorsFreeCameraStateV1* output);
    /* Queues the same game-thread action used by the Actors interface. */
    GakuStatus (*setEnabled)(void* context, uint32_t enabled);
} GakuActorsFreeCameraV1;

#ifdef __cplusplus
}
#endif
