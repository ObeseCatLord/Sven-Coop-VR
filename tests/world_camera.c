#include "world_camera.h"
#include <math.h>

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
    if (!vr_world_scope_projection(matrix, origin, 0, quarter_turn, .025f) ||
        !projects_to(matrix, (float[3]){10,-18,30}, (float[3]){0,0,0}) ||
        !projects_to(matrix, (float[3]){10.05f,-18,30.05f}, (float[3]){1,-1,0}) ||
        !vr_world_scope_projection(matrix, origin, -quarter_turn, 0, .025f) ||
        !projects_to(matrix, (float[3]){10,-20,32}, (float[3]){0,0,0}) ||
        vr_world_scope_projection(matrix, origin, 0, 0, 0))
        return 5;
    return 0;
}
