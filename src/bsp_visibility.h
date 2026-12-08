#ifndef SVENVR_BSP_VISIBILITY_H
#define SVENVR_BSP_VISIBILITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t first, count; } VrWorldMesh;
typedef struct { const unsigned char *data; size_t count; } VrBspLump;
typedef struct VrBspVisibility VrBspVisibility;
typedef struct { uint8_t rgb[3], density; bool available; } VrBspFog;

enum { VrVisPlanes, VrVisNodes, VrVisLeaves, VrVisMarks, VrVisCompressed, VrVisLumpCount };

/* World face spans are filled by the map decoder, in vertex-buffer order. */
VrBspVisibility *vr_bsp_visibility_create(const VrBspLump lumps[VrVisLumpCount],
    uint32_t root, uint32_t vis_leaves, uint32_t first_face, uint32_t face_count);
void vr_bsp_visibility_destroy(VrBspVisibility *vis);
void vr_bsp_visibility_set_face(VrBspVisibility *vis, uint32_t index, VrWorldMesh mesh);
void vr_bsp_visibility_set_fog(VrBspVisibility *vis, uint32_t index, VrBspFog fog);
bool vr_bsp_liquid_contents(int contents);
int vr_bsp_point_contents(const VrBspVisibility *vis, uint32_t root, const float point[3]);
VrBspFog vr_bsp_contents_fog(int contents);
VrBspFog vr_bsp_world_fog(const VrBspVisibility *vis, const float point[3]);
/* Cache one conservative union for both eyes. Returns NULL for a full world draw. */
const VrWorldMesh *vr_bsp_visibility_spans(VrBspVisibility *vis,
    const float eyes[2][3], uint32_t *count);
const VrWorldMesh *vr_bsp_scope_spans(VrBspVisibility *vis, const float origin[3], uint32_t *count);

#endif
