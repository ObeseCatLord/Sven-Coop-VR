#include "studio_reference.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { HeaderSize = 244, BoneSize = 112 };

static uint32_t studio_u32(const unsigned char *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1]<<8 | (uint32_t)data[2]<<16 | (uint32_t)data[3]<<24;
}

static float studio_float(const unsigned char *data)
{
    uint32_t bits = studio_u32(data);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static VrBoneMatrix local_pose(const unsigned char *bone)
{
    float x = studio_float(bone+76), y = studio_float(bone+80), z = studio_float(bone+84);
    float sx = sinf(x), sy = sinf(y), sz = sinf(z);
    float cx = cosf(x), cy = cosf(y), cz = cosf(z);
    return (VrBoneMatrix){.row = {
        {cz*cy, cz*sy*sx - sz*cx, cz*sy*cx + sz*sx, studio_float(bone+64)},
        {sz*cy, sz*sy*sx + cz*cx, sz*sy*cx - cz*sx, studio_float(bone+68)},
        {-sy, cy*sx, cy*cx, studio_float(bone+72)},
    }};
}

static VrBoneMatrix compose(VrBoneMatrix parent, VrBoneMatrix local)
{
    VrBoneMatrix result;
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 4; ++j)
            result.row[i][j] = parent.row[i][0]*local.row[0][j] +
                parent.row[i][1]*local.row[1][j] + parent.row[i][2]*local.row[2][j] +
                (j == 3 ? parent.row[i][3] : 0);
    return result;
}

static bool build_reference(StudioReference *reference, const float origin[3])
{
    const unsigned char *data = reference->data;
    size_t length = reference->length;
    if (length < HeaderSize || studio_u32(data) != 0x54534449u || studio_u32(data+4) != 10)
        return false;
    size_t declared_length = studio_u32(data+72);
    if (declared_length < HeaderSize || declared_length > length) return false;
    length = declared_length;
    unsigned count = studio_u32(data+140), offset = studio_u32(data+144), parts = studio_u32(data+204);
    if (!count || count > VR_STUDIO_BONES || offset < HeaderSize || offset > length ||
        count > (length-offset)/BoneSize || !parts || parts > 32) return false;
    VrBoneMatrix root = {.row = {
        {1, 0, 0, origin[0]},
        {0, 1, 0, origin[1]},
        {0, 0, 1, origin[2]},
    }};
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *bone = data+offset+i*BoneSize;
        uint32_t parent = studio_u32(bone+32);
        if (parent != UINT32_MAX && parent >= i) return false;
        reference->parents[i] = parent == UINT32_MAX ? -1 : (int)parent;
        reference->bones[i] = compose(parent == UINT32_MAX ? root : reference->bones[parent], local_pose(bone));
    }
    reference->length = length;
    reference->count = count;
    reference->parts = parts;
    reference->bone_offset = offset;
    return true;
}

bool studio_reference_load(StudioReference *reference, const char *path, const float origin[3])
{
    *reference = (StudioReference){0};
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length > 0 && length <= 32*1024*1024 && fseek(file, 0, SEEK_SET) == 0) {
        reference->length = (size_t)length;
        reference->data = malloc(reference->length);
    }
    bool loaded = reference->data &&
        fread(reference->data, 1, reference->length, file) == reference->length &&
        build_reference(reference, origin);
    fclose(file);
    if (!loaded) {
        free(reference->data);
        *reference = (StudioReference){0};
    }
    return loaded;
}

int studio_reference_bone(const StudioReference *reference, const char *name)
{
    for (unsigned i = 0; i < reference->count; ++i)
        if (!strncasecmp((const char *)reference->data + reference->bone_offset+i*BoneSize, name, 32))
            return (int)i;
    return -1;
}

void studio_reference_merge(StudioReference *attachment, const StudioReference *player)
{
    for (unsigned i = 0; i < attachment->count; ++i) {
        const unsigned char *bone = attachment->data + attachment->bone_offset + i*BoneSize;
        int matching = studio_reference_bone(player, (const char *)bone);
        if (matching >= 0)
            attachment->bones[i] = player->bones[matching];
        else if (attachment->parents[i] >= 0)
            attachment->bones[i] = compose(attachment->bones[attachment->parents[i]], local_pose(bone));
    }
}
