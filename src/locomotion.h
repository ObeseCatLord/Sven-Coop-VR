#ifndef SVENVR_LOCOMOTION_H
#define SVENVR_LOCOMOTION_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    VR_MOVE_BODY,
    VR_MOVE_HEAD,
    VR_MOVE_HAND
} VrMoveDirection;

typedef struct { float forward, side; } VrMoveAxes;
typedef enum { VR_JUMP_NONE, VR_JUMP_NORMAL, VR_JUMP_DUCK } VrJumpAction;
typedef struct {
    uint32_t first_press;
    VrJumpAction held;
    bool primed, wait_for_release;
} VrQuickJump;

VrMoveAxes vr_move_to_command(VrMoveAxes axes, float reference_yaw, float command_yaw);
VrMoveAxes vr_move_stick(float forward, float side);
float vr_turn_delta(float axis, float dt, bool smooth, bool *snap_held);
float vr_comfort_step(float level, float strength, bool moving, float frame_seconds);
void vr_turn_pivot(float x, float z, float radians, float *center_x, float *center_z);
void vr_tracking_offset(float out[3], float x, float y, float z, float body_yaw);
typedef float (*VrViewTrace)(float start[3], float end[3]);
bool vr_clip_stereo_view(const float stock_origin[3], float eyes[2][3], VrViewTrace trace);
bool vr_head_crouch(bool crouched, bool tracked, float height_delta);
float vr_crouch_view_compensation(float head_delta, float standing_height, float view_height);
VrJumpAction vr_quick_jump(VrQuickJump *jump, bool available, bool pressed, uint32_t now);

#endif
