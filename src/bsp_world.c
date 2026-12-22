#include "bsp_world.h"
#include "bsp_wad.h"
#include "world_brush.h"
#include "world_sky.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    GoldSrcBspVersion = 30, LumpCount = 15, LumpEntities = 0, LumpPlanes = 1, LumpTextures = 2, LumpVertices = 3,
    LumpVis = 4, LumpNodes = 5, LumpTexinfo = 6,
    LumpFaces = 7, LumpLighting = 8, LumpLeaves = 10, LumpMarks = 11, LumpEdges = 12, LumpSurfedges = 13, LumpModels = 14,
    MaxWorldVertices = 3000000, AtlasSize = 4096, AtlasMaxHeight = 16384, LightmapShelves = 65, MaxTextures = 4096,
};

typedef VrBspLump Lump;
typedef enum { SurfaceSolid, SurfaceSky, SurfaceLiquid, SurfaceSkip } Surface;
typedef struct { unsigned x, y, w, h; } Tile;
typedef struct {
    unsigned char *pixels;
    unsigned x, y, row_height, bottom, height, limit;
    unsigned lost;
    struct { unsigned x, y, open; } shelves[LightmapShelves]; /* One open row per lightmap height. */
} Atlas;

static uint32_t u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static uint16_t u16(const unsigned char *p)
{
    return (uint16_t)(p[0] | p[1]<<8);
}

static float f32(const unsigned char *p)
{
    uint32_t bits = u32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool read_lump(const unsigned char *file, size_t size, unsigned index, unsigned stride,
    Lump *result)
{
    const unsigned char *entry = file + 4 + index*8;
    uint32_t offset = u32(entry), length = u32(entry+4);
    if (offset > size || length > size-offset || length % stride) return false;
    *result = (Lump){file + offset, length/stride};
    return true;
}

static bool read_corner(VrWorldVertex *out, Lump vertices, Lump edges, Lump surfedges, uint32_t index)
{
    uint32_t signed_edge = u32(surfedges.data + index*4u);
    bool reversed = (signed_edge & UINT32_C(0x80000000)) != 0;
    uint32_t edge = reversed ? 0u - signed_edge : signed_edge;
    if (!edge || edge >= edges.count) return false;
    uint16_t vertex = u16(edges.data + edge*4u + (reversed ? 2u : 0u));
    if (vertex >= vertices.count) return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        out->position[axis] = f32(vertices.data + vertex*12u + axis*4u);
        if (!isfinite(out->position[axis])) return false;
    }
    return true;
}

/* Most maps fit in one square. Add more rows only when a map needs them. */
static bool grow_atlas(Atlas *atlas, unsigned rows)
{
    unsigned height = (rows + AtlasSize-1) / AtlasSize * AtlasSize;
    if (height > atlas->limit) height = atlas->limit;
    if (rows > height) return false;
    size_t old = (size_t)AtlasSize*atlas->height*4, size = (size_t)AtlasSize*height*4;
    unsigned char *pixels = realloc(atlas->pixels, size);
    if (!pixels) return false;
    memset(pixels + old, 0, size - old);
    atlas->pixels = pixels;
    atlas->height = height;
    return true;
}

static Tile reserve_tile(Atlas *atlas, unsigned width, unsigned height)
{
    if (!width || !height || width > AtlasSize-2 || height > AtlasSize-2) return (Tile){0};
    unsigned x = atlas->x, y = atlas->y, row = atlas->row_height;
    if (width + 2 > AtlasSize - x || (height + 2 > row && y + row != atlas->bottom)) {
        x = 0;
        y = atlas->bottom;
        row = 0;
    }
    if (height + 2 > atlas->height - y && !grow_atlas(atlas, y + height + 2)) {
        ++atlas->lost;
        return (Tile){0};
    }
    atlas->x = x + width + 2;
    atlas->y = y;
    atlas->row_height = height + 2 > row ? height + 2 : row;
    if (atlas->bottom < y + atlas->row_height) atlas->bottom = y + atlas->row_height;
    return (Tile){x + 1, y + 1, width, height};
}

/* Faces arrive in map order. Sharing a row between unequal heights would waste most of it. */
static Tile reserve_lightmap(Atlas *atlas, unsigned width, unsigned height)
{
    if (!width || !height || width > AtlasSize-2 || height >= LightmapShelves)
        return reserve_tile(atlas, width, height);
    unsigned x = atlas->shelves[height].x, y = atlas->shelves[height].y;
    if (!atlas->shelves[height].open || width + 2 > AtlasSize - x) {
        x = 0;
        y = atlas->bottom;
        if (height + 2 > atlas->height - y && !grow_atlas(atlas, y + height + 2)) {
            ++atlas->lost;
            return (Tile){0};
        }
        atlas->bottom = y + height + 2;
        atlas->shelves[height].open = 1;
    }
    atlas->shelves[height].x = x + width + 2;
    atlas->shelves[height].y = y;
    return (Tile){x + 1, y + 1, width, height};
}

static void paint_tile(Atlas *atlas, Tile tile, const unsigned char *pixels,
    const unsigned char *palette, bool masked)
{
    for (int y = -1; y <= (int)tile.h; ++y) {
        unsigned sy = y < 0 ? (palette ? tile.h-1 : 0) : (unsigned)y;
        if (sy == tile.h) sy = palette ? 0 : tile.h-1;
        for (int x = -1; x <= (int)tile.w; ++x) {
            unsigned sx = x < 0 ? (palette ? tile.w-1 : 0) : (unsigned)x;
            if (sx == tile.w) sx = palette ? 0 : tile.w-1;
            size_t index = sy*tile.w + sx;
            size_t destination = (size_t)((int)tile.y+y)*AtlasSize + (size_t)((int)tile.x+x);
            unsigned char *dst = atlas->pixels + destination*4;
            const unsigned char *rgb = palette ? palette + 3*pixels[index] : pixels + 3*index;
            memcpy(dst, rgb, 3);
            dst[3] = masked && pixels[index] == 255 ? 0 : 255;
        }
    }
}

static Tile add_miptex(Atlas *atlas, const unsigned char *mip, size_t size, VrBspFog *fog)
{
    if (size < 40) return (Tile){0};
    uint32_t w = u32(mip+16), h = u32(mip+20), image = u32(mip+24), last = u32(mip+36);
    if (w < 16 || h < 16 || w > 1024 || h > 1024 || w % 16 || h % 16 ||
        image < 40 || image > size || w*h > size-image ||
        last < image+w*h || last > size || (w/8)*(h/8) > size-last) return (Tile){0};
    size_t palette = last + (w/8)*(h/8);
    if (size-palette < 2+256*3 || u16(mip+palette) != 256) return (Tile){0};
    if (mip[0] == '!' || !memcmp(mip, "water", 5)) {
        const unsigned char *colors = mip+palette+2;
        *fog = (VrBspFog){{colors[9], colors[10], colors[11]}, colors[12], true};
    }
    Tile tile = reserve_tile(atlas, w, h);
    if (tile.w) paint_tile(atlas, tile, mip+image, mip+palette+2, mip[0] == '{');
    return tile;
}

static const unsigned char *miptex(Lump textures, uint32_t index, uint32_t count)
{
    if (index >= count) return NULL;
    uint32_t offset = u32(textures.data + 4 + index*4);
    if (offset < 4 + count*4 || offset > textures.count || textures.count-offset < 40)
        return NULL;
    return textures.data + offset;
}

static Surface surface_type(Lump textures, const unsigned char *mapping, uint32_t count, bool allow_sky)
{
    const unsigned char *mip = miptex(textures, u32(mapping+32), count);
    if (mip && (mip[0] == '!' || (mip[0] == '*' && memcmp(mip, "*default", 8)) ||
        !memcmp(mip, "water", 5) || !memcmp(mip, "laser", 5)))
        return SurfaceLiquid;
    if (!(u32(mapping+36) & 1u)) return SurfaceSolid;
    if (allow_sky && mip && (mip[0] | 32) == 's' && (mip[1] | 32) == 'k' && (mip[2] | 32) == 'y')
        return SurfaceSky;
    return SurfaceSkip;
}

static Tile read_texture(Atlas *atlas, Lump textures, uint32_t index, uint32_t count,
    VrBspWad *wads, size_t wad_count, VrBspFog *fog)
{
    const unsigned char *mip = miptex(textures, index, count);
    if (!mip) return (Tile){0};
    if (u32(mip+24)) return add_miptex(atlas, mip, textures.count-(size_t)(mip-textures.data), fog);
    for (size_t i = 0; i < wad_count; ++i) {
        size_t size;
        unsigned char *bytes = vr_bsp_wad_texture(&wads[i], mip, &size);
        if (!bytes) continue;
        Tile tile = add_miptex(atlas, bytes, size, fog);
        free(bytes);
        if (tile.w) return tile;
    }
    return (Tile){0};
}

typedef struct { uint32_t index, height; } TextureOrder;

static int taller_first(const void *a, const void *b)
{
    const TextureOrder *left = a, *right = b;
    if (left->height != right->height) return left->height > right->height ? -1 : 1;
    return left->index < right->index ? -1 : left->index > right->index;
}

static int animation_slot(const unsigned char *mip)
{
    if (!mip || mip[0] != '+' || !mip[2]) return -1;
    unsigned char frame = mip[1] & 0xdf;
    if (mip[1] >= '0' && mip[1] <= '9') return mip[1] - '0';
    if (frame >= 'A' && frame <= 'J') return 10 + frame - 'A';
    return -1;
}

static unsigned pack_animations(Atlas *atlas, Lump textures, const Tile *materials,
    uint32_t count, uint32_t *animations)
{
    unsigned packed = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *first = miptex(textures, i, count);
        if (animations[i] || !materials[i].w || animation_slot(first) < 0) continue;
        Tile frames[20] = {0};
        uint32_t indices[20];
        for (uint32_t j = i; j < count; ++j) {
            const unsigned char *mip = miptex(textures, j, count);
            int slot = animation_slot(mip);
            if (slot < 0 || animations[j] || strncmp((const char *)first + 2, (const char *)mip + 2, 14) ||
                materials[j].w != materials[i].w || materials[j].h != materials[i].h) continue;
            animations[j] = UINT32_MAX;
            if (!frames[slot].w) {
                frames[slot] = materials[j];
                indices[slot] = j;
            }
        }
        unsigned primary = 0, alternate = 0;
        while (primary < 10 && frames[primary].w) ++primary;
        while (alternate < 10 && frames[10+alternate].w) ++alternate;
        if (primary + alternate < 2) continue;
        Tile table = reserve_tile(atlas, 1 + primary + alternate, 1);
        if (!table.w) continue;

        /* One header texel with the loop lengths, then a pair of LE uint16
           atlas coordinates per frame. The high bit selects the base loop. */
        unsigned char *data = atlas->pixels + ((size_t)table.y * AtlasSize + table.x) * 4;
        data[0] = (unsigned char)primary;
        data[1] = (unsigned char)alternate;
        uint32_t address = table.x | table.y << 16;
        for (unsigned f = 0; f < primary + alternate; ++f) {
            bool second = f >= primary;
            unsigned slot = second ? 10 + f - primary : f;
            Tile tile = frames[slot];
            data += 4;
            data[0] = (unsigned char)tile.x;
            data[1] = (unsigned char)(tile.x >> 8);
            data[2] = (unsigned char)tile.y;
            data[3] = (unsigned char)(tile.y >> 8);
            animations[indices[slot]] = address | (second ? UINT32_C(0x80000000) : 0u);
        }
        ++packed;
    }
    return packed;
}

static Tile pack_sky(Atlas *atlas, const char *path, const char *name)
{
    VrSkyImage images[VrSkyFaceCount] = {0};
    if (!vr_sky_read_named(images, path, name)) return (Tile){0};
    unsigned width = images[0].width, height = images[0].height;
    Tile block = reserve_tile(atlas, 3*(width+2), 2*(height+2));
    if (block.w)
        vr_sky_pack(images, atlas->pixels + ((size_t)block.y*AtlasSize+block.x)*4, AtlasSize);
    vr_sky_free(images);
    return block.w ? (Tile){block.x+1, block.y+1, width, height} : (Tile){0};
}

static bool surface_uv(float uv[2], const float position[3], const unsigned char *texinfo, bool liquid)
{
    for (unsigned axis = 0; axis < 2; ++axis) {
        const unsigned char *vec = texinfo + axis*16;
        uv[axis] = liquid ? 0 : f32(vec+12);
        for (unsigned j = 0; j < 3; ++j) uv[axis] += position[j]*f32(vec+j*4);
        if (!isfinite(uv[axis])) return false;
    }
    return true;
}

typedef struct {
    VrWorldVertex *vertices;
    uint32_t count, capacity;
} MeshBuilder;

static bool append_polygon(MeshBuilder *mesh, const VrWorldVertex *corners, unsigned count, uint32_t limit)
{
    if (count < 3) return false;
    uint32_t needed = mesh->count + 3u*(count-2u);
    if (needed > limit) return false;
    if (needed > mesh->capacity) {
        uint32_t capacity = mesh->capacity <= MaxWorldVertices/2 ? mesh->capacity*2 : MaxWorldVertices;
        if (capacity < needed) capacity = needed;
        VrWorldVertex *vertices = realloc(mesh->vertices, capacity * sizeof(*vertices));
        if (!vertices) return false;
        mesh->vertices = vertices;
        mesh->capacity = capacity;
    }
    for (unsigned i = 2; i < count; ++i) {
        mesh->vertices[mesh->count++] = corners[0];
        mesh->vertices[mesh->count++] = corners[i-1];
        mesh->vertices[mesh->count++] = corners[i];
    }
    return true;
}

enum { LiquidGrid = 64, LiquidSplitMargin = 8, LiquidMaxCorners = 64, LiquidMaxDepth = 24 };

static bool liquid_split_plane(const VrWorldVertex *corners, unsigned count, unsigned *axis, float *cut)
{
    for (unsigned i = 0; i < 3; ++i) {
        float min = corners[0].position[i], max = min;
        for (unsigned j = 1; j < count; ++j) {
            min = fminf(min, corners[j].position[i]);
            max = fmaxf(max, corners[j].position[i]);
        }
        float grid = LiquidGrid * floorf((.5f*min + .5f*max) / LiquidGrid + .5f);
        if (grid - min < LiquidSplitMargin || max - grid < LiquidSplitMargin) continue;
        *axis = i;
        *cut = grid;
        return true;
    }
    return false;
}

static bool subdivide_liquid(MeshBuilder *mesh, const VrWorldVertex *corners, unsigned count,
    uint32_t limit, unsigned depth, unsigned *splits_left)
{
    unsigned axis;
    float cut;
    if (!depth || !*splits_left || count > LiquidMaxCorners-2 ||
        !liquid_split_plane(corners, count, &axis, &cut))
        return append_polygon(mesh, corners, count, limit);

    /* Clip the face against the nearest 64-unit plane as Xash3D does for water. */
    VrWorldVertex side[2][LiquidMaxCorners];
    unsigned lengths[2] = {0};
    --*splits_left;
    for (unsigned i = 0; i < count; ++i) {
        const VrWorldVertex *a = &corners[i], *b = &corners[(i+1) % count];
        float av = a->position[axis], bv = b->position[axis];
        if (lengths[0] >= LiquidMaxCorners-1 || lengths[1] >= LiquidMaxCorners-1)
            return false;
        if (av <= cut) side[0][lengths[0]++] = *a;
        if (av >= cut) side[1][lengths[1]++] = *a;
        if ((av < cut && bv > cut) || (av > cut && bv < cut)) {
            const VrWorldVertex *low = av < bv ? a : b, *high = av < bv ? b : a;
            double start = low->position[axis];
            double t = ((double)cut-start) / ((double)high->position[axis]-start);
            VrWorldVertex v = *low;
            for (unsigned k = 0; k < 3; ++k)
                v.position[k] = (float)((1-t)*low->position[k] + t*high->position[k]);
            v.position[axis] = cut;
            for (unsigned k = 0; k < 2; ++k)
                v.uv[k] = (float)((1-t)*low->uv[k] + t*high->uv[k]);
            side[0][lengths[0]++] = v;
            side[1][lengths[1]++] = v;
        }
    }
    return lengths[0] >= 3 && lengths[1] >= 3 &&
        subdivide_liquid(mesh, side[0], lengths[0], limit, depth-1, splits_left) &&
        subdivide_liquid(mesh, side[1], lengths[1], limit, depth-1, splits_left);
}

static Tile add_lightmap(Atlas *atlas, Lump lighting, const unsigned char *face,
    const float minimum[2], const float maximum[2], float grid[2], uint8_t styles[4])
{
    memset(styles, 255, 4);
    uint32_t offset = u32(face+16);
    if (face[12] == 255 || offset >= lighting.count) return (Tile){0};
    unsigned size[2];
    for (unsigned axis = 0; axis < 2; ++axis) {
        grid[axis] = floorf(minimum[axis]/16);
        float extent = ceilf(maximum[axis]/16) - grid[axis] + 1;
        if (extent < 1 || extent > AtlasSize-2) return (Tile){0};
        size[axis] = (unsigned)extent;
    }
    size_t layer_bytes = (size_t)size[0]*size[1]*3;
    size_t available = (lighting.count-offset)/layer_bytes;
    if (!available) return (Tile){0};
    unsigned count = 1;
    while (count < 4 && count < available && face[12+count] != 255) ++count;
    unsigned lost = atlas->lost;
    Tile strip = reserve_lightmap(atlas, count*(size[0]+2)-2, size[1]);
    if (!strip.w && count > 1) {
        atlas->lost = lost;
        count = 1;
        strip = reserve_lightmap(atlas, size[0], size[1]);
    }
    if (!strip.w) return strip;
    Tile layer = {strip.x, strip.y, size[0], size[1]};
    for (unsigned i = 0; i < count; ++i) {
        paint_tile(atlas, layer, lighting.data+offset+i*layer_bytes, NULL, false);
        layer.x += size[0]+2;
        styles[i] = face[12+i];
    }
    return (Tile){strip.x, strip.y, size[0], size[1]};
}

static void material_vertex(VrWorldVertex *vertex, Tile material, Tile light, const float grid[2],
    const unsigned char fallback_rgb[3])
{
    vertex->tile[0] = (float)material.x;
    vertex->tile[1] = (float)material.y;
    vertex->tile[2] = (float)material.w;
    vertex->tile[3] = (float)material.h;
    vertex->light_uv[0] = light.x + .5f + (light.w > 1 ? vertex->uv[0]/16 - grid[0] : 0);
    vertex->light_uv[1] = light.y + .5f + (light.h > 1 ? vertex->uv[1]/16 - grid[1] : 0);
    vertex->uv[0] /= material.w;
    vertex->uv[1] /= material.h;
    for (unsigned axis = 0; axis < 3; ++axis)
        vertex->color[axis] = fallback_rgb ? .12f + .88f * fallback_rgb[axis] / 255.0f : 1;
}

static VrBspVisibility *read_visibility(const unsigned char *file, size_t size, const unsigned char *world)
{
    Lump lumps[VrVisLumpCount];
    if (!read_lump(file, size, LumpPlanes, 20, &lumps[VrVisPlanes]) ||
        !read_lump(file, size, LumpNodes, 24, &lumps[VrVisNodes]) ||
        !read_lump(file, size, LumpLeaves, 28, &lumps[VrVisLeaves]) ||
        !read_lump(file, size, LumpMarks, 2, &lumps[VrVisMarks]) ||
        !read_lump(file, size, LumpVis, 1, &lumps[VrVisCompressed]))
        return NULL;
    return vr_bsp_visibility_create(lumps, u32(world+36), u32(world+52), u32(world+56), u32(world+60));
}

bool vr_bsp_world_decode_map(VrBspWorld *world, const void *data, size_t size, const char *path)
{
    const unsigned char *file = data;
    Lump models, faces, vertices, edges, surfedges, texinfo, lighting, textures, entities;
    if (!world || world->vertices || !file || size < 4 + 8*LumpCount || u32(file) != GoldSrcBspVersion ||
        !read_lump(file, size, LumpModels, 64, &models) || !models.count || models.count > VrWorldMaxModels ||
        !read_lump(file, size, LumpFaces, 20, &faces) ||
        !read_lump(file, size, LumpVertices, 12, &vertices) ||
        !read_lump(file, size, LumpEdges, 4, &edges) ||
        !read_lump(file, size, LumpSurfedges, 4, &surfedges) ||
        !read_lump(file, size, LumpTexinfo, 40, &texinfo) ||
        !read_lump(file, size, LumpLighting, 1, &lighting) ||
        !read_lump(file, size, LumpTextures, 1, &textures) ||
        !read_lump(file, size, LumpEntities, 1, &entities))
        return false;
    uint32_t capacity = 0;
    uint32_t sky_faces = 0, liquid_faces = 0;
    uint32_t texture_count = textures.count >= 4 ? u32(textures.data) : 0;
    if (texture_count > MaxTextures || (texture_count && 4 + texture_count*4 > textures.count))
        texture_count = 0;
    uint16_t max_corners = 0;
    for (unsigned model = 0; model < models.count; ++model) {
        const unsigned char *entry = models.data + model*64;
        uint32_t first = u32(entry+56), count = u32(entry+60);
        if (first > faces.count || count > faces.count-first) return false;
        for (uint32_t i = 0; i < count; ++i) {
            const unsigned char *face = faces.data + (first+i)*20u;
            uint16_t corners = u16(face+8), texture = u16(face+10);
            uint32_t start = u32(face+4);
            if (corners < 3 || texture >= texinfo.count || start > surfedges.count ||
                corners > surfedges.count-start) return false;
            const unsigned char *mapping = texinfo.data + texture*40u;
            Surface surface = surface_type(textures, mapping, texture_count, !model && path);
            if (surface == SurfaceSkip) continue;
            sky_faces += surface == SurfaceSky;
            liquid_faces += surface == SurfaceLiquid;
            uint32_t added = 3u*(corners-2u);
            if (added > MaxWorldVertices-capacity) return false;
            capacity += added;
            if (corners > max_corners) max_corners = corners;
        }
        if (!model && !capacity) return false;
    }
    VrBspVisibility *visibility = read_visibility(file, size, models.data);
    MeshBuilder mesh = {.vertices = malloc(capacity * sizeof(*mesh.vertices)), .capacity = capacity};
    VrWorldMesh *model_meshes = calloc(models.count, sizeof(*model_meshes));
    float (*centers)[3] = calloc(models.count, sizeof(*centers));
    VrBspLiquidVolume *volumes = calloc(models.count, sizeof(*volumes));
    VrWorldVertex *corners = malloc(max_corners * sizeof(*corners));
    Atlas atlas = {.pixels = calloc((size_t)AtlasSize*AtlasSize, 4), .height = AtlasSize,
        .limit = world->atlas_limit >= AtlasSize && world->atlas_limit < AtlasMaxHeight ?
            world->atlas_limit : AtlasMaxHeight};
    size_t material_slots = texture_count ? texture_count : 1;
    Tile *materials = calloc(material_slots, sizeof(*materials));
    VrBspFog *fog = calloc(material_slots, sizeof(*fog));
    uint32_t *animations = calloc(material_slots, sizeof(*animations));
    TextureOrder *order = calloc(material_slots, sizeof(*order));
    if (!model_meshes || !centers || !volumes || !mesh.vertices || !corners || !atlas.pixels || !materials || !fog || !animations || !order)
        goto fail;
    const unsigned char white[] = {255, 255, 255}, unlit[] = {170, 170, 170};
    Tile blank = reserve_tile(&atlas, 1, 1);
    paint_tile(&atlas, blank, white, NULL, false);
    VrBspWad wads[VrBspMaxWads] = {0};
    size_t wad_count = vr_bsp_wads_open(wads, path, entities.data, entities.count);
    uint32_t material_count = 0, lightmap_count = 0;
    /* Rows of similar heights waste little space. */
    for (uint32_t i = 0; i < texture_count; ++i) {
        const unsigned char *mip = miptex(textures, i, texture_count);
        order[i] = (TextureOrder){i, mip ? u32(mip+20) : 0};
    }
    qsort(order, texture_count, sizeof(*order), taller_first);
    for (uint32_t n = 0; n < texture_count; ++n) {
        uint32_t i = order[n].index;
        materials[i] = read_texture(&atlas, textures, i, texture_count, wads, wad_count, &fog[i]);
        material_count += materials[i].w != 0;
    }
    for (size_t i = 0; i < wad_count; ++i) vr_bsp_wad_close(&wads[i]);

    unsigned animation_count = pack_animations(&atlas, textures, materials, texture_count, animations);
    uint32_t remaining = capacity, liquid_triangles = 0;
    unsigned splits_left = MaxWorldVertices/3;
    for (unsigned model = 0; model < models.count; ++model) {
        const unsigned char *entry = models.data + model*64;
        uint32_t first = u32(entry+56), count = u32(entry+60);
        uint32_t start_vertex = mesh.count;
        volumes[model].root = u32(entry+36);
        for (unsigned axis = 0; axis < 3; ++axis) {
            volumes[model].minimum[axis] = f32(entry+axis*4);
            volumes[model].maximum[axis] = f32(entry+12+axis*4);
            centers[model][axis] = .5f*volumes[model].minimum[axis] + .5f*volumes[model].maximum[axis];
        }
        for (uint32_t i = 0; i < count; ++i) {
            const unsigned char *face = faces.data + (first+i)*20u;
            uint16_t corner_count = u16(face+8);
            const unsigned char *mapping = texinfo.data + u16(face+10)*40u;
            Surface surface = surface_type(textures, mapping, texture_count, !model && path);
            if (surface == SurfaceSkip) continue;
            uint32_t image = u32(mapping+32), start = u32(face+4);
            if (surface == SurfaceLiquid && image < texture_count && fog[image].available) {
                if (!model) vr_bsp_visibility_set_fog(visibility, i, fog[image]);
                else if (!volumes[model].fog.available) volumes[model].fog = fog[image];
            }
            Tile material = image < texture_count && materials[image].w ? materials[image] : blank;
            float minimum[2] = {INFINITY, INFINITY}, maximum[2] = {-INFINITY, -INFINITY};
            for (uint16_t j = 0; j < corner_count; ++j) {
                corners[j] = (VrWorldVertex){0};
                if (!read_corner(&corners[j], vertices, edges, surfedges, start+j) ||
                    (surface != SurfaceSky && !surface_uv(corners[j].uv, corners[j].position, mapping,
                        surface == SurfaceLiquid))) goto fail;
                if (surface == SurfaceSky) {
                    corners[j].tile[2] = -1;
                    corners[j].tile[3] = 1;
                }
                if (surface == SurfaceLiquid) {
                    corners[j].tile[0] = (float)material.x;
                    corners[j].tile[1] = (float)material.y;
                    corners[j].tile[2] = (float)material.w;
                    corners[j].tile[3] = -(float)material.h;
                }
                if (surface != SurfaceSolid) continue;
                for (unsigned axis = 0; axis < 2; ++axis) {
                    minimum[axis] = fminf(minimum[axis], corners[j].uv[axis]);
                    maximum[axis] = fmaxf(maximum[axis], corners[j].uv[axis]);
                }
            }
            if (surface == SurfaceSolid) {
                float grid[2] = {0};
                uint8_t styles[4];
                Tile light = add_lightmap(&atlas, lighting, face, minimum, maximum, grid, styles);
                const unsigned char *fallback_rgb = NULL;
                if (light.w) ++lightmap_count;
                else {
                    uint32_t offset = u32(face+16);
                    fallback_rgb = face[12] != 255 && offset <= lighting.count && lighting.count-offset >= 3 ?
                        lighting.data+offset : unlit;
                    light = blank;
                }
                for (uint16_t j = 0; j < corner_count; ++j) {
                    material_vertex(&corners[j], material, light, grid, fallback_rgb);
                    if (image < texture_count && animations[image] != UINT32_MAX)
                        corners[j].animation = animations[image];
                    corners[j].light_stride = light.w + 2;
                    memcpy(corners[j].light_styles, styles, sizeof(styles));
                }
            }
            uint32_t first_vertex = mesh.count;
            remaining -= 3u*(corner_count-2u);
            uint32_t limit = MaxWorldVertices - remaining;
            if (surface != SurfaceLiquid ||
                !subdivide_liquid(&mesh, corners, corner_count, limit, LiquidMaxDepth, &splits_left)) {
                /* Preserve the original face if subdivision ran out of room. */
                mesh.count = first_vertex;
                if (!append_polygon(&mesh, corners, corner_count, limit)) goto fail;
            }
            uint32_t face_vertices = mesh.count-first_vertex;
            if (surface == SurfaceLiquid) liquid_triangles += face_vertices/3;
            if (!model) vr_bsp_visibility_set_face(visibility, i, (VrWorldMesh){first_vertex, face_vertices});
        }
        model_meshes[model] = (VrWorldMesh){start_vertex, mesh.count-start_vertex};
    }
    char sky_name[VrSkyNameSize] = {0};
    Tile sky = {0};
    if (sky_faces && vr_sky_map_name(sky_name, entities.data, entities.count))
        sky = pack_sky(&atlas, path, sky_name);
    else sky_name[0] = 0;
    if (sky_faces)
        for (uint32_t i = 0; i < model_meshes[0].count; ++i)
            if (mesh.vertices[i].tile[2] < 0) {
                mesh.vertices[i].tile[0] = (float)sky.x;
                mesh.vertices[i].tile[1] = (float)sky.y;
                mesh.vertices[i].tile[2] = sky.w ? -(float)sky.w : -1;
                mesh.vertices[i].tile[3] = (float)sky.h;
            }
    *world = (VrBspWorld){.vertices = mesh.vertices, .models = model_meshes, .model_count = (unsigned)models.count,
        .count = mesh.count, .visibility = visibility, .atlas = atlas.pixels, .model_centers = centers,
        .liquid_volumes = volumes, .has_sky_portals = sky_faces != 0,
        .atlas_width = AtlasSize, .atlas_height = atlas.bottom, .lost_tiles = atlas.lost,
        .materials = material_count, .lightmaps = lightmap_count, .sky_faces = sky.w ? sky_faces : 0,
        .liquid_faces = liquid_faces, .liquid_triangles = liquid_triangles, .animations = animation_count};
    memcpy(world->sky_name, sky_name, sizeof(world->sky_name));
    free(materials);
    free(fog);
    free(animations);
    free(order);
    free(corners);
    return true;
fail:
    vr_bsp_visibility_destroy(visibility);
    free(materials);
    free(fog);
    free(animations);
    free(order);
    free(corners);
    free(atlas.pixels);
    free(model_meshes);
    free(centers);
    free(volumes);
    free(mesh.vertices);
    return false;
}

bool vr_bsp_world_decode(VrBspWorld *world, const void *data, size_t size)
{
    return vr_bsp_world_decode_map(world, data, size, NULL);
}

VrBspFog vr_bsp_brush_fog(const VrBspVisibility *vis, const VrBspLiquidVolume *volume,
    const float point[3], int contents)
{
    if (!vr_bsp_liquid_contents(contents)) return (VrBspFog){0};
    for (unsigned axis = 0; axis < 3; ++axis)
        if (!(point[axis] >= volume->minimum[axis] && point[axis] <= volume->maximum[axis]))
            return (VrBspFog){0};
    int hull = vr_bsp_point_contents(vis, volume->root, point);
    if (hull != -2 && !vr_bsp_liquid_contents(hull)) return (VrBspFog){0};
    return volume->fog.available ? volume->fog : vr_bsp_contents_fog(contents);
}

void vr_bsp_world_destroy(VrBspWorld *world)
{
    vr_bsp_visibility_destroy(world->visibility);
    free(world->atlas);
    free(world->vertices);
    free(world->models);
    free(world->model_centers);
    free(world->liquid_volumes);
    *world = (VrBspWorld){0};
}
