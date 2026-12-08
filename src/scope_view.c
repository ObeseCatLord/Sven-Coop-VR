#include "scope_view.h"
#include "view_axes.h"
#include <string.h>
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

bool vr_aim_impact(float point[3], const float shot_origin[3], const float shot_angles[3], VrViewTrace trace)
{
    const float range = 8192, radians = .0174532925199433f;
    float pitch = shot_angles[0]*radians, yaw = shot_angles[1]*radians;
    float direction[3] = {cosf(pitch)*cosf(yaw), cosf(pitch)*sinf(yaw), -sinf(pitch)};
    float start[3], end[3];
    memcpy(start, shot_origin, sizeof(start));
    for (unsigned i = 0; i < 3; ++i) {
        end[i] = shot_origin[i] + range*direction[i];
        if (!isfinite(end[i])) return false;
    }
    float fraction = trace(start, end);
    if (!(fraction > 1/range && fraction < 1)) return false;
    float distance = fraction*range - .5f;
    for (unsigned i = 0; i < 3; ++i)
        point[i] = shot_origin[i] + distance*direction[i];
    return true;
}

VrPanelHit vr_aim_project(const float point[3], const float origin[3], const float angles[3],
    const float fov[4], VrViewTrace trace)
{
    const float radians = .0174532925199433f;
    float right[3], up[3], forward[3];
    vr_world_view_axes(angles[0]*radians, angles[1]*radians, angles[2]*radians, right, up, forward);
    float x = 0, y = 0, depth = 0;
    for (unsigned i = 0; i < 3; ++i) {
        float delta = point[i] - origin[i];
        x += right[i]*delta;
        y += up[i]*delta;
        depth += forward[i]*delta;
    }
    if (!(depth > 2)) return (VrPanelHit){0};
    float u = (x/depth - fov[0]) / (fov[1] - fov[0]);
    float v = (fov[3] - y/depth) / (fov[3] - fov[2]);
    if (!(u > 0 && u < 1 && v > 0 && v < 1)) return (VrPanelHit){0};
    float start[3], end[3];
    memcpy(start, origin, sizeof(start));
    memcpy(end, point, sizeof(end));
    if (trace(start, end) != 1) return (VrPanelHit){0};
    return (VrPanelHit){.u = u, .v = v, .valid = true, .inside = true};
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
