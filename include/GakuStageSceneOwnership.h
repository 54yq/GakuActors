#pragma once
#include <cstdint>

inline constexpr char kGakuStageSceneOwnershipService[] = "gakustage.scene-ownership/v1";
struct GakuStageSceneOwnershipV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*ownsPhotographyBackground)();
};
