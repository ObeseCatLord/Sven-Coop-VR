#include "pose_net.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif
#include <stdbool.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    uint8_t ip[4], reserved[26];
    uint16_t port;
} NetAddress;

typedef struct {
    int connected;
    NetAddress local, remote;
    /* The adapter only reads connection state and the two addresses. */
    unsigned char remaining[64];
} NetStatus;

typedef struct {
    void (*init)(void);
    void (*status)(NetStatus *);
} NetApi;

/* The Sven 5.26 client uses the GoldSrc engine table for these entries. */
typedef struct {
    void *entries_before_net_api[86];
    const NetApi *net;
    void *entries_before_unreliable_command[10];
    int (*send_unreliable)(const char *);
} EnginePoseApi;

_Static_assert(sizeof(NetAddress) == 36, "Sven 5.26 network address ABI");
_Static_assert(offsetof(NetStatus, remote) == 40, "Sven 5.26 network status ABI");

_Static_assert(offsetof(NetAddress, port) == 34, "Sven 5.26 network port ABI");

static EnginePoseApi api;
static struct in_addr host;
static uint16_t port;
static uint32_t last_send;
static bool enabled;
static bool twist_supported;
static uint32_t twist_confirmed;
static uint32_t last_probe;
static bool probed;

void vr_pose_net_reset(void)
{
    last_send = 0;
    twist_supported = false;
    probed = false;
}

void vr_pose_net_bind(const void *engine_table)
{
    enabled = false;
    vr_pose_net_reset();
    const char *endpoint = getenv("SVENVR_POSE_SERVER");
    char address[16], extra;
    unsigned port_number;
    if (!engine_table || !endpoint ||
        sscanf(endpoint, "%15[0-9.]:%u%c", address, &port_number, &extra) != 2 ||
        port_number == 0 || port_number > 65535 || inet_pton(AF_INET, address, &host) != 1)
        return;
    /* Copy the two relevant entries while the engine initializes the client. */
    const unsigned char *table = engine_table;
    memcpy(&api.net, table + offsetof(EnginePoseApi, net), sizeof(api.net));
    memcpy(&api.send_unreliable, table + offsetof(EnginePoseApi, send_unreliable),
        sizeof(api.send_unreliable));
    port = htons((uint16_t)port_number);
    enabled = api.net && api.net->status && api.send_unreliable;
}

bool vr_pose_net_peer(void)
{
    if (!enabled) return false;
    NetStatus status = {0};
    api.net->status(&status);
    const int address_type_ipv4 = 3;
    bool matching = status.connected && status.remote.type == address_type_ipv4 &&
        status.remote.port == port && !memcmp(status.remote.ip, &host, sizeof(host));
    if (!matching) twist_supported = false;
    return matching;
}

void vr_pose_net_accept_twist(uint32_t now_ms)
{
    if (!vr_pose_net_peer()) return;
    twist_supported = true;
    twist_confirmed = now_ms;
}

bool vr_pose_hand_offset(const float point[3], int hand[3])
{
    if (!isfinite(point[0]) || !isfinite(point[1]) || !isfinite(point[2]) ||
        fabsf(point[0]) > 80 || fabsf(point[1]) > 80 || point[2] < -55 || point[2] > 80)
        return false;
    int x = (int)lroundf(point[0]), y = (int)lroundf(point[1]), z = (int)lroundf(point[2]);
    if (x*x + y*y + z*z > 85*85) return false;
    hand[0] = x;
    hand[1] = y;
    hand[2] = z;
    return true;
}

void vr_pose_net_send(uint32_t now_ms, int mask, int yaw, const int hands[2][3], const int twist[2])
{
    if (!mask || now_ms - last_send < 85u || !vr_pose_net_peer()) return;
    last_send = now_ms;
    char command[96];
    if (!probed || now_ms - last_probe >= 1000u) {
        api.send_unreliable(".svenvrpose 0");
        last_probe = now_ms;
        probed = true;
    }
    bool extended = twist_supported && now_ms - twist_confirmed < 2500u;
    int written = snprintf(command, sizeof(command), ".svenvrpose %d %d %d %d %d %d %d %d %d",
        extended ? 2 : 1, mask, yaw, hands[0][0], hands[0][1], hands[0][2],
        hands[1][0], hands[1][1], hands[1][2]);
    if (written < 0 || (size_t)written >= sizeof(command)) return;
    if (extended) {
        size_t available = sizeof(command) - (size_t)written;
        int extra = snprintf(command + written, available, " %d %d", twist[0], twist[1]);
        if (extra < 0 || (size_t)extra >= available) return;
    }
    api.send_unreliable(command);
}
