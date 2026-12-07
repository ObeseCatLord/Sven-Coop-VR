#include "locomotion.h"
#include <math.h>

VrMoveAxes vr_move_to_command(VrMoveAxes axes, float reference_yaw, float command_yaw)
{
    float delta = command_yaw - reference_yaw;
    if (!isfinite(delta)) return (VrMoveAxes){0};
    float cosine = cosf(delta), sine = sinf(delta);
    return (VrMoveAxes){axes.forward*cosine - axes.side*sine,
                       axes.forward*sine + axes.side*cosine};
}

VrMoveAxes vr_move_stick(float forward, float side)
{
    float distance = hypotf(forward, side);
    const float deadzone = .20f;
    if (!isfinite(distance) || distance <= deadzone) return (VrMoveAxes){0};
    float magnitude = (fminf(distance, 1) - deadzone) / (1 - deadzone);
    return (VrMoveAxes){forward*magnitude/distance, side*magnitude/distance};
}

float vr_turn_delta(float axis, float dt, bool smooth, bool *snap_held)
{
    if (!isfinite(axis)) return 0;
    if (!smooth) {
        if (fabsf(axis) < .25f) *snap_held = false;
        if (fabsf(axis) <= .75f || *snap_held) return 0;
        *snap_held = true;
        return copysignf(.5235987756f, -axis);
    }
    float input = vr_move_stick(axis, 0).forward;
    if (!isfinite(dt) || dt <= 0) return 0;
    return -input * 2.094395102f * fminf(dt, .05f);
}

void vr_turn_pivot(float x, float z, float radians, float *center_x, float *center_z)
{
    float dx = x - *center_x, dz = z - *center_z;
    float cosine = cosf(radians), sine = sinf(radians);
    *center_x = x - (cosine*dx - sine*dz);
    *center_z = z - (sine*dx + cosine*dz);
}

void vr_tracking_offset(float out[3], float x, float y, float z, float body_yaw)
{
    float cosine = cosf(body_yaw), sine = sinf(body_yaw);
    out[0] = 40 * (-z*cosine + x*sine);
    out[1] = 40 * (-z*sine - x*cosine);
    out[2] = 40 * y;
}

bool vr_head_crouch(bool crouched, bool tracked, float height_delta)
{
    return tracked && isfinite(height_delta) && height_delta <= (crouched ? -.23f : -.32f);
}

/* The eye still follows movement below the stock duck view. Cancel at most
 * the tracked head drop so the game's hull movement remains intact. */
float vr_crouch_view_compensation(float head_delta, float standing_height, float view_height)
{
    if (!isfinite(head_delta) || !isfinite(standing_height) || !isfinite(view_height) ||
        head_delta >= 0 || view_height >= standing_height)
        return 0;
    return fminf(-40 * head_delta, standing_height - view_height);
}

VrJumpAction vr_quick_jump(VrQuickJump *jump, bool available, bool pressed, uint32_t now)
{
    if (!available) {
        *jump = (VrQuickJump){.wait_for_release = true};
        return VR_JUMP_NONE;
    }
    if (!pressed) {
        jump->held = VR_JUMP_NONE;
        jump->wait_for_release = false;
        return VR_JUMP_NONE;
    }
    if (jump->wait_for_release || jump->held != VR_JUMP_NONE) return jump->held;

    /* Lambda1VR uses the time between presses, including the initial hold. */
    uint32_t elapsed = now - jump->first_press;
    if (jump->primed && elapsed > 1 && elapsed < 300) {
        jump->held = VR_JUMP_DUCK;
        jump->primed = false;
    } else {
        jump->held = VR_JUMP_NORMAL;
        jump->first_press = now;
        jump->primed = true;
    }
    return jump->held;
}
