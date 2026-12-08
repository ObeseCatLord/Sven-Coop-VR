#ifndef SVENVR_AVATAR_IK_H
#define SVENVR_AVATAR_IK_H

#include <stdbool.h>

enum { VR_STUDIO_BONES = 128 };
typedef struct { float x, y, z; } VrVec3;
typedef struct { float row[3][4]; } VrBoneMatrix;
typedef struct { int upper, lower, hand; } VrArmChain;

/* wrist_twist is a continuous angle in radians, weighted by blend inside the solver. */
bool vr_arm_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    VrArmChain arm, VrVec3 target, VrVec3 outward, float blend, float wrist_twist);
/* Apply each matched joint's world rotation while preserving the held rig's own offsets. */
enum { VR_ATTACHMENT_JOINTS = 7 };
typedef struct { int bone; VrBoneMatrix before, after; } VrAttachmentJoint;
bool vr_attachment_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    const VrAttachmentJoint joints[], unsigned joint_count);
typedef struct { float x, y, z, w; } VrWristRotation;
VrWristRotation vr_wrist_rotation(bool left, float pitch, float yaw, float roll);
VrWristRotation vr_wrist_interpolate(VrWristRotation from, VrWristRotation to, float blend);
bool vr_wrist_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    int hand, VrWristRotation rotation, float blend);

typedef struct { float pitch, roll; } VrHeadTilt;

/* Angles are radians. Zero tilt weight preserves the stock pitch and roll. */
bool vr_head_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    int head, float body_yaw, float tracked_yaw, const VrHeadTilt *tilt, float blend, float tilt_weight);

#endif
