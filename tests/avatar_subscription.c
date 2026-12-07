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
static char previous_command[40];
static char first_command[40];
static char second_command[40];
static Uint32 capability_time;
static unsigned capability_version;
typedef int (*TextMessage)(const char *, int, void *);
static TextMessage receive_pose;

typedef struct {
    int index, player;
    unsigned char before_origin[0xb48 - 2*sizeof(int)];
    float origin[3];
    float angles[3];
} Entity;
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
    } bones[8];
} StudioModel;

static const StudioModel model = {
    .magic = 0x54534449u, .version = 10, .length = sizeof(StudioModel),
    .count = 8, .bones_offset = 244,
    .bones = {
        {.name = "Bip01 R Arm1", .parent = -1},
        {.name = "Bip01 R Arm2", .parent = 0},
        {.name = "Bip01 R Hand", .parent = 1},
        {.name = "Bip01 L Arm1", .parent = -1},
        {.name = "Bip01 L Arm2", .parent = 3},
        {.name = "Bip01 L Hand", .parent = 4},
        {.name = "Bip01 Head", .parent = 7},
        {.name = "Bip01 Spine", .parent = -1},
    },
};
static VrBoneMatrix stock[] = {
    {{{1,0,0,0}, {0,1,0,0}, {0,0,1,15}}},
    {{{1,0,0,12}, {0,1,0,0}, {0,0,1,15}}},
    {{{1,0,0,22}, {0,1,0,0}, {0,0,1,15}}},
    {{{1,0,0,0}, {0,1,0,-4}, {0,0,1,15}}},
    {{{1,0,0,12}, {0,1,0,-4}, {0,0,1,15}}},
    {{{1,0,0,22}, {0,1,0,-4}, {0,0,1,15}}},
    {{{0,0,1,0}, {0,1,0,0}, {-1,0,0,35}}},
    {{{1,0,0,0}, {0,1,0,0}, {0,0,1,29}}},
};
static VrBoneMatrix world[8], light[8], drawn[8], drawn_light[8];
static const StudioApi *wrapped;
static Entity remote = {.index = 2, .player = 1};
static unsigned char weapon[0xb60];
static bool drawing_weapon;
static VrViewmodelPose drawn_viewmodel;
static float drawn_angles[3], drawn_hand;
static struct ViewmodelCvar {
    const char *name, *string;
    int flags;
    float value;
} hand_cvar = {"cl_righthand", "0.25", 7, .25f};
static bool has_hand_cvar;
static unsigned hand_regs;

Uint32 SDLCALL SDL_GetTicks(void) { return ticks; }
Uint64 SDLCALL SDL_GetPerformanceCounter(void) { return ticks; }
bool vr_pose_net_peer(void) { return configured_peer; }
void vr_pose_net_accept_capability(uint32_t now, unsigned version)
{
    capability_time = now;
    capability_version = version;
}

static struct ViewmodelCvar *find_cvar(const char *name)
{
    return has_hand_cvar && !strcmp(name, "cl_righthand") ? &hand_cvar : NULL;
}

static struct ViewmodelCvar *register_cvar(const char *name, const char *value, int flags)
{
    if (flags || strcmp(name, "cl_righthand") || strcmp(value, "0")) return NULL;
    ++hand_regs;
    has_hand_cvar = true;
    return &hand_cvar;
}

static int add_command(const char *name, void (*callback)(void))
{
    if (strcmp(name, "svenvr_avatar") != 0) return 0;
    toggle = callback;
    return 1;
}

static int server_command(const char *command)
{
    ++commands;
    memcpy(first_command, second_command, sizeof(first_command));
    memcpy(second_command, previous_command, sizeof(second_command));
    memcpy(previous_command, last_command, sizeof(previous_command));
    snprintf(last_command, sizeof(last_command), "%s", command);
    return 1;
}

static int hook_message(const char *name, TextMessage callback)
{
    if (strcmp(name, "TextMsg") != 0) return 0;
    receive_pose = callback;
    return 1;
}

static const Entity *current_entity(void)
{
    return drawing_weapon ? (const void *)weapon : &remote;
}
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

static int draw_model(int flags)
{
    memcpy(&drawn_viewmodel, weapon + 0xb48, sizeof(drawn_viewmodel));
    memcpy(drawn_angles, weapon + 0x2cc, sizeof(drawn_angles));
    drawn_hand = hand_cvar.value;
    return flags;
}

static int load_studio(int version, void **interface, const void *engine)
{
    static const StudioInterface studio = {
        .version = 1, .draw_model = draw_model, .draw_player = draw_player
    };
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
    for (unsigned bone = 0; bone < sizeof(stock)/sizeof(stock[0]); ++bone)
        for (unsigned axis = 0; axis < 3; ++axis) {
            world[bone].row[axis][3] += remote.origin[axis];
            light[bone].row[axis][3] += remote.origin[axis];
        }
    studio->draw_player(1, &state);
}

static void deliver_pose(char version, const char *text)
{
    char message[112];
    int n = snprintf(message, sizeof(message), "%cSVIK%c %s", 2, version, text);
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
        void *before_register[14];
        struct ViewmodelCvar *(*register_var)(const char *, const char *, int);
        void *before_add[2];
        int (*add_command)(const char *, void (*)(void));
        int (*hook_message)(const char *, TextMessage);
        int (*server_command)(const char *);
        void *before_find[52];
        struct ViewmodelCvar *(*find_var)(const char *);
        void *remaining[61];
    } api = {.register_var = register_cvar, .find_var = find_cvar, .add_command = add_command, .hook_message = hook_message, .server_command = server_command};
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
    if (commands != 4 || strcmp(first_command, ".svenvrwatch 2 10000") ||
        strcmp(second_command, ".svenvrwatch 3 10000") ||
        strcmp(previous_command, ".svenvrwatch 4 10000") || strcmp(last_command, ".svenvrwatch 5 10000")) return 4;
    vr_avatar_reset();
    poll(false);
    if (commands != 4) return 5;
    poll(true);
    if (commands != 8 || strcmp(first_command, ".svenvrwatch 2 10600") ||
        strcmp(last_command, ".svenvrwatch 5 10600")) return 6;

    configured_peer = false;
    poll(true);
    poll(true);
    if (commands != 8) return 7;
    configured_peer = true;
    poll(false);
    if (commands != 8) return 8;
    poll(true);
    if (commands != 12 || strcmp(first_command, ".svenvrwatch 2 11800") ||
        strcmp(last_command, ".svenvrwatch 5 11800")) return 9;

    StudioApi engine = {.current_entity = current_entity, .bone_transform = bone_transform,
        .light_transform = light_transform, .set_header = set_header, .draw_points = draw_points};
    void *interface = NULL;
    if (!receive_pose || !vr_avatar_studio_interface(load_studio, 1, &interface, &engine, true))
        return 11;
    const StudioInterface *studio = interface;
    char capability[] = "\002SVCP2";
    receive_pose("TextMsg", sizeof(capability), capability);
    if (capability_time != ticks || capability_version != 2) return 26;
    capability[5] = '3';
    receive_pose("TextMsg", sizeof(capability), capability);
    if (capability_time != ticks || capability_version != 3) return 31;
    deliver_pose('1', "10600 2 7 1 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 12;
    deliver_pose('1', "11800 2 7 1 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f ||
        memcmp(drawn, drawn_light, sizeof(drawn)) || memcmp(world, stock, sizeof(stock)) ||
        memcmp(light, stock, sizeof(stock))) return 13;

    /* Upgrade an active sender's world-space stream without interpolating
       from its world coordinates to its new local offsets. */
    remote.origin[0] = 1000.25f;
    deliver_pose('2', "11800 2 7 2 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[2].row[0][3] - 1008.25f) > .01f ||
        fabsf(drawn[2].row[2][3] - 26) > .01f) return 20;
    /* A delayed sample follows the current interpolated entity, including
       its fractional position, while corrupt offsets are ignored. */
    remote.origin[0] += 18.5f;
    remote.origin[1] = -11.75f;
    deliver_pose('2', "11800 2 7 3 2 0 0 0 0 80 80 26");
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[0][3] - 1026.75f) > .01f ||
        fabsf(drawn[2].row[1][3] + 3.75f) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f ||
        fabsf(length_between(1, 2) - 10) > .01f ||
        memcmp(drawn, drawn_light, sizeof(drawn))) return 21;
    remote.origin[0] = remote.origin[1] = 0;
    deliver_pose('2', "11800 2 7 3 3 0 8 -8 26 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[5].row[2][3] - 26) > .01f) return 22;
    ticks += 85;
    deliver_pose('2', "11800 2 7 4 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[5].row[2][3] - 26) > .01f) return 23;
    ticks += 55;
    deliver_pose('2', "11800 2 7 5 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[5].row[2][3] - 20.5f) > .01f ||
        fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(3, 4) - 12) > .01f ||
        fabsf(length_between(4, 5) - 10) > .01f) return 24;
    ticks += 55;
    simulate_render(studio);
    if (memcmp(&drawn[3], &stock[3], 3 * sizeof(*stock)) ||
        fabsf(drawn[2].row[2][3] - 26) > .01f) return 25;
    VrBoneMatrix without_twist = drawn[2];
    deliver_pose('3', "11800 2 7 6 2 0 0 0 0 8 8 26 0 90");
    ticks += 85;
    simulate_render(studio);
    if (!memcmp(&without_twist, &drawn[2], sizeof(without_twist)) ||
        fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(1, 2) - 10) > .01f) return 27;
    deliver_pose('3', "11800 2 7 7 2 60 0 0 0 8 8 26 0 90");
    simulate_render(studio);
    if (memcmp(&drawn[6], &stock[6], sizeof(*stock))) return 28;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[6].row[0][2] - .5f) > .001f ||
        fabsf(drawn[6].row[1][2] - .8660254f) > .001f ||
        fabsf(drawn[6].row[2][3] - stock[6].row[2][3]) > .001f ||
        fabsf(length_between(1, 2) - 10) > .01f ||
        memcmp(drawn, drawn_light, sizeof(drawn)) || memcmp(world, stock, sizeof(stock)))
        return 29;
    remote.angles[1] = 175;
    deliver_pose('2', "11800 2 7 8 2 175 0 0 0 8 8 26");
    ticks += 85;
    deliver_pose('2', "11800 2 7 9 2 -175 0 0 0 8 8 26");
    ticks += 42;
    simulate_render(studio);
    if (drawn[6].row[0][2] > -.999f || fabsf(drawn[6].row[1][2]) > .01f)
        return 30;
    remote.angles[1] = 0;
    deliver_pose('4', "11800 2 7 10 2 0 0 0 0 8 8 26 0 0 30 -30");
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f ||
        fabsf(drawn[6].row[1][0] + .5f) > .001f ||
        fabsf(drawn[6].row[2][3] - stock[6].row[2][3]) > .001f ||
        fabsf(length_between(1, 2) - 10) > .01f) return 32;
    deliver_pose('4', "11800 2 7 11 2 0 0 0 0 8 8 26 0 0 -91 0");
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f) return 33;
    deliver_pose('4', "11800 2 7 11 0 0 0 0 0 0 0 0 0 0 30 -30");
    ticks += 111;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f ||
        memcmp(&drawn[0], &stock[0], 6 * sizeof(*stock))) return 34;
    ticks += 351;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 14;

    toggle();
    vr_avatar_reset();
    poll(true);
    if (commands != 13 || strcmp(last_command, ".svenvrwatch 0")) return 10;

    unsetenv("SVENVR_POSE_SERVER");
    vr_avatar_prepare_engine(&api, 7);
    if (!vr_avatar_studio_interface(load_studio, 1, &interface, &engine, true)) return 15;
    studio = interface;
    VrViewmodelPose pose = {{15, 8, 3}, {10, 90, -15}};
    VrViewmodelPose stock_pose = {{8, 2, 20}, {0, 45, 0}};
    float stock_angles[] = {1, 46, 2};
    memcpy(weapon + 0xb48, &stock_pose, sizeof(stock_pose));
    memcpy(weapon + 0x2cc, stock_angles, sizeof(stock_angles));
    vr_avatar_bind_viewmodel(&api, 7, false);
    if (hand_regs) return 35;
    vr_avatar_bind_viewmodel(&api, 7, true);
    vr_avatar_bind_viewmodel(&api, 7, true);
    if (hand_regs != 1) return 36;
    vr_avatar_set_viewmodel(weapon, &pose, true);
    if (studio->draw_model(1) != 1 || memcmp(&drawn_viewmodel, &stock_pose, sizeof(stock_pose)) || drawn_hand != .25f)
        return 16;
    drawing_weapon = true;
    if (studio->draw_model(2) != 2 || memcmp(&drawn_viewmodel, &stock_pose, sizeof(stock_pose)) || drawn_hand != .25f)
        return 17;
    for (unsigned eye = 0; eye < 2; ++eye) {
        if (studio->draw_model(1) != 1 || memcmp(&drawn_viewmodel, &pose, sizeof(pose)) ||
            memcmp(drawn_angles, pose.angles, sizeof(drawn_angles)) ||
            memcmp(weapon + 0xb48, &stock_pose, sizeof(stock_pose)) ||
            memcmp(weapon + 0x2cc, stock_angles, sizeof(stock_angles)) ||
            drawn_hand != 1 || hand_cvar.value != .25f || strcmp(hand_cvar.string, "0.25") || hand_cvar.flags != 7)
            return 18;
    }
    vr_avatar_set_viewmodel(weapon, &pose, false);
    if (studio->draw_model(1) != 1 || drawn_hand != 0 || hand_cvar.value != .25f) return 37;
    vr_avatar_hide_viewmodel(weapon);
    drawn_hand = -1;
    if (studio->draw_model(1) != 1 || drawn_hand != -1 || hand_cvar.value != .25f) return 38;
    if (studio->draw_model(3) != 2 || drawn_hand != .25f) return 39;
    vr_avatar_hide_viewmodel(NULL);
    vr_avatar_set_viewmodel(NULL, NULL, false);
    if (studio->draw_model(1) != 1 || memcmp(&drawn_viewmodel, &stock_pose, sizeof(stock_pose)))
        return 19;
    return 0;
}
