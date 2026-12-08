#include "studio_mesh.h"
#include <string.h>

enum {
    Part = 244, Model = 320, EmptyModel = 432, Mesh = 544, Positions = 564,
    VertexBones = 612, Normals = 616, NormalBones = 628, Commands = 630, Length = 700,
};

static void write_le(unsigned char *data, unsigned width, uint32_t value)
{
    for (unsigned i = 0; i < width; ++i) data[i] = (unsigned char)(value >> (8*i));
}

static void write_float(unsigned char *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    write_le(data, 4, bits);
}

static void fixture(unsigned char data[Length])
{
    memcpy(data, "IDST", 4);
    write_le(data+4, 4, 10);
    write_le(data+72, 4, Length);
    write_le(data+140, 4, 2);
    write_le(data+204, 4, 1);
    write_le(data+208, 4, Part);
    write_le(data+Part+64, 4, 2);
    write_le(data+Part+68, 4, 1);
    write_le(data+Part+72, 4, Model);
    write_le(data+Model+72, 4, 1);
    write_le(data+Model+76, 4, Mesh);
    write_le(data+Model+80, 4, 4);
    write_le(data+Model+84, 4, VertexBones);
    write_le(data+Model+88, 4, Positions);
    write_le(data+Model+92, 4, 1);
    write_le(data+Model+96, 4, NormalBones);
    write_le(data+Model+100, 4, Normals);
    write_le(data+Mesh+4, 4, Commands);
    for (unsigned i = 0; i < 4; ++i) {
        write_float(data+Positions+i*12, (float)i);
        data[VertexBones+i] = i % 2;
    }
    write_float(data+Normals+8, 1);
    write_le(data+Commands, 2, 4);
    write_le(data+Commands+34, 2, 65536-4);
    for (unsigned i = 0; i < 4; ++i) {
        write_le(data+Commands+2+i*8, 2, i);
        write_le(data+Commands+36+i*8, 2, i);
    }
}

int main(void)
{
    unsigned char data[Length] = {0};
    fixture(data);
    const void *model = vr_studio_body_model(data, sizeof(data), 0, 0);
    const void *empty = vr_studio_body_model(data, sizeof(data), 0, 1);
    if (model != data+Model || empty != data+EmptyModel ||
        vr_studio_body_model(data, sizeof(data), 1, 0) ||
        vr_studio_body_model(data, sizeof(data)-1, 0, 0))
        return 1;

    VrBoneMatrix bones[2] = {
        {.row = {{1,0,0,0},{0,1,0,0},{0,0,1,0}}},
        {.row = {{1,0,0,10},{0,1,0,0},{0,0,1,0}}},
    };
    const VrBoneMatrix yawed = {.row = {{0,-1,0,2},{1,0,0,3},{0,0,1,4}}};
    VrBoneMatrix reflected[2], already_mirrored[2];
    if (!vr_studio_mirror_pose(reflected, bones, 2, &yawed) ||
        reflected[0].row[0][3] != 4 || reflected[1].row[0][3] != -6 ||
        reflected[0].row[0][0] != -1 || reflected[0].row[2][2] != 1 ||
        vr_studio_mirror_pose(already_mirrored, reflected, 2, &yawed))
        return 4;

    VrStudioFrame frame = {0};
    int status = 2;
    if (!vr_studio_append(&frame, data, sizeof(data), empty, bones, 2) || frame.count)
        goto end;
    if (!vr_studio_append(&frame, data, sizeof(data), model, bones, 2) || frame.count != 12)
        goto end;
    const float expected[] = {0,11,2,2,11,13,0,11,2,0,2,13};
    for (unsigned i = 0; i < 12; ++i)
        if (frame.vertices[i].position[0] != expected[i] || frame.vertices[i].color[0] <= .18f)
            goto end;
    /* Malformed index in the final triangle must roll back the entire append. */
    data[Commands+60] = 8;
    status = 3;
    if (vr_studio_append(&frame, data, sizeof(data), model, bones, 2) || frame.count != 12)
        goto end;
    status = 0;
end:
    vr_studio_frame_destroy(&frame);
    return status;
}
