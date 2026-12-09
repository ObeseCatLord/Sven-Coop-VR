#ifndef SVENVR_POSE_NET_H
#define SVENVR_POSE_NET_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void vr_pose_net_bind(const void *engine_table);
void vr_pose_net_reset(void);
void vr_pose_net_disconnect(void);
bool vr_pose_net_select_current(void);
void vr_pose_net_unselect(void);
bool vr_pose_net_configured(void);
void vr_pose_net_suspend(uint32_t now_ms);
void vr_pose_net_stop_sharing(uint32_t now_ms, int (*send_reliable)(const char *), uint32_t viewer_connection);
void vr_pose_net_poll_opt_out(uint32_t now_ms);
/* Zero unless connected to the configured endpoint. Changes when the peer changes. */
uint32_t vr_pose_net_connection(void);
typedef struct {
    uint32_t connection;
    unsigned capability;
    bool configured, recent_pose, throws_enabled, throws_confirmed;
    bool ladder_enabled, ladder_confirmed;
} VrPoseNetStatus;
VrPoseNetStatus vr_pose_net_status(uint32_t now);
void vr_pose_net_accept_capability(uint32_t now_ms, unsigned version);
void vr_pose_net_accept_throw(uint32_t now_ms);
bool vr_pose_net_throw_ready(uint32_t now_ms);
void vr_pose_net_accept_ladder(uint32_t now_ms);
bool vr_pose_net_ladder_ready(uint32_t now_ms);
void vr_pose_net_request_use_cue(uint32_t now_ms);
bool vr_pose_hand_offset(const float point[3], int hand[3]);
bool vr_pose_format_command(char *command, size_t capacity, unsigned version, int mask, int yaw,
    const int hands[2][3], const int twist[2], const int head_tilt[2], const int wrist[2][2]);
void vr_pose_net_send(uint32_t now_ms, int mask, int yaw, const int hands[2][3], const int twist[2], const int head_tilt[2],
    const int wrist[2][2]);

#endif
