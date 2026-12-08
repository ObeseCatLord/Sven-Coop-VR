#ifndef SVENVR_WORLD_CAMERA_H
#define SVENVR_WORLD_CAMERA_H

#include "locomotion.h"

/* Axes and origin in Sven world units. FOV bounds are tangents. */
bool vr_world_view_projection(float out[16], const float origin[3], const float right[3],
    const float up[3], const float forward[3], float left, float right_edge,
    float bottom, float top, float near_plane, float far_plane);
bool vr_world_scope_projection(float out[16], const float origin[3], float pitch, float yaw, float tangent);

/* Trace a local flashlight. XYZ is the lit point and W is its intensity. */
bool vr_world_flashlight(float light[4], const float eye[3], const float hand[3],
    const float forward[3], VrViewTrace trace);

#endif
