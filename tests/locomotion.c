#include "locomotion.h"
#include <math.h>
#include <stddef.h>

static bool close_to(float actual, float expected)
{
    return fabsf(actual - expected) < .0001f;
}

static unsigned traces;
static float wall, side_wall, ceiling, floor_limit = -100;

static float trace_plane(float start, float end, float limit)
{
    if (start >= limit) return 0;
    return end > limit ? (limit - start)/(end - start) : 1;
}

static float trace_walls(float start[3], float end[3])
{
    ++traces;
    float oblique = trace_plane(start[0] + .5f*start[1], end[0] + .5f*end[1], wall);
    float side = trace_plane(start[1], end[1], side_wall);
    float cap = trace_plane(start[2], end[2], ceiling);
    float floor = trace_plane(-start[2], -end[2], -floor_limit);
    return fminf(fminf(oblique, side), fminf(cap, floor));
}

static bool clip_head_views(void)
{
    const float stock[] = {0, 0, 28};
    float eyes[2][3] = {{20, -1.2f, 28}, {20, 1.2f, 28}};
    wall = side_wall = ceiling = 100;
    if (vr_clip_stereo_view(stock, eyes, trace_walls) || traces != 11 ||
        !close_to(eyes[0][0], 20) || !close_to(eyes[1][0], 20))
        return false;

    /* The oblique wall stops the lean and keeps both eyes at the requested crouch height. */
    float oblique[2][3] = {{34, -1.2f, 20}, {34, 1.2f, 20}};
    wall = 26;
    if (!vr_clip_stereo_view(stock, oblique, trace_walls) ||
        !(oblique[0][0] > 10 && oblique[0][0] < 15) ||
        !close_to(oblique[0][0], oblique[1][0]) ||
        !close_to(oblique[1][1] - oblique[0][1], 2.4f) ||
        !close_to(oblique[0][2], 20) || !close_to(oblique[1][2], 20))
        return false;

    /* The original lean ray misses this wall. The radial clearance lets X keep moving. */
    float parallel[2][3] = {{20, 7.8f, 28}, {20, 10.2f, 28}};
    wall = 100;
    side_wall = 20;
    if (!vr_clip_stereo_view(stock, parallel, trace_walls) ||
        !close_to(parallel[0][0], 20) || !close_to(parallel[1][0], 20) ||
        !close_to((parallel[0][1] + parallel[1][1])*.5f, 8))
        return false;

    /* Both margins apply at the corner without splitting the stereo pair. */
    float corner[2][3] = {{30, 21.8f, 28}, {30, 24.2f, 28}};
    wall = 24;
    if (!vr_clip_stereo_view(stock, corner, trace_walls)) return false;
    float x = corner[0][0], y = (corner[0][1] + corner[1][1])*.5f;
    if (!(x > 0 && y > 0 && x + .5f*y < 12 && y <= 8.001f) ||
        !close_to(x, corner[1][0]) || !close_to(corner[1][1] - corner[0][1], 2.4f))
        return false;

    wall = 100;
    float tall[2][3] = {{4, -1.2f, 38.5f}, {4, 1.2f, 39.5f}};
    ceiling = 34;
    if (!vr_clip_stereo_view(stock, tall, trace_walls) ||
        !close_to(tall[0][0], 4) || !close_to(tall[1][0], 4) ||
        !close_to(tall[0][2], 32) || !close_to(tall[1][2], 33))
        return false;

    /* No new displacement if the safe gap is narrower than the wall margin. */
    wall = .4f;
    float tight[2][3] = {{20, -1.2f, 28}, {20, 1.2f, 28}};
    if (!vr_clip_stereo_view(stock, tight, trace_walls) ||
        !close_to(tight[0][0], 0) || !close_to(tight[1][0], 0) ||
        !close_to(tight[1][1] - tight[0][1], 2.4f))
        return false;

    unsigned before = traces;
    if (vr_clip_stereo_view(stock, tight, trace_walls) || traces != before) return false;
    tight[0][1] = NAN;
    return vr_clip_stereo_view(stock, tight, trace_walls) && traces == before &&
        close_to(tight[0][1], 0) && close_to(tight[1][2], 28);
}

static bool adjustable_view_height(void)
{
    wall = side_wall = 100;
    ceiling = 34;
    floor_limit = 16;
    const float origin[2][3] = {{10, -1.25f, 27.5f}, {10, 1.25f, 28.5f}};
    float eyes[2][3];
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned axis = 0; axis < 3; ++axis)
            eyes[side][axis] = origin[side][axis];

    if (!close_to(vr_adjust_stereo_height(eyes, .4f, trace_walls), .1125f) ||
        !close_to(eyes[0][2], 32) || !close_to(eyes[1][2], 33) ||
        eyes[0][0] != origin[0][0] || eyes[1][1] != origin[1][1])
        return false;
    if (!close_to(vr_adjust_stereo_height(eyes, -.5f, trace_walls), -.375f) ||
        !close_to(eyes[0][2], 17) || !close_to(eyes[1][2], 18))
        return false;
    unsigned before = traces;
    if (vr_adjust_stereo_height(eyes, 0, trace_walls) || vr_adjust_stereo_height(eyes, NAN, trace_walls) ||
        traces != before || !close_to(vr_adjust_stereo_height(eyes, 2, NULL), 1) ||
        !close_to(eyes[0][2], 57) || !close_to(eyes[1][2], 58) ||
        !close_to(vr_adjust_stereo_height(eyes, -.20f, NULL), -.20f))
        return false;
    floor_limit = -100;
    return close_to(eyes[0][2], 49) && close_to(eyes[1][2], 50);
}

static bool room_scale(void)
{
    const int64_t frame = INT64_C(1000000000), step = INT64_C(10000000);
    const float quarter = 1.57079632679f;
    VrRoomScale state = {0};
    float x = 0, z = 0;
    VrMoveAxes metres = vr_room_scale_step(&state, .4f, -.3f, frame, &x, &z);
    if (metres.forward || metres.side || !close_to(x, .4f) || !close_to(z, -.3f)) return false;

    metres = vr_room_scale_step(&state, .405f, -.31f, frame + step, &x, &z);
    if (!close_to(metres.forward, .01f) || !close_to(metres.side, .005f)) return false;
    VrMoveAxes velocity = vr_room_scale_velocity(metres, .01f, 1, 0, quarter);
    if (!close_to(velocity.forward, -20) || !close_to(velocity.side, 40)) return false;

    metres = vr_room_scale_step(&state, .6f, -.5f, frame + step, &x, &z);
    if (metres.forward || metres.side || !close_to(x, .405f) || !close_to(z, -.31f)) return false;
    metres = vr_room_scale_step(&state, 2, 1, frame + 2*step, &x, &z);
    if (metres.forward || metres.side || x != 2 || z != 1) return false;
    metres = vr_room_scale_step(&state, 2, 0.99f, frame + 3*step, &x, &z);
    if (!close_to(metres.forward, .01f) || metres.side) return false;
    metres = vr_room_scale_step(&state, 2, 0.9f, frame + 100*step, &x, &z);
    if (metres.forward || metres.side || !close_to(z, .9f)) return false;

    vr_room_scale_step(&state, NAN, 0, frame + 101*step, &x, &z);
    metres = vr_room_scale_step(&state, 2.1f, .9f, frame + 102*step, &x, &z);
    if (metres.forward || metres.side || !close_to(x, 2.1f)) return false;
    velocity = vr_room_scale_velocity((VrMoveAxes){.15f,.15f}, .01f, 2, 0, 0);
    return close_to(hypotf(velocity.forward, velocity.side), 240) &&
        !vr_room_scale_velocity((VrMoveAxes){.01f,0}, NAN, 1, 0, 0).forward;
}

static bool one_hand_movement(void)
{
    VrOneHandStick state = {0};
    VrMoveAxes first = vr_move_one_hand(&state, (VrMoveAxes){1, 0});
    if (!close_to(first.forward, .25f * powf(.0625f, 2.2f)) || first.side)
        return false;
    for (unsigned i = 0; i < 3; ++i)
        vr_move_one_hand(&state, (VrMoveAxes){1, 0});
    VrMoveAxes full = vr_move_one_hand(&state, (VrMoveAxes){1, 0});
    VrMoveAxes release = vr_move_one_hand(&state, (VrMoveAxes){0, 0});
    if (!close_to(full.forward, 1) || !close_to(release.forward, .75f * powf(.6875f, 2.2f)))
        return false;
    VrMoveAxes lost = vr_move_one_hand(&state, (VrMoveAxes){NAN, 0});
    VrMoveAxes recovered = vr_move_one_hand(&state, (VrMoveAxes){0, -1});
    if (lost.forward || lost.side || recovered.forward || !close_to(recovered.side, -first.forward))
        return false;
    VrMoveAxes diagonal;
    for (unsigned i = 0; i < 4; ++i)
        diagonal = vr_move_one_hand(&state, (VrMoveAxes){1, 1});
    return close_to(hypotf(diagonal.forward, diagonal.side), 1) &&
        close_to(diagonal.forward, diagonal.side);
}

static bool lean_limit(void)
{
    float x = 0, z = 0;
    vr_lean_limit(.2f, -.2f, .75f, &x, &z);
    if (x || z) return false;
    vr_lean_limit(.6f, -.8f, .75f, &x, &z);
    if (!close_to(x, .15f) || !close_to(z, -.2f)) return false;
    vr_lean_limit(NAN, 0, 0, &x, &z);
    if (!close_to(x, .15f) || !close_to(z, -.2f)) return false;
    vr_lean_limit(.6f, -.8f, 0, &x, &z);
    return close_to(x, .6f) && close_to(z, -.8f);
}

static bool preserve_stock_move(void)
{
    float up = -160;
    const float aim[3] = {-30, 90, 0};

    /* Test against the stock world basis at yaw zero. Old forward points
       up at 30 degrees, and old right is level. The new weapon points down. */
    const float looking_up[3] = {-30, 0, 0};
    const float looking_down[3] = {30, 0, 0};
    VrMoveAxes swim = vr_reorient_move((VrMoveAxes){120, -40}, looking_up, looking_down, &up);
    if (!close_to(swim.forward, 120) || !close_to(swim.side, -40) || !close_to(up, -40)) return false;
    /* Positive yaw turns old forward movement into positive strafe at 90 degrees. */
    up = 0;
    swim = vr_reorient_move((VrMoveAxes){120, 0}, looking_up, aim, &up);
    if (!close_to(swim.forward, 0) || !close_to(swim.side, 120 * .86602540378f) || !close_to(up, 60))
        return false;

    const float rolled[3] = {0, 0, 30}, level[3] = {0};
    up = 0;
    swim = vr_reorient_move((VrMoveAxes){0, 100}, rolled, level, &up);
    return close_to(swim.forward, 0) && close_to(swim.side, 100 * .86602540378f) && close_to(up, -50);
}

static bool swim_steering(void)
{
    const VrMoveAxes forward = {1, 0};
    const VrMoveAxes back = {-1, 0};
    const VrMoveAxes side = {0, 1};
    const float cosine = .86602540378f;
    const float quarter = 1.57079632679f;
    float up;
    VrMoveAxes move = vr_swim_move(forward, 0, 0, .5f, -30, 0, &up);
    if (!close_to(move.forward, 1) || !close_to(up, 0)) return false;
    move = vr_swim_move(back, 0, 0, .5f, 30, 0, &up);
    if (!close_to(move.forward, -1) || !close_to(up, -1)) return false;
    move = vr_swim_move(forward, 0, quarter, -.5f, 0, 0, &up);
    if (!close_to(move.forward, 0) || !close_to(move.side, cosine) || !close_to(up, -.5f))
        return false;
    move = vr_swim_move(side, 0, 0, .5f, 30, 30, &up);
    if (!close_to(move.side * cosine, 1) || !close_to(move.forward * cosine - .25f * move.side, 0) ||
        !close_to(up - .5f * move.forward - .5f * cosine * move.side, 0))
        return false;
    move = vr_swim_move(forward, 0, 0, 0, -30, 0, &up);
    if (!close_to(move.forward * cosine, 1) || !close_to(up + .5f * move.forward, 0))
        return false;
    move = vr_swim_move(forward, 0, 0, 2, 89, 0, &up);
    if (move.forward != 0 || move.side != 0 || up != 1) return false;
    move = vr_swim_move(forward, 0, 0, 0, 89, 0, &up);
    if (!close_to(move.forward, 4) || !close_to(up, 3.9993908f)) return false;
    move = vr_swim_move((VrMoveAxes){0}, 0, 0, 1, 30, 0, &up);
    if (move.forward != 0 || move.side != 0 || up != 0) return false;
    move = vr_swim_move(forward, 0, 0, NAN, 30, 0, &up);
    return move.forward == 1 && move.side == 0 && up == 0;
}

int main(void)
{
    if (!one_hand_movement()) return 21;
    if (!lean_limit()) return 22;
    if (!swim_steering()) return 23;
    if (!preserve_stock_move()) return 25;
    if (!room_scale()) return 19;
    const float quarter = 1.57079632679f;
    VrMoveAxes forward = vr_move_to_command((VrMoveAxes){1, 0}, 0, quarter);
    if (!close_to(forward.forward, 0) || !close_to(forward.side, 1))
        return 1;
    VrMoveAxes strafe = vr_move_to_command((VrMoveAxes){0, 1}, quarter, 0);
    if (!close_to(strafe.forward, 1) || !close_to(strafe.side, 0))
        return 2;

    VrMoveAxes centered = vr_move_stick(.14f, .14f);
    VrMoveAxes diagonal = vr_move_stick(1, 1);
    if (centered.forward || centered.side || !close_to(hypotf(diagonal.forward, diagonal.side), 1))
        return 3;

    VrMoveAxes fine = vr_move_fine_control(vr_move_stick(-.36f, .48f));
    VrMoveAxes fast = vr_move_fine_control(diagonal);
    if (!close_to(fine.forward, -.15f) || !close_to(fine.side, .20f) ||
        !close_to(fast.forward, diagonal.forward) || !close_to(fast.side, diagonal.side) ||
        vr_move_fine_control(centered).forward || vr_move_fine_control(centered).side)
        return 3;

    bool held = false;
    float turn = vr_turn_delta(.71f, .016f, 45, false, &held);
    if (!close_to(turn, -quarter/2) || !held || vr_turn_delta(-1, .016f, 45, false, &held))
        return 4;
    if (vr_turn_delta(.20f, .016f, 30, false, &held) || !held ||
        vr_turn_delta(.19f, .016f, 30, false, &held) ||
        !close_to(vr_turn_delta(-1, .016f, 30, false, &held), quarter/3))
        return 5;
    if (!close_to(vr_turn_delta(1, 1, 15, true, &held), -.104719755f) ||
        !close_to(vr_turn_delta(-.60f, .025f, 45, true, &held), .039269908f) ||
        vr_turn_delta(1, -1, 45, true, &held) ||
        vr_turn_delta(1, .016f, 0, true, &held) ||
        vr_turn_delta(.2f, .016f, 45, true, &held))
        return 6;

    held = false;
    if (vr_turn_delta(NAN, .016f, 45, false, &held) || !held ||
        vr_turn_delta(1, .016f, 45, false, &held) ||
        vr_turn_delta(0, .016f, 45, false, &held) || held ||
        !close_to(vr_turn_delta(1, .016f, 45, false, &held), -quarter/2))
        return 18;

    float x = .8f, z = -.3f, center_x = .4f, center_z = .5f, yaw = -.8f;
    float before[3], after[3];
    vr_tracking_offset(before, x-center_x, -.25f, z-center_z, yaw);
    vr_turn_pivot(x, z, turn, &center_x, &center_z);
    vr_tracking_offset(after, x-center_x, -.25f, z-center_z, yaw+turn);
    if (!close_to(before[0], after[0]) || !close_to(before[1], after[1]) ||
        !close_to(after[2], -10))
        return 7;

    if (vr_head_crouch(false, true, -.27f, .32f) || !vr_head_crouch(false, true, -.34f, .32f) ||
        !vr_head_crouch(true, true, -.27f, .32f) || vr_head_crouch(true, true, -.20f, .32f) ||
        vr_head_crouch(true, false, -.8f, .32f) || vr_head_crouch(true, true, NAN, .32f) ||
        !vr_head_crouch(false, true, -.22f, .20f) || !vr_head_crouch(true, true, -.12f, .20f) ||
        vr_head_crouch(true, true, -.10f, .20f) || vr_head_crouch(false, true, -.34f, .48f) ||
        vr_head_crouch(true, true, -.6f, NAN))
        return 8;
    if (vr_head_crouch_ratio(false, true, -.254f, .85f) ||
        !vr_head_crouch_ratio(false, true, -.256f, .85f) ||
        !vr_head_crouch_ratio(true, true, -.222f, .85f) ||
        vr_head_crouch_ratio(true, true, -.220f, .85f) ||
        vr_head_crouch_ratio(true, false, -.6f, .85f) ||
        vr_head_crouch_ratio(true, true, NAN, .85f) ||
        vr_head_crouch_ratio(true, true, -.6f, 0) ||
        vr_head_crouch_ratio(true, true, -.6f, .98f))
        return 25;

    if (!close_to(vr_crouch_view_compensation(-.35f, 28, 24), 4) ||
        !close_to(vr_crouch_view_compensation(-.35f, 28, 12), 14) ||
        !close_to(vr_crouch_view_compensation(-.50f, 28, 12), 16) ||
        vr_crouch_view_compensation(.1f, 28, 12) || vr_crouch_view_compensation(-.4f, 28, 28) ||
        vr_crouch_view_compensation(-.4f, NAN, 12))
        return 9;

    VrCrouchView crouch_lift = {.active = true};
    const uint32_t crouch_release = UINT32_MAX - 100;
    if (!close_to(vr_crouch_view_step(&crouch_lift, true, true, crouch_release - 200, -.4f, 28, 12), 16) ||
        !close_to(vr_crouch_view_step(&crouch_lift, false, true, crouch_release, -.2f, 28, 12), 8) ||
        !close_to(vr_crouch_view_step(&crouch_lift, false, true, crouch_release + 249, -.2f, 28, 12), 8) ||
        vr_crouch_view_step(&crouch_lift, false, true, crouch_release + 250, -.2f, 28, 12) ||
        crouch_lift.active ||
        vr_crouch_view_step(&crouch_lift, false, true, crouch_release + 251, -.22f, 28, 12))
        return 22;

    crouch_lift = (VrCrouchView){.active = true};
    if (!close_to(vr_crouch_view_step(&crouch_lift, false, true, 100, -.2f, 28, 12), 8) ||
        vr_crouch_view_step(&crouch_lift, false, true, 110, -.2f, 28, 28) || crouch_lift.active)
        return 23;

    crouch_lift = (VrCrouchView){.active = true};
    if (vr_crouch_view_step(&crouch_lift, true, false, 200, -.4f, 28, 12) || crouch_lift.active)
        return 24;

    VrQuickJump jump = {0};
    if (vr_quick_jump(&jump, true, true, 0) != VR_JUMP_NORMAL ||
        vr_quick_jump(&jump, true, true, 100) != VR_JUMP_NORMAL ||
        vr_quick_jump(&jump, true, false, 125) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 299) != VR_JUMP_DUCK ||
        vr_quick_jump(&jump, true, true, 450) != VR_JUMP_DUCK ||
        vr_quick_jump(&jump, true, false, 460) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 470) != VR_JUMP_NORMAL)
        return 10;

    if (vr_quick_jump(&jump, false, true, 480) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 485) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, false, 490) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 500) != VR_JUMP_NORMAL ||
        vr_quick_jump(&jump, true, false, 530) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 800) != VR_JUMP_NORMAL)
        return 11;

    jump = (VrQuickJump){0};
    if (vr_quick_jump(&jump, true, true, UINT32_MAX - 30) != VR_JUMP_NORMAL ||
        vr_quick_jump(&jump, true, false, UINT32_MAX) != VR_JUMP_NONE ||
        vr_quick_jump(&jump, true, true, 5) != VR_JUMP_DUCK)
        return 12;
    if (!clip_head_views()) return 13;
    if (!adjustable_view_height()) return 20;

    float at60 = 0, at90 = 0;
    for (unsigned i = 0; i < 10; ++i) at60 = vr_comfort_step(at60, .7f, true, 1.0f/60);
    for (unsigned i = 0; i < 15; ++i) at90 = vr_comfort_step(at90, .7f, true, 1.0f/90);
    if (!close_to(at60, .35f) || !close_to(at60, at90)) return 14;
    for (unsigned i = 0; i < 40; ++i) at90 = vr_comfort_step(at90, .7f, false, 1.0f/90);
    if (at90 || vr_comfort_step(.4f, 0, true, .01f) ||
        !close_to(vr_comfort_step(.4f, .7f, false, NAN), .4f) ||
        !close_to(vr_comfort_step(.4f, .7f, true, 20), .505f))
        return 15;
    const VrMoveAxes raw_stick = vr_move_stick(1, 1);
    const uint16_t cardinal = SVENVR_IN_FORWARD | SVENVR_IN_MOVERIGHT;
    if (vr_move_buttons(1u, raw_stick) != (1u | cardinal) ||
        vr_move_buttons(1u, (VrMoveAxes){-.7f, -.7f}) != (1u | SVENVR_IN_BACK | SVENVR_IN_MOVELEFT) ||
        vr_move_buttons(SVENVR_IN_BACK, raw_stick) != (SVENVR_IN_BACK | SVENVR_IN_MOVERIGHT) ||
        vr_move_buttons(0, (VrMoveAxes){.24f, -.24f}) != 0 ||
        vr_move_buttons(SVENVR_IN_DUCK, (VrMoveAxes){NAN, 0}) != SVENVR_IN_DUCK)
        return 16;

    if (!close_to(vr_swim_upmove(0, 2, true, SVENVR_IN_DUCK), -160) ||
        vr_swim_upmove(0, 1, true, SVENVR_IN_DUCK) != 0 ||
        vr_swim_upmove(0, 3, false, SVENVR_IN_DUCK) != 0 ||
        vr_swim_upmove(0, 3, true, SVENVR_IN_DUCK | SVENVR_IN_JUMP) != 0 ||
        vr_swim_upmove(180, 3, true, SVENVR_IN_DUCK) != 180)
        return 17;

    float cmd_forward = 120, cmd_side = 160, cmd_up = -150;
    vr_move_limit(&cmd_forward, &cmd_side, &cmd_up, 100);
    if (!close_to(cmd_forward, 48) || !close_to(cmd_side, 64) || !close_to(cmd_up, -60)) return 21;
    vr_move_limit(&cmd_forward, &cmd_side, &cmd_up, 120);
    vr_move_limit(&cmd_forward, &cmd_side, &cmd_up, 0);
    vr_move_limit(&cmd_forward, &cmd_side, &cmd_up, NAN);
    if (cmd_forward != 48 || cmd_side != 64 || cmd_up != -60) return 22;

    return 0;
}
