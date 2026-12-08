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

bool vr_scope_proximity(VrScopeProximity *state, VrScopeProximityInput input, uint32_t now)
{
    /* Both stock Sven 5.26 weapons set a 550 ms secondary-attack cooldown. */
    enum { Crossbow = 6, SniperRifle = 23, ToggleIntervalMs = 600, AcknowledgeMs = 1500 };
    if (state->weapon != input.weapon)
        *state = (VrScopeProximity){.weapon = input.weapon};
    if (input.weapon != Crossbow && input.weapon != SniperRifle) return false;

    /* Lambda1VR enters at 28 cm. A slightly wider release distance avoids tracking jitter. */
    bool close_to_head = input.distance >= 0 && input.distance < (state->close_to_head ? .33f : .28f);
    bool entered = close_to_head && !state->close_to_head;
    state->close_to_head = close_to_head;
    if (input.manual) {
        state->stage = VrProximityIdle;
        return false;
    }
    if (!isfinite(input.fov) || input.fov < 0) return false;
    bool zoomed = input.fov > 0 && input.fov < vr_scope_default_fov(input.default_fov) - .5f;
    uint32_t elapsed = now-state->toggled_at;
    if (state->stage == VrProximityEntering) {
        if (zoomed) state->stage = VrProximityScoped;
        else if (elapsed >= AcknowledgeMs) state->stage = VrProximityIdle;
    } else if (state->stage == VrProximityExiting) {
        if (!zoomed || elapsed >= AcknowledgeMs) state->stage = VrProximityIdle;
    } else if (state->stage == VrProximityScoped && !zoomed) {
        state->stage = VrProximityIdle;
    }

    if (!input.can_toggle) return false;
    if (state->stage == VrProximityIdle && entered && !zoomed) {
        state->stage = VrProximityEntering;
    } else if (state->stage == VrProximityScoped && !close_to_head && elapsed >= ToggleIntervalMs) {
        state->stage = VrProximityExiting;
    } else return false;
    state->toggled_at = now;
    return true;
}
