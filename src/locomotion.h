#ifndef SVENVR_LOCOMOTION_H
#define SVENVR_LOCOMOTION_H

#include <stdbool.h>

typedef enum {
    VR_MOVE_BODY,
    VR_MOVE_HEAD,
    VR_MOVE_HAND
} VrMoveDirection;

typedef struct { float forward, side; } VrMoveAxes;

VrMoveAxes vr_move_to_command(VrMoveAxes axes, float reference_yaw, float command_yaw);
VrMoveAxes vr_move_stick(float forward, float side);
float vr_turn_delta(float axis, float dt, bool smooth, bool *snap_held);
void vr_turn_pivot(float x, float z, float radians, float *center_x, float *center_z);

#endif
