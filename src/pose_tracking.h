#ifndef SVENVR_POSE_TRACKING_H
#define SVENVR_POSE_TRACKING_H
#include "controls.h"

typedef struct {
    int mask, yaw;
    int hands[2][3], twist[2], head_tilt[2], wrist[2][2];
} VrTrackedPose;

/* yaw_reference is the body yaw when centered and the engine view yaw otherwise.
   A missing tracked position reference can only produce a head rotation sample. */
bool vr_pose_track_sample(const VrHand hand[2], XrQuaternionf head, const XrVector3f *center,
    bool centered, float yaw_reference, float eye_height, VrTrackedPose *sample);
#endif
