#ifndef SVENVR_WORLD_SPRITE_H
#define SVENVR_WORLD_SPRITE_H

#include "world_brush.h"
#include <stddef.h>
#include <stdint.h>

enum { VrSpriteAtlasSize = 2048, VrSpriteMaxInstances = 256, VrBeamTrailCapacity = 2048, VrParticleMaxCount = 2048, VrTracerMaxCount = 1024 };
/* GoldSrc HUD_AddEntity types used for native sprites. */
enum { VrSpriteNetworked = 0, VrSpriteTemporary = 2, VrSpriteBeam = 3, VrSpriteFragmented = 4 };
typedef struct VrSpriteCache VrSpriteCache;
typedef struct VrSpriteAsset VrSpriteAsset;

enum { VrBeamSine = 0x10, VrBeamSolid = 0x20, VrBeamShadeIn = 0x40, VrBeamShadeOut = 0x80 };

typedef enum { VrBeamPoint = 0, VrBeamTorus = 19, VrBeamDisk = 20, VrBeamCylinder = 21, VrBeamFollow = 22, VrBeamRing = 24 } VrBeamShape;

typedef struct {
    float target[3], frame_rate, scroll, noise, frequency;
    VrBeamShape shape;
    int segments;
    unsigned links[2], flags, trail_first, trail_count;
    bool active, transient;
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

typedef struct { float position[3], brightness; } VrBeamTrailPoint;
typedef struct { float position[3]; uint8_t color, alpha; } VrParticleSample;
typedef struct { float start[3]; uint32_t rgba; float end[3], half_width; } VrTracerSample;

typedef struct {
    VrSpriteInstance instances[VrSpriteMaxInstances];
    VrBeamTrailPoint trail[VrBeamTrailCapacity];
    VrParticleSample particles[VrParticleMaxCount];
    VrTracerSample tracers[VrTracerMaxCount];
    unsigned count, trail_count, particle_count, tracer_count;
} VrSpriteFrame;

typedef struct {
    float tile[4];
    float origin[3], axes[3][3];
    VrBrushBlend blend;
} VrSpriteDraw;

typedef struct {
    float origin[3], axes[3][3];
    float phase, repeat, brightness[2];
    bool shade_across;
} VrBeamSpan;

/* Sven 5.26 stores the beam pool with 32-bit links on both desktop builds. */
enum { VrEngineBeamCount = 128 };
typedef struct {
    uint32_t next;
    int32_t type;
    uint32_t flags;
    float source[3], target[3], delta[3], age_fraction, frequency, die, width, amplitude;
    float color[3], brightness, speed, frame_rate, frame;
    int32_t segments, start, end, model, frames;
    uint32_t followed_model, particles;
} VrEngineBeam;

typedef struct {
    float origin[3];
    uint16_t color, packed_color;
    uint32_t next;
    float velocity[3], ramp, die;
    uint32_t type, death_callback, think_callback, context;
} VrEngineParticle;

typedef struct {
    const VrEngineParticle *items;
    uintptr_t address;
    unsigned count;
} VrEngineParticlePool;

void vr_sprite_capture_beams(VrSpriteFrame *frame, const VrEngineBeam *pool, uintptr_t pool_address,
    uintptr_t active, double time, const char *(*model_name)(int), const VrEngineParticlePool *particles);
void vr_sprite_capture_particles(VrSpriteFrame *frame, const VrEngineParticlePool *pool,
    uintptr_t active, double time);
void vr_sprite_capture_tracers(VrSpriteFrame *frame, const VrEngineParticlePool *pool,
    uintptr_t active, double time, const float custom_color[4]);
bool vr_sprite_capture(VrSpriteFrame *frame, int type, const void *entity, const char *name);
void vr_sprite_resolve_beams(VrSpriteFrame *frame, void *(*entity_by_index)(int));
unsigned vr_beam_span_count(const VrSpriteInstance *sprite);
bool vr_beam_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const float eye[3],
    float time, unsigned index, unsigned count);
bool vr_beam_trail_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const VrBeamTrailPoint points[],
    const float eye[3], unsigned index);
const VrSpriteAsset *vr_sprite_load(VrSpriteCache **cache, const char *name);
const VrSpriteAsset *vr_sprite_decode(VrSpriteCache **cache, const void *bytes, size_t size);
const unsigned char *vr_sprite_atlas(const VrSpriteCache *cache, unsigned *revision, unsigned *rows);
bool vr_sprite_draw_info(VrSpriteDraw *out, const VrSpriteAsset *asset, const VrSpriteInstance *sprite,
    const float eye[3], const float view_projection[16], float time);
void vr_sprite_cache_destroy(VrSpriteCache *cache);

#endif
