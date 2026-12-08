#ifndef SVENVR_TEST_STUDIO_REFERENCE_H
#define SVENVR_TEST_STUDIO_REFERENCE_H

#include "studio_mesh.h"

typedef struct {
    unsigned char *data;
    size_t length;
    unsigned count, parts;
    size_t bone_offset;
    int parents[VR_STUDIO_BONES];
    VrBoneMatrix bones[VR_STUDIO_BONES];
} StudioReference;

bool studio_reference_load(StudioReference *reference, const char *path, const float origin[3]);
/* Emulate the stock merge of a held model with the player's cached, unmodified bones. */
void studio_reference_merge(StudioReference *attachment, const StudioReference *player);
int studio_reference_bone(const StudioReference *reference, const char *name);

#endif
