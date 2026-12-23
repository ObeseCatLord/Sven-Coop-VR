#include "diagnostics.h"
#include "game_files.h"
#include "studio_mesh.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HeaderSize = 244, TextureSize = 80, MaxTextures = 128,
    MaxSkinEntries = 4096, MaxModels = 256, MaxFile = 32*1024*1024 };

struct VrStudioSkin {
    char name[64];
    unsigned references, families;
    uint16_t *indices;
    VrStudioTexture *textures;
    unsigned texture_count, last_used;
    bool loaded, incomplete;
};

struct VrStudioMaterials {
    unsigned char *atlas;
    unsigned char *flashlight;
    size_t flashlight_size;
    bool flashlight_checked;
    VrStudioFrame hands[2];
    bool hands_checked;
    unsigned count, revision, x, y, row_height, height, frame;
    unsigned largest, waiting; /* Texture size limit, and frames spent waiting for room. */
    bool full, reported_full;
    VrStudioSkin models[MaxModels];
};

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1]<<8;
}

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static VrStudioSkin *find_skin(VrStudioFrame *frame, const char *name)
{
    if (!frame->materials) frame->materials = calloc(1, sizeof(*frame->materials));
    VrStudioMaterials *materials = frame->materials;
    if (!materials) return NULL;
    if (!materials->largest) materials->largest = VrStudioAtlasSize;
    if (name)
        for (unsigned i = 0; i < materials->count; ++i)
            if (!strcmp(materials->models[i].name, name)) {
                materials->models[i].last_used = materials->frame;
                return &materials->models[i];
            }
    VrStudioSkin *skin = NULL;
    for (unsigned i = 0; i < materials->count && !skin; ++i)
        if (!materials->models[i].name[0] && !materials->models[i].textures) skin = &materials->models[i];
    if (!skin) {
        if (materials->count == MaxModels) {
            materials->full = true;
            return NULL;
        }
        skin = &materials->models[materials->count++];
    }
    *skin = (VrStudioSkin){.last_used = materials->frame};
    if (name) strcpy(skin->name, name);
    return skin;
}

static bool texture_prefix(const unsigned char *name, const char *prefix)
{
    while (*prefix)
        if (tolower(*name++) != *prefix++) return false;
    return true;
}

static int palette_index(const unsigned char *digits)
{
    int index = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (digits[i] < '0' || digits[i] > '9') return -1;
        index = index*10 + digits[i]-'0';
    }
    return index <= 255 ? index : -1;
}

static bool remap_ranges(const unsigned char *name, unsigned range[3])
{
    if (texture_prefix(name, "dm_base")) {
        range[0] = 160;
        range[1] = 191;
        range[2] = 223;
        return true;
    }
    if (!texture_prefix(name, "remap") || name[6] != '_' || name[10] != '_' || name[14] != '_')
        return false;
    int start = palette_index(name + 7), middle = palette_index(name + 11), end = palette_index(name + 15);
    if (start < 0 || middle < start || end < middle) return false;
    range[0] = (unsigned)start;
    range[1] = (unsigned)middle;
    range[2] = (unsigned)end;
    return true;
}

/* Shelves only move down, so earlier rows stay valid until the atlas is repacked. */
static bool reserve_tile(VrStudioMaterials *materials, unsigned w, unsigned h, unsigned *left, unsigned *top)
{
    unsigned x = materials->x, y = materials->y;
    if (x + w > VrStudioAtlasSize) {
        x = 0;
        y += materials->row_height;
    }
    unsigned height = materials->height ? materials->height : VrStudioAtlasSize;
    while (y + h > height && height < VrStudioAtlasMaxRows) height *= 2;
    if (y + h > height) return false;
    if (height != materials->height) {
        const size_t row = VrStudioAtlasSize * 4;
        unsigned char *grown = realloc(materials->atlas, height * row);
        if (!grown) return false;
        memset(grown + materials->height * row, 0, (height - materials->height) * row);
        materials->atlas = grown;
        materials->height = height;
    }
    if (y != materials->y) materials->row_height = 0;
    if (h > materials->row_height) materials->row_height = h;
    materials->y = y;
    materials->x = x + w;
    *left = x;
    *top = y;
    return true;
}

/* Halve a texture until its longer side fits the limit. Chrome is sampled in fixed 64-pixel coordinates. */
static unsigned shrink_for(const VrStudioMaterials *materials, unsigned w, unsigned h, bool chrome)
{
    unsigned shrink = 0;
    while (!chrome && (w > h ? w : h) >> shrink > materials->largest) ++shrink;
    return shrink;
}

static unsigned halved(unsigned size, unsigned shrink)
{
    return size >> shrink ? size >> shrink : 1;
}

static bool pack_texture(VrStudioMaterials *materials, VrStudioTexture *texture, const unsigned char *entry,
    const unsigned char *data, size_t length, unsigned first_pixel)
{
    enum { Chrome = 0x02, Additive = 0x20, Masked = 0x40 };
    unsigned flags = le32(entry+64), w = le32(entry+68), h = le32(entry+72);
    unsigned offset = le32(entry+76);
    if (!w || !h || w > VrStudioAtlasSize || h > VrStudioAtlasSize || offset < first_pixel ||
        offset > length || length-offset < (size_t)w*h + 768) return true;
    unsigned x, y;
    unsigned shrink = shrink_for(materials, w, h, (flags & Chrome) != 0), tile_w = halved(w, shrink), tile_h = halved(h, shrink);
    if (!reserve_tile(materials, tile_w, tile_h, &x, &y)) return false;
    unsigned range[3];
    bool remappable = remap_ranges(entry, range);
    const unsigned char *indices = data+offset, *palette = indices+(size_t)w*h;
    for (unsigned row = 0; row < tile_h; ++row) {
        unsigned char *rgba = materials->atlas + ((size_t)(y+row)*VrStudioAtlasSize+x)*4;
        for (unsigned col = 0; col < tile_w; ++col) {
            /* Keep whole pixels. Blending would mix the mask and player color tags. */
            unsigned index = indices[(row << shrink)*w + (col << shrink)];
            memcpy(rgba, palette+index*3, 3);
            /* Alpha tags preserve the palette ranges without duplicating a skin per player. */
            rgba[3] = 255;
            if ((flags & Masked) && index == 255) rgba[3] = 0;
            else if (remappable && index >= range[0] && index <= range[2])
                rgba[3] = index <= range[1] ? 64 : 128;
            rgba += 4;
        }
    }
    ++materials->revision;
    *texture = (VrStudioTexture){.tile = {(float)x, (float)y, -(float)tile_w, -(float)tile_h},
        .shrink = shrink, .additive = (flags & (Additive | Masked)) == Additive, .chrome = (flags & Chrome) != 0,
        .remappable = remappable};
    return true;
}

static void decode(VrStudioMaterials *materials, VrStudioSkin *skin, const unsigned char *data, size_t size)
{
    if (!data || size < HeaderSize || memcmp(data, "IDST", 4) || le32(data+4) != 10) return;
    unsigned length = le32(data+72), textures = le32(data+180), table = le32(data+184);
    unsigned pixels = le32(data+188), refs = le32(data+192), families = le32(data+196), indices = le32(data+200);
    if (length < HeaderSize || length > size || !textures || textures > MaxTextures ||
        table < HeaderSize || table > length || textures > (length-table)/TextureSize ||
        indices < HeaderSize || indices > length || pixels < table + textures*TextureSize || pixels > length ||
        !refs || !families || refs > MaxSkinEntries/families || refs*families > (length-indices)/2)
        return;
    skin->indices = malloc(refs*families*sizeof(*skin->indices));
    skin->textures = calloc(textures, sizeof(*skin->textures));
    if (!skin->indices || !skin->textures) return;
    skin->references = refs;
    skin->families = families;
    skin->texture_count = textures;
    for (unsigned i = 0; i < refs*families; ++i) skin->indices[i] = le16(data+indices+2*i);
    for (unsigned i = 0; i < textures; ++i)
        if (!pack_texture(materials, &skin->textures[i], data+table+TextureSize*i, data, length, pixels))
            materials->full = skin->incomplete = true;
}

const VrStudioSkin *vr_studio_skin_decode(VrStudioFrame *frame, const void *data, size_t size)
{
    VrStudioSkin *skin = find_skin(frame, NULL);
    if (skin) decode(frame->materials, skin, data, size);
    return skin;
}

static unsigned char *load_model(const char *name, size_t *size)
{
    FILE *file = vr_game_open_file(name, NULL, 0);
    if (!file) return NULL;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    unsigned char *data = NULL;
    if (length >= HeaderSize && length <= MaxFile && fseek(file, 0, SEEK_SET) == 0)
        data = malloc((size_t)length);
    if (data && fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(file);
    if (data) *size = (size_t)length;
    return data;
}

const VrStudioSkin *vr_studio_skin_load(VrStudioFrame *frame, const char *name)
{
    if (!name || strncmp(name, "models/", 7)) return NULL;
    size_t length = 0;
    while (length < 64 && name[length]) ++length;
    if (length < 12 || length >= 63 || strstr(name, "..") || strpbrk(name, "\\:") ||
        strcmp(name+length-4, ".mdl")) return NULL;
    VrStudioSkin *skin = find_skin(frame, name);
    if (!skin || skin->loaded) return skin;
    skin->loaded = true;
    size_t size;
    unsigned char *data = load_model(name, &size);
    if (data) decode(frame->materials, skin, data, size);
    if (data && !skin->texture_count && !le32(data+180)) {
        char companion[64];
        snprintf(companion, sizeof(companion), "%.*sT.mdl", (int)length-4, name);
        free(data);
        data = load_model(companion, &size);
        if (data) decode(frame->materials, skin, data, size);
    }
    free(data);
    return skin;
}

bool vr_studio_append_flashlight(VrStudioFrame *frame, const float grip[3],
    const float forward[3], const float up[3], float lens[3])
{
    const char *name = "models/w_flashlight.mdl";
    VrStudioSkin *skin = find_skin(frame, name);
    if (!skin) return false;
    VrStudioMaterials *materials = frame->materials;
    if (!materials->flashlight_checked) {
        materials->flashlight_checked = true;
        size_t size;
        unsigned char *data = load_model(name, &size);
        if (data) {
            unsigned bone = le32(data+144);
            /* The stock model has one root and its lens points along local -Y. */
            if (le32(data+140) == 1 && bone >= HeaderSize && bone <= size - 112 &&
                !memcmp(data+bone, "world_flashlight", sizeof("world_flashlight")) &&
                le32(data+bone+32) == UINT32_MAX) {
                materials->flashlight = data;
                materials->flashlight_size = size;
            } else free(data);
        }
    }
    /* Repacking the atlas can drop this skin while the flashlight is away. */
    if (materials->flashlight && !skin->loaded) {
        skin->loaded = true;
        decode(materials, skin, materials->flashlight, materials->flashlight_size);
    }
    const unsigned char *model = materials->flashlight;
    size_t size = materials->flashlight_size;
    const void *body = vr_studio_body_model(model, size, 0, 0);
    if (!body || !skin->texture_count) return false;

    const float side[] = {up[1]*forward[2] - up[2]*forward[1],
                          up[2]*forward[0] - up[0]*forward[2],
                          up[0]*forward[1] - up[1]*forward[0]};
    VrBoneMatrix transform;
    for (unsigned axis = 0; axis < 3; ++axis) {
        transform.row[axis][0] = side[axis];
        transform.row[axis][1] = -forward[axis];
        transform.row[axis][2] = up[axis];
        /* Anchor the middle of the handle at the grip. */
        transform.row[axis][3] = grip[axis] + 2.5f*forward[axis] - 1.4f*up[axis];
    }
    unsigned first = frame->count;
    if (!vr_studio_append(frame, model, size, body, &transform, 1, skin, 0, 0) ||
        frame->count == first) return false;
    vr_studio_mark_entity(frame, first, 0, 255, true);
    for (unsigned axis = 0; axis < 3; ++axis)
        lens[axis] = transform.row[axis][3] + 7.9f*forward[axis] + 2.2f*up[axis];
    return true;
}

bool vr_studio_append_hand(VrStudioFrame *frame, bool left, const VrBoneMatrix *pose)
{
    const char *name = "models/player/gordon/gordon.mdl";
    VrStudioSkin *skin = find_skin(frame, name);
    if (!skin) return false;
    VrStudioMaterials *materials = frame->materials;
    if (!materials->hands_checked) {
        materials->hands_checked = true;
        size_t size;
        unsigned char *data = load_model(name, &size);
        if (data && !skin->loaded) {
            skin->loaded = true;
            decode(materials, skin, data, size);
        }
        if (data && skin->texture_count)
            for (unsigned i = 0; i < 2; ++i)
                if (!vr_studio_hand_mesh(&materials->hands[i], data, size, skin, i == 0))
                    vr_studio_frame_destroy(&materials->hands[i]);
        free(data);
    }
    return vr_studio_place_hand(frame, &materials->hands[left ? 0 : 1], pose);
}

const VrStudioTexture *vr_studio_skin_texture(const VrStudioSkin *skin, unsigned family, unsigned reference)
{
    if (!skin || !skin->families || reference >= skin->references) return NULL;
    if (family >= skin->families) family = 0;
    unsigned texture = skin->indices[family*skin->references+reference];
    if (texture >= skin->texture_count || !skin->textures[texture].tile[2]) return NULL;
    return &skin->textures[texture];
}

const unsigned char *vr_studio_atlas(const VrStudioFrame *frame, unsigned *revision, unsigned *rows)
{
    *revision = frame->materials ? frame->materials->revision : 0;
    *rows = frame->materials ? frame->materials->y + frame->materials->row_height : 0;
    return frame->materials ? frame->materials->atlas : NULL;
}

unsigned vr_studio_atlas_height(const VrStudioFrame *frame)
{
    return frame->materials ? frame->materials->height : 0;
}

static void free_skin(VrStudioSkin *skin)
{
    free(skin->indices);
    free(skin->textures);
    *skin = (VrStudioSkin){0};
}

static bool shrinks_any(const VrStudioMaterials *materials)
{
    for (unsigned i = 0; i < materials->count; ++i)
        for (unsigned t = 0; t < materials->models[i].texture_count; ++t) {
            const VrStudioTexture *texture = &materials->models[i].textures[t];
            if (shrink_for(materials, (unsigned)-texture->tile[2], (unsigned)-texture->tile[3], texture->chrome))
                return true;
        }
    return false;
}

void vr_studio_trim_materials(VrStudioFrame *frame)
{
    enum { UnusedFrames = 120, SmallestLimit = 64 };
    VrStudioMaterials *old = frame->materials;
    if (!old) return;
    unsigned now = ++old->frame;
    if (!old->full) return;
    if (!old->reported_full) vr_log("SvenVR: the character texture atlas is full, reusing space from unseen models\n");
    old->reported_full = true;
    size_t unused = 0;
    unsigned wanted = 0, stale_models = 0;
    for (unsigned i = 0; i < old->count; ++i) {
        const VrStudioSkin *skin = &old->models[i];
        bool stale = skin->name[0] && now - skin->last_used > UnusedFrames;
        for (unsigned t = 0; t < skin->texture_count; ++t) {
            size_t area = (size_t)(skin->textures[t].tile[2] * skin->textures[t].tile[3]);
            if (stale) unused += area;
        }
        stale_models += stale;
        wanted += skin->name[0] && !stale && skin->incomplete;
    }
    /* Repacking costs one frame. Wait until it frees a useful share of the atlas. */
    bool no_slots = old->count == MaxModels && stale_models;
    if (!no_slots && !wanted) {
        old->waiting = 0;
        return;
    }
    if (!no_slots && unused < (size_t)VrStudioAtlasSize * old->height / 8) {
        /* Everyone is still in view. Smaller textures beat models without any. */
        if (old->largest <= SmallestLimit || ++old->waiting <= UnusedFrames) return;
        old->largest /= 2;
        while (old->largest > SmallestLimit && !shrinks_any(old)) old->largest /= 2;
        vr_log("SvenVR: limiting character textures to %u pixels to fit every model\n", old->largest);
    }
    old->waiting = 0;
    unsigned char *pixels = old->atlas;
    old->atlas = NULL;
    old->x = old->y = old->row_height = old->height = 0;
    old->full = false;
    for (unsigned i = 0; i < old->count; ++i) {
        VrStudioSkin *skin = &old->models[i];
        /* An incomplete skin loads again on its next draw. */
        if (skin->name[0] && (skin->incomplete || now - skin->last_used > UnusedFrames)) {
            free_skin(skin);
            continue;
        }
        for (unsigned t = 0; t < skin->texture_count; ++t) {
            VrStudioTexture *texture = &skin->textures[t];
            unsigned w = (unsigned)-texture->tile[2], h = (unsigned)-texture->tile[3], x, y;
            if (!w || !h) continue;
            unsigned shrink = shrink_for(old, w, h, texture->chrome);
            w = halved(w, shrink);
            h = halved(h, shrink);
            if (!reserve_tile(old, w, h, &x, &y)) {
                *texture = (VrStudioTexture){0};
                skin->incomplete = old->full = true;
                continue;
            }
            for (unsigned row = 0; row < h; ++row) {
                unsigned char *to = old->atlas + ((size_t)(y+row)*VrStudioAtlasSize + x)*4;
                const unsigned char *from = pixels +
                    ((size_t)((unsigned)texture->tile[1] + (row << shrink))*VrStudioAtlasSize + (unsigned)texture->tile[0])*4;
                if (!shrink) memcpy(to, from, (size_t)w*4);
                else for (unsigned col = 0; col < w; ++col) memcpy(to + col*4, from + ((size_t)col << shrink)*4, 4);
            }
            texture->tile[0] = (float)x;
            texture->tile[1] = (float)y;
            texture->tile[2] = -(float)w;
            texture->tile[3] = -(float)h;
            texture->shrink += shrink;
        }
    }
    free(pixels);
    /* The glove meshes hold copies of their old texture coordinates. */
    for (unsigned i = 0; i < 2; ++i) vr_studio_frame_destroy(&old->hands[i]);
    old->hands_checked = false;
    ++old->revision;
    ++frame->atlas_generation;
}

void vr_studio_clear_materials(VrStudioFrame *frame)
{
    VrStudioMaterials *materials = frame->materials;
    if (!materials) return;
    for (unsigned i = 0; i < materials->count; ++i) {
        free_skin(&materials->models[i]);
    }
    free(materials->atlas);
    free(materials->flashlight);
    for (unsigned i = 0; i < 2; ++i) vr_studio_frame_destroy(&materials->hands[i]);
    free(materials);
    frame->materials = NULL;
    ++frame->atlas_generation;
}
