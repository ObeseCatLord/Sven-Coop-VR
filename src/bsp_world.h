#ifndef SVENVR_BSP_WORLD_H
#define SVENVR_BSP_WORLD_H

#include "bsp_visibility.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    float position[3];
    float color[3];
    float uv[2], tile[4], light_uv[2];
} VrWorldVertex;

typedef struct {
    VrWorldVertex *vertices;
    VrWorldMesh *models;
    float (*model_centers)[3];
    VrBspVisibility *visibility;
    unsigned model_count;
    uint32_t count;
    unsigned char *atlas;
    uint32_t atlas_width, atlas_height, materials, lightmaps, sky_faces, liquid_faces;
} VrBspWorld;

/* Decode the static world and inline brush models from a little-endian GoldSrc BSP v30. */
bool vr_bsp_world_decode(VrBspWorld *world, const void *data, size_t size);
bool vr_bsp_world_decode_map(VrBspWorld *world, const void *data, size_t size, const char *path);
void vr_bsp_world_destroy(VrBspWorld *world);

#endif
