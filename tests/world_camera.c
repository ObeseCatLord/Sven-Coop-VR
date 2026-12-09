#include "world_camera.h"
#include <float.h>
#include <math.h>
#include <stddef.h>

static bool projects_to(const float matrix[16], const float position[3], const float expected[3])
{
    float clip[4];
    for (unsigned row = 0; row < 4; ++row) {
        clip[row] = matrix[12 + row];
        for (unsigned axis = 0; axis < 3; ++axis)
            clip[row] += matrix[axis * 4 + row] * position[axis];
    }
    if (!(clip[3] > 0)) return false;
    for (unsigned axis = 0; axis < 3; ++axis)
        if (!(fabsf(clip[axis] / clip[3] - expected[axis]) < .0001f)) return false;
    return true;
}

static bool within_depth(const float matrix[16], float x)
{
    const float z = matrix[2]*x + matrix[14];
    const float w = matrix[3]*x + matrix[15];
    return z >= 0 && z <= w;
}

static bool world_draw_distance(void)
{
    if (vr_world_far_clip(0) != 8192 || vr_world_far_clip(NAN) != 8192 ||
        vr_world_far_clip(INFINITY) != 8192 || vr_world_far_clip(FLT_MAX) != 8192 ||
        fabsf(vr_world_far_clip(36000) - 62280) > .01f)
        return false;
    const float origin[3] = {0};
    float right[3], up[3], forward[3], matrix[16];
    vr_world_view_axes(0, 0, 0, right, up, forward);
    const float far_plane = vr_world_far_clip(36000);
    if (!vr_world_view_projection(matrix, origin, right, up, forward,
            -1, 1, -1, 1, 2, far_plane) ||
        !within_depth(matrix, 36000) || within_depth(matrix, 100000))
        return false;
    return vr_world_scope_projection(matrix, origin, 0, 0, .025f, far_plane) &&
        within_depth(matrix, 36000) && !within_depth(matrix, 100000) &&
        vr_world_scope_projection(matrix, origin, 0, 0, .025f, vr_world_far_clip(4096)) &&
        !within_depth(matrix, 8000);
}

static float wall_trace(float start[3], float end[3])
{
    if (start[0] >= 10 || start[1] >= 1000) return 0;
    if (end[0] > 10) return (10 - start[0]) / (end[0] - start[0]);
    if (end[1] > 1000) return (1000 - start[1]) / (end[1] - start[1]);
    return 1;
}

static float miss_trace(float start[3], float end[3])
{
    (void)start;
    (void)end;
    return 1;
}

static bool flashlight(void)
{
    VrFlashlight light;
    const float eye[3] = {0, 0, 0}, hand[3] = {20, 0, 0}, forward[3] = {0, 2, 0};
    if (!vr_world_flashlight(&light, eye, hand, forward, wall_trace) ||
        !(fabsf(light.origin[0]-9.5f) < .001f) || light.origin[1] != 0 ||
        light.direction[0] != 0 || light.direction[1] != 1 ||
        !(fabsf(light.range-1000) < .001f) ||
        vr_world_flashlight_pack(&light) != ((1000u << 20) | (1023u << 10) | 512u))
        return false;
    if (!vr_world_flashlight(&light, eye, hand, (float[3]){0,0,-1}, miss_trace) ||
        vr_world_flashlight_pack(&light) != ((2000u << 20) | (1023u << 10) | 1023u))
        return false;
    return !vr_world_flashlight(&light, eye, hand, (float[3]){NAN, 0, 0}, wall_trace) &&
        vr_world_flashlight_pack(&light) == 0;
}

static bool dynamic_lights(void)
{
    VrEngineLight input[VrDynamicLightCount+3] = {0};
    for (unsigned i = 0; i < sizeof(input)/sizeof(*input); ++i) {
        input[i].origin[0] = 100 + 10*i;
        input[i].radius = 128;
        input[i].color[0] = 255;
        input[i].expires = 2;
    }
    input[0].expires = .9f;
    input[1].origin[0] = NAN;
    input[2].minimum = 128;
    input[3].dark = 1;
    VrDynamicLights frame;
    const float origin[3] = {0};
    vr_world_dynamic_lights(&frame, input, sizeof(input)/sizeof(*input), 1, origin, NULL);
    if (frame.count[0] != VrDynamicLightCount || frame.origin_radius[0][0] != 130 ||
        frame.color_minimum[0][0] != -1 || frame.color_minimum[1][0] != 1 ||
        frame.origin_radius[VrDynamicLightCount-1][0] != 280) return false;
    /* A replaced flashlight must free its slot for another light even at capacity. */
    input[2].minimum = 0;
    vr_world_dynamic_lights(&frame, input, sizeof(input)/sizeof(*input), 1, origin, &input[3]);
    if (frame.count[0] != VrDynamicLightCount || frame.origin_radius[0][0] != 120 ||
        frame.origin_radius[1][0] != 140 || frame.color_minimum[1][0] != 1 ||
        frame.origin_radius[VrDynamicLightCount-1][0] != 280) return false;
    vr_world_dynamic_lights(&frame, input, sizeof(input)/sizeof(*input), 2.01, origin, NULL);
    return frame.count[0] == 0 && frame.origin_radius[0][3] == 0;
}

int main(void)
{
    const float origin[3] = {10, -20, 30}, right[3] = {1, 0, 0};
    const float up[3] = {0, 0, 1}, forward[3] = {0, 1, 0};
    float matrix[16];
    if (!vr_world_view_projection(matrix, origin, right, up, forward, -1, .5f, -.5f, 1, 2, 100))
        return 1;

    /* Asymmetric frustum, Vulkan's downward Y and 0..1 depth. */
    if (!projects_to(matrix, (float[3]){8, -18, 32}, (float[3]){-1, -1, 0}) ||
        !projects_to(matrix, (float[3]){11, -18, 29}, (float[3]){1, 1, 0}) ||
        !projects_to(matrix, (float[3]){-15, 80, 55}, (float[3]){0, 0, 1}))
        return 2;

    const float right_eye[3] = {11, -20, 30};
    if (!vr_world_view_projection(matrix, right_eye, right, up, forward, -1, .5f, -.5f, 1, 2, 100) ||
        !projects_to(matrix, (float[3]){8, -18, 32}, (float[3]){-5.f/3, -1, 0}))
        return 3;

    if (vr_world_view_projection(matrix, origin, right, up, forward, 0, 0, -1, 1, 2, 100) ||
        vr_world_view_projection(matrix, origin, right, up, forward, -1, 1, -1, 1, 2, 2) ||
        vr_world_view_projection(matrix, origin, right, up, forward, -1, 1, -1, NAN, 2, 100) ||
        vr_world_view_projection(matrix, (float[3]){INFINITY, 0, 0}, right, up, forward,
            -1, 1, -1, 1, 2, 100))
        return 4;
    const float quarter_turn = 1.57079632679f;
    if (!vr_world_scope_projection(matrix, origin, 0, quarter_turn, .025f, 8192) ||
        !projects_to(matrix, (float[3]){10,-18,30}, (float[3]){0,0,0}) ||
        !projects_to(matrix, (float[3]){10.05f,-18,30.05f}, (float[3]){1,-1,0}) ||
        !vr_world_scope_projection(matrix, origin, -quarter_turn, 0, .025f, 8192) ||
        !projects_to(matrix, (float[3]){10,-20,32}, (float[3]){0,0,0}) ||
        vr_world_scope_projection(matrix, origin, 0, 0, 0, 8192))
        return 5;
    if (!flashlight()) return 6;
    if (!dynamic_lights()) return 7;
    float tilted_right[3], tilted_up[3], tilted_forward[3];
    vr_world_view_axes(0, 0, -quarter_turn, tilted_right, tilted_up, tilted_forward);
    if (!vr_world_view_projection(matrix, origin, tilted_right, tilted_up, tilted_forward,
            -1, 1, -1, 1, 2, 100) ||
        !projects_to(matrix, (float[3]){12,-20,32}, (float[3]){1,0,0}) ||
        !projects_to(matrix, (float[3]){12,-18,30}, (float[3]){0,-1,0}))
        return 8;
    return world_draw_distance() ? 0 : 9;
}
