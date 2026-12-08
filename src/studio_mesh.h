#ifndef SVENVR_STUDIO_MESH_H
#define SVENVR_STUDIO_MESH_H

#include "avatar_ik.h"
#include "bsp_world.h"

enum { VrStudioMaxFrameVertices = 98304 };

typedef struct {
    VrWorldVertex *vertices;
    uint32_t count, capacity;
} VrStudioFrame;

/* Resolve a GoldSrc body value to the requested body part's selected submodel. */
const void *vr_studio_body_model(const void *data, size_t size, unsigned part, unsigned body);
/* Append the given body model with its current client-evaluated world-space bones. */
bool vr_studio_append(VrStudioFrame *frame, const void *data, size_t size,
    const void *submodel, const VrBoneMatrix *bones, unsigned bone_count);
void vr_studio_frame_destroy(VrStudioFrame *frame);

#endif
