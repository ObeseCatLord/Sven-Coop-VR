#include "world_camera.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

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

void vr_world_view_axes(float pitch, float yaw, float roll, float right[3], float up[3], float forward[3])
{
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
    float cr = cosf(roll), sr = sinf(roll);
    right[0] = cr*sy - sr*sp*cy;
    right[1] = -cr*cy - sr*sp*sy;
    right[2] = -sr*cp;
    up[0] = cr*sp*cy + sr*sy;
    up[1] = cr*sp*sy - sr*cy;
    up[2] = cr*cp;
    forward[0] = cp*cy;
    forward[1] = cp*sy;
    forward[2] = -sp;
}

bool vr_world_scope_projection(float out[16], const float origin[3], float pitch, float yaw, float tangent)
{
    float right[3], up[3], forward[3];
    vr_world_view_axes(pitch, yaw, 0, right, up, forward);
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


_Static_assert(sizeof(VrEngineLight) == 40 && offsetof(VrEngineLight, expires) == 20,
    "Sven renderer dynamic light ABI");

void vr_world_dynamic_lights(VrDynamicLights *out, const VrEngineLight *engine,
    unsigned count, double time, const float camera[3])
{
    *out = (VrDynamicLights){0};
    if (!engine || !isfinite(time)) return;
    float scores[VrDynamicLightCount] = {0};
    for (unsigned i = 0; i < count; ++i) {
        const VrEngineLight *light = &engine[i];
        if (!isfinite(light->expires) || light->expires < time ||
            !isfinite(light->minimum) || !isfinite(light->radius) || light->radius <= 0 ||
            light->minimum >= light->radius) continue;
        float distance = hypotf(hypotf(light->origin[0]-camera[0], light->origin[1]-camera[1]),
            light->origin[2]-camera[2]);
        if (!isfinite(distance)) continue;
        float peak = fmaxf(light->color[0], fmaxf(light->color[1], light->color[2]));
        float score = light->radius / (distance + 64) * peak;
        unsigned slot = 0;
        while (slot < out->count[0] && scores[slot] >= score) ++slot;
        if (slot == VrDynamicLightCount || !(score > 0)) continue;
        if (out->count[0] < VrDynamicLightCount) ++out->count[0];
        unsigned move = out->count[0]-slot-1;
        memmove(scores+slot+1, scores+slot, move * sizeof(*scores));
        memmove(out->origin_radius+slot+1, out->origin_radius+slot, move * sizeof(*out->origin_radius));
        memmove(out->color_minimum+slot+1, out->color_minimum+slot, move * sizeof(*out->color_minimum));
        scores[slot] = score;
        float intensity = light->dark ? -1/255.0f : 1/255.0f;
        memcpy(out->origin_radius[slot], light->origin, sizeof(light->origin));
        out->origin_radius[slot][3] = light->radius;
        for (unsigned channel = 0; channel < 3; ++channel)
            out->color_minimum[slot][channel] = intensity * light->color[channel];
        out->color_minimum[slot][3] = fmaxf(0, light->minimum);
    }
}
