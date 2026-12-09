#ifndef SVENVR_STOCK_FLASHLIGHT_H
#define SVENVR_STOCK_FLASHLIGHT_H

#include "world_camera.h"

typedef struct {
    VrEngineLight *light;
    VrEngineLight before, rendered;
} VrFlashlightLight;

typedef struct {
    VrFlashlightLight world, entity;
} VrStockFlashlight;

/* The stock renderer owns allocation, keys, and expiry. */
bool vr_stock_flashlight_matches(const VrEngineLight *world, const VrEngineLight *entity,
    int player, double now);
bool vr_stock_flashlight_apply(VrStockFlashlight *patch, VrEngineLight *world,
    VrEngineLight *entity, int player, double now, const VrFlashlight *beam);
void vr_stock_flashlight_restore(VrStockFlashlight *patch);

#endif
