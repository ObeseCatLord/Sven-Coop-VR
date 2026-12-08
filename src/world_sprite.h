#ifndef SVENVR_WORLD_SPRITE_H
#define SVENVR_WORLD_SPRITE_H

#include "world_brush.h"
#include <stddef.h>

enum { VrSpriteAtlasSize = 2048, VrSpriteMaxInstances = 256 };
/* GoldSrc HUD_AddEntity types used for native sprites. */
enum { VrSpriteNetworked = 0, VrSpriteTemporary = 2, VrSpriteBeam = 3, VrSpriteFragmented = 4 };
typedef struct VrSpriteCache VrSpriteCache;
typedef struct VrSpriteAsset VrSpriteAsset;

enum { VrBeamSine = 0x10, VrBeamSolid = 0x20, VrBeamShadeIn = 0x40, VrBeamShadeOut = 0x80 };

typedef struct {
    float target[3], frame_rate, scroll, noise;
    unsigned links[2], flags;
    bool active;
} VrWorldBeam;

typedef struct {
    char path[128];
    int entity;
    const void *local_entity; /* Per-frame identity for unnumbered client entities. */
    bool temporary;
    float origin[3], angles[3], scale, frame, opacity, tint[3];
    VrBrushBlend blend;
    VrWorldBeam beam;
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

typedef struct {
    float origin[3], axes[3][3];
    float phase, repeat, brightness[2];
} VrBeamSpan;

bool vr_sprite_capture(VrSpriteFrame *frame, int type, const void *entity, const char *name);
void vr_sprite_resolve_beams(VrSpriteFrame *frame, void *(*entity_by_index)(int));
unsigned vr_beam_span_count(const VrSpriteInstance *sprite);
bool vr_beam_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const float eye[3],
    float time, unsigned index, unsigned count);
const VrSpriteAsset *vr_sprite_load(VrSpriteCache **cache, const char *name);
const VrSpriteAsset *vr_sprite_decode(VrSpriteCache **cache, const void *bytes, size_t size);
const unsigned char *vr_sprite_atlas(const VrSpriteCache *cache, unsigned *revision, unsigned *rows);
bool vr_sprite_draw_info(VrSpriteDraw *out, const VrSpriteAsset *asset, const VrSpriteInstance *sprite,
    const float eye[3], const float view_projection[16], float time);
void vr_sprite_cache_destroy(VrSpriteCache *cache);

#endif
