#include "world_sprite.h"
#include "view_axes.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SpriteHeader = 40, SpritePalette = 256, MaxAssets = 128, MaxGroups = 512,
    MaxFrames = 1024, MaxFile = 16*1024*1024
};
enum { SpriteNormal, SpriteAdditive, SpriteIndexedAlpha, SpriteAlphaTest };
enum { FacingUpright = 0, FixedFacingUpright, Facing, Oriented, FacingRolled };
enum { Single, Group, Angled };
/* Stock Sven 5.26 i386 cl_entity_t offsets. */
enum { ModelIndex = 0x2d8, RenderPose = 0xb48, Attachment = 0xb60, AttachmentCount = 4 };
enum { BeamPoints, BeamEntPoint, BeamEnts };

typedef struct {
    unsigned first, count, kind;
} FrameGroup;
typedef struct {
    int left, top;
    unsigned width, height, x, y;
    float until;
    bool packed;
} SpriteCel;
typedef struct {
    SpriteCel cel;
    const unsigned char *indices;
} SourceCel;

struct VrSpriteAsset {
    char name[128];
    unsigned orientation, format, groups;
    FrameGroup *group;
    SpriteCel *cel;
};

struct VrSpriteCache {
    unsigned count, revision, x, y, row_height;
    unsigned char *pixels;
    VrSpriteAsset assets[MaxAssets];
};

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static float real32(const unsigned char *p)
{
    uint32_t bits = le32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static const unsigned char *take(const unsigned char **cursor, const unsigned char *end, size_t count)
{
    if (count > (size_t)(end - *cursor)) return NULL;
    const unsigned char *result = *cursor;
    *cursor += count;
    return result;
}

static bool parse_groups(VrSpriteAsset *asset, SourceCel cels[MaxFrames], unsigned *total,
    const unsigned char *cursor, const unsigned char *end)
{
    for (unsigned i = 0; i < asset->groups; ++i) {
        const unsigned char *mode = take(&cursor, end, 4);
        if (!mode || le32(mode) > Angled) return false;
        unsigned kind = le32(mode), count = 1;
        const unsigned char *intervals = NULL;
        if (kind != Single) {
            const unsigned char *length = take(&cursor, end, 4);
            if (!length) return false;
            count = le32(length);
            if (!count || count > MaxFrames || (kind == Angled && count != 8)) return false;
            intervals = take(&cursor, end, count * 4u);
            if (!intervals) return false;
        }
        if (count > MaxFrames - *total) return false;
        asset->group[i] = (FrameGroup){.kind = kind, .first = *total, .count = count};
        float previous = 0;
        for (unsigned j = 0; j < count; ++j) {
            const unsigned char *header = take(&cursor, end, 16);
            if (!header) return false;
            unsigned width = le32(header+8), height = le32(header+12);
            int left = (int32_t)le32(header), top = (int32_t)le32(header+4);
            if (!width || !height || width > VrSpriteAtlasSize || height > VrSpriteAtlasSize ||
                left < -4096 || left > 4096 || top < -4096 || top > 4096)
                return false;
            const unsigned char *indices = take(&cursor, end, (size_t)width * height);
            float until = kind == Group ? real32(intervals + j*4) : 0;
            if (!indices || (kind == Group && (!isfinite(until) || until <= previous))) return false;
            cels[(*total)++] = (SourceCel){.cel = {left, top, width, height, 0, 0, until, false},
                .indices = indices};
            previous = until;
        }
    }
    return true;
}

static void pack_cel(VrSpriteCache *cache, SpriteCel *cel, const SourceCel *source,
    const unsigned char *palette, unsigned format)
{
    *cel = source->cel;
    unsigned x = cache->x, y = cache->y;
    if (x + cel->width > VrSpriteAtlasSize) {
        x = 0;
        y += cache->row_height;
    }
    if (y + cel->height > VrSpriteAtlasSize) return;
    if (!cache->pixels) cache->pixels = calloc(VrSpriteAtlasSize*VrSpriteAtlasSize, 4);
    if (!cache->pixels) return;
    for (unsigned row = 0; row < cel->height; ++row) {
        unsigned char *out = cache->pixels + ((size_t)(y+row)*VrSpriteAtlasSize+x)*4;
        for (unsigned col = 0; col < cel->width; ++col, out += 4) {
            unsigned index = source->indices[row*cel->width+col];
            memcpy(out, palette + 3*(format == SpriteIndexedAlpha ? 255 : index), 3);
            out[3] = format == SpriteIndexedAlpha ? index :
                (format == SpriteAlphaTest && index == 255 ? 0 : 255);
        }
    }
    if (y != cache->y) cache->row_height = 0;
    if (cel->height > cache->row_height) cache->row_height = cel->height;
    cache->x = x + cel->width;
    cache->y = y;
    cel->packed = true;
    cel->x = x;
    cel->y = y;
    ++cache->revision;
}

static bool decode(VrSpriteCache *cache, VrSpriteAsset *asset, const void *bytes, size_t size)
{
    const unsigned char *data = bytes;
    const size_t palette_end = SpriteHeader + 2 + 3*SpritePalette;
    if (!data || size < palette_end || size > MaxFile || memcmp(data, "IDSP", 4) ||
        le32(data+4) != 2 || data[40] != 0 || data[41] != 1)
        return false;
    unsigned orientation = le32(data+8), format = le32(data+12), groups = le32(data+28);
    if (orientation > FacingRolled || format > SpriteAlphaTest || !groups || groups > MaxGroups) return false;

    VrSpriteAsset decoded = {.orientation = orientation, .format = format, .groups = groups};
    decoded.group = calloc(groups, sizeof(*decoded.group));
    if (!decoded.group) return false;
    SourceCel source[MaxFrames];
    unsigned total = 0;
    if (parse_groups(&decoded, source, &total, data + palette_end, data + size))
        decoded.cel = calloc(total, sizeof(*decoded.cel));
    if (!decoded.cel) {
        free(decoded.group);
        return false;
    }
    for (unsigned i = 0; i < total; ++i)
        pack_cel(cache, &decoded.cel[i], &source[i], data + SpriteHeader + 2, format);
    strcpy(decoded.name, asset->name);
    *asset = decoded;
    return true;
}

static VrSpriteAsset *new_asset(VrSpriteCache **cache)
{
    if (!*cache) *cache = calloc(1, sizeof(**cache));
    if (!*cache || (*cache)->count == MaxAssets) return NULL;
    return &(*cache)->assets[(*cache)->count++];
}

const VrSpriteAsset *vr_sprite_decode(VrSpriteCache **cache, const void *bytes, size_t size)
{
    VrSpriteAsset *asset = new_asset(cache);
    if (!asset) return NULL;
    if (decode(*cache, asset, bytes, size)) return asset;
    --(*cache)->count;
    return NULL;
}

static bool sprite_name(const char *name, char canonical[128])
{
    if (!name) return false;
    size_t length = 0;
    while (length < 128 && name[length]) {
        canonical[length] = (char)tolower((unsigned char)name[length]);
        ++length;
    }
    if (length < 13 || length == 128) return false;
    canonical[length] = 0;
    return !strncmp(canonical, "sprites/", 8) && !strstr(canonical, "..") &&
        !strpbrk(canonical, "\\:") && !strcmp(canonical + length - 4, ".spr");
}

const VrSpriteAsset *vr_sprite_load(VrSpriteCache **cache, const char *name)
{
    char canonical[128];
    if (!sprite_name(name, canonical)) return NULL;
    if (*cache)
        for (unsigned i = 0; i < (*cache)->count; ++i)
            if (!strcmp((*cache)->assets[i].name, canonical)) return &(*cache)->assets[i];
    VrSpriteAsset *asset = new_asset(cache);
    if (!asset) return NULL;
    strcpy(asset->name, canonical);
    static const char *const roots[] = {"svencoop_addon", "svencoop", "svencoop_downloads"};
    char path[160];
    FILE *file = NULL;
    for (unsigned i = 0; i < sizeof(roots)/sizeof(*roots) && !file; ++i) {
        snprintf(path, sizeof(path), "%s/%s", roots[i], name);
        file = fopen(path, "rb");
        /* Old map entities can capitalize names stored in lowercase on disk. */
        if (!file && strcmp(name, canonical)) {
            snprintf(path, sizeof(path), "%s/%s", roots[i], canonical);
            file = fopen(path, "rb");
        }
    }
    if (!file) return asset;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length > 0 && length <= MaxFile && fseek(file, 0, SEEK_SET) == 0) {
        unsigned char *data = malloc((size_t)length);
        if (data && fread(data, 1, (size_t)length, file) == (size_t)length)
            decode(*cache, asset, data, (size_t)length);
        free(data);
    }
    fclose(file);
    return asset;
}

const unsigned char *vr_sprite_atlas(const VrSpriteCache *cache, unsigned *revision, unsigned *rows)
{
    *revision = cache ? cache->revision : 0;
    *rows = cache ? cache->y + cache->row_height : 0;
    return cache ? cache->pixels : NULL;
}

void vr_sprite_cache_destroy(VrSpriteCache *cache)
{
    if (!cache) return;
    for (unsigned i = 0; i < cache->count; ++i) {
        free(cache->assets[i].group);
        free(cache->assets[i].cel);
    }
    free(cache->pixels);
    free(cache);
}

/* Use the same server beam fields as Lambda1VR's R_BeamDrawCustomEntity. */
static bool capture_beam(VrSpriteInstance *sprite, const unsigned char *state, unsigned mode)
{
    enum { Target = 0x2cc, Sequence = 0x2dc, Skin = 0x2e8, AnimTime = 0x30c,
        FrameRate = 0x310, Body = 0x314 };
    unsigned shape = mode & 15;
    VrWorldBeam *beam = &sprite->beam;
    if (shape > BeamEnts || sprite->scale <= 0) return false;
    beam->active = true;
    beam->flags = mode & 0xf0;
    memcpy(beam->target, state + Target, sizeof(beam->target));
    memcpy(&beam->scroll, state + AnimTime, sizeof(beam->scroll));
    memcpy(&beam->frame_rate, state + FrameRate, sizeof(beam->frame_rate));
    int32_t noise;
    memcpy(&noise, state + Body, sizeof(noise));
    beam->noise = fminf(10, fmaxf(0, noise / 100.f));
    if (shape == BeamEntPoint || shape == BeamEnts) {
        uint32_t start = 0;
        uint16_t end;
        if (shape == BeamEnts) memcpy(&start, state + Sequence, sizeof(start));
        memcpy(&end, state + Skin, sizeof(end));
        if (start > UINT16_MAX || (shape == BeamEnts && (!start || !end))) return false;
        beam->links[0] = start;
        beam->links[1] = end;
    }
    if (!isfinite(beam->scroll) || !isfinite(beam->frame_rate)) return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(beam->target[i])) return false;
    sprite->blend = beam->flags & VrBeamSolid ? VrBrushOpaque : VrBrushAdditive;
    return true;
}

bool vr_sprite_capture(VrSpriteFrame *frame, int type, const void *entity, const char *name)
{
    enum { NoDraw = 128, Frame = 0x2e0, Effects = 0x2ec, Scale = 0x2f0,
        RenderMode = 0x2f8, RenderAmount = 0x2fc, RenderColor = 0x300 };
    bool temporary = type == VrSpriteTemporary;
    bool local = temporary || type == VrSpriteFragmented;
    bool beam = type == VrSpriteBeam;
    char canonical[128];
    if ((!local && !beam && type != VrSpriteNetworked) || !entity || !sprite_name(name, canonical))
        return false;
    VrSpriteInstance sprite = {.opacity = 1, .tint = {1,1,1}, .temporary = temporary,
        .local_entity = local ? entity : NULL};
    const unsigned char *state = entity;
    uint32_t effects, mode;
    if (!local) memcpy(&sprite.entity, state, sizeof(sprite.entity));
    memcpy(&effects, state + Effects, sizeof(effects));
    memcpy(&mode, state + RenderMode, sizeof(mode));
    /* Temporary effects can reuse curstate.effects as the flicker phase. */
    if ((!local && sprite.entity <= 0) || (!temporary && (effects & NoDraw)) ||
        mode > (beam ? 255u : 5u)) return false;
    memcpy(&sprite.frame, state + Frame, sizeof(float));
    memcpy(&sprite.scale, state + Scale, sizeof(float));
    memcpy(sprite.origin, state + RenderPose, sizeof(sprite.origin));
    memcpy(sprite.angles, state + RenderPose + sizeof(sprite.origin), sizeof(sprite.angles));
    if (!isfinite(sprite.frame) || !isfinite(sprite.scale) || sprite.scale < 0 || sprite.scale > (beam ? 512 : 64))
        return false;
    if (beam && !capture_beam(&sprite, state, mode)) return false;
    if (sprite.scale == 0) sprite.scale = 1;
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(sprite.origin[i]) || !isfinite(sprite.angles[i])) return false;
    if (mode || sprite.beam.active) {
        int32_t amount;
        memcpy(&amount, state + RenderAmount, sizeof(amount));
        sprite.opacity = fminf(1, fmaxf(0, amount/255.f));
        if (sprite.opacity == 0) return false;
        if (!sprite.beam.active) sprite.blend = mode == 3 || mode == 5 ? VrBrushAdditive : VrBrushAlpha;
    }
    if (sprite.beam.active || state[RenderColor] || state[RenderColor+1] || state[RenderColor+2])
        for (unsigned i = 0; i < 3; ++i) sprite.tint[i] = state[RenderColor+i]/255.f;
    strcpy(sprite.path, name);
    for (unsigned i = 0; i < frame->count; ++i) {
        VrSpriteInstance *old = &frame->instances[i];
        if (local ? old->local_entity != entity || old->temporary != temporary :
            old->local_entity || old->entity != sprite.entity) continue;
        *old = sprite;
        return true;
    }
    if (frame->count == VrSpriteMaxInstances) return false;
    frame->instances[frame->count++] = sprite;
    return true;
}

_Static_assert(sizeof(VrEngineBeam) == 0x7c && offsetof(VrEngineBeam, model) == 0x6c,
    "Sven 5.26 beam pool layout");

_Static_assert(sizeof(VrEngineParticle) == 0x38 && offsetof(VrEngineParticle, next) == 0x10 &&
    offsetof(VrEngineParticle, die) == 0x24, "Sven 5.26 particle pool layout");

enum { ParticlePoolLimit = 65536 };

static bool particle_index(const VrEngineParticlePool *pool, uintptr_t address, unsigned *index)
{
    if (!pool || !pool->items || !pool->address || pool->count > ParticlePoolLimit ||
        address < pool->address) return false;
    uintptr_t offset = address - pool->address;
    if (offset >= pool->count*sizeof(*pool->items) || offset % sizeof(*pool->items)) return false;
    *index = offset/sizeof(*pool->items);
    return true;
}

void vr_sprite_capture_particles(VrSpriteFrame *frame, const VrEngineParticlePool *pool,
    uintptr_t active, double time)
{
    enum { StaticParticle = 0, BlobParticle = 6 };
    if (!isfinite(time)) return;
    uint8_t visited[ParticlePoolLimit/8] = {0};
    unsigned index;
    while (frame->particle_count < VrParticleMaxCount && particle_index(pool, active, &index)) {
        unsigned byte = index/8, mask = 1u << (index % 8);
        if (visited[byte] & mask) break;
        visited[byte] |= mask;
        VrEngineParticle particle;
        memcpy(&particle, pool->items + index, sizeof(particle));
        active = particle.next;
        if (!isfinite(particle.die) || particle.die <= time || particle.color > 255 ||
            (particle.type == BlobParticle && (particle.context & 255u) != 255) ||
            !isfinite(particle.origin[0]) || !isfinite(particle.origin[1]) || !isfinite(particle.origin[2]))
            continue;

        /* Use Lambda1VR's final 1/16-second fade for moving particles. */
        uint8_t alpha = particle.type == StaticParticle ? 255 :
            (uint8_t)lround(fmin(1, (particle.die - time)*16)*255);
        if (!alpha) continue;
        VrParticleSample *sample = &frame->particles[frame->particle_count++];
        memcpy(sample->position, particle.origin, sizeof(sample->position));
        sample->color = particle.color;
        sample->alpha = alpha;
    }
}

void vr_sprite_capture_tracers(VrSpriteFrame *frame, const VrEngineParticlePool *pool,
    uintptr_t active, double time, const float custom_color[4])
{
    /* Lambda1VR's tracer color indices and separate additive opacity. */
    enum { CustomColor = 4 };
    const uint8_t colors[][3] = {
        {255,255,255}, {255,0,0}, {0,255,0}, {0,0,255}, {0,0,0}, {255,167,17},
        {255,130,90}, {55,60,144}, {255,130,90}, {255,140,90}, {200,130,90}, {255,120,70}
    };
    if (!frame || !isfinite(time)) return;
    uint8_t visited[ParticlePoolLimit/8] = {0};
    unsigned index;
    while (frame->tracer_count < VrTracerMaxCount && particle_index(pool, active, &index)) {
        unsigned bit = 1u << (index % 8);
        if (visited[index / 8] & bit) break;
        visited[index / 8] |= bit;

        VrEngineParticle tracer;
        memcpy(&tracer, pool->items + index, sizeof(tracer));
        active = tracer.next;
        double remaining = tracer.die - time;
        unsigned alpha = tracer.packed_color & 255u;
        if (!alpha || !isfinite(remaining) || remaining <= 0 || !isfinite(tracer.ramp)) continue;

        /* Shorten the streak near expiry, using Sven's current origin and velocity. */
        double scale = fmin(remaining, .1) * tracer.ramp;
        VrTracerSample sample = {.half_width = tracer.type == 0 ? 1.5f : tracer.type == 1 ? .5f : 1.f};
        for (unsigned axis = 0; axis < 3; ++axis) {
            sample.start[axis] = tracer.origin[axis];
            sample.end[axis] = tracer.origin[axis] + (float)(tracer.velocity[axis] * scale);
        }
        float dx = sample.end[0] - sample.start[0], dy = sample.end[1] - sample.start[1];
        float dz = sample.end[2] - sample.start[2], length_squared = dx*dx + dy*dy + dz*dz;
        if (!isfinite(length_squared) || length_squared < .000001f) continue;

        unsigned color = tracer.color < sizeof(colors)/sizeof(*colors) ? tracer.color : CustomColor;
        sample.rgba = alpha << 24;
        for (unsigned axis = 0; axis < 3; ++axis) {
            unsigned byte = colors[color][axis];
            if (color == CustomColor)
                byte = (unsigned)lroundf(255 * fminf(1, fmaxf(0, custom_color[axis])) *
                    fminf(1, fmaxf(0, custom_color[3])));
            sample.rgba |= byte << (8*axis);
        }
        frame->tracers[frame->tracer_count++] = sample;
    }
}


static void trail_point(VrSpriteFrame *frame, unsigned first, const float position[3], float brightness)
{
    if (frame->trail_count == VrBeamTrailCapacity ||
        !isfinite(position[0]) || !isfinite(position[1]) || !isfinite(position[2])) return;
    if (frame->trail_count > first) {
        const float *prev = frame->trail[frame->trail_count-1].position;
        if (hypotf(hypotf(position[0]-prev[0], position[1]-prev[1]), position[2]-prev[2]) < .1f)
            return;
    }
    VrBeamTrailPoint *point = &frame->trail[frame->trail_count++];
    memcpy(point->position, position, sizeof(point->position));
    point->brightness = brightness;
}

static bool capture_trail(VrSpriteFrame *frame, VrWorldBeam *beam, const VrEngineBeam *node,
    double time, const VrEngineParticlePool *pool)
{
    enum { MaxTrailLinks = 64, StartVisible = 0x10000000 };
    if (!(node->amplitude > 0) || !isfinite(node->amplitude) || !node->particles) return false;

    unsigned first = frame->trail_count;
    if ((node->flags & (StartVisible | 1u)) == (StartVisible | 1u))
        trail_point(frame, first, node->source, 1);
    uintptr_t address = node->particles;
    uintptr_t visited[MaxTrailLinks];
    unsigned index;
    for (unsigned i = 0; i < MaxTrailLinks && particle_index(pool, address, &index); ++i) {
        for (unsigned j = 0; j < i; ++j)
            if (visited[j] == address) goto finish;
        visited[i] = address;

        VrEngineParticle particle;
        memcpy(&particle, pool->items + index, sizeof(particle));
        address = particle.next;
        if (isfinite(particle.die) && particle.die > time)
            trail_point(frame, first, particle.origin, fmin(1, (particle.die-time)/node->amplitude));
    }
finish:
    if (frame->trail_count - first < 2) {
        frame->trail_count = first;
        return false;
    }
    beam->trail_first = first;
    beam->trail_count = frame->trail_count - first;
    frame->trail[frame->trail_count-1].brightness = 0;
    return true;
}

void vr_sprite_capture_beams(VrSpriteFrame *frame, const VrEngineBeam *pool, uintptr_t pool_address,
    uintptr_t active, double time, const char *(*model_name)(int), const VrEngineParticlePool *particles)
{
    if (!pool || !pool_address || !model_name || !isfinite(time)) return;
    enum { BeamStart = 1, BeamEnd = 2, BeamFadeIn = 4, BeamFadeOut = 8 };
    const uint32_t forever = UINT32_C(1) << 31;
    bool visited[VrEngineBeamCount] = {0};
    while (active >= pool_address && frame->count < VrSpriteMaxInstances) {
        uintptr_t offset = active - pool_address;
        if (offset >= VrEngineBeamCount*sizeof(*pool) || offset % sizeof(*pool)) break;
        unsigned index = offset / sizeof(*pool);
        if (visited[index]) break;
        visited[index] = true;
        VrEngineBeam node;
        memcpy(&node, pool + index, sizeof(node));
        active = node.next;
        if ((node.type != VrBeamPoint && node.type != VrBeamTorus && node.type != VrBeamDisk &&
            node.type != VrBeamCylinder && node.type != VrBeamRing && node.type != VrBeamFollow) || node.model <= 0 || node.model >= 8192 ||
            !(node.flags & forever || node.die > time) ||
            !(node.width > 0 && node.width <= 512 && node.brightness > 0) ||
            !isfinite(node.frame) || !isfinite(node.frame_rate) ||
            !isfinite(node.frequency) || !isfinite(node.speed)) continue;

        VrSpriteInstance sprite = {.entity = (int)index, .scale = node.width, .frame = node.frame,
            .opacity = fminf(1, node.brightness), .blend = node.flags & VrBeamSolid ? VrBrushOpaque : VrBrushAdditive,
            .beam = {.active = true, .transient = true, .flags = node.flags & 0xf0,
                .frame_rate = node.frame_rate, .frequency = node.frequency, .scroll = node.speed,
                .shape = node.type, .segments = node.segments,
                .noise = fmaxf(0, fminf(10, node.amplitude))}};
        const int32_t links[] = {node.start, node.end};
        bool linked = true;
        for (unsigned i = 0; i < 2 && node.type != VrBeamFollow; ++i) {
            if (!(node.flags & (i == 0 ? BeamStart : BeamEnd))) continue;
            if (links[i] > 0 && links[i] <= UINT16_MAX) sprite.beam.links[i] = links[i];
            /* For negative user-entity links, use the endpoint the stock client resolved. */
            else if (!(links[i] < 0 && links[i] >= -UINT16_MAX && (node.flags & (UINT32_C(1) << (28+i)))))
                linked = false;
        }
        if (!linked) continue;
        double remaining = node.die - time;
        double total = node.frequency + remaining;
        if (!(node.flags & forever) && isfinite(total) && total > 0) {
            float fraction = fmax(0, fmin(1, remaining/total));
            if (node.flags & BeamFadeIn) sprite.opacity *= fraction;
            else if (node.flags & BeamFadeOut) sprite.opacity *= 1 - fraction;
        }
        for (unsigned i = 0; i < 3; ++i) sprite.tint[i] = fmaxf(0, fminf(1, node.color[i]));
        memcpy(sprite.origin, node.source, sizeof(sprite.origin));
        memcpy(sprite.beam.target, node.target, sizeof(sprite.beam.target));
        if (!isfinite(node.source[0]) || !isfinite(node.source[1]) || !isfinite(node.source[2]) ||
            !isfinite(node.target[0]) || !isfinite(node.target[1]) || !isfinite(node.target[2])) continue;
        const char *name = model_name(node.model);
        char canonical[sizeof(sprite.path)];
        if (!sprite_name(name, canonical) ||
            (node.type == VrBeamFollow && !capture_trail(frame, &sprite.beam, &node, time, particles))) continue;
        strcpy(sprite.path, name);
        frame->instances[frame->count++] = sprite;
    }
}

static bool resolve_attachment(float point[3], unsigned link, void *(*entity_by_index)(int))
{
    unsigned index = link & 0xfff, attachment = link >> 12;
    if (!link) return true;
    if (!entity_by_index || !index || attachment > AttachmentCount) return false;
    const unsigned char *entity = entity_by_index(index);
    if (!entity) return false;
    int model;
    memcpy(&model, entity + ModelIndex, sizeof(model));
    if (model <= 0) return false;
    unsigned offset = attachment ? Attachment + (attachment - 1)*sizeof(float[3]) : RenderPose;
    memcpy(point, entity + offset, sizeof(float[3]));
    return isfinite(point[0]) && isfinite(point[1]) && isfinite(point[2]);
}

void vr_sprite_resolve_beams(VrSpriteFrame *frame, void *(*entity_by_index)(int))
{
    for (unsigned i = 0; i < frame->count; ++i) {
        VrSpriteInstance *sprite = &frame->instances[i];
        VrWorldBeam *beam = &sprite->beam;
        if (beam->active && (!resolve_attachment(sprite->origin, beam->links[0], entity_by_index) ||
            !resolve_attachment(beam->target, beam->links[1], entity_by_index))) sprite->opacity = 0;
    }
}

static void cross(float out[3], const float a[3], const float b[3])
{
    out[0] = a[1]*b[2] - a[2]*b[1];
    out[1] = a[2]*b[0] - a[0]*b[2];
    out[2] = a[0]*b[1] - a[1]*b[0];
}

static float normalize(float axis[3])
{
    float length = hypotf(hypotf(axis[0], axis[1]), axis[2]);
    if (length > .0001f && isfinite(length))
        for (unsigned i = 0; i < 3; ++i) axis[i] /= length;
    return length;
}

static float beam_direction(const VrSpriteInstance *sprite, float direction[3])
{
    for (unsigned i = 0; i < 3; ++i)
        direction[i] = sprite->beam.target[i] - sprite->origin[i];
    return normalize(direction);
}

unsigned vr_beam_span_count(const VrSpriteInstance *sprite)
{
    if (!sprite->beam.active || sprite->opacity <= 0) return 0;
    if (sprite->beam.shape == VrBeamFollow)
        return sprite->beam.trail_count > 1 ? sprite->beam.trail_count - 1 : 0;
    float direction[3], length = beam_direction(sprite, direction);
    if (!isfinite(length) || length < .1f || length > 65536.f) return 0;
    if (sprite->beam.shape != VrBeamPoint) {
        float samples = sprite->beam.segments;
        if (sprite->beam.shape == VrBeamRing) samples *= 3.14159265f;
        return (unsigned)fminf(64, fmaxf(8, samples - 1));
    }
    if (sprite->beam.noise > 0)
        return (unsigned)fminf(24, fmaxf(2, ceilf(length / fmaxf(8, sprite->scale))));
    unsigned shade = sprite->beam.flags & (VrBeamShadeIn | VrBeamShadeOut);
    return shade == (VrBeamShadeIn | VrBeamShadeOut) ? 2 : 1;
}

static float beam_brightness(unsigned flags, float fraction)
{
    float start = flags & VrBeamShadeIn ? fraction : 1;
    float end = flags & VrBeamShadeOut ? 1 - fraction : 1;
    return fminf(start, end);
}

static void beam_point(float point[3], const VrSpriteInstance *sprite, const float side[3],
    const float up[3], float time, float length, float fraction)
{
    const VrWorldBeam *beam = &sprite->beam;
    float side_offset = 0, up_offset = 0;
    if (beam->noise > 0 && fraction > 0 && fraction < 1) {
        float envelope = sinf(fraction*3.14159265f);
        if (beam->flags & VrBeamSine) {
            double frequency = beam->transient ? beam->frequency : (double)time*beam->scroll;
            float phase = fraction*6*3.14159265f + (float)fmod(frequency, 6.28318531);
            side_offset = envelope*beam->noise*100*cosf(phase);
            up_offset = envelope*beam->noise*100*sinf(phase);
        } else {
            float phase = fraction*22 + (float)fmod((double)time*9 + sprite->entity*.618, 62.8318531);
            side_offset = envelope*beam->noise*length*.02f*(sinf(phase) + .5f*sinf(2.3f*phase));
        }
    }
    for (unsigned i = 0; i < 3; ++i)
        point[i] = sprite->origin[i] + fraction*(beam->target[i] - sprite->origin[i]) +
            side_offset*side[i] + up_offset*up[i];
}

typedef struct {
    float center[3], axes[2][3];
    float upper_radius, lower_radius;
} BeamCircle;

static bool beam_circle(BeamCircle *circle, const VrSpriteInstance *sprite)
{
    const VrWorldBeam *beam = &sprite->beam;
    const float *source = sprite->origin, *target = beam->target;
    *circle = (BeamCircle){.center = {source[0], source[1], source[2]}, .axes = {{1,0,0}, {0,1,0}}};
    float radius = beam->frequency * (target[2] - source[2]);
    if (beam->shape == VrBeamRing) {
        for (unsigned i = 0; i < 3; ++i) {
            circle->axes[0][i] = .5f*(target[i]-source[i]);
            circle->center[i] += circle->axes[0][i];
        }
        radius = normalize(circle->axes[0]);
        cross(circle->axes[1], circle->axes[0], (float[3]){0,0,1});
        if (!(normalize(circle->axes[1]) > .001f))
            memcpy(circle->axes[1], (float[3]){0,1,0}, sizeof(circle->axes[1]));
    } else if (beam->shape == VrBeamDisk) {
        radius = fmodf(beam->frequency, sprite->scale*.1f)*(target[2] - source[2]);
    }
    circle->upper_radius = radius;
    circle->lower_radius = beam->shape == VrBeamCylinder ? radius + beam->frequency*sprite->scale : radius;
    return isfinite(radius) && isfinite(circle->lower_radius) &&
        fmaxf(fabsf(radius), fabsf(circle->lower_radius)) <= 65536 &&
        fmaxf(fabsf(radius), fabsf(circle->lower_radius)) > .01f;
}

static void circle_edge(float first[3], float second[3], const BeamCircle *circle,
    const VrSpriteInstance *sprite, const float eye[3], float angle)
{
    const VrWorldBeam *beam = &sprite->beam;
    float sine = sinf(angle), cosine = cosf(angle), radial[3], tangent[3];
    for (unsigned i = 0; i < 3; ++i) {
        radial[i] = sine*circle->axes[0][i] + cosine*circle->axes[1][i];
        tangent[i] = cosine*circle->axes[0][i] - sine*circle->axes[1][i];
        first[i] = circle->center[i] + radial[i]*circle->lower_radius;
        second[i] = circle->center[i] + radial[i]*circle->upper_radius;
    }
    if (beam->shape == VrBeamCylinder) {
        first[2] -= sprite->scale;
        second[2] += sprite->scale;
        return;
    }
    if (beam->shape == VrBeamDisk) {
        memcpy(second, circle->center, sizeof(circle->center));
        return;
    }

    /* Identical positions in both eyes. The ribbon width turns toward each eye. */
    float phase = fmodf(beam->frequency, 6.28318531f);
    float noise = beam->noise*fminf(.015f*fabsf(circle->upper_radius), 64);
    float wobble = noise*sinf(5*angle + phase);
    float rise = noise*sinf(7*angle - phase);
    float ray[3], side[3];
    for (unsigned i = 0; i < 3; ++i) first[i] += wobble*radial[i];
    first[2] += rise;
    for (unsigned i = 0; i < 3; ++i) ray[i] = eye[i] - first[i];
    cross(side, tangent, ray);
    if (!(normalize(side) > .001f)) memcpy(side, radial, sizeof(side));
    /* Keep the winding consistent when the expansion runs with a negative radius. */
    float width = copysignf(sprite->scale, circle->upper_radius);
    for (unsigned i = 0; i < 3; ++i) {
        second[i] = first[i] + width*side[i];
        first[i] -= width*side[i];
    }
}

static void beam_panel(VrBeamSpan *span, const float near_left[3], const float near_right[3],
    const float far_left[3], const float far_right[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        span->origin[i] = near_left[i];
        span->axes[0][i] = near_right[i] - near_left[i];
        span->axes[1][i] = far_left[i] - near_left[i];
        span->axes[2][i] = (far_right[i] - far_left[i]) - span->axes[0][i];
    }
}

static void trail_edge(float left[3], float right[3], const VrBeamTrailPoint points[], unsigned count,
    unsigned index, const float eye[3], float width)
{
    const float *center = points[index].position;
    const float *prev = points[index ? index-1 : index].position;
    const float *next = points[index+1 < count ? index+1 : index].position;
    float incoming[3], outgoing[3], tangent[3], view[3], side[3];
    for (unsigned i = 0; i < 3; ++i) {
        incoming[i] = center[i] - prev[i];
        outgoing[i] = next[i] - center[i];
        view[i] = eye[i] - center[i];
    }
    normalize(incoming);
    normalize(outgoing);
    for (unsigned i = 0; i < 3; ++i) tangent[i] = incoming[i] + outgoing[i];
    if (!(normalize(tangent) > .001f)) memcpy(tangent, outgoing, sizeof(tangent));
    cross(side, tangent, view);
    if (!(normalize(side) > .001f)) {
        cross(side, tangent, (float[3]){0,0,1});
        if (!(normalize(side) > .001f)) {
            cross(side, tangent, (float[3]){0,1,0});
            normalize(side);
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        left[i] = center[i] - width*side[i];
        right[i] = center[i] + width*side[i];
    }
}

bool vr_beam_trail_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const VrBeamTrailPoint points[],
    const float eye[3], unsigned index)
{
    unsigned count = sprite->beam.trail_count;
    if (count < 2 || index >= count - 1) return false;
    float near_left[3], near_right[3], far_left[3], far_right[3];
    trail_edge(near_left, near_right, points, count, index, eye, sprite->scale);
    trail_edge(far_left, far_right, points, count, index+1, eye, sprite->scale);
    beam_panel(span, near_left, near_right, far_left, far_right);
    span->phase = 0;
    span->repeat = 1;
    span->shade_across = false;
    span->brightness[0] = points[index].brightness;
    span->brightness[1] = points[index+1].brightness;
    return true;
}

static bool circular_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const float eye[3],
    float length, unsigned index, unsigned count)
{
    BeamCircle circle;
    if (!beam_circle(&circle, sprite)) return false;
    float first = (float)index/count;
    float last = index+1 == count ? 0 : (float)(index+1)/count;
    float near_left[3], near_right[3], far_left[3], far_right[3];
    circle_edge(near_left, near_right, &circle, sprite, eye, first*6.28318531f);
    circle_edge(far_left, far_right, &circle, sprite, eye, last*6.28318531f);
    beam_panel(span, near_left, near_right, far_left, far_right);
    float repeat = sprite->beam.shape == VrBeamRing ?
        fmaxf(.5f, .0314159265f*length)/8 : fmaxf(.5f, .01f*length);
    span->phase = fmod((double)sprite->beam.frequency*sprite->beam.scroll + first*repeat, 1);
    span->repeat = repeat/count;
    span->shade_across = sprite->beam.shape == VrBeamCylinder;
    span->brightness[0] = 1;
    span->brightness[1] = span->shade_across ? 0 : 1;
    return true;
}

bool vr_beam_span(VrBeamSpan *span, const VrSpriteInstance *sprite, const float eye[3],
    float time, unsigned index, unsigned count)
{
    if (index >= count || sprite->beam.shape == VrBeamFollow) return false;
    float direction[3], length = beam_direction(sprite, direction);
    if (sprite->beam.shape != VrBeamPoint) return circular_span(span, sprite, eye, length, index, count);
    float ray[3], side[3], noise_side[3], noise_up[3];
    for (unsigned i = 0; i < 3; ++i) ray[i] = eye[i] - sprite->origin[i];
    cross(noise_side, direction, (float[3]){0, 0, 1});
    if (!(normalize(noise_side) > .001f)) {
        cross(noise_side, direction, (float[3]){0, 1, 0});
        normalize(noise_side);
    }
    cross(noise_up, direction, noise_side);
    cross(side, direction, ray);
    if (!(normalize(side) > .001f)) memcpy(side, noise_side, sizeof(side));
    if (!isfinite(time)) time = 0;
    /* Keep both eyes and the scope on the same centerline. */
    float first = (float)index/count, last = (float)(index + 1)/count;
    float start[3], end[3];
    beam_point(start, sprite, noise_side, noise_up, time, length, first);
    beam_point(end, sprite, noise_side, noise_up, time, length, last);
    for (unsigned i = 0; i < 3; ++i) {
        span->origin[i] = start[i] - sprite->scale*side[i];
        span->axes[0][i] = 2*sprite->scale*side[i];
        span->axes[1][i] = end[i] - start[i];
        span->axes[2][i] = 0;
    }
    const double speed = sprite->beam.scroll;
    const double frequency = sprite->beam.transient ? sprite->beam.frequency : time*speed;
    span->phase = fmod(frequency*speed + first*length*.01, 1);
    span->repeat = length*.01f/count;
    span->shade_across = false;
    span->brightness[0] = beam_brightness(sprite->beam.flags, first);
    span->brightness[1] = beam_brightness(sprite->beam.flags, last);
    return true;
}

static bool billboard(float right[3], float up[3], const float to_sprite[3],
    const float matrix[16], unsigned orientation, const float angles[3])
{
    const float radians = .0174532925199433f;
    float forward[3] = {to_sprite[0], to_sprite[1], to_sprite[2]};
    if (orientation == Oriented) {
        vr_world_view_axes(angles[0]*radians, angles[1]*radians, angles[2]*radians, right, up, forward);
        return true;
    }

    /* Follow the ray to the sprite, as Lambda1VR does for each stereo eye. */
    normalize(forward);
    float horizontal = hypotf(forward[0], forward[1]);
    if (horizontal > .0447f) {
        right[0] = forward[1]/horizontal;
        right[1] = -forward[0]/horizontal;
        right[2] = 0;
    } else {
        for (unsigned i = 0; i < 3; ++i) forward[i] = matrix[4*i+3];
        if (!(normalize(forward) > .001f)) return false;
        float shear = matrix[0]*forward[0] + matrix[4]*forward[1] + matrix[8]*forward[2];
        for (unsigned i = 0; i < 3; ++i) right[i] = matrix[4*i] - shear*forward[i];
        if (!(normalize(right) > .001f)) return false;
    }
    if (orientation == FacingUpright || orientation == FixedFacingUpright) {
        right[2] = 0;
        if (!(normalize(right) > .001f)) return false;
        up[0] = up[1] = 0;
        up[2] = 1;
    } else {
        cross(up, right, forward);
    }
    if (orientation == FacingRolled || orientation == Facing) {
        float sine = sinf(angles[2]*radians), cosine = cosf(angles[2]*radians);
        for (unsigned i = 0; i < 3; ++i) {
            float x = right[i];
            right[i] = x*cosine + up[i]*sine;
            up[i] = up[i]*cosine - x*sine;
        }
    }
    return true;
}

bool vr_sprite_draw_info(VrSpriteDraw *out, const VrSpriteAsset *asset, const VrSpriteInstance *sprite,
    const float eye[3], const float matrix[16], float time)
{
    if (!asset || !asset->groups) return false;
    unsigned index = (unsigned)fminf(fmaxf(sprite->frame, 0), asset->groups-1);
    if (sprite->beam.active) {
        double animated = fmod(sprite->frame + (double)sprite->beam.frame_rate*time, asset->groups);
        if (isfinite(animated)) index = (unsigned)fmin(asset->groups-1, animated < 0 ? animated + asset->groups : animated);
    }
    const FrameGroup *group = &asset->group[index];
    const SpriteCel *cel = &asset->cel[group->first];
    float delta[3];
    for (unsigned i = 0; i < 3; ++i) delta[i] = sprite->origin[i] - eye[i];
    if (group->kind == Angled) {
        float yaw = atan2f(delta[1], delta[0]) * 57.295779513f;
        float turn = remainderf(yaw - sprite->angles[1], 360);
        cel += ((unsigned)(int)roundf(turn/45 + 1) - 4u) & 7u;
    } else if (group->kind == Group) {
        float period = cel[group->count-1].until;
        float phase = isfinite(time) && time > 0 ? fmodf(time, period) : 0;
        unsigned frame = 0;
        while (frame + 1 < group->count && phase >= cel[frame].until) ++frame;
        cel += frame;
    }
    if (!cel->packed) return false;

    *out = (VrSpriteDraw){.tile = {cel->x, cel->y, cel->width, cel->height}, .blend = sprite->blend};
    if (sprite->beam.active) return sprite->opacity > 0;

    float right[3], up[3];
    if (!billboard(right, up, delta, matrix, asset->orientation, sprite->angles)) return false;
    if (sprite->blend == VrBrushOpaque && asset->format == SpriteIndexedAlpha) out->blend = VrBrushAlpha;
    if (sprite->blend == VrBrushOpaque && asset->format == SpriteAdditive) out->blend = VrBrushAdditive;
    for (unsigned i = 0; i < 3; ++i) {
        out->origin[i] = sprite->origin[i] + sprite->scale*(cel->left*right[i] + cel->top*up[i]);
        out->axes[0][i] = right[i]*cel->width*sprite->scale;
        out->axes[1][i] = -up[i]*cel->height*sprite->scale;
    }
    return true;
}
