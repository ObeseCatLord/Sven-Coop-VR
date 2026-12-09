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
typedef struct { VrMoveAxes samples[4]; } VrOneHandStick;
/* The GoldSrc usercmd_t button positions. */
enum {
    SVENVR_IN_JUMP = 1u << 1, SVENVR_IN_DUCK = 1u << 2,
    SVENVR_IN_FORWARD = 1u << 3, SVENVR_IN_BACK = 1u << 4,
    SVENVR_IN_MOVELEFT = 1u << 9, SVENVR_IN_MOVERIGHT = 1u << 10,
};
typedef enum { VR_JUMP_NONE, VR_JUMP_NORMAL, VR_JUMP_DUCK } VrJumpAction;
typedef struct {
    uint32_t first_press;
    VrJumpAction held;
    bool primed, wait_for_release;
} VrQuickJump;

typedef struct { float x, z; int64_t time; bool valid; } VrRoomScale;

/* Consume one OpenXR sample and move the horizontal tracking origin with it.
 * The returned axes are metres along tracking forward and right. */
VrMoveAxes vr_room_scale_step(VrRoomScale *state, float x, float z, int64_t time,
    float *center_x, float *center_z);
VrMoveAxes vr_room_scale_velocity(VrMoveAxes metres, float frame_seconds, float factor,
    float tracking_yaw, float command_yaw);

VrMoveAxes vr_move_to_command(VrMoveAxes axes, float reference_yaw, float command_yaw);
void vr_move_limit(float *forward, float *side, float *up, float maxspeed);
VrMoveAxes vr_move_stick(float forward, float side);
VrMoveAxes vr_move_fine_control(VrMoveAxes stick);
/* Pass an unavailable axis to discard the one-controller movement history. */
VrMoveAxes vr_move_one_hand(VrOneHandStick *state, VrMoveAxes stick);
uint16_t vr_move_buttons(uint16_t stock, VrMoveAxes stick);
float vr_swim_upmove(float stock, int water_level, bool vr_duck, uint16_t buttons);
/* Yaws use radians. Command pitch and roll use GoldSrc degrees. */
VrMoveAxes vr_swim_move(VrMoveAxes stick, float reference_yaw, float command_yaw,
    float head_up, float command_pitch, float command_roll, float *up);
/* Re-express stock underwater movement after changing weapon aim. Angles use GoldSrc degrees. */
VrMoveAxes vr_reorient_move(VrMoveAxes move, const float body[3], const float aim[3], float *up);
/* Pass a non-finite axis while the turn stick is unavailable. Snap turning then
 * needs a fresh neutral reading before it can activate. */
float vr_turn_delta(float axis, float dt, float degrees, bool smooth, bool *snap_held);
float vr_comfort_step(float level, float strength, bool moving, float frame_seconds);
void vr_turn_pivot(float x, float z, float radians, float *center_x, float *center_z);
/* Move the horizontal tracking origin only by the amount past the lean radius. */
void vr_lean_limit(float x, float z, float radius, float *center_x, float *center_z);
void vr_tracking_offset(float out[3], float x, float y, float z, float body_yaw);
enum { GameUnitsPerMetre = 40 };
typedef float (*VrViewTrace)(float start[3], float end[3]);
bool vr_clip_stereo_view(const float stock_origin[3], float eyes[2][3], VrViewTrace trace);
/* Adjust both eyes equally after leaning has been clipped. Return the actual metres applied. */
float vr_adjust_stereo_height(float eyes[2][3], float metres, VrViewTrace trace);
bool vr_head_crouch(bool crouched, bool tracked, float height_delta, float drop_metres);
bool vr_head_crouch_ratio(bool crouched, bool tracked, float height_delta, float ratio);
typedef struct { bool active, releasing; uint32_t released_at; } VrCrouchView;
float vr_crouch_view_compensation(float head_delta, float standing_height, float view_height);
float vr_crouch_view_step(VrCrouchView *lift, bool crouched, bool tracked, uint32_t now,
    float head_delta, float standing_height, float view_height);
VrJumpAction vr_quick_jump(VrQuickJump *jump, bool available, bool pressed, uint32_t now);

#endif
