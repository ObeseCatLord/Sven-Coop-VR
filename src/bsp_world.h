#ifndef SVENVR_BSP_WORLD_H
#define SVENVR_BSP_WORLD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    float position[3];
    float color[3];
} VrWorldVertex;

typedef struct {
    VrWorldVertex *vertices;
    uint32_t count;
} VrBspWorld;

/* Decode only the static world model from a little-endian GoldSrc BSP v30. */
bool vr_bsp_world_decode(VrBspWorld *world, const void *data, size_t size);
void vr_bsp_world_destroy(VrBspWorld *world);

#endif
