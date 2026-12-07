#include "bsp_world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    GoldSrcBspVersion = 30, LumpCount = 15, LumpVertices = 3, LumpTexinfo = 6,
    LumpFaces = 7, LumpLighting = 8, LumpEdges = 12, LumpSurfedges = 13, LumpModels = 14,
    MaxWorldVertices = 3000000,
};

typedef struct { const unsigned char *data; size_t count; } Lump;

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

static bool read_corner(VrWorldVertex *out, Lump vertices, Lump edges, Lump surfedges, uint32_t index,
    const unsigned char color[3])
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
        out->color[axis] = .12f + .88f * color[axis] / 255.0f;
    }
    return true;
}

bool vr_bsp_world_decode(VrBspWorld *world, const void *data, size_t size)
{
    const unsigned char *file = data;
    Lump models, faces, vertices, edges, surfedges, texinfo, lighting;
    if (!world || world->vertices || !file || size < 4 + 8*LumpCount || u32(file) != GoldSrcBspVersion ||
        !read_lump(file, size, LumpModels, 64, &models) || !models.count ||
        !read_lump(file, size, LumpFaces, 20, &faces) ||
        !read_lump(file, size, LumpVertices, 12, &vertices) ||
        !read_lump(file, size, LumpEdges, 4, &edges) ||
        !read_lump(file, size, LumpSurfedges, 4, &surfedges) ||
        !read_lump(file, size, LumpTexinfo, 40, &texinfo) ||
        !read_lump(file, size, LumpLighting, 1, &lighting))
        return false;
    uint32_t first = u32(models.data+56), count = u32(models.data+60);
    if (first > faces.count || count > faces.count-first) return false;
    uint32_t capacity = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *face = faces.data + (first+i)*20u;
        uint16_t corners = u16(face+8), texture = u16(face+10);
        uint32_t start = u32(face+4);
        if (corners < 3 || texture >= texinfo.count || start > surfedges.count ||
            corners > surfedges.count-start) return false;
        if (u32(texinfo.data + texture*40u + 36u) & 1u) continue;
        uint32_t added = 3u*(corners-2u);
        if (added > MaxWorldVertices-capacity) return false;
        capacity += added;
    }
    if (!capacity) return false;
    VrWorldVertex *mesh = malloc(capacity * sizeof(*mesh));
    if (!mesh) return false;
    uint32_t written = 0;
    const unsigned char unlit[] = {170, 170, 170};
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *face = faces.data + (first+i)*20u;
        uint16_t corners = u16(face+8), texture = u16(face+10);
        if (u32(texinfo.data + texture*40u + 36u) & 1u) continue;
        uint32_t light = u32(face+16), start = u32(face+4);
        const unsigned char *color = light <= lighting.count && lighting.count-light >= 3 ?
            lighting.data+light : unlit;
        VrWorldVertex anchor, previous, next;
        if (!read_corner(&anchor, vertices, edges, surfedges, start, color) ||
            !read_corner(&previous, vertices, edges, surfedges, start+1, color))
            goto fail;
        for (uint16_t corner = 2; corner < corners; ++corner) {
            if (!read_corner(&next, vertices, edges, surfedges, start+corner, color)) goto fail;
            mesh[written++] = anchor;
            mesh[written++] = previous;
            mesh[written++] = next;
            previous = next;
        }
    }
    *world = (VrBspWorld){mesh, written};
    return true;
fail:
    free(mesh);
    return false;
}

void vr_bsp_world_destroy(VrBspWorld *world)
{
    free(world->vertices);
    *world = (VrBspWorld){0};
}
