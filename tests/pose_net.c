#define _POSIX_C_SOURCE 200809L
#include "pose_net.h"
#include <arpa/inet.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    unsigned char ip[4], unused[26];
    unsigned short port;
} TestAddress;

typedef struct {
    int connected;
    TestAddress local, remote;
    unsigned char remaining[64];
} TestStatus;

static TestStatus current;
static unsigned sends, probes, head_probes, wrist_probes;
static char last_command[112];

static void status(TestStatus *out)
{
    *out = current;
}

static int send_command(const char *command)
{
    if (!strcmp(command, ".svenvrpose 0")) {
        ++probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose 0 3")) {
        ++head_probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose 0 4")) {
        ++wrist_probes;
        return 1;
    }
    ++sends;
    strcpy(last_command, command);
    return 1;
}

int main(void)
{
    struct {
        void (*init)(void);
        void (*status)(TestStatus *);
    } net = {.status = status};
    struct {
        void *prefix[86];
        void *net;
        void *middle[10];
        int (*send)(const char *);
    } engine = {.net = &net, .send = send_command};
    const int hands[2][3] = {{15, 6, 14}, {19, -8, 35}};
    const int twist[2] = {-90, 42}, head[2] = {32, -40};
    current.connected = 1;
    current.remote.type = 3;
    current.remote.port = htons(27015);
    current.remote.ip[0] = 127;
    current.remote.ip[3] = 1;

    unsetenv("SVENVR_POSE_SERVER");
    vr_pose_net_bind(&engine);
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 1;
    setenv("SVENVR_POSE_SERVER", "127.0.0.1:27015", 1);
    vr_pose_net_bind(&engine);
    current.remote.port = htons(27016);
    vr_pose_net_accept_capability(1000, 3);
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 2;
    current.remote.port = htons(27015);
    current.connected = 0;
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 3;
    current.connected = 1;
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends != 1 || probes != 1 || head_probes != 1 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 4;
    vr_pose_net_send(1084, 3, 35, hands, twist, head, NULL);
    if (sends != 1) return 5;
    vr_pose_net_accept_capability(1085, 2);
    vr_pose_net_send(1085, 3, 35, hands, twist, head, NULL);
    if (sends != 2) return 6;
    if (strcmp(last_command, ".svenvrpose 2 3 35 15 6 14 19 -8 35 -90 42")) return 9;
    vr_pose_net_accept_capability(1170, 3);
    vr_pose_net_send(1170, 3, 35, hands, twist, head, NULL);
    if (sends != 3 || strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40"))
        return 12;
    vr_pose_net_send(3670, 3, 35, hands, twist, head, NULL);
    if (probes != 2 || strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 10;
    vr_pose_net_accept_capability(3680, 2);
    vr_pose_net_reset();
    vr_pose_net_send(3770, 3, 35, hands, twist, head, NULL);
    if (probes != 3 || strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 11;
    vr_pose_net_send(3860, 0, 35, hands, twist, head, NULL);
    if (sends != 5) return 13;
    vr_pose_net_accept_capability(3900, 3);
    vr_pose_net_send(3950, 0, 35, hands, twist, head, NULL);
    if (sends != 6 || strcmp(last_command, ".svenvrpose 3 0 35 15 6 14 19 -8 35 -90 42 32 -40"))
        return 14;
    const int wrist[2][2] = {{-90, 180}, {89, -170}};
    vr_pose_net_send(4800, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 1 ||
        strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40")) return 15;
    vr_pose_net_accept_capability(4885, 4);
    vr_pose_net_send(4885, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 1 ||
        strcmp(last_command, ".svenvrpose 4 3 35 15 6 14 19 -8 35 -90 42 32 -40 -90 180 89 -170")) return 16;
    vr_pose_net_accept_capability(7200, 3);
    vr_pose_net_send(7385, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 2 ||
        strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40")) return 17;
    int offset[3];
    const float in_range[] = {16.5f, -8.5f, 35.1f};
    if (!vr_pose_hand_offset(in_range, offset) ||
        offset[0] != 17 || offset[1] != -9 || offset[2] != 35) return 7;
    const float too_far[] = {80, 50, 35}, out_of_range[] = {0, 0, -56};
    const float invalid[] = {NAN, 0, 0};
    if (vr_pose_hand_offset(too_far, offset) ||
        vr_pose_hand_offset(out_of_range, offset) ||
        vr_pose_hand_offset(invalid, offset)) return 8;
    return 0;
}
