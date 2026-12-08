#define _POSIX_C_SOURCE 200809L
#include "desktop_adapter.h"
#include "pose_net.h"
#include <SDL_timer.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    unsigned char ip[4], reserved[16];
    uint32_t steam_low, steam_high;
    unsigned char padding[2];
    uint16_t port;
} Address;

typedef struct {
    int connected;
    Address local, remote;
    unsigned char remaining[64];
} Status;

static void (*share)(void);
static void (*report)(void);
static char printed[384];
static Status current;
static unsigned sends, stock_disconnects;

static int stock_initialize(const void *engine, int version) { return engine && version == 7; }
static void stock_disconnect(void) { ++stock_disconnects; }
static void get_status(Status *out) { *out = current; }
static void print(const char *message) { snprintf(printed, sizeof(printed), "%s", message); }

static int add(const char *name, void (*callback)(void))
{
    if (!strcmp(name, "svenvr_pose_share")) share = callback;
    if (!strcmp(name, "svenvr_pose_status")) report = callback;
    return 1;
}

static int send_command(const char *command)
{
    ++sends;
    return command != NULL;
}

int main(void)
{
    if (unsetenv("SVENVR_POSE_SERVER") || unsetenv("SVENVR_SERVER_THROWS")) return 1;
    struct {
        void (*init)(void);
        void (*status)(Status *);
    } net = {.status = get_status};
    const void *symbols[134] = {[17] = (void *)add, [19] = (void *)send_command, [30] = (void *)print,
        [86] = &net, [97] = (void *)send_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)stock_initialize);
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    if (!initialize || !disconnect || !initialize(symbols, 7) || !share || !report) return 2;
    share();
    if (!strstr(printed, "join a supported") || sends) return 3;

    current.connected = 1;
    current.remote = (Address){.type = 3, .ip = {127, 0, 0, 1}, .port = htons(27015)};
    const int hands[2][3] = {{15, 6, 14}, {19, -8, 35}}, twist[2] = {0}, head[2] = {0};
    vr_pose_net_send(1000, 3, 0, hands, twist, head, NULL);
    if (sends) return 4;
    share();
    report();
    if (!strstr(printed, "endpoint matched") || !strstr(printed, "Viewer waiting") ||
        !strstr(printed, "Left wrist samples 0, right wrist samples 0, max arm length delta 0.00000 units") ||
        !strstr(printed, "Physical grenade server support off"))
        return 5;
    vr_pose_net_send(1000, 3, 0, hands, twist, head, NULL);
    if (!sends) return 6;

    share();
    report();
    if (!strstr(printed, "endpoint unconfigured") || !strstr(printed, "Viewer off")) return 7;
    unsigned previous = sends;
    vr_pose_net_send(1200, 3, 0, hands, twist, head, NULL);
    if (sends != previous) return 8;
    share();
    disconnect();
    report();
    if (stock_disconnects != 1 || !strstr(printed, "endpoint unconfigured") ||
        !strstr(printed, "Viewer off")) return 9;
    vr_pose_net_send(1400, 3, 0, hands, twist, head, NULL);
    if (sends != previous) return 10;
    if (setenv("SVENVR_SERVER_THROWS", "1", 1) || !initialize(symbols, 7)) return 11;
    share();
    report();
    if (!strstr(printed, "Physical grenade server support waiting for server")) return 12;
    uint32_t now = SDL_GetTicks();
    const int wrist[2][2] = {{0}};
    vr_pose_net_accept_capability(now, 4);
    vr_pose_net_send(now, 3, 0, hands, twist, head, wrist);
    vr_pose_net_accept_throw(now);
    report();
    if (!strstr(printed, "Physical grenade server support confirmed")) return 13;
    disconnect();
    report();
    if (!strstr(printed, "Physical grenade server support waiting for server")) return 14;
    puts("Console actions and disconnect control pose traffic on the current endpoint.");
    return 0;
}
