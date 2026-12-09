#include "locomotion.h"
#include <math.h>

enum { RoomScaleMaxSpeed = 240 };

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

void vr_move_limit(float *forward, float *side, float *up, float maxspeed)
{
    if (!isfinite(maxspeed) || maxspeed <= 0) return;
    double f = *forward, s = *side, u = *up;
    double squared = f*f + s*s + u*u;
    if (!isfinite(squared) || squared <= (double)maxspeed * maxspeed) return;
    double scale = maxspeed / sqrt(squared);
    *forward = (float)(f * scale);
    *side = (float)(s * scale);
    *up = (float)(u * scale);
}

VrMoveAxes vr_move_stick(float forward, float side)
{
    float distance = hypotf(forward, side);
    const float deadzone = .20f;
    if (!isfinite(distance) || distance <= deadzone) return (VrMoveAxes){0};
    float magnitude = (fminf(distance, 1) - deadzone) / (1 - deadzone);
    return (VrMoveAxes){forward*magnitude/distance, side*magnitude/distance};
}

VrMoveAxes vr_move_fine_control(VrMoveAxes stick)
{
    /* Apply Lambda1VR's squared movement response to the radial magnitude
       so fine steering keeps the heading and full diagonal speed. */
    float magnitude = hypotf(stick.forward, stick.side);
    return (VrMoveAxes){stick.forward * magnitude, stick.side * magnitude};
}

VrMoveAxes vr_move_one_hand(VrOneHandStick *state, VrMoveAxes stick)
{
    if (!isfinite(stick.forward) || !isfinite(stick.side)) {
        *state = (VrOneHandStick){0};
        return (VrMoveAxes){0};
    }
    /* Lambda1VR-PC's one-controller mode averages four command samples
       before applying the radial dead zone and 2.2-power response. */
    const unsigned count = sizeof(state->samples) / sizeof(state->samples[0]);
    for (unsigned i = count - 1; i > 0; --i)
        state->samples[i] = state->samples[i - 1];
    state->samples[0] = stick;
    VrMoveAxes average = {0};
    for (unsigned i = 0; i < count; ++i) {
        average.forward += state->samples[i].forward;
        average.side += state->samples[i].side;
    }
    average.forward /= count;
    average.side /= count;
    float distance = hypotf(average.forward, average.side);
    if (distance <= .20f) return (VrMoveAxes){0};
    float gain = powf((fminf(distance, 1) - .20f) / .80f, 2.2f) / fmaxf(distance, 1);
    return (VrMoveAxes){average.forward * gain, average.side * gain};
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

static VrMoveAxes swim_command(VrMoveAxes move, float pitch, float roll, float *up)
{
    float pitch_sine = sinf(pitch), roll_sine = sinf(roll);
    float pitch_cosine = cosf(pitch), roll_cosine = cosf(roll);
    /* Undo the weapon's horizontal projection. Bound the correction near
       vertical aim, where the stock axes carry little horizontal motion. */
    move.side /= copysignf(fmaxf(fabsf(roll_cosine), .25f), roll_cosine);
    move.forward = (move.forward + roll_sine * pitch_sine * move.side) /
        copysignf(fmaxf(fabsf(pitch_cosine), .25f), pitch_cosine);
    *up += pitch_sine * move.forward + roll_sine * pitch_cosine * move.side;
    return move;
}

VrMoveAxes vr_swim_move(VrMoveAxes stick, float reference_yaw, float command_yaw,
    float head_up, float command_pitch, float command_roll, float *up)
{
    *up = 0;
    if (!isfinite(head_up) || !isfinite(command_pitch) || !isfinite(command_roll))
        return vr_move_to_command(stick, reference_yaw, command_yaw);
    head_up = fmaxf(-1, fminf(1, head_up));
    *up = stick.forward * head_up;
    stick.forward *= sqrtf(1 - head_up * head_up);
    const float radians = .0174532925199433f;
    return swim_command(vr_move_to_command(stick, reference_yaw, command_yaw),
        command_pitch * radians, command_roll * radians, up);
}

VrMoveAxes vr_reorient_move(VrMoveAxes move, const float body[3], const float aim[3], float *up)
{
    const float radians = .0174532925199433f;
    if (!isfinite(body[1]) || !isfinite(aim[1])) return move;
    if (!isfinite(body[0]) || !isfinite(body[2]) || !isfinite(aim[0]) || !isfinite(aim[2]))
        return move;
    float pitch = body[0] * radians, roll = body[2] * radians;
    float pitch_sine = sinf(pitch), pitch_cosine = cosf(pitch), roll_sine = sinf(roll);
    /* GoldSrc water movement uses the full forward/right vectors and adds upmove on world Z. */
    *up -= move.forward * pitch_sine + move.side * roll_sine * pitch_cosine;
    VrMoveAxes horizontal = {move.forward * pitch_cosine - move.side * roll_sine * pitch_sine,
        move.side * cosf(roll)};
    return swim_command(vr_move_to_command(horizontal, body[1] * radians, aim[1] * radians),
        aim[0] * radians, aim[2] * radians, up);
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

void vr_lean_limit(float x, float z, float radius, float *center_x, float *center_z)
{
    float dx = x - *center_x, dz = z - *center_z;
    float distance = hypotf(dx, dz);
    if (!isfinite(distance) || !(radius >= 0) || distance <= radius) return;
    /* Lambda1VR-PC's lean leash shifts the shared center by only the excess. */
    float excess = (distance - radius) / distance;
    *center_x += dx * excess;
    *center_z += dz * excess;
}

void vr_tracking_offset(float out[3], float x, float y, float z, float body_yaw)
{
    float cosine = cosf(body_yaw), sine = sinf(body_yaw);
    out[0] = GameUnitsPerMetre * (-z*cosine + x*sine);
    out[1] = GameUnitsPerMetre * (-z*sine - x*cosine);
    out[2] = GameUnitsPerMetre * y;
}

static float view_trace(VrViewTrace trace, const float from[3], const float to[3])
{
    float start[3] = {from[0], from[1], from[2]};
    float end[3] = {to[0], to[1], to[2]};
    float fraction = trace(start, end);
    return fraction >= 0 && fraction <= 1 ? fraction : 0;
}

static float stereo_trace(VrViewTrace trace, const float from[3], const float to[3],
    const float offsets[2][3])
{
    float fraction = view_trace(trace, from, to);
    for (unsigned eye = 0; eye < 2 && fraction > 0; ++eye) {
        float start[3], end[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            start[axis] = from[axis] + offsets[eye][axis];
            end[axis] = to[axis] + offsets[eye][axis];
        }
        fraction = fminf(fraction, view_trace(trace, start, end));
    }
    return fraction;
}

static bool head_wall_margin(VrViewTrace trace, float point[3], bool push)
{
    /* Lambda1VR's twelve-unit horizontal margin covers wide eye near planes. */
    const float diagonal = 8.485281374f;
    const float offsets[8][2] = {
        {12,0},{diagonal,diagonal},{0,12},{-diagonal,diagonal},
        {-12,0},{-diagonal,-diagonal},{0,-12},{diagonal,-diagonal},
    };
    bool clear = true;
    for (unsigned ray = 0; ray < 8; ++ray) {
        float end[3] = {point[0] + offsets[ray][0], point[1] + offsets[ray][1], point[2]};
        float fraction = view_trace(trace, point, end);
        if (fraction == 1) continue;
        clear = false;
        if (!push) return false;
        if (fraction > 0) {
            point[0] -= offsets[ray][0]*(1-fraction);
            point[1] -= offsets[ray][1]*(1-fraction);
        }
    }
    return clear;
}

static float clip_fraction(float fraction, float length)
{
    return fraction == 1 ? 1 : fmaxf(0, fraction - 1/length);
}

bool vr_clip_stereo_view(const float stock_origin[3], float eyes[2][3], VrViewTrace trace)
{
    float center[3], offsets[2][3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        center[axis] = eyes[0][axis] + (eyes[1][axis] - eyes[0][axis]) * .5f;
        for (unsigned eye = 0; eye < 2; ++eye)
            offsets[eye][axis] = eyes[eye][axis] - center[axis];
    }
    float dx = center[0] - stock_origin[0], dy = center[1] - stock_origin[1];
    float dz = center[2] - stock_origin[2], horizontal = hypotf(dx, dy);
    if (!isfinite(horizontal) || !isfinite(dz)) {
        for (unsigned eye = 0; eye < 2; ++eye)
            for (unsigned axis = 0; axis < 3; ++axis)
                eyes[eye][axis] = stock_origin[axis];
        return true;
    }

    /* Solve height before lean, so a wall does not pull a crouched view upwards. */
    float base[3] = {stock_origin[0], stock_origin[1], center[2]};
    if (fabsf(dz) > .001f) {
        float height = stereo_trace(trace, stock_origin, base, offsets);
        base[2] = stock_origin[2] + dz*clip_fraction(height, fabsf(dz));
    }
    float candidate[3] = {center[0], center[1], base[2]};
    if (horizontal > .001f) {
        float reach = stereo_trace(trace, base, candidate, offsets);
        float along = clip_fraction(reach, horizontal);
        float end[3] = {base[0]+dx*along, base[1]+dy*along, base[2]};
        candidate[0] = end[0];
        candidate[1] = end[1];

        /* Push away from adjacent walls, then check the stereo path again. */
        bool clear = head_wall_margin(trace, candidate, true);
        if (!clear) {
            head_wall_margin(trace, candidate, true);
            float x = candidate[0] - base[0], y = candidate[1] - base[1];
            clear = x*dx + y*dy >= 0 && hypotf(x, y) <= horizontal &&
                head_wall_margin(trace, candidate, false) && stereo_trace(trace, base, candidate, offsets) == 1;
        }
        if (!clear) {
            /* In a tight corner keep the furthest reachable point on the original path. */
            float low = 0, high = along;
            for (unsigned i = 0; i < 6 && high > low; ++i) {
                float mid = (low + high) * .5f;
                float point[3] = {base[0]+dx*mid, base[1]+dy*mid, base[2]};
                if (head_wall_margin(trace, point, false) && stereo_trace(trace, base, point, offsets) == 1)
                    low = mid;
                else high = mid;
            }
            candidate[0] = base[0]+dx*low;
            candidate[1] = base[1]+dy*low;
        }
    }
    if (candidate[0] == center[0] && candidate[1] == center[1] && candidate[2] == center[2])
        return false;
    for (unsigned eye = 0; eye < 2; ++eye)
        for (unsigned axis = 0; axis < 3; ++axis)
            eyes[eye][axis] += candidate[axis] - center[axis];
    return true;
}

float vr_adjust_stereo_height(float eyes[2][3], float metres, VrViewTrace trace)
{
    if (!isfinite(metres) || metres == 0) return 0;
    metres = fmaxf(-1, fminf(1, metres));
    float shift = GameUnitsPerMetre * metres;
    if (trace) {
        float center[3], offsets[2][3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            if (!isfinite(eyes[0][axis]) || !isfinite(eyes[1][axis])) return 0;
            center[axis] = eyes[0][axis] + (eyes[1][axis] - eyes[0][axis])*.5f;
            offsets[0][axis] = eyes[0][axis] - center[axis];
            offsets[1][axis] = eyes[1][axis] - center[axis];
        }
        const float end[] = {center[0], center[1], center[2] + shift};
        float fraction = stereo_trace(trace, center, end, offsets);
        shift *= clip_fraction(fraction, fabsf(shift));
    }
    for (unsigned i = 0; i < 2; ++i) eyes[i][2] += shift;
    return shift / GameUnitsPerMetre;
}

bool vr_head_crouch(bool crouched, bool tracked, float height_delta, float drop_metres)
{
    const float hysteresis_metres = .09f;
    if (!tracked || !isfinite(height_delta) || !isfinite(drop_metres) || drop_metres <= hysteresis_metres)
        return false;
    float threshold = crouched ? drop_metres - hysteresis_metres : drop_metres;
    return height_delta <= -threshold;
}

bool vr_head_crouch_ratio(bool crouched, bool tracked, float height_delta, float ratio)
{
    const float reference_height = 1.7f, release_margin = .02f;
    if (!tracked || !isfinite(height_delta) || !(ratio > 0 && ratio < .98f)) return false;
    /* Lambda1VR applies the ratio to a fixed reference height at the calibrated pose. */
    float height = reference_height + height_delta;
    return crouched ? height <= reference_height * (ratio + release_margin) :
        height < reference_height * ratio;
}

/* The eye still follows movement below the stock duck view. Cancel at most
 * the tracked head drop so the game's hull movement remains intact. */
float vr_crouch_view_compensation(float head_delta, float standing_height, float view_height)
{
    if (!isfinite(head_delta) || !isfinite(standing_height) || !isfinite(view_height) ||
        head_delta >= 0 || view_height >= standing_height)
        return 0;
    return fminf(-GameUnitsPerMetre * head_delta, standing_height - view_height);
}

float vr_crouch_view_step(VrCrouchView *lift, bool crouched, bool tracked, uint32_t now,
    float head_delta, float standing_height, float view_height)
{
    const uint32_t unduck_grace_ms = 250;
    if (!lift->active) return 0;
    if (!tracked || !isfinite(head_delta) || !isfinite(standing_height) || !isfinite(view_height)) {
        *lift = (VrCrouchView){0};
        return 0;
    }
    if (crouched) {
        lift->releasing = false;
    } else {
        if (!lift->releasing) {
            lift->releasing = true;
            lift->released_at = now;
        }
        /* Preserve compensation while stock prediction unducks, unless a ceiling or
           held crouch button leaves the player ducked past that transition. */
        if (view_height >= standing_height - .01f || now - lift->released_at >= unduck_grace_ms) {
            *lift = (VrCrouchView){0};
            return 0;
        }
    }
    return vr_crouch_view_compensation(head_delta, standing_height, view_height);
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
