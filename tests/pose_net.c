#define _POSIX_C_SOURCE 200809L
#include "pose_net.h"
#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    unsigned char ip[4], unused[10];
    unsigned short port;
} TestAddress;

typedef struct {
    int connected;
    TestAddress local, remote;
    int loss;
    double latency, connection_time, rate;
} TestStatus;

static TestStatus current;
static unsigned sends;
static char last_command[96];

static void status(TestStatus *out)
{
    *out = current;
}

static int send_command(const char *command)
{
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
    current.connected = 1;
    current.remote.type = 3;
    current.remote.port = htons(27015);
    current.remote.ip[0] = 127;
    current.remote.ip[3] = 1;

    unsetenv("SVENVR_POSE_SERVER");
    vr_pose_net_bind(&engine);
    vr_pose_net_send(1000, 3, 35, hands);
    if (sends) return 1;
    setenv("SVENVR_POSE_SERVER", "127.0.0.1:27015", 1);
    vr_pose_net_bind(&engine);
    current.remote.port = htons(27016);
    vr_pose_net_send(1000, 3, 35, hands);
    if (sends) return 2;
    current.remote.port = htons(27015);
    current.connected = 0;
    vr_pose_net_send(1000, 3, 35, hands);
    if (sends) return 3;
    current.connected = 1;
    vr_pose_net_send(1000, 3, 35, hands);
    if (sends != 1 || strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 4;
    vr_pose_net_send(1084, 3, 35, hands);
    if (sends != 1) return 5;
    vr_pose_net_send(1085, 3, 35, hands);
    return sends == 2 ? 0 : 6;
}
