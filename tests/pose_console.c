#define _POSIX_C_SOURCE 200809L
#include "desktop_adapter.h"
#include "pose_net.h"
#include <SDL_timer.h>
#include <arpa/inet.h>
#include <stddef.h>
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
static unsigned viewer_subscriptions, pose_stops, pose_stops_at_swap, stock_moves;
static unsigned reliable_stops;
static unsigned viewer_stops, viewer_stop_attempts;
static bool reject_reliable_stop, reject_unreliable_stop, reject_viewer_stop;
static Uint32 ticks = 1000;
static const char *level = "";

typedef struct {
    unsigned char before_spectator[0x4c];
    int spectator;
    unsigned char before_max_clients[0xac - 0x50];
    int max_clients, view_entity;
    unsigned char remaining[0xe8 - 0xb4];
} TestRefdef;
_Static_assert(offsetof(TestRefdef, view_entity) == 0xb0, "Sven test camera ABI");
_Static_assert(sizeof(TestRefdef) == 0xe8, "Sven test refdef ABI");

Uint32 SDLCALL SDL_GetTicks(void) { return ticks; }
static int stock_initialize(const void *engine, int version) { return engine && version == 7; }
static void stock_disconnect(void) { ++stock_disconnects; }
static void stock_refdef(void *params) { (void)params; }
static void stock_swap(SDL_Window *window)
{
    (void)window;
    pose_stops_at_swap = pose_stops;
}
static void stock_move(float time, void *command, int active)
{
    if (time > 0 && command && active == 0) ++stock_moves;
}
static const char *level_name(void) { return level; }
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
    if (command && !strncmp(command, ".svenvrwatch 11 ", 16)) ++viewer_subscriptions;
    if (command && !strcmp(command, ".svenvrpose stop")) {
        if (reject_unreliable_stop) return 0;
        ++pose_stops;
    }
    return command != NULL;
}

static int send_reliable_command(const char *command)
{
    if (command && !strcmp(command, ".svenvrpose stop")) {
        ++reliable_stops;
        return !reject_reliable_stop;
    }
    if (command && !strcmp(command, ".svenvrwatch 0")) {
        ++viewer_stop_attempts;
        if (reject_viewer_stop) return 0;
        ++viewer_stops;
    }
    return send_command(command);
}

int main(void)
{
    if (unsetenv("SVENVR_POSE_SERVER") || unsetenv("SVENVR_SERVER_THROWS")) return 1;
    struct {
        void (*init)(void);
        void (*status)(Status *);
    } net = {.status = get_status};
    const void *symbols[134] = {[17] = (void *)add, [19] = (void *)send_reliable_command, [30] = (void *)print,
        [74] = (void *)level_name, [86] = &net, [97] = (void *)send_command};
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

    if (setenv("SVENVR_OPENXR", "0", 1)) return 15;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    if (!refdef) return 15;
    share();
    level = "maps/svencoop1.bsp";
    ticks += 300;
    vr_desktop_swap(NULL, stock_swap);
    if (viewer_subscriptions) return 16;
    TestRefdef camera = {.spectator = 1, .max_clients = 4, .view_entity = 2};
    refdef(&camera);
    ticks += 300;
    vr_desktop_swap(NULL, stock_swap);
    if (viewer_subscriptions != 1) return 17;
    level = "";
    refdef(&camera);
    ticks += 5000;
    vr_desktop_swap(NULL, stock_swap);
    if (viewer_subscriptions != 1) return 18;
    level = "maps/svencoop2.bsp";
    refdef(&camera);
    ticks += 300;
    vr_desktop_swap(NULL, stock_swap);
    if (viewer_subscriptions != 2) return 19;
    puts("The observer subscribes from spectator mode and resumes in the next loaded map.");

    /* The engine can stop making active movement commands before the next
       swap. Confirm the relay and seed a live stream on the selected peer. */
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    uint32_t command[52 / sizeof(uint32_t)] = {0};
    if (!move) return 20;
    vr_pose_net_accept_capability(ticks, 4);
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    if (!vr_pose_net_status(ticks).recent_pose) return 21;
    ++ticks;
    move(.01f, command, 0);
    if (pose_stops != 1 || vr_pose_net_status(ticks).recent_pose) return 22;
    ticks += 124;
    move(.01f, command, 0);
    if (pose_stops != 1) return 23;
    ++ticks;
    move(.01f, command, 0);
    ticks += 125;
    move(.01f, command, 0);
    if (pose_stops != 2 || stock_moves != 4) return 24;
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    if (!vr_pose_net_status(ticks).recent_pose) return 25;
    puts("Inactive movement stops the pose stream, retries once, and permits the next live pose.");
    refdef(&camera);
    ++ticks;
    vr_desktop_swap(NULL, stock_swap);
    if (pose_stops_at_swap != 3 || viewer_subscriptions != 2 ||
        vr_pose_net_status(ticks).recent_pose) return 26;
    puts("The spectator view stops sending before the swap even with no movement callback.");

    ticks += 250;
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    if (!vr_pose_net_status(ticks).recent_pose) return 27;
    share();
    if (reliable_stops != 1 || pose_stops != 3 || vr_pose_net_configured()) return 28;

    share();
    vr_pose_net_accept_capability(ticks, 4);
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    reject_reliable_stop = true;
    share();
    if (reliable_stops != 2 || pose_stops != 4 || vr_pose_net_configured()) return 29;
    unsigned opted_out = sends;
    ticks += 250;
    move(.01f, command, 0);
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    if (sends != opted_out || pose_stops != 4) return 30;

    share();
    vr_pose_net_accept_capability(ticks, 4);
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    ticks += 650;
    share();
    if (reliable_stops != 2 || pose_stops != 4 || vr_pose_net_configured()) return 31;
    puts("Explicit opt-out uses a reliable stop, falls back when the queue refuses it, and sends no further poses.");

    share();
    refdef(&camera);
    ticks += 300;
    vr_desktop_swap(NULL, stock_swap);
    vr_pose_net_accept_capability(ticks, 4);
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    if (viewer_subscriptions != 3 || !vr_pose_net_status(ticks).recent_pose) return 32;
    reject_unreliable_stop = reject_viewer_stop = true;
    unsigned prior_viewer_stops = viewer_stops, prior_viewer_attempts = viewer_stop_attempts;
    share();
    if (reliable_stops != 3 || pose_stops != 4 || viewer_stops != prior_viewer_stops ||
        viewer_stop_attempts != prior_viewer_attempts + 1 || vr_pose_net_configured()) return 33;
    reject_reliable_stop = reject_unreliable_stop = reject_viewer_stop = false;
    ticks += 249;
    vr_desktop_swap(NULL, stock_swap);
    if (reliable_stops != 3 || viewer_stop_attempts != prior_viewer_attempts + 1) return 34;
    ++ticks;
    vr_desktop_swap(NULL, stock_swap);
    if (reliable_stops != 4 || pose_stops != 4 || viewer_stops != prior_viewer_stops + 1 ||
        viewer_stop_attempts != prior_viewer_attempts + 2 || vr_pose_net_configured()) return 35;
    opted_out = sends;
    ticks += 250;
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist);
    vr_desktop_swap(NULL, stock_swap);
    if (sends != opted_out || reliable_stops != 4) return 36;
    puts("Combined opt-out retries both refused stops without resuming pose sharing.");
    return 0;
}
