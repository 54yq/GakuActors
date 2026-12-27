#pragma once
#include "GakuPlugin.h"

// Optional service. The provider owns both indexed draw leases. Attach and
// detach on the Unity thread. The callback runs synchronously on the calling
// D3D11 thread for a single triangle with one instance. Never retain the
// continuation, its argument or the borrowed context beyond the callback.
// Client code must stay resident through in-flight draws, as for Loader hooks.
#define GAKU_SERVICE_INDEXED_DRAW "gakuactors.indexed-draw/v1"
struct ID3D11DeviceContext;
typedef void (*GakuIndexedTriangleFn)(struct ID3D11DeviceContext* context,
    void (*issue)(void*),void* argument);
typedef struct GakuIndexedDrawV1 {
    uint32_t abiVersion,structSize;
    GakuStatus (*attach)(struct ID3D11DeviceContext*,GakuIndexedTriangleFn);
    GakuStatus (*detach)(GakuIndexedTriangleFn);
} GakuIndexedDrawV1;
