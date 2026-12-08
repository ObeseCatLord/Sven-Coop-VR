#include "bsp_visibility.h"
#include <math.h>
#include <string.h>

static void put(unsigned char *out, uint32_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) out[i] = (unsigned char)(value >> (8*i));
}

static void leaf(unsigned char *out, int contents, int vis, unsigned first, unsigned count)
{
    put(out, (uint32_t)contents, 4);
    put(out+4, (uint32_t)vis, 4);
    put(out+20, first, 2);
    put(out+22, count, 2);
}

static void node(unsigned char *out, unsigned plane, int front, int back)
{
    put(out, plane, 4);
    put(out+4, (uint32_t)front, 2);
    put(out+6, (uint32_t)back, 2);
}

static VrBspVisibility *fixture(const unsigned char *rows, size_t length, bool cycle)
{
    unsigned char planes[3][20] = {0};
    unsigned char nodes[3][24] = {0};
    unsigned char leaves[10][28] = {0};
    unsigned char marks[10] = {0};
    put(planes[0], 0x3f800000, 4);   /* X=0 divides the dry and wet rooms. */
    put(planes[1]+8, 0x3f800000, 4); /* Z=0 divides the water surface. */
    put(planes[2], 0x3f800000, 4);
    put(planes[2]+12, 0xbf000000, 4); /* A solid ledge starts at X=-0.5 underground. */
    node(nodes[0], 0, cycle ? 0 : -2, 1);
    node(nodes[1], 1, -3, 2);
    node(nodes[2], 2, -1, -4);
    leaf(leaves[0], -2, -1, 0, 0);
    leaf(leaves[1], -1, 0, 0, 2);
    leaf(leaves[2], -1, 3, 2, 1);
    leaf(leaves[3], -3, 5, 3, 1);
    leaf(leaves[9], -1, -1, 4, 1);
    put(marks, 10, 2);
    put(marks+2, 10, 2); /* A face may be referenced by several leaves. */
    put(marks+4, 11, 2);
    put(marks+6, 12, 2);
    put(marks+8, 13, 2);
    const VrBspLump lumps[VrVisLumpCount] = {
        [VrVisPlanes] = {&planes[0][0], 3}, [VrVisNodes] = {&nodes[0][0], 3},
        [VrVisLeaves] = {&leaves[0][0], 10}, [VrVisMarks] = {marks, 5},
        [VrVisCompressed] = {rows, length},
    };
    VrBspVisibility *vis = vr_bsp_visibility_create(lumps, 0, 9, 10, 4);
    vr_bsp_visibility_set_face(vis, 0, (VrWorldMesh){0, 3});
    vr_bsp_visibility_set_face(vis, 1, (VrWorldMesh){33, 3});
    vr_bsp_visibility_set_face(vis, 2, (VrWorldMesh){39, 3});
    vr_bsp_visibility_set_face(vis, 3, (VrWorldMesh){90, 3});
    return vis;
}

int main(void)
{
    /* Leaf 1 uses a zero-byte run. Leaf 2 sees leaf 9. Leaf 3 has no vis row. */
    const unsigned char rows[] = {1, 0, 1, 2, 1};
    VrBspVisibility *vis = fixture(rows, sizeof(rows), false);
    if (!vis) return 1;
    const float dry[2][3] = {{1, 0, 32}, {2, 0, 32}};
    const float split[2][3] = {{1, 0, 32}, {-2, 0, 32}};
    const float waterline[2][3] = {{-1, 0, 4}, {-2, 0, 4}};
    const float solid[2][3] = {{0, 0, -32}, {2, 0, 32}};
    const float invalid[2][3] = {{NAN, 0, 0}, {-2, 0, 4}};
    uint32_t count;
    const VrWorldMesh *spans = vr_bsp_visibility_spans(vis, dry, &count);
    if (!spans || count != 1 || spans[0].first || spans[0].count != 3) return 2;
    if (vr_bsp_visibility_spans(vis, dry, &count) != spans || count != 1) return 3;
    const VrWorldMesh *scope = vr_bsp_scope_spans(vis, split[1], &count);
    if (!scope || count != 2 || scope[0].first != 33 || scope[1].first != 90 ||
        vr_bsp_visibility_spans(vis, dry, &count) != spans || count != 1 ||
        !spans || spans[0].first || spans[0].count != 3 ||
        vr_bsp_scope_spans(vis, split[1], &count) != scope || count != 2)
        return 11;
    if (vr_bsp_scope_spans(vis, waterline[0], &count) || count) return 12;
    spans = vr_bsp_visibility_spans(vis, split, &count);
    if (!spans || count != 3 || spans[1].first != 33 || spans[1].count != 3 || spans[2].first != 90) return 4;
    if (vr_bsp_visibility_spans(vis, waterline, &count) || count) return 5;
    if (vr_bsp_visibility_spans(vis, invalid, &count) || count ||
        vr_bsp_visibility_spans(vis, solid, &count) || count) return 6;
    vr_bsp_visibility_destroy(vis);

    const unsigned char wet_rows[] = {1, 0, 1, 2, 1, 4, 0, 1};
    vis = fixture(wet_rows, sizeof(wet_rows), false);
    const float underwater[3] = {-2, 0, -4};
    const VrBspFog authored = {{25, 50, 75}, 80, true};
    vr_bsp_visibility_set_fog(vis, 2, authored);
    VrBspFog fog = vr_bsp_world_fog(vis, underwater);
    if (!fog.available || fog.density != 80 || memcmp(fog.rgb, authored.rgb, sizeof(fog.rgb)) ||
        vr_bsp_world_fog(vis, waterline[0]).available || vr_bsp_world_fog(vis, solid[0]).available ||
        vr_bsp_point_contents(vis, 1, underwater) != -3 ||
        vr_bsp_point_contents(vis, UINT32_MAX, underwater) != 0) return 10;
    spans = vr_bsp_visibility_spans(vis, waterline, &count);
    if (!spans || count != 2 || spans[0].first != 33 || spans[0].count != 9) return 7;
    vr_bsp_visibility_destroy(vis);

    const unsigned char bad_run[] = {1, 0, 2};
    vis = fixture(bad_run, sizeof(bad_run), false);
    if (vr_bsp_visibility_spans(vis, dry, &count) || count ||
        vr_bsp_visibility_spans(vis, dry, &count) || count) return 8;
    vr_bsp_visibility_destroy(vis);

    vis = fixture(rows, sizeof(rows), true);
    if (vr_bsp_visibility_spans(vis, dry, &count) || count) return 9;
    vr_bsp_visibility_destroy(vis);
    return 0;
}
