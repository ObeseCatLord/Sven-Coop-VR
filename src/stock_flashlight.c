#include "stock_flashlight.h"
#include <math.h>
#include <string.h>

static bool matches(const VrEngineLight *light, int key, float radius, double now)
{
    return light && light->key == key && light->radius == radius &&
        light->expires >= (float)now && light->expires <= (float)(now + .25);
}

bool vr_stock_flashlight_matches(const VrEngineLight *world, const VrEngineLight *entity,
    int player, double now)
{
    return player >= 1 && player <= 64 && isfinite(now) &&
        matches(world, player, 80, now) && matches(entity, player + 64, 128, now);
}

bool vr_stock_flashlight_apply(VrStockFlashlight *patch, VrEngineLight *world,
    VrEngineLight *entity, int player, double now, const VrFlashlight *beam)
{
    if (patch->world.light || !vr_stock_flashlight_matches(world, entity, player, now) ||
        !(beam->range > 0 && beam->range <= 2000)) return false;

    VrEngineLight target = *world, near = *entity;
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (!isfinite(beam->origin[axis]) || !(fabsf(beam->direction[axis]) <= 1)) return false;
        target.origin[axis] = beam->origin[axis] + beam->range * beam->direction[axis];
        near.origin[axis] = beam->origin[axis] + fminf(18, beam->range) * beam->direction[axis];
    }
    float falloff = fminf(1, 500 / beam->range);
    memset(target.color, (int)(255 * falloff * falloff), sizeof(target.color));
    patch->world = (VrFlashlightLight){world, *world, target};
    patch->entity = (VrFlashlightLight){entity, *entity, near};
    *world = target;
    *entity = near;
    return true;
}

static void restore(VrFlashlightLight *entry)
{
    if (entry->light && !memcmp(entry->light, &entry->rendered, sizeof(entry->rendered)))
        *entry->light = entry->before;
    entry->light = NULL;
}

void vr_stock_flashlight_restore(VrStockFlashlight *patch)
{
    restore(&patch->world);
    restore(&patch->entity);
}
