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
