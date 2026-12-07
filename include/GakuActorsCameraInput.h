#pragma once
#include <stdint.h>

#define GAKU_SERVICE_ACTORS_CAMERA_INPUT "gakuactors.camera-input"

typedef struct GakuActorsCameraPoseV1 {
    float position[3];
    float rotation[4];
    float fov;
    uint32_t firstPerson;
} GakuActorsCameraPoseV1;

typedef struct GakuActorsCameraInputV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    /* Unity main thread. A non-null seed enables input and pose sampling. Returns GakuStatus. */
    int32_t (*setSeed)(const GakuActorsCameraPoseV1* seed);
    uint32_t (*sample)(GakuActorsCameraPoseV1* output);
    uint32_t (*isReady)(void);
} GakuActorsCameraInputV1;
