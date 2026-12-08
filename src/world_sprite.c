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

bool vr_sprite_capture(VrSpriteFrame *frame, int type, const void *entity, const char *name)
{
    enum { NormalEntity = 0, NoDraw = 128, Frame = 0x2e0, Effects = 0x2ec, Scale = 0x2f0,
        RenderMode = 0x2f8, RenderAmount = 0x2fc, RenderColor = 0x300, RenderPose = 0xb48 };
    char canonical[128];
    if (type != NormalEntity || !entity || !sprite_name(name, canonical)) return false;
    VrSpriteInstance sprite = {.opacity = 1, .tint = {1,1,1}};
    const unsigned char *state = entity;
    uint32_t effects, mode;
    memcpy(&sprite.entity, state, sizeof(sprite.entity));
    memcpy(&effects, state + Effects, sizeof(effects));
    memcpy(&mode, state + RenderMode, sizeof(mode));
    if (sprite.entity <= 0 || (effects & NoDraw) || mode > 5) return false;
    memcpy(&sprite.frame, state + Frame, sizeof(float));
    memcpy(&sprite.scale, state + Scale, sizeof(float));
    memcpy(sprite.origin, state + RenderPose, sizeof(sprite.origin));
    memcpy(sprite.angles, state + RenderPose + sizeof(sprite.origin), sizeof(sprite.angles));
    if (!isfinite(sprite.frame) || !isfinite(sprite.scale) || sprite.scale < 0 || sprite.scale > 64)
        return false;
    if (sprite.scale == 0) sprite.scale = 1;
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(sprite.origin[i]) || !isfinite(sprite.angles[i])) return false;
    if (mode) {
        int32_t amount;
        memcpy(&amount, state + RenderAmount, sizeof(amount));
        sprite.opacity = fminf(1, fmaxf(0, amount/255.f));
        if (sprite.opacity == 0) return false;
        sprite.blend = mode == 3 || mode == 5 ? VrBrushAdditive : VrBrushAlpha;
    }
    if (state[RenderColor] || state[RenderColor+1] || state[RenderColor+2])
        for (unsigned i = 0; i < 3; ++i) sprite.tint[i] = state[RenderColor+i]/255.f;
    strcpy(sprite.path, name);
    for (unsigned i = 0; i < frame->count; ++i) {
        if (frame->instances[i].entity != sprite.entity) continue;
        frame->instances[i] = sprite;
        return true;
    }
    if (frame->count == VrSpriteMaxInstances) return false;
    frame->instances[frame->count++] = sprite;
    return true;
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

    float right[3], up[3];
    if (!billboard(right, up, delta, matrix, asset->orientation, sprite->angles)) return false;
    *out = (VrSpriteDraw){.tile = {cel->x, cel->y, cel->width, cel->height}, .blend = sprite->blend};
    if (sprite->blend == VrBrushOpaque && asset->format == SpriteIndexedAlpha) out->blend = VrBrushAlpha;
    if (sprite->blend == VrBrushOpaque && asset->format == SpriteAdditive) out->blend = VrBrushAdditive;
    for (unsigned i = 0; i < 3; ++i) {
        out->origin[i] = sprite->origin[i] + sprite->scale*(cel->left*right[i] + cel->top*up[i]);
        out->axes[0][i] = right[i]*cel->width*sprite->scale;
        out->axes[1][i] = -up[i]*cel->height*sprite->scale;
    }
    return true;
}
