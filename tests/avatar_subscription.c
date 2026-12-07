#include "avatar.h"
#include "avatar_ik.h"
#include "pose_net.h"
#include <SDL_timer.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void (*toggle)(void);
static bool configured_peer;
static Uint32 ticks;
static unsigned commands;
static char last_command[40];
typedef int (*TextMessage)(const char *, int, void *);
static TextMessage receive_pose;

typedef struct { int index, player; } Entity;
typedef struct {
    void *before_entity[6];
    const Entity *(*current_entity)(void);
    void *before_transforms[9];
    VrBoneMatrix *(*bone_transform)(void);
    VrBoneMatrix *(*light_transform)(void);
    void *before_points[7];
    void (*draw_points)(void);
    void *before_header[9];
    void (*set_header)(const void *);
    void *remaining[11];
} StudioApi;
typedef struct { int type, number; } Player;
typedef struct {
    int version;
    int (*draw_model)(int);
    int (*draw_player)(int, Player *);
} StudioInterface;
typedef struct {
    uint32_t magic;
    int version;
    char name[64];
    int length;
    float bounds[15];
    int flags, count, bones_offset;
    unsigned char before_bones[96];
    struct {
        char name[32];
        int parent;
        unsigned char remaining[76];
    } bones[3];
} StudioModel;

static const StudioModel model = {
    .magic = 0x54534449u, .version = 10, .length = sizeof(StudioModel),
    .count = 3, .bones_offset = 244,
    .bones = {
        {.name = "Bip01 R Arm1", .parent = -1},
        {.name = "Bip01 R Arm2", .parent = 0},
        {.name = "Bip01 R Hand", .parent = 1},
    },
};
static VrBoneMatrix stock[] = {
    {{{1,0,0,0}, {0,1,0,0}, {0,0,1,15}}},
    {{{1,0,0,12}, {0,1,0,0}, {0,0,1,15}}},
    {{{1,0,0,22}, {0,1,0,0}, {0,0,1,15}}},
};
static VrBoneMatrix world[3], light[3], drawn[3], drawn_light[3];
static const StudioApi *wrapped;
static const Entity remote = {2, 1};

Uint32 SDLCALL SDL_GetTicks(void) { return ticks; }
Uint64 SDLCALL SDL_GetPerformanceCounter(void) { return ticks; }
bool vr_pose_net_peer(void) { return configured_peer; }

static int add_command(const char *name, void (*callback)(void))
{
    if (strcmp(name, "svenvr_avatar") != 0) return 0;
    toggle = callback;
    return 1;
}

static int server_command(const char *command)
{
    ++commands;
    snprintf(last_command, sizeof(last_command), "%s", command);
    return 1;
}

static int hook_message(const char *name, TextMessage callback)
{
    if (strcmp(name, "TextMsg") != 0) return 0;
    receive_pose = callback;
    return 1;
}

static const Entity *current_entity(void) { return &remote; }
static VrBoneMatrix *bone_transform(void) { return world; }
static VrBoneMatrix *light_transform(void) { return light; }
static void set_header(const void *header) { (void)header; }
static void draw_points(void)
{
    memcpy(drawn, world, sizeof(drawn));
    memcpy(drawn_light, light, sizeof(drawn_light));
}

static int draw_player(int flags, Player *state)
{
    (void)flags;
    (void)state;
    wrapped->set_header(&model);
    wrapped->draw_points();
    return 1;
}

static int load_studio(int version, void **interface, const void *engine)
{
    static const StudioInterface studio = {.version = 1, .draw_player = draw_player};
    if (version != 1) return 0;
    wrapped = engine;
    *interface = (void *)&studio;
    return 1;
}

static float length_between(unsigned a, unsigned b)
{
    return hypotf(hypotf(drawn[a].row[0][3] - drawn[b].row[0][3],
        drawn[a].row[1][3] - drawn[b].row[1][3]), drawn[a].row[2][3] - drawn[b].row[2][3]);
}

static void simulate_render(const StudioInterface *studio)
{
    Player state = {.number = remote.index};
    memcpy(world, stock, sizeof(world));
    memcpy(light, stock, sizeof(light));
    studio->draw_player(1, &state);
}

static void deliver_pose(const char *text)
{
    char message[112];
    int n = snprintf(message, sizeof(message), "%cSVIK1 %s", 2, text);
    receive_pose("TextMsg", n + 1, message);
}

static void poll(bool in_world)
{
    ticks += 300;
    vr_avatar_poll(in_world);
}

int main(void)
{
    struct {
        void *before_add[17];
        int (*add_command)(const char *, void (*)(void));
        int (*hook_message)(const char *, TextMessage);
        int (*server_command)(const char *);
        void *remaining[114];
    } api = {.add_command = add_command, .hook_message = hook_message, .server_command = server_command};
    if (setenv("SVENVR_POSE_SERVER", "127.0.0.1:27137", 1) != 0) return 1;
    const void *wrapped_engine = vr_avatar_prepare_engine(&api, 7);
    int (*hook_text)(const char *, TextMessage);
    memcpy(&hook_text, (const unsigned char *)wrapped_engine + 18 * sizeof(void *), sizeof(hook_text));
    hook_text("TextMsg", NULL);
    vr_avatar_init();
    if (!toggle) return 2;
    toggle();
    if (commands) return 3;

    configured_peer = true;
    toggle();
    if (commands != 1 || strcmp(last_command, ".svenvrwatch 2 10000")) return 4;
    vr_avatar_reset();
    poll(false);
    if (commands != 1) return 5;
    poll(true);
    if (commands != 2 || strcmp(last_command, ".svenvrwatch 2 10600")) return 6;

    configured_peer = false;
    poll(true);
    poll(true);
    if (commands != 2) return 7;
    configured_peer = true;
    poll(false);
    if (commands != 2) return 8;
    poll(true);
    if (commands != 3 || strcmp(last_command, ".svenvrwatch 2 11800")) return 9;

    StudioApi engine = {.current_entity = current_entity, .bone_transform = bone_transform,
        .light_transform = light_transform, .set_header = set_header, .draw_points = draw_points};
    void *interface = NULL;
    if (!receive_pose || !vr_avatar_studio_interface(load_studio, 1, &interface, &engine))
        return 11;
    const StudioInterface *studio = interface;
    deliver_pose("10600 2 7 1 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 12;
    deliver_pose("11800 2 7 1 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f ||
        memcmp(drawn, drawn_light, sizeof(drawn)) || memcmp(world, stock, sizeof(stock)) ||
        memcmp(light, stock, sizeof(stock))) return 13;
    ticks += 351;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 14;

    toggle();
    vr_avatar_reset();
    poll(true);
    if (commands != 4 || strcmp(last_command, ".svenvrwatch 0")) return 10;
    return 0;
}
