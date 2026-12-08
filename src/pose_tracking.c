#include "pose_tracking.h"
#include "locomotion.h"
#include "pose_net.h"
#include <math.h>

bool vr_pose_track_sample(const VrHand hand[2], XrQuaternionf head, const XrVector3f *center,
    bool centered, float yaw_reference, float eye_height, VrTrackedPose *sample)
{
    const float pi = 3.14159265358979323846f;
    float head_angles[3];
    if (!vr_controls_heading_angles(head, head_angles)) return false;
    float head_yaw = head_angles[1] * pi / 180;
    float body = centered ? yaw_reference : yaw_reference - head_yaw;
    float facing = body + head_yaw;
    if (!isfinite(facing)) return false;
    *sample = (VrTrackedPose){0};
    sample->yaw = (int)lroundf(remainderf(facing * 180 / pi, 360));
    sample->head_tilt[0] = -(int)lroundf(head_angles[0]);
    sample->head_tilt[1] = (int)lroundf(head_angles[2]);
    if (!center) return true;
    for (unsigned i = 0; i < 2; ++i) {
        if (!hand[i].grip_valid) continue;
        XrVector3f grip = hand[i].grip.position;
        float point[3];
        vr_tracking_offset(point, grip.x - center->x, grip.y - center->y,
                           grip.z - center->z, body);
        point[2] += eye_height;
        if (!vr_pose_hand_offset(point, sample->hands[i])) continue;
        float angles[3];
        if (!vr_controls_aim_angles(hand[i].grip.orientation, NULL, body, angles)) continue;
        sample->mask |= 1 << i;
        sample->twist[i] = (int)lroundf(angles[2]);
        sample->wrist[i][0] = (int)lroundf(angles[0]);
        sample->wrist[i][1] = (int)lroundf(remainderf(angles[1], 360));
    }
    return true;
}
