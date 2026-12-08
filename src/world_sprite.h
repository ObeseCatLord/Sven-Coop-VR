#ifndef SVENVR_WORLD_SPRITE_H
#define SVENVR_WORLD_SPRITE_H

#include "world_brush.h"
#include <stddef.h>

enum { VrSpriteAtlasSize = 2048, VrSpriteMaxInstances = 256 };
typedef struct VrSpriteCache VrSpriteCache;
typedef struct VrSpriteAsset VrSpriteAsset;

typedef struct {
    char path[128];
    int entity;
    float origin[3], angles[3], scale, frame, opacity, tint[3];
    VrBrushBlend blend;
} VrSpriteInstance;

typedef struct {
    VrSpriteInstance instances[VrSpriteMaxInstances];
    unsigned count;
} VrSpriteFrame;

typedef struct {
    float tile[4];
    float origin[3], axes[3][3];
    VrBrushBlend blend;
} VrSpriteDraw;

bool vr_sprite_capture(VrSpriteFrame *frame, int type, const void *entity, const char *name);
const VrSpriteAsset *vr_sprite_load(VrSpriteCache **cache, const char *name);
const VrSpriteAsset *vr_sprite_decode(VrSpriteCache **cache, const void *bytes, size_t size);
const unsigned char *vr_sprite_atlas(const VrSpriteCache *cache, unsigned *revision, unsigned *rows);
bool vr_sprite_draw_info(VrSpriteDraw *out, const VrSpriteAsset *asset, const VrSpriteInstance *sprite,
    const float eye[3], const float view_projection[16], float time);
void vr_sprite_cache_destroy(VrSpriteCache *cache);

#endif
