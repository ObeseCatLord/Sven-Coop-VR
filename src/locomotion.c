#include "locomotion.h"
#include <math.h>

enum { GameUnitsPerMetre = 40, RoomScaleMaxSpeed = 240 };

VrMoveAxes vr_room_scale_step(VrRoomScale *state, float x, float z, int64_t time,
    float *center_x, float *center_z)
{
    if (!isfinite(x) || !isfinite(z)) {
        state->valid = false;
        return (VrMoveAxes){0};
    }
    if (state->valid && time == state->time) return (VrMoveAxes){0};

    double elapsed = (double)time - (double)state->time;
    VrMoveAxes metres = {state->z - z, x - state->x};
    bool continuous = state->valid && elapsed > 0 && elapsed <= 250000000 &&
        hypotf(metres.forward, metres.side) <= .25f;
    *state = (VrRoomScale){.x = x, .z = z, .time = time, .valid = true};
    *center_x = x;
    *center_z = z;
    return continuous ? metres : (VrMoveAxes){0};
}

VrMoveAxes vr_room_scale_velocity(VrMoveAxes metres, float frame_seconds, float factor,
    float tracking_yaw, float command_yaw)
{
    if (!(frame_seconds > 0 && frame_seconds <= .25f) || !(factor > 0 && factor <= 2)) return (VrMoveAxes){0};
    float distance = hypotf(metres.forward, metres.side);
    if (!(distance > 0 && distance <= .25f)) return (VrMoveAxes){0};
    float speed = fminf(RoomScaleMaxSpeed, distance * GameUnitsPerMetre * factor / frame_seconds);
    VrMoveAxes input = {(metres.forward/distance)*speed, (metres.side/distance)*speed};
    return vr_move_to_command(input, tracking_yaw, command_yaw);
}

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

uint16_t vr_move_buttons(uint16_t stock, VrMoveAxes stick)
{
    const float threshold = .30f;
    /* Discrete input follows the raw stick for ladders and map scripts.
       Keep stock keyboard buttons authoritative on any axis they use. */
    if (!(stock & (SVENVR_IN_FORWARD | SVENVR_IN_BACK))) {
        if (stick.forward > threshold) stock |= SVENVR_IN_FORWARD;
        else if (stick.forward < -threshold) stock |= SVENVR_IN_BACK;
    }
    if (!(stock & (SVENVR_IN_MOVELEFT | SVENVR_IN_MOVERIGHT))) {
        if (stick.side > threshold) stock |= SVENVR_IN_MOVERIGHT;
        else if (stick.side < -threshold) stock |= SVENVR_IN_MOVELEFT;
    }
    return stock;
}

float vr_swim_upmove(float stock, int water_level, bool vr_duck, uint16_t buttons)
{
    /* The stock jump button already swims up. An intentional VR crouch
       supplies the missing downward axis when the player is underwater. */
    if (water_level >= 2 && vr_duck && !(buttons & SVENVR_IN_JUMP) && stock == 0)
        return -160;
    return stock;
}

float vr_turn_delta(float axis, float dt, float degrees, bool smooth, bool *snap_held)
{
    if (!isfinite(axis)) {
        *snap_held = true;
        return 0;
    }
    if (!(degrees > 0 && degrees <= 180)) return 0;
    const float radians = degrees * .0174532925199433f;
    float magnitude = fabsf(axis);
    if (!smooth) {
        if (magnitude < .20f) *snap_held = false;
        if (magnitude <= .70f || *snap_held) return 0;
        *snap_held = true;
        return copysignf(radians, -axis);
    }

    if (magnitude <= .20f || !isfinite(dt) || dt <= 0) return 0;
    /* Lambda1VR's squared response makes fine turns easier near center. */
    float input = (fminf(magnitude, 1) - .20f) / .80f;
    return copysignf(input * input * radians * 8 * fminf(dt, .05f), -axis);
}

float vr_comfort_step(float level, float strength, bool moving, float frame_seconds)
{
    if (!(strength > 0 && strength <= 1)) return 0;
    if (!isfinite(level)) level = 0;
    level = fmaxf(0, fminf(level, strength));
    if (!isfinite(frame_seconds) || frame_seconds <= 0) return level;
    /* Lambda1VR advances by 5% per frame. Use its 60 Hz rate across displays. */
    float step = 3 * strength * fminf(.05f, frame_seconds);
    return moving ? fminf(strength, level + step) : fmaxf(0, level - step);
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
    out[0] = GameUnitsPerMetre * (-z*cosine + x*sine);
    out[1] = GameUnitsPerMetre * (-z*sine - x*cosine);
    out[2] = GameUnitsPerMetre * y;
}

bool vr_clip_stereo_view(const float stock_origin[3], float eyes[2][3], VrViewTrace trace)
{
    float center[3], displacement[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        center[axis] = eyes[0][axis] + (eyes[1][axis] - eyes[0][axis]) * .5f;
        displacement[axis] = center[axis] - stock_origin[axis];
    }
    float length = hypotf(hypotf(displacement[0], displacement[1]), displacement[2]);
    if (!isfinite(length)) {
        for (unsigned eye = 0; eye < 2; ++eye)
            for (unsigned axis = 0; axis < 3; ++axis)
                eyes[eye][axis] = stock_origin[axis];
        return true;
    }
    if (length <= .001f) return false;

    /* A single fraction keeps the original eye separation at a wall. */
    float fraction = 1;
    for (unsigned ray = 0; ray < 3; ++ray) {
        float start[3], end[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            end[axis] = ray < 2 ? eyes[ray][axis] : center[axis];
            start[axis] = end[axis] - displacement[axis];
        }
        float hit = trace(start, end);
        if (!(hit >= 0 && hit <= 1)) hit = 0;
        fraction = fminf(fraction, hit);
    }
    if (fraction == 1) return false;

    const float clearance = 1;
    float correction = 1 - fmaxf(0, fraction - clearance/length);
    for (unsigned eye = 0; eye < 2; ++eye)
        for (unsigned axis = 0; axis < 3; ++axis)
            eyes[eye][axis] -= displacement[axis] * correction;
    return true;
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
