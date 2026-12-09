#include "scope_view.h"
#include <math.h>

static bool follows_aim(void)
{
    const XrVector3f head = {1, 1.6f, 2};
    const float half_turn = 1.57079632679f;
    const float degrees[3] = {30, 135, 43};
    VrScopePlacement scope = vr_scope_follow(head, (XrVector3f){1, 1.6f, 1.6f}, degrees, half_turn);
    const XrQuaternionf q = scope.pose.orientation;
    /* Local +Z, the front of the quad, faces the player. */
    const float normal[3] = {2*(q.x*q.z+q.w*q.y), 2*(q.y*q.z-q.w*q.x),
        1-2*(q.x*q.x+q.y*q.y)};
    const XrVector3f center = scope.pose.position;
    if (fabsf(.4f*normal[0] - (head.x-center.x)) > .0001f ||
        fabsf(.4f*normal[1] - (head.y-center.y)) > .0001f ||
        fabsf(.4f*normal[2] - (head.z-center.z)) > .0001f ||
        fabsf(normal[0] - .6123724f) > .0001f || fabsf(normal[1] - .5f) > .0001f ||
        fabsf(scope.width / .4f - VR_SCOPE_WIDTH_M / VR_SCOPE_DISTANCE_M) > .0001f)
        return false;
    const float forward[3] = {0, 90, 0};
    scope = vr_scope_follow(head, (XrVector3f){1, 1.6f, 1.9f}, forward, half_turn);
    if (fabsf(scope.pose.position.z - (head.z - .28f)) > .0001f) return false;
    scope = vr_scope_follow(head, (XrVector3f){1, 1.6f, -2}, forward, half_turn);
    if (fabsf(scope.pose.position.z - (head.z - 1.f)) > .0001f) return false;
    return vr_scope_follow(head, head, degrees, half_turn).width == 0 &&
        vr_scope_follow(head, (XrVector3f){0, NAN, 0}, degrees, half_turn).width == 0 &&
        vr_scope_follow(head, (XrVector3f){1, 1.6f, 1.6f}, degrees, NAN).width == 0;
}

static bool mounts_scope(void)
{
    const XrVector3f head = {1, 1.6f, 2};
    const float viewer[3] = {10, 20, 30}, gun[3] = {18, 36, 26}, angles[3] = {0, 90, 0};
    const float mount[4] = {4, 2, 3, 4}, turn = 1.57079632679f;
    VrScopePlacement lens = vr_scope_mount(head, viewer, gun, angles, turn, mount, false);
    VrScopePlacement mirror = vr_scope_mount(head, viewer, gun, angles, turn, mount, true);
    if (fabsf(lens.width - .1f) > .0001f || fabsf(lens.pose.position.x - 1.25f) > .0001f ||
        fabsf(mirror.pose.position.x - 1.15f) > .0001f || fabsf(lens.pose.position.y - 1.575f) > .0001f ||
        fabsf(lens.pose.position.z - 1.5f) > .0001f || fabsf(lens.pose.orientation.w - 1) > .0001f)
        return false;
    double distance = sqrt(.25*.25 + .025*.025 + .5*.5);
    double expected = .2 * .1 * VR_SCOPE_DISTANCE_M / (distance * VR_SCOPE_WIDTH_M);
    return fabs(vr_scope_mount_tangent(lens, head, .2) - expected) < .0001 &&
        vr_scope_mount(head, viewer, viewer, angles, turn, (float[4]){0, 0, 0, 5}, false).width == 0 &&
        vr_scope_mount(head, viewer, gun, angles, NAN, mount, false).width == 0;
}

static bool stabilizes_scope(void)
{
    const int64_t start = INT64_C(1000000000), frame = INT64_C(13888889);
    VrScopeAim state = {0};
    vr_scope_select(&state, true, true, true, false, true);
    float aim[3] = {10, 179, 30};
    vr_scope_filter(&state, true, aim, start);
    if (aim[0] != 10 || aim[1] != 179) return false;

    aim[0] = 18;
    aim[1] = -173;
    vr_scope_filter(&state, true, aim, start + frame);
    if (fabsf(aim[0] - 11) > .001f || fabsf(aim[1] - 180) > .001f || aim[2] != 30) return false;
    aim[0] = 40;
    aim[1] = 90;
    /* The rendered scope and usercmd read the same filtered sample. */
    vr_scope_filter(&state, true, aim, start + frame);
    if (fabsf(aim[0] - 11) > .001f || fabsf(aim[1] - 180) > .001f) return false;

    vr_scope_select(&state, true, true, false, false, true);
    aim[0] = 19;
    vr_scope_filter(&state, true, aim, start + 2*frame);
    if (!state.stable || !state.valid || fabsf(aim[0] - 12) > .001f) return false;
    vr_scope_select(&state, true, true, true, true, true);
    if (!state.stable || !state.valid) return false;

    /* Losing the aiming controller too makes the next sample start fresh. */
    vr_scope_select(&state, true, false, true, false, true);
    vr_scope_select(&state, true, true, true, true, true);
    if (!state.stable || state.valid) return false;
    vr_scope_select(&state, true, true, true, false, true);
    vr_scope_select(&state, true, true, true, true, true);
    vr_scope_select(&state, true, true, true, true, true);
    aim[1] = -80;
    vr_scope_filter(&state, true, aim, start + frame);
    if (state.stable || aim[1] != -80) return false;

    vr_scope_select(&state, false, true, true, false, true);
    vr_scope_select(&state, true, true, true, false, true);
    vr_scope_filter(&state, true, aim, start + 2*frame);
    if (!state.stable || aim[1] != -80) return false;

    aim[1] = 0;
    vr_scope_filter(&state, true, aim, start + 3*frame);
    if (fabsf(aim[1] + 70) > .001f) return false;
    aim[1] = 40;
    vr_scope_filter(&state, true, aim, start + 100*frame);
    return aim[1] == 40;
}

static bool proximity_scope(void)
{
    VrScopeProximity state = {0};
    VrScopeProximityInput input = {.weapon = 6, .distance = .45f, .fov = 90, .default_fov = 90,
        .braced = true, .can_toggle = true};
    if (vr_scope_proximity(&state, input, 10)) return false;
    input.distance = .27f;
    if (!vr_scope_proximity(&state, input, 20) || state.stage != VrProximityEntering) return false;
    input.distance = .30f;
    if (vr_scope_proximity(&state, input, 50) || !state.close_to_head) return false;
    input.fov = 20;
    if (vr_scope_proximity(&state, input, 60) || state.stage != VrProximityScoped) return false;
    input.distance = NAN;
    input.braced = false;
    if (vr_scope_proximity(&state, input, 100) || !state.close_to_head ||
        vr_scope_proximity(&state, input, 620) || state.stage != VrProximityScoped) return false;
    input.distance = .30f;
    if (vr_scope_proximity(&state, input, 621) || !state.close_to_head) return false;
    input.distance = .35f;
    input.can_toggle = false;
    if (vr_scope_proximity(&state, input, 622)) return false;
    input.can_toggle = true;
    if (!vr_scope_proximity(&state, input, 623) || state.stage != VrProximityExiting ||
        vr_scope_proximity(&state, input, 624)) return false;
    input.fov = 0;
    if (vr_scope_proximity(&state, input, 680) || state.stage != VrProximityIdle) return false;

    input.weapon = 23;
    input.braced = true;
    input.distance = .26f;
    input.fov = 20;
    if (vr_scope_proximity(&state, input, 1200)) return false;
    input.distance = .40f;
    if (vr_scope_proximity(&state, input, 1201)) return false;
    input.distance = .25f;
    input.fov = 90;
    input.manual = true;
    if (vr_scope_proximity(&state, input, 1202)) return false;
    input.manual = false;
    if (vr_scope_proximity(&state, input, 1203)) return false;
    input.distance = .40f;
    if (vr_scope_proximity(&state, input, 1204)) return false;
    input.distance = .25f;
    if (!vr_scope_proximity(&state, input, 1205) || vr_scope_proximity(&state, input, 3000) ||
        state.stage != VrProximityIdle) return false;
    input.weapon = 8;
    input.fov = 20;
    return !vr_scope_proximity(&state, input, 3001) && state.stage == VrProximityIdle;
}

static bool proximity_scope_release(void)
{
    VrScopeProximity state = {0};
    VrScopeProximityInput input = {.weapon = 23, .distance = .25f, .fov = 90, .default_fov = 90,
        .released = true, .can_toggle = true};
    if (vr_scope_proximity(&state, input, 100)) return false;
    input.braced = true;
    input.released = false;
    if (!vr_scope_proximity(&state, input, 200)) return false;
    input.fov = 20;
    if (vr_scope_proximity(&state, input, 220) || state.stage != VrProximityScoped) return false;
    input.braced = false;
    input.released = true;
    if (vr_scope_proximity(&state, input, 799) ||
        !vr_scope_proximity(&state, input, 800) || state.stage != VrProximityExiting) return false;
    input.fov = 90;
    if (vr_scope_proximity(&state, input, 820) || state.stage != VrProximityIdle) return false;
    input.braced = true;
    input.released = false;
    return vr_scope_proximity(&state, input, 900);
}

static bool proximity_release_without_pose(void)
{
    VrScopeProximity state = {0};
    VrScopeProximityInput input = {.weapon = 23, .distance = .26f, .fov = 90, .default_fov = 90,
        .braced = true, .can_toggle = true};
    if (!vr_scope_proximity(&state, input, 100)) return false;
    input.fov = 20;
    if (vr_scope_proximity(&state, input, 150) || state.stage != VrProximityScoped) return false;

    input.braced = false;
    input.distance = NAN;
    if (vr_scope_proximity(&state, input, 710) || !state.close_to_head) return false;
    input.released = true;
    input.can_toggle = false;
    if (vr_scope_proximity(&state, input, 711) || state.stage != VrProximityScoped) return false;
    input.can_toggle = true;
    if (!vr_scope_proximity(&state, input, 712) || state.stage != VrProximityExiting ||
        state.close_to_head || vr_scope_proximity(&state, input, 713)) return false;

    input.fov = 90;
    if (vr_scope_proximity(&state, input, 750) || state.stage != VrProximityIdle) return false;
    input.released = false;
    input.braced = true;
    input.distance = .30f;
    if (vr_scope_proximity(&state, input, 850)) return false;
    input.distance = .26f;
    return vr_scope_proximity(&state, input, 860);
}

static bool proximity_scope_deferred(void)
{
    VrScopeProximity state = {0};
    VrScopeProximityInput input = {.weapon = 23, .distance = .27f, .fov = 90, .default_fov = 90,
        .braced = true, .can_toggle = false};
    if (vr_scope_proximity(&state, input, 100)) return false;
    input.distance = .30f;
    input.can_toggle = true;
    if (!vr_scope_proximity(&state, input, 200) ||
        vr_scope_proximity(&state, input, 201) || state.stage != VrProximityEntering) return false;

    /* A manual toggle, release, or tracking break cancels a deferred approach. */
    for (unsigned interruption = 0; interruption < 3; ++interruption) {
        state = (VrScopeProximity){0};
        input.distance = .27f;
        input.can_toggle = false;
        if (vr_scope_proximity(&state, input, 300)) return false;
        input.manual = interruption == 0;
        input.released = interruption == 1;
        if (interruption == 2) input.distance = NAN;
        if (vr_scope_proximity(&state, input, 310)) return false;
        input.manual = input.released = false;
        input.can_toggle = true;
        input.distance = .30f;
        if (vr_scope_proximity(&state, input, 320)) return false;
    }
    return true;
}

static float aim_trace(float start[3], float end[3])
{
    if (start[1] < 0) return .5f; /* An obstruction blocks only this eye. */
    if (end[0] > 100) return (100 - start[0]) / (end[0] - start[0]);
    return 1;
}

static bool aim_dot(void)
{
    const float shot[3] = {0}, bounds[4] = {-.75f, 1.25f, -.5f, 1.5f};
    const float visible[3] = {0, 1, 0}, blocked[3] = {0, -1, 0};
    float point[3];
    if (!vr_aim_impact(point, shot, shot, aim_trace) || point[0] != 99.5f ||
        fabsf(point[1]) > .001f || fabsf(point[2]) > .001f)
        return false;
    VrPanelHit hit = vr_aim_project(point, visible, shot, bounds, aim_trace);
    return hit.inside && fabsf(hit.u - .380025f) < .0001f && fabsf(hit.v - .75f) < .0001f &&
        !vr_aim_project(point, blocked, shot, bounds, aim_trace).inside &&
        !vr_aim_project(point, visible, (float[3]){0,180,0}, bounds, aim_trace).inside &&
        !vr_aim_impact(point, shot, (float[3]){0,180,0}, aim_trace) &&
        !vr_aim_impact(point, shot, (float[3]){NAN,0,0}, aim_trace);
}

static float close_wall(float start[3], float end[3])
{
    (void)start;
    (void)end;
    return .001f;
}

static bool aim_beam(void)
{
    const float shot[3] = {0}, eye[3] = {0, 1, 0};
    VrAimBeam hit = vr_aim_beam(shot, shot, aim_trace);
    VrAimBeam miss = vr_aim_beam(shot, (float[3]){0,180,0}, aim_trace);
    VrAimBeam short_hit = vr_aim_beam(shot, shot, close_wall);
    float along[3], side[3];
    return hit.valid && hit.start[0] == 10 && hit.end[0] == 99.5f &&
        miss.valid && miss.end[0] == -2048 && !short_hit.valid &&
        vr_aim_beam_axes(&hit, eye, along, side) && along[0] == 89.5f &&
        fabsf(side[2] - .25f) < .001f &&
        !vr_aim_beam_axes(&hit, shot, along, side);
}

static bool adjusts_scope_zoom(void)
{
    VrScopeStick state = {0};
    VrMoveAxes up = {1,0}, down = {-1,0}, center = {0,0}, unavailable = {NAN,NAN};
    double stock = vr_scope_tangent(20, 90);
    if (!vr_scope_stick(&state, 6, false, true, up) ||
        vr_scope_stick(&state, 6, true, true, up) ||
        vr_scope_lens_tangent(&state, 6, stock) != stock) return false;
    vr_scope_stick(&state, 6, true, true, center);
    vr_scope_stick(&state, 6, true, true, up);
    vr_scope_stick(&state, 6, true, true, up);
    if (fabs(vr_scope_lens_tangent(&state, 6, stock) - stock/1.25) > 1e-9) return false;
    vr_scope_stick(&state, 6, true, false, unavailable);
    vr_scope_stick(&state, 6, true, true, down);
    if (fabs(vr_scope_lens_tangent(&state, 6, stock) - stock/1.25) > 1e-9 ||
        fabs(vr_scope_lens_tangent(&state, 23, stock) - stock) > 1e-9) return false;
    for (unsigned i = 0; i < 4; ++i) {
        vr_scope_stick(&state, 6, true, true, center);
        vr_scope_stick(&state, 6, true, true, up);
    }
    if (fabs(vr_scope_lens_tangent(&state, 6, stock) - stock/2) > 1e-9) return false;
    vr_scope_stick(&state, 23, true, true, down);
    if (fabs(vr_scope_lens_tangent(&state, 23, stock) - stock) > 1e-9) return false;
    for (unsigned i = 0; i < 2; ++i) {
        vr_scope_stick(&state, 23, true, true, center);
        vr_scope_stick(&state, 23, true, true, down);
    }
    return fabs(vr_scope_lens_tangent(&state, 23, stock) - stock/.8) <= 1e-9 &&
        !vr_scope_stick(&state, 23, false, false, unavailable) &&
        !vr_scope_stick(&state, 23, false, true, down) &&
        fabs(vr_scope_lens_tangent(&state, 23, stock) - stock) <= 1e-9 &&
        vr_scope_stick(&state, 23, false, true, center) &&
        vr_scope_stick(&state, 23, false, true, down);
}

static bool keeps_zoom_with_its_weapon(void)
{
    VrScopeZoom zoom = {0};
    vr_scope_observe_zoom(&zoom, 6, 40, 70);
    if (fabs(vr_scope_weapon_tangent(&zoom, 6, 70) - vr_scope_tangent(40, 70)) > 1e-8 ||
        vr_scope_weapon_tangent(&zoom, 23, 70)) return false;
    vr_scope_observe_zoom(&zoom, 23, 40, 70);
    vr_scope_observe_zoom(&zoom, 23, 40, 70);
    if (!zoom.stale || vr_scope_weapon_tangent(&zoom, 23, 70) || vr_scope_weapon_tangent(&zoom, 6, 70))
        return false;
    vr_scope_observe_zoom(&zoom, 23, 52, 70);
    vr_scope_observe_zoom(&zoom, 23, 61, 70);
    if (!zoom.stale || vr_scope_weapon_tangent(&zoom, 23, 70)) return false;
    vr_scope_observe_zoom(&zoom, 23, 70, 70);
    if (zoom.stale) return false;
    vr_scope_observe_zoom(&zoom, 23, 40, 70);
    if (vr_scope_weapon_tangent(&zoom, 23, 70) <= 0) return false;
    vr_scope_observe_zoom(&zoom, 23, 20, 70);
    if (fabs(vr_scope_weapon_tangent(&zoom, 23, 70) - vr_scope_tangent(20, 70)) > 1e-8) return false;
    vr_scope_observe_zoom(&zoom, 0, 35, 70);
    vr_scope_observe_zoom(&zoom, 23, 35, 70);
    if (vr_scope_weapon_tangent(&zoom, 23, 70)) return false;
    vr_scope_observe_zoom(&zoom, 42, 25, 70);
    if (fabs(vr_scope_weapon_tangent(&zoom, 42, 70) - vr_scope_tangent(25, 70)) > 1e-8 ||
        vr_scope_weapon_tangent(&zoom, 42, 70) <= 0) return false;
    /* The reset can already be underway when CurWeapon changes. */
    vr_scope_observe_zoom(&zoom, 6, 40, 70);
    if (!zoom.stale || vr_scope_weapon_tangent(&zoom, 6, 70)) return false;
    vr_scope_observe_zoom(&zoom, 6, 32, 70);
    return !zoom.stale && vr_scope_weapon_tangent(&zoom, 6, 70) > 0;
}

int main(void)
{
    double inset = VR_SCOPE_WIDTH_M / (2.0 * VR_SCOPE_DISTANCE_M);
    double twenty = vr_scope_tangent(20, 90), forty = vr_scope_tangent(40, 90);
    if (fabs(inset / twenty - 5.6712818) > .000001 ||
        fabs(inset / forty - 2.7474774) > .000001 ||
        fabs(vr_scope_tangent(20, NAN) - twenty) > .000001 ||
        vr_scope_tangent(40, 70) <= forty ||
        vr_scope_tangent(89, 90) >= inset)
        return 1;
    if (vr_scope_tangent(90, 90) || vr_scope_tangent(89.75f, 90) ||
        vr_scope_tangent(110, 90) || vr_scope_tangent(0, 90) ||
        vr_scope_tangent(NAN, 90) || vr_scope_tangent(INFINITY, 90))
        return 2;
    const float player[3] = {123, -321, 15};
    const float standing[3] = {0, 0, 28}, crouched[3] = {0, 0, 12};
    const float bad_height[3] = {0, 0, NAN};
    float origin[3];
    if (!vr_scope_origin(origin, player, standing) ||
        origin[0] != 123 || origin[1] != -321 || origin[2] != 43)
        return 3;
    if (!vr_scope_origin(origin, player, crouched) || origin[2] != 27 ||
        vr_scope_origin(origin, player, bad_height))
        return 4;
    if (!stabilizes_scope()) return 5;
    if (!mounts_scope()) return 12;
    if (!proximity_scope() || !proximity_scope_release()) return 6;
    if (!proximity_scope_deferred()) return 11;
    if (!proximity_release_without_pose()) return 12;
    if (!aim_dot()) return 7;
    if (!aim_beam()) return 8;
    if (!follows_aim()) return 9;
    if (!adjusts_scope_zoom()) return 10;
    if (!keeps_zoom_with_its_weapon()) return 12;
    return 0;
}
