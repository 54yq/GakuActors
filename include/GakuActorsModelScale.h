#pragma once
#include <stdint.h>

// Optional read-only bridge. Query on the Unity thread with the controller's
// instance ID, never a Stage animation ID. Zero means no whole external model.
// The returned factor excludes all transient scaling applied by the director.
#define GAKU_SERVICE_ACTORS_MODEL_SCALE "gakuactors.model-scale/v1"
struct GakuActorsModelScaleV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    float (*readBase)(void* context, int controllerId);
};
