#include "world_brush.h"
#include <math.h>
#include <string.h>

static bool close_to(float actual, float expected)
{
    return fabsf(actual - expected) < .0001f;
}

int main(void)
{
    const float origin[3] = {12, -64, 28}, angles[3] = {0, 90, 0};
    unsigned char entity[0xb60] = {0};
    uint32_t index = 17;
    memcpy(entity, &index, sizeof(index));
    memcpy(entity + 0xb48, origin, sizeof(origin));
    memcpy(entity + 0xb54, angles, sizeof(angles));
    VrBrushFrame frame = {0};
    if (!vr_brush_capture(&frame, 0, entity, "*25") || frame.count != 1 ||
        frame.instances[0].entity != 17 || frame.instances[0].model != 25)
        return 1;
    if (memcmp(origin, frame.instances[0].origin, sizeof(origin)) ||
        memcmp(angles, frame.instances[0].angles, sizeof(angles))) return 2;

    float result[16];
    const float eye[16] = {2,0,0,0, 0,3,0,0, 0,0,4,0, -3,4,5,1};
    vr_brush_projection(result, eye, &frame.instances[0]);
    if (!close_to(result[0], 0) || !close_to(result[1], 3) ||
        !close_to(result[4], -2) || !close_to(result[5], 0) || !close_to(result[10], 4) ||
        !close_to(result[12], 21) || !close_to(result[13], -188) || !close_to(result[14], 117) ||
        !close_to(result[15], 1))
        return 3;

    uint32_t mode = 4;
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    if (!vr_brush_capture(&frame, 0, entity, "*51") || frame.count != 1 || frame.instances[0].model != 51)
        return 4;
    if (vr_brush_capture(&frame, 3, entity, "*1") ||
        vr_brush_capture(&frame, 0, entity, "models/player.mdl") ||
        vr_brush_capture(&frame, 0, entity, "*4096") ||
        vr_brush_capture(&frame, 0, entity, "*0") || vr_brush_capture(&frame, 0, entity, "*2x"))
        return 5;
    uint32_t effects = 128;
    memcpy(entity + 0x2ec, &effects, sizeof(effects));
    if (vr_brush_capture(&frame, 0, entity, "*51")) return 6;
    effects = 0;
    mode = 2;
    memcpy(entity + 0x2ec, &effects, sizeof(effects));
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    if (vr_brush_capture(&frame, 0, entity, "*51")) return 7;
    mode = 0;
    float nan = NAN;
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    memcpy(entity + 0xb54, &nan, sizeof(nan));
    if (vr_brush_capture(&frame, 0, entity, "*51")) return 8;
    return frame.count == 1 ? 0 : 9;
}
