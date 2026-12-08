#include "bsp_visibility.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { MaxLeaves = 32767, MaxFaces = 65536, MaxSpans = 256 };

typedef struct {
    uint32_t count;
    int leaves[4];
    VrWorldMesh spans[MaxSpans];
} VrBspSpanCache;

struct VrBspVisibility {
    VrBspLump lumps[VrVisLumpCount];
    unsigned char *lump_bytes, *rows, *marked;
    VrWorldMesh *faces;
    VrBspFog *face_fog;
    uint32_t root, vis_leaves, first_face, face_count;
    VrBspSpanCache stereo, scope;
};

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1]<<8;
}

static float real32(const unsigned char *p)
{
    uint32_t bits = le32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

VrBspVisibility *vr_bsp_visibility_create(const VrBspLump lumps[VrVisLumpCount],
    uint32_t root, uint32_t vis_leaves, uint32_t first_face, uint32_t face_count)
{
    static const unsigned strides[VrVisLumpCount] = {
        [VrVisPlanes] = 20, [VrVisNodes] = 24, [VrVisLeaves] = 28,
        [VrVisMarks] = 2, [VrVisCompressed] = 1,
    };
    if (!vis_leaves || vis_leaves > MaxLeaves || vis_leaves >= lumps[VrVisLeaves].count ||
        root >= lumps[VrVisNodes].count || lumps[VrVisNodes].count > MaxLeaves ||
        !lumps[VrVisPlanes].count ||
        !face_count || first_face >= MaxFaces || face_count > MaxFaces-first_face)
        return NULL;
    size_t length = 0;
    for (unsigned i = 0; i < VrVisLumpCount; ++i) {
        if (lumps[i].count > (SIZE_MAX-length)/strides[i]) return NULL;
        length += lumps[i].count * strides[i];
    }
    VrBspVisibility *vis = calloc(1, sizeof(*vis));
    if (!vis) return NULL;
    vis->lump_bytes = malloc(length);
    vis->rows = malloc((vis_leaves + 7)/8);
    vis->marked = malloc(face_count);
    vis->faces = calloc(face_count, sizeof(*vis->faces));
    vis->face_fog = calloc(face_count, sizeof(*vis->face_fog));
    if (!vis->lump_bytes || !vis->rows || !vis->marked || !vis->faces || !vis->face_fog) {
        vr_bsp_visibility_destroy(vis);
        return NULL;
    }
    unsigned char *dest = vis->lump_bytes;
    for (unsigned i = 0; i < VrVisLumpCount; ++i) {
        size_t bytes = lumps[i].count * strides[i];
        if (bytes) memcpy(dest, lumps[i].data, bytes);
        vis->lumps[i] = (VrBspLump){dest, lumps[i].count};
        dest += bytes;
    }
    vis->root = root;
    vis->vis_leaves = vis_leaves;
    vis->first_face = first_face;
    vis->face_count = face_count;
    vis->stereo.leaves[0] = vis->scope.leaves[0] = -1;
    return vis;
}

void vr_bsp_visibility_destroy(VrBspVisibility *vis)
{
    if (!vis) return;
    free(vis->face_fog);
    free(vis->faces);
    free(vis->marked);
    free(vis->rows);
    free(vis->lump_bytes);
    free(vis);
}

void vr_bsp_visibility_set_face(VrBspVisibility *vis, uint32_t index, VrWorldMesh mesh)
{
    if (vis && index < vis->face_count) vis->faces[index] = mesh;
}

void vr_bsp_visibility_set_fog(VrBspVisibility *vis, uint32_t index, VrBspFog fog)
{
    if (vis && index < vis->face_count) vis->face_fog[index] = fog;
}

static int find_leaf(const VrBspVisibility *vis, uint32_t root, const float point[3])
{
    const VrBspLump nodes = vis->lumps[VrVisNodes], planes = vis->lumps[VrVisPlanes];
    uint32_t index = root;
    for (size_t step = 0; step < nodes.count && index < nodes.count; ++step) {
        const unsigned char *node = nodes.data + index*24;
        uint32_t plane_index = le32(node);
        if (plane_index >= planes.count) break;
        const unsigned char *plane = planes.data + plane_index*20;
        float d = point[0]*real32(plane) + point[1]*real32(plane+4) +
            point[2]*real32(plane+8) - real32(plane+12);
        if (!isfinite(d)) break;
        index = le16(node + (d > 0 ? 4 : 6));
        if (index & 0x8000u) {
            unsigned leaf = 0xffffu - index;
            return leaf < vis->lumps[VrVisLeaves].count ? (int)leaf : -1;
        }
    }
    return -1;
}

bool vr_bsp_liquid_contents(int contents)
{
    return (contents >= -5 && contents <= -3) || (contents >= -14 && contents <= -9);
}

static int signed_contents(const VrBspVisibility *vis, int leaf)
{
    const unsigned char *entry = vis->lumps[VrVisLeaves].data + (unsigned)leaf*28;
    uint32_t raw = le32(entry);
    return raw <= INT32_MAX ? (int)raw : -1 - (int)(UINT32_MAX-raw);
}

int vr_bsp_point_contents(const VrBspVisibility *vis, uint32_t root, const float point[3])
{
    if (!vis) return 0;
    int leaf = find_leaf(vis, root, point);
    return leaf >= 0 ? signed_contents(vis, leaf) : 0;
}

VrBspFog vr_bsp_contents_fog(int contents)
{
    if (!vr_bsp_liquid_contents(contents)) return (VrBspFog){0};
    if (contents == -4) return (VrBspFog){{55, 95, 24}, 105, true};
    if (contents == -5) return (VrBspFog){{200, 60, 16}, 120, true};
    return (VrBspFog){{45, 79, 105}, 70, true};
}

VrBspFog vr_bsp_world_fog(const VrBspVisibility *vis, const float point[3])
{
    if (!vis) return (VrBspFog){0};
    int leaf = find_leaf(vis, vis->root, point);
    if (leaf <= 0) return (VrBspFog){0};
    int contents = signed_contents(vis, leaf);
    if (!vr_bsp_liquid_contents(contents)) return (VrBspFog){0};
    const unsigned char *entry = vis->lumps[VrVisLeaves].data + (unsigned)leaf*28;
    VrBspLump marks = vis->lumps[VrVisMarks];
    unsigned first = le16(entry+20), count = le16(entry+22);
    if (first <= marks.count && count <= marks.count-first) {
        for (unsigned i = 0; i < count; ++i) {
            uint32_t face = le16(marks.data+2*(first+i)) - vis->first_face;
            if (face < vis->face_count && vis->face_fog[face].available) return vis->face_fog[face];
        }
    }
    return vr_bsp_contents_fog(contents);
}

static uint32_t leaf_contents(const VrBspVisibility *vis, int leaf)
{
    return le32(vis->lumps[VrVisLeaves].data + (unsigned)leaf*28);
}

static bool is_solid(const VrBspVisibility *vis, int leaf)
{
    return leaf == 0 || leaf_contents(vis, leaf) == UINT32_MAX-1; /* CONTENTS_SOLID = -2 */
}

static bool add_row(VrBspVisibility *vis, unsigned leaf, unsigned char *row, unsigned bytes)
{
    const VrBspLump compressed = vis->lumps[VrVisCompressed];
    size_t offset = le32(vis->lumps[VrVisLeaves].data + leaf*28 + 4);
    for (unsigned written = 0; written < bytes;) {
        if (offset >= compressed.count) return false;
        unsigned char value = compressed.data[offset++];
        if (value) {
            row[written++] |= value;
            continue;
        }
        if (offset >= compressed.count) return false;
        unsigned skip = compressed.data[offset++];
        if (!skip || skip > bytes-written) return false;
        written += skip;
    }
    row[(leaf-1)/8] |= 1u << ((leaf-1)%8);
    return true;
}

static bool mark_faces(VrBspVisibility *vis, const unsigned char *row)
{
    memset(vis->marked, 0, vis->face_count);
    const VrBspLump marks = vis->lumps[VrVisMarks];
    for (uint32_t i = 0; i < vis->vis_leaves; ++i) {
        if (!(row[i/8] & (1u << (i%8)))) continue;
        const unsigned char *leaf = vis->lumps[VrVisLeaves].data + (i+1)*28;
        unsigned first = le16(leaf+20), count = le16(leaf+22);
        if (first > marks.count || count > marks.count-first) return false;
        for (unsigned j = 0; j < count; ++j) {
            uint32_t face = le16(marks.data + 2*(first+j));
            if (face < vis->first_face || face-vis->first_face >= vis->face_count) return false;
            vis->marked[face-vis->first_face] = 1;
        }
    }
    return true;
}

static const VrWorldMesh *visible_spans(VrBspVisibility *vis, VrBspSpanCache *cache,
    const float views[][3], unsigned view_count, uint32_t *count)
{
    *count = 0;
    if (!vis->lumps[VrVisMarks].count || !vis->lumps[VrVisCompressed].count) return NULL;
    int leaves[4] = {0};
    for (unsigned view = 0; view < view_count; ++view) {
        const float *origin = views[view];
        int leaf = find_leaf(vis, vis->root, origin);
        if (leaf <= 0 || (unsigned)leaf > vis->vis_leaves || is_solid(vis, leaf))
            return NULL;
        leaves[view] = leaf;
        /* Match the renderer's secondary sample across a water boundary. */
        float sample[] = {origin[0], origin[1], origin[2] +
            (leaf_contents(vis, leaf) == UINT32_MAX ? -16.f : 16.f)};
        int neighbor = find_leaf(vis, vis->root, sample);
        if (neighbor < 0) return NULL;
        if (neighbor != leaf && !is_solid(vis, neighbor)) {
            if ((unsigned)neighbor > vis->vis_leaves) return NULL;
            leaves[2+view] = neighbor;
        }
    }
    if (!memcmp(leaves, cache->leaves, sizeof(leaves))) {
        *count = cache->count;
        return *count ? cache->spans : NULL;
    }
    memcpy(cache->leaves, leaves, sizeof(leaves));
    if (leaves[1] == leaves[0]) leaves[1] = 0;
    if (leaves[3] == leaves[2]) leaves[3] = 0;
    cache->count = 0;
    unsigned bytes = (vis->vis_leaves + 7)/8;
    memset(vis->rows, 0, bytes);
    for (unsigned i = 0; i < 4; ++i)
        if (leaves[i] && !add_row(vis, (unsigned)leaves[i], vis->rows, bytes)) return NULL;
    if (!mark_faces(vis, vis->rows)) return NULL;

    uint32_t written = 0;
    for (uint32_t i = 0; i < vis->face_count; ++i) {
        VrWorldMesh mesh = vis->faces[i];
        if (!vis->marked[i] || !mesh.count) continue;
        VrWorldMesh *last = written ? &cache->spans[written-1] : NULL;
        /* Include up to eight neighboring triangles to avoid another draw call. */
        if (last && mesh.first - (last->first + last->count) <= 24)
            last->count = mesh.first + mesh.count - last->first;
        else {
            if (written == MaxSpans) return NULL;
            cache->spans[written++] = mesh;
        }
    }
    cache->count = written;
    *count = written;
    return written ? cache->spans : NULL;
}

const VrWorldMesh *vr_bsp_visibility_spans(VrBspVisibility *vis,
    const float eyes[2][3], uint32_t *count)
{
    *count = 0;
    return vis ? visible_spans(vis, &vis->stereo, eyes, 2, count) : NULL;
}

const VrWorldMesh *vr_bsp_scope_spans(VrBspVisibility *vis, const float origin[3], uint32_t *count)
{
    *count = 0;
    if (!vis) return NULL;
    const float scope[][3] = {{origin[0], origin[1], origin[2]}};
    return visible_spans(vis, &vis->scope, scope, 1, count);
}
