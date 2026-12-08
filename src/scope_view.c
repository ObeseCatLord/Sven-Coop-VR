#include "scope_view.h"
#include <math.h>

float vr_scope_default_fov(float default_fov)
{
    return default_fov >= 45 && default_fov <= 140 ? default_fov : 90;
}

double vr_scope_tangent(float hud_fov, float default_fov)
{
    default_fov = vr_scope_default_fov(default_fov);
    if (!(hud_fov >= 1 && hud_fov < default_fov - .5f)) return 0;
    const double half_degrees_to_radians = .008726646259971648;
    const double display_tangent = VR_SCOPE_WIDTH_M / (2.0 * VR_SCOPE_DISTANCE_M);
    const double relative_fov = tan(hud_fov * half_degrees_to_radians) /
        tan(default_fov * half_degrees_to_radians);
    return display_tangent * relative_fov;
}

bool vr_scope_origin(float origin[3], const float player[3], const float view_height[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        origin[i] = player[i] + view_height[i];
        if (!isfinite(origin[i])) return false;
    }
    return true;
}

void vr_scope_select(VrScopeAim *state, bool scoped, bool available, bool pressed, bool default_stable)
{
    if (!scoped || !state->scoped) state->stable = default_stable;
    else if (available && pressed && !state->switch_held) state->stable = !state->stable;
    state->scoped = scoped;
    state->switch_held = pressed;
    if (!scoped || !available || !state->stable) state->valid = false;
}

void vr_scope_filter(VrScopeAim *state, bool scoped, float angles[3], int64_t sample_time)
{
    if (!scoped || !state->stable || !isfinite(angles[0]) || !isfinite(angles[1])) {
        state->valid = false;
        return;
    }
    double elapsed = ((double)sample_time - (double)state->sample_time) * 1e-9;
    if (!state->valid || elapsed < 0 || elapsed > .25) {
        state->pitch = angles[0];
        state->yaw = angles[1];
        state->valid = true;
    } else if (sample_time != state->sample_time) {
        /* Lambda1VR moves 1/8 of the way to its target per sample. Use
           the equivalent at 72 Hz so other refresh rates feel the same. */
        float weight = (float)-expm1(log(.875) * 72 * elapsed);
        state->pitch += weight * (angles[0] - state->pitch);
        state->yaw += weight * remainderf(angles[1] - state->yaw, 360);
    }
    state->sample_time = sample_time;
    angles[0] = state->pitch;
    angles[1] = state->yaw;
}
