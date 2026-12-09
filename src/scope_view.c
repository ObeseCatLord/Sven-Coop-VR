#include "scope_view.h"
#include "view_axes.h"
#include <string.h>
#include <math.h>

static XrQuaternionf lens_rotation(float pitch, float yaw)
{
    const float cp = cosf(pitch*.5f), sp = sinf(pitch*.5f);
    const float cy = cosf(yaw*.5f), sy = sinf(yaw*.5f);
    return (XrQuaternionf){-sp*cy, cp*sy, sp*sy, cp*cy};
}

VrScopePlacement vr_scope_follow(XrVector3f head, XrVector3f grip, const float shot_angles[3],
    float body_yaw)
{
    const float radians = .0174532925199433f;
    float pitch = shot_angles[0]*radians;
    float yaw = shot_angles[1]*radians - body_yaw;
    float distance = hypotf(hypotf(grip.x-head.x, grip.y-head.y), grip.z-head.z);
    if (!isfinite(pitch) || !isfinite(yaw) || !isfinite(distance) || distance < .02f)
        return (VrScopePlacement){0};

    /* Reuse Lambda1VR's aim-line placement. Keep angular size fixed as the grip moves. */
    distance = fmaxf(.28f, fminf(distance, 1.f));
    float horizontal = distance*cosf(pitch);
    return (VrScopePlacement){
        .pose = {
            .position = {head.x - horizontal*sinf(yaw), head.y - distance*sinf(pitch),
                head.z - horizontal*cosf(yaw)},
            .orientation = lens_rotation(pitch, yaw),
        },
        .width = distance*VR_SCOPE_WIDTH_M/VR_SCOPE_DISTANCE_M,
    };
}

VrScopePlacement vr_scope_mount(XrVector3f head, const float viewer[3], const float gun_origin[3],
    const float gun_angles[3], float body_yaw, const float mount[4], bool left_handed)
{
    const float radians = .0174532925199433f;
    const float shot[3] = {-gun_angles[0], gun_angles[1], gun_angles[2]};
    float right[3], up[3], forward[3], center[3];
    vr_world_view_axes(shot[0]*radians, shot[1]*radians, shot[2]*radians, right, up, forward);
    float side = left_handed ? -mount[1] : mount[1];
    for (unsigned i = 0; i < 3; ++i)
        center[i] = gun_origin[i] + mount[0]*forward[i] + side*right[i] + mount[2]*up[i];
    return vr_scope_mount_world(head, viewer, center, shot, body_yaw, mount[3]);
}

VrScopePlacement vr_scope_mount_world(XrVector3f head, const float viewer[3], const float center[3],
    const float shot_angles[3], float body_yaw, float diameter)
{
    const float radians = .0174532925199433f, metres_per_unit = .025f;
    if (!(diameter >= .4f && diameter <= 20) || !isfinite(shot_angles[0]) || !isfinite(shot_angles[1]))
        return (VrScopePlacement){0};
    float delta[3];
    for (unsigned i = 0; i < 3; ++i) delta[i] = (center[i] - viewer[i])*metres_per_unit;
    /* Inverse of the tracking-to-world transform, relative to the rendered eye center. */
    float cosine = cosf(body_yaw), sine = sinf(body_yaw);
    XrVector3f offset = {delta[0]*sine - delta[1]*cosine, delta[2],
        -delta[0]*cosine - delta[1]*sine};
    float distance = hypotf(hypotf(offset.x, offset.y), offset.z);
    float width = diameter*metres_per_unit;
    if (!(distance > .02f && width < 2*distance) || !isfinite(distance))
        return (VrScopePlacement){0};
    return (VrScopePlacement){
        .pose = {
            .position = {head.x + offset.x, head.y + offset.y, head.z + offset.z},
            .orientation = lens_rotation(shot_angles[0]*radians, shot_angles[1]*radians - body_yaw),
        },
        .width = width,
    };
}

double vr_scope_mount_tangent(VrScopePlacement placement, XrVector3f head, double tangent)
{
    if (!(placement.width > 0)) return tangent;
    XrVector3f lens = placement.pose.position;
    double distance = hypot(hypot(lens.x-head.x, lens.y-head.y), lens.z-head.z);
    return tangent * (placement.width * VR_SCOPE_DISTANCE_M) / (distance * VR_SCOPE_WIDTH_M);
}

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

void vr_scope_observe_zoom(VrScopeZoom *zoom, int weapon, float fov, float default_fov)
{
    bool changed_weapon = zoom->weapon > 0 && zoom->weapon != weapon;
    bool widening = fov >= zoom->fov - .5f;
    if (vr_scope_tangent(fov, default_fov) <= 0) {
        zoom->weapon = 0;
        zoom->stale = false;
    } else if ((changed_weapon || zoom->stale) && (weapon <= 0 || widening)) {
        /* CurWeapon can arrive before the end of a gradual FOV reset. */
        zoom->weapon = 0;
        zoom->stale = true;
    } else if (fov != zoom->fov) {
        /* A new reduction can also start a scope before FOV returns to default. */
        zoom->weapon = weapon;
        zoom->stale = false;
    } else if (zoom->weapon != weapon) {
        zoom->weapon = 0;
    }
    zoom->fov = fov;
}

double vr_scope_weapon_tangent(const VrScopeZoom *zoom, int weapon, float default_fov)
{
    return weapon > 0 && zoom->weapon == weapon ? vr_scope_tangent(zoom->fov, default_fov) : 0;
}

enum { ScopeWidest = -1, ScopeTightest = 3 };

bool vr_scope_stick(VrScopeStick *state, int weapon, bool scoped, bool adjust, VrMoveAxes axes)
{
    if (!scoped || state->weapon != weapon) {
        state->weapon = weapon;
        state->step = 0;
        state->zoom_ready = false;
    }
    bool centered = fabsf(axes.forward) <= .2f && fabsf(axes.side) <= .2f;
    if (!scoped) {
        if (centered) state->walk_blocked = false;
        return !state->walk_blocked;
    }
    state->walk_blocked = true;
    if (!adjust || !isfinite(axes.forward) || !isfinite(axes.side)) {
        state->zoom_ready = false;
    } else if (centered) {
        state->zoom_ready = true;
    } else if (state->zoom_ready && fabsf(axes.forward) > .6f && fabsf(axes.side) <= .4f) {
        if (axes.forward > 0 && state->step < ScopeTightest) ++state->step;
        if (axes.forward < 0 && state->step > ScopeWidest) --state->step;
        state->zoom_ready = false;
    }
    return false;
}

double vr_scope_lens_tangent(const VrScopeStick *state, int weapon, double stock_tangent)
{
    static const double magnifications[] = {.8, 1, 1.25, 1.6, 2};
    return weapon == state->weapon ? stock_tangent / magnifications[state->step - ScopeWidest] : stock_tangent;
}

bool vr_scope_origin(float origin[3], const float player[3], const float view_height[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        origin[i] = player[i] + view_height[i];
        if (!isfinite(origin[i])) return false;
    }
    return true;
}

static VrAimBeam trace_aim(const float origin[3], const float angles[3],
    float range, float near, bool require_hit, VrViewTrace trace)
{
    const float radians = .0174532925199433f;
    float pitch = angles[0]*radians, yaw = angles[1]*radians;
    float direction[3] = {cosf(pitch)*cosf(yaw), cosf(pitch)*sinf(yaw), -sinf(pitch)};
    float start[3], end[3];
    memcpy(start, origin, sizeof(start));
    for (unsigned i = 0; i < 3; ++i) {
        end[i] = origin[i] + range*direction[i];
        if (!isfinite(end[i])) return (VrAimBeam){0};
    }
    float fraction = trace(start, end);
    if (!(fraction > 0 && fraction <= 1) || (require_hit && fraction == 1))
        return (VrAimBeam){0};
    float distance = fraction == 1 ? range : fraction*range - .5f;
    if (distance <= near) return (VrAimBeam){0};
    VrAimBeam ray = {.valid = true};
    for (unsigned i = 0; i < 3; ++i) {
        ray.start[i] = origin[i] + near*direction[i];
        ray.end[i] = origin[i] + distance*direction[i];
    }
    return ray;
}

VrAimBeam vr_aim_beam(const float shot_origin[3], const float shot_angles[3], VrViewTrace trace)
{
    /* Keep the bright near end out of the player's eyes. Trace from the true origin. */
    return trace_aim(shot_origin, shot_angles, 2048, 10, false, trace);
}

bool vr_aim_impact(float point[3], const float shot_origin[3], const float shot_angles[3], VrViewTrace trace)
{
    VrAimBeam ray = trace_aim(shot_origin, shot_angles, 8192, 0, true, trace);
    if (ray.valid) memcpy(point, ray.end, sizeof(ray.end));
    return ray.valid;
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

void vr_scope_select(VrScopeAim *state, bool scoped, bool aiming, bool switch_available,
    bool pressed, bool default_stable)
{
    if (!scoped || !state->scoped) state->stable = default_stable;
    else if (aiming && switch_available && pressed && state->switch_armed) state->stable = !state->stable;
    state->scoped = scoped;
    state->switch_armed = aiming && switch_available && !pressed;
    if (!scoped || !aiming || !state->stable) state->valid = false;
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
    bool tracked = isfinite(input.distance) && input.distance >= 0;
    bool close_to_head = tracked && input.distance < (state->close_to_head ? .33f : .28f);
    bool approaching = input.braced && !input.released && close_to_head;
    bool entered = approaching && !state->close_to_head;
    if (input.released) state->close_to_head = false;
    else if (tracked) state->close_to_head = close_to_head && (input.braced || state->close_to_head);
    if (input.manual) {
        state->stage = VrProximityIdle;
        return false;
    }
    if (state->stage == VrProximityApproach && !approaching) state->stage = VrProximityIdle;
    if (state->stage == VrProximityIdle && entered) state->stage = VrProximityApproach;
    if (!isfinite(input.fov) || input.fov < 0) return false;
    bool zoomed = input.fov > 0 && input.fov < vr_scope_default_fov(input.default_fov) - .5f;
    uint32_t elapsed = now-state->toggled_at;
    if (state->stage == VrProximityEntering) {
        if (zoomed) state->stage = VrProximityScoped;
        else if (elapsed >= AcknowledgeMs) state->stage = VrProximityIdle;
    } else if (state->stage == VrProximityExiting) {
        if (!zoomed || elapsed >= AcknowledgeMs) state->stage = VrProximityIdle;
    } else if ((state->stage == VrProximityScoped && !zoomed) ||
               (state->stage == VrProximityApproach && zoomed)) {
        state->stage = VrProximityIdle;
    }

    if (!input.can_toggle) return false;
    /* A real grip release is usable even when OpenXR has no controller pose. */
    bool left_scope = input.released || (tracked && !close_to_head);
    if (state->stage == VrProximityApproach) {
        state->stage = VrProximityEntering;
    } else if (state->stage == VrProximityScoped && left_scope &&
        elapsed >= ToggleIntervalMs) {
        state->stage = VrProximityExiting;
    } else return false;
    state->toggled_at = now;
    return true;
}
