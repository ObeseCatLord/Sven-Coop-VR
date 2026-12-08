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
    const float wave_height = .5f;
    memcpy(entity + 0x2f0, &wave_height, sizeof(wave_height));
    int16_t contents = -3;
    memcpy(entity + 0x2e8, &contents, sizeof(contents));
    VrBrushFrame frame = {0};
    if (!vr_brush_capture(&frame, 0, entity, "*25") || frame.count != 1 ||
        frame.instances[0].entity != 17 || frame.instances[0].model != 25 ||
        frame.instances[0].contents != -3 || frame.instances[0].wave_height != wave_height)
        return 1;
    if (memcmp(origin, frame.instances[0].origin, sizeof(origin)) ||
        memcmp(angles, frame.instances[0].angles, sizeof(angles))) return 2;
    float local[3];
    vr_brush_local_point(local, (const float[3]){10,-61,35}, &frame.instances[0]);
    if (!close_to(local[0], 3) || !close_to(local[1], 2) || !close_to(local[2], 7)) return 11;

    vr_brush_local_vector(local, (const float[3]){0,1,0}, &frame.instances[0]);
    if (!close_to(local[0], 1) || !close_to(local[1], 0) || !close_to(local[2], 0)) return 14;
    float rows[3][4];
    vr_brush_world_rows(rows, &frame.instances[0]);
    if (!close_to(rows[0][0], 0) || !close_to(rows[0][1], -1) || rows[0][3] != 12 ||
        !close_to(rows[1][0], 1) || !close_to(rows[1][1], 0) || rows[1][3] != -64 ||
        rows[2][2] != 1 || rows[2][3] != 28) return 15;
    float result[16];
    const float eye[16] = {2,0,0,0, 0,3,0,0, 0,0,4,0, -3,4,5,1};
    vr_brush_projection(result, eye, &frame.instances[0]);
    if (!close_to(result[0], 0) || !close_to(result[1], 3) ||
        !close_to(result[4], -2) || !close_to(result[5], 0) || !close_to(result[10], 4) ||
        !close_to(result[12], 21) || !close_to(result[13], -188) || !close_to(result[14], 117) ||
        !close_to(result[15], 1))
        return 3;

    uint32_t mode = 4;
    float animated = 1;
    memcpy(entity + 0x2e0, &animated, sizeof(animated));
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    if (!vr_brush_capture(&frame, 0, entity, "*51") || frame.count != 1 || frame.instances[0].model != 51 ||
        !frame.instances[0].alternate_texture) return 4;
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
    int32_t amount = 128;
    memcpy(entity + 0x2ec, &effects, sizeof(effects));
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    memcpy(entity + 0x2fc, &amount, sizeof(amount));
    if (!vr_brush_capture(&frame, 0, entity, "*51") || frame.instances[0].blend != VrBrushAlpha ||
        !close_to(frame.instances[0].opacity, 128/255.0f)) return 7;
    mode = 5;
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    if (!vr_brush_capture(&frame, 0, entity, "*51") || frame.instances[0].blend != VrBrushAdditive ||
        !close_to(frame.instances[0].opacity, 128/255.0f)) return 12;
    mode = 1;
    const uint8_t color[] = {0, 128, 192};
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    memcpy(entity + 0x300, color, sizeof(color));
    if (!vr_brush_capture(&frame, 0, entity, "*51") || frame.instances[0].blend != VrBrushAlpha ||
        !frame.instances[0].solid_color || memcmp(frame.instances[0].color, color, sizeof(color)) ||
        !close_to(frame.instances[0].opacity, 128/255.0f)) return 13;
    const float forward_x[16] = {[3] = 1};
    VrBrushInstance window = {.origin = {2,0,0}, .angles = {0,90,0}};
    float depth = vr_brush_view_depth(&window, forward_x, (const float[3]){0,-8,0});
    if (!close_to(depth, 10)) return 10;
    VrTranslucentDraw draws[] = {
        {.type = VrTranslucentBrush, .depth = depth, .blend = VrBrushAlpha},
        {.type = VrTranslucentStudio, .depth = 12, .blend = VrBrushAlpha, .first = 3},
        {.type = VrTranslucentSprite, .depth = 14, .blend = VrBrushAdditive},
        {.type = VrTranslucentStudio, .depth = 12, .blend = VrBrushAlpha},
        {.type = VrTranslucentSprite, .depth = 12, .blend = VrBrushAdditive},
    };
    vr_sort_translucent(draws, sizeof(draws)/sizeof(*draws));
    if (draws[0].type != VrTranslucentSprite || draws[1].type != VrTranslucentStudio ||
        draws[1].first || draws[2].type != VrTranslucentStudio || draws[2].first != 3 ||
        draws[3].type != VrTranslucentSprite || draws[4].type != VrTranslucentBrush)
        return 16;
    mode = 0;
    float nan = NAN;
    memcpy(entity + 0x2f8, &mode, sizeof(mode));
    memcpy(entity + 0xb54, &nan, sizeof(nan));
    if (vr_brush_capture(&frame, 0, entity, "*51")) return 8;
    return frame.count == 1 ? 0 : 9;
}
