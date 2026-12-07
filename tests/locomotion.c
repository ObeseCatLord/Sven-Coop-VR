#include "locomotion.h"
#include <math.h>

static bool close_to(float actual, float expected)
{
    return fabsf(actual - expected) < .0001f;
}

static void tracking_to_world(float x, float z, float body, float *px, float *py)
{
    *px = -z*cosf(body) + x*sinf(body);
    *py = -z*sinf(body) - x*cosf(body);
}

int main(void)
{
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

    bool held = false;
    float turn = vr_turn_delta(1, .016f, false, &held);
    if (!close_to(turn, -quarter/3) || !held || vr_turn_delta(1, .016f, false, &held))
        return 4;
    if (vr_turn_delta(.1f, .016f, false, &held) || !close_to(vr_turn_delta(-1, .016f, false, &held), quarter/3))
        return 5;
    if (!close_to(vr_turn_delta(1, 1, true, &held), -.104719755f) ||
        vr_turn_delta(1, -1, true, &held))
        return 6;

    float x = .8f, z = -.3f, center_x = .4f, center_z = .5f, yaw = -.8f;
    float before_x, before_y, after_x, after_y;
    tracking_to_world(x-center_x, z-center_z, yaw, &before_x, &before_y);
    vr_turn_pivot(x, z, turn, &center_x, &center_z);
    tracking_to_world(x-center_x, z-center_z, yaw+turn, &after_x, &after_y);
    if (!close_to(before_x, after_x) || !close_to(before_y, after_y))
        return 7;

    if (vr_head_crouch(false, true, -.27f) || !vr_head_crouch(false, true, -.34f) ||
        !vr_head_crouch(true, true, -.27f) || vr_head_crouch(true, true, -.20f) ||
        vr_head_crouch(true, false, -.8f) || vr_head_crouch(true, true, NAN))
        return 8;

    if (!close_to(vr_crouch_view_compensation(-.35f, 28, 24), 4) ||
        !close_to(vr_crouch_view_compensation(-.35f, 28, 12), 14) ||
        !close_to(vr_crouch_view_compensation(-.50f, 28, 12), 16) ||
        vr_crouch_view_compensation(.1f, 28, 12) || vr_crouch_view_compensation(-.4f, 28, 28) ||
        vr_crouch_view_compensation(-.4f, NAN, 12))
        return 9;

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
    return 0;
}
