#ifndef SVENVR_POSE_NET_H
#define SVENVR_POSE_NET_H
#include <stdint.h>
#include <stdbool.h>

void vr_pose_net_bind(const void *engine_table);
bool vr_pose_net_peer(void);
bool vr_pose_hand_offset(const float point[3], int hand[3]);
void vr_pose_net_send(uint32_t now_ms, int mask, int yaw, const int hands[2][3]);

#endif
