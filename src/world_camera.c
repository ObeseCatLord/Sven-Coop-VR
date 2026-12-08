#include "world_camera.h"
#include <math.h>

bool vr_world_view_projection(float out[16], const float origin[3], const float right[3],
    const float up[3], const float forward[3], float left, float right_edge,
    float bottom, float top, float near_plane, float far_plane)
{
    if (!(isfinite(left) && isfinite(right_edge) && isfinite(bottom) && isfinite(top) &&
        isfinite(near_plane) && isfinite(far_plane) && right_edge > left && top > bottom &&
        near_plane > 0 && far_plane > near_plane)) return false;
    float horizontal = right_edge - left, vertical = top - bottom;
    if (!isfinite(horizontal) || !isfinite(vertical)) return false;
    float depth = far_plane / (far_plane - near_plane);
    float translation[4] = {0, 0, -near_plane * depth, 0};
    for (unsigned axis = 0; axis < 3; ++axis) {
        float column[4] = {
            (2*right[axis] - (right_edge+left)*forward[axis]) / horizontal,
            (-2*up[axis] + (top+bottom)*forward[axis]) / vertical,
            depth*forward[axis],
            forward[axis],
        };
        for (unsigned row = 0; row < 4; ++row) {
            translation[row] -= column[row]*origin[axis];
            if (!isfinite(column[row]) || !isfinite(translation[row])) return false;
            out[axis*4+row] = column[row];
        }
    }
    for (unsigned row = 0; row < 4; ++row) out[12+row] = translation[row];
    return true;
}

bool vr_world_scope_projection(float out[16], const float origin[3], float pitch, float yaw, float tangent)
{
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
    const float right[3] = {sy, -cy, 0};
    const float up[3] = {sp*cy, sp*sy, cp};
    const float forward[3] = {cp*cy, cp*sy, -sp};
    return vr_world_view_projection(out, origin, right, up, forward,
        -tangent, tangent, -tangent, tangent, 2, 8192);
}

bool vr_world_flashlight(VrFlashlight *light, const float eye[3], const float hand[3],
    const float forward[3], VrViewTrace trace)
{
    const float range = 2000;
    *light = (VrFlashlight){0};
    if (!trace) return false;
    float length = hypotf(hypotf(forward[0], forward[1]), forward[2]);
    if (!(length > .001f) || !isfinite(length)) return false;
    float start[3], end[3], reach[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (!isfinite(eye[axis]) || !isfinite(hand[axis]) || fabsf(hand[axis]-eye[axis]) > 100)
            return false;
        start[axis] = eye[axis];
        end[axis] = hand[axis];
        reach[axis] = hand[axis] - eye[axis];
    }
    float fraction = trace(start, end);
    if (!(fraction >= 0 && fraction <= 1)) return false;
    /* Back away from clipped geometry before tracing forward from the hand. */
    if (fraction < 1) fraction *= .95f;
    for (unsigned axis = 0; axis < 3; ++axis) {
        start[axis] = eye[axis] + fraction*reach[axis];
        end[axis] = start[axis] + range*forward[axis]/length;
    }
    fraction = trace(start, end);
    if (!(fraction > 0 && fraction <= 1)) return false;
    light->range = fraction*range;
    for (unsigned axis = 0; axis < 3; ++axis) {
        light->origin[axis] = start[axis];
        light->direction[axis] = forward[axis]/length;
    }
    return true;
}

uint32_t vr_world_flashlight_pack(const VrFlashlight *light)
{
    if (!light || !(light->range > 0 && light->range <= 4095)) return 0;
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(light->origin[i])) return 0;
    float x = light->direction[0], y = light->direction[1], z = light->direction[2];
    float magnitude = fabsf(x) + fabsf(y) + fabsf(z);
    if (!(magnitude > .001f && isfinite(magnitude))) return 0;
    x /= magnitude;
    y /= magnitude;
    if (z < 0) {
        float folded_x = copysignf(1 - fabsf(y), x);
        y = copysignf(1 - fabsf(x), y);
        x = folded_x;
    }
    uint32_t u = (uint32_t)lroundf((x + 1)*511.5f);
    uint32_t v = (uint32_t)lroundf((y + 1)*511.5f);
    uint32_t range = (uint32_t)ceilf(light->range);
    return (range << 20) | (v << 10) | u;
}
