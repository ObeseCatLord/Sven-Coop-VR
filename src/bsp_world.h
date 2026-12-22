#ifndef SVENVR_BSP_WORLD_H
#define SVENVR_BSP_WORLD_H

#include "bsp_visibility.h"
#include "world_sky.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { VrLightStyleCount = 256 };

typedef struct {
    float position[3];
    float color[3];
    float uv[2], tile[4], light_uv[2];
    float light_stride;
    uint8_t light_styles[4];
    uint32_t animation;
} VrWorldVertex;

typedef struct {
    uint32_t root;
    float minimum[3], maximum[3];
    VrBspFog fog;
} VrBspLiquidVolume;

typedef struct {
    VrWorldVertex *vertices;
    VrWorldMesh *models;
    float (*model_centers)[3];
    VrBspLiquidVolume *liquid_volumes;
    VrBspVisibility *visibility;
    unsigned model_count;
    char sky_name[VrSkyNameSize];
    bool has_sky_portals;
    uint32_t count;
    unsigned char *atlas;
    uint32_t atlas_width, atlas_height, materials, lightmaps, sky_faces, liquid_faces, liquid_triangles, animations;
    uint32_t lost_tiles;  /* Textures and lightmaps that did not fit. */
    uint32_t atlas_limit; /* Input: tallest image the device accepts, or 0 for the default. */
} VrBspWorld;

/* Decode the static world and inline brush models from a little-endian GoldSrc BSP v30. */
bool vr_bsp_world_decode(VrBspWorld *world, const void *data, size_t size);
bool vr_bsp_world_decode_map(VrBspWorld *world, const void *data, size_t size, const char *path);
void vr_bsp_world_destroy(VrBspWorld *world);
VrBspFog vr_bsp_brush_fog(const VrBspVisibility *vis, const VrBspLiquidVolume *volume,
    const float point[3], int contents);

#endif
