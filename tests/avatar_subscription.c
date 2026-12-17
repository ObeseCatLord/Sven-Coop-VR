#include "avatar.h"
#include "avatar_ik.h"
#include "pose_net.h"
#include "pose_wire.h"
#include "studio_reference.h"
#include <SDL_timer.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET TestSocket;
#define TestInvalidSocket INVALID_SOCKET
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int TestSocket;
#define TestInvalidSocket (-1)
#define close_socket close
#endif
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void (*toggle)(void);
typedef enum { WaveIPv4, WaveListen, WaveSteam, WaveManual } WavePeer;
static bool configured_peer;
static WavePeer wave_peer;
static const char *level = "maps/svencoop1.bsp";

static unsigned level_queries;
static const char *level_name(void) { ++level_queries; return level; }
static Uint32 ticks;
static Uint64 performance_counter_override;
static unsigned commands;
static int refused_mode = -1, refused_nonce;
static unsigned unsubscribe_attempts, refused_unsubscribes;
static unsigned compact_commands;
static int compact_nonce, confirmation_nonce;
static char last_command[40];
static char previous_command[40];
static char oldest_command[40];
static char earliest_command[40], mode2_command[40];
static char first_command[40];
static char second_command[40];

typedef int (*TextMessage)(const char *, int, void *);
static TextMessage receive_pose, receive_init_hud, receive_weapon, receive_flashlight, receive_damage, receive_geiger;
typedef struct {
    int flags, entity_index;
    unsigned char reserved[40];
    float damage, unused_fparam;
    int pitch;
} EventArgs;
typedef void (*EventCallback)(EventArgs *);
static EventCallback receive_shot, receive_gauss, receive_gauss_spin, receive_unwrapped_event;
static EventArgs *last_shot;

typedef struct {
    int index, player;
    unsigned char before_mode[0x2f8 - 2*sizeof(int)];
    uint32_t render_mode;
    int32_t render_amount;
    unsigned char before_origin[0xb48 - 0x300];
    float origin[3];
    float angles[3];
} Entity;
typedef struct {
    void *before_extradata[4];
    const void *(*model_extradata)(const void *);
    const void *(*get_model_by_index)(int index);
    const Entity *(*current_entity)(void);
    void *before_transforms[9];
    VrBoneMatrix *(*bone_transform)(void);
    VrBoneMatrix *(*light_transform)(void);
    void *alias_transform;
    const VrBoneMatrix *(*rotation_matrix)(void);
    void (*setup_model)(int, void **, void **);
    void *before_points[4];
    void (*draw_points)(void);
    void *before_remap[4];
    void (*set_remap_colors)(int, int);
    void *before_header[4];
    void (*set_header)(const void *);
    void *remaining[11];
} StudioApi;
typedef struct {
    int type, number;
    unsigned char before_weapon_model[0xb4 - 2*sizeof(int)];
    int weapon_model;
} Player;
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
    uint32_t submodel[28], mesh[5];
    float vertices[3][3], normal[3];
    uint8_t vertex_bones[3], normal_bone;
    int16_t commands[14];
} StudioModel;

#define MODEL_OFFSET(field) offsetof(StudioModel, field)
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
    .submodel = {
        [18] = 1, [19] = MODEL_OFFSET(mesh), [20] = 3,
        [21] = MODEL_OFFSET(vertex_bones), [22] = MODEL_OFFSET(vertices),
        [23] = 1, [24] = MODEL_OFFSET(normal_bone), [25] = MODEL_OFFSET(normal),
    },
    .mesh = {1, MODEL_OFFSET(commands)},
    .vertices = {{0,0,0}, {1,0,0}, {0,1,0}},
    .normal = {0,0,1},
    .vertex_bones = {2,2,2},
    .commands = {3, 0,0,0,0, 1,0,0,0, 2,0,0,0, 0},
};
#undef MODEL_OFFSET
static const StudioModel *player_model = &model;
static VrStudioFrame captured;
static StudioModel attached_model;
static const char attached_name[] = "models/p_fixture.mdl";
static const void *current_header;
static const StudioReference *reference_draw, *reference_held;
static const char *reference_held_name;
static VrBoneMatrix held_observed[VR_STUDIO_BONES];
static uint32_t player_vertices;
static VrBoneMatrix reference_world[VR_STUDIO_BONES], reference_light[VR_STUDIO_BONES];
static VrBoneMatrix reference_observed[VR_STUDIO_BONES];
static VrBoneMatrix attached_drawn[8], attached_stock[8];
static bool render_attachment, attachment_restored;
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
static VrBoneMatrix weapon_root;
static const StudioApi *wrapped;
static Entity remote = {.index = 2, .player = 1};
static unsigned char weapon[0xb60];
static bool drawing_weapon;
static float fixture_wrist_side = 4;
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
Uint64 SDLCALL SDL_GetPerformanceCounter(void) { return performance_counter_override ? performance_counter_override : ticks; }
typedef struct {
    int type;
    unsigned char ip[4], unused[16];
    uint32_t steam_id_low, steam_id_high;
    unsigned char padding[2];
    uint16_t port;
} NetAddress;

typedef struct {
    int connected;
    NetAddress local, remote;
    unsigned char remaining[64];
} NetStatus;

static uint16_t connection_port;
static TestSocket sender_socket = TestInvalidSocket;
static bool reject_next_pose;

static void connection_status(NetStatus *out)
{
    *out = (NetStatus){.connected = configured_peer,
        .remote = {.type = 3, .ip = {127, 0, 0, 1}, .port = connection_port}};
    if (wave_peer == WaveListen) out->remote = (NetAddress){.type = 1};
    if (wave_peer == WaveSteam)
        out->remote = (NetAddress){.type = 7, .steam_id_low = 24691357, .steam_id_high = 0x01100001};
}

static int send_unreliable(const char *command)
{
    if (reject_next_pose && !strncmp(command, ".svenvrpose 4 ", 14)) {
        reject_next_pose = false;
        return 0;
    }
    if (sender_socket == TestInvalidSocket) return 1;
    int length = (int)strlen(command) + 1;
    return send(sender_socket, command, length, 0) == length;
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
    int mode, nonce;
    if (!strcmp(command, ".svenvrwatch 0")) {
        ++unsubscribe_attempts;
        if (refused_unsubscribes) {
            --refused_unsubscribes;
            return 0;
        }
    }
    if (sscanf(command, ".svenvrwatch %d %d", &mode, &nonce) == 2 && mode == refused_mode) {
        refused_nonce = nonce;
        refused_mode = -1;
        return 0;
    }
    /* Keep counting the legacy chain separately to verify older relays still work. */
    if (sscanf(command, ".svenvrwatch 10 %d", &compact_nonce) == 1) {
        ++compact_commands;
        return 1;
    }
    if (sscanf(command, ".svenvrwatch 11 %d", &confirmation_nonce) == 1) return 1;
    ++commands;
    memcpy(mode2_command, earliest_command, sizeof(mode2_command));
    memcpy(earliest_command, oldest_command, sizeof(earliest_command));
    memcpy(oldest_command, first_command, sizeof(oldest_command));
    memcpy(first_command, second_command, sizeof(first_command));
    memcpy(second_command, previous_command, sizeof(second_command));
    memcpy(previous_command, last_command, sizeof(previous_command));
    snprintf(last_command, sizeof(last_command), "%s", command);
    return 1;
}

static int hook_message(const char *name, TextMessage callback)
{
    if (!strcmp(name, "TextMsg")) receive_pose = callback;
    else if (!strcmp(name, "InitHUD")) receive_init_hud = callback;
    else if (!strcmp(name, "CurWeapon")) receive_weapon = callback;
    else if (!strcmp(name, "Flashlight")) receive_flashlight = callback;
    else if (!strcmp(name, "Damage")) receive_damage = callback;
    else if (!strcmp(name, "Geiger")) receive_geiger = callback;
    else return 0;
    return 1;
}

static int stock_init_hud(const char *name, int size, void *data)
{
    return !strcmp(name, "InitHUD") && !size && !data ? 29 : 0;
}

static int stock_text(const char *name, int size, void *data)
{
    return !strcmp(name, "TextMsg") && size > 0 && data ? 23 : 0;
}

static int stock_weapon(const char *name, int size, void *data)
{
    return !strcmp(name, "CurWeapon") && size >= 0 && data ? 17 : 0;
}

static int stock_flashlight(const char *name, int size, void *data)
{
    return !strcmp(name, "Flashlight") && size >= 0 && data ? 19 : 0;
}

static const void *local_player(void)
{
    static const Entity player = {.index = 1};
    return &player;
}

static void hook_event(const char *name, EventCallback callback)
{
    if (!strcmp(name, "events/shotgun1.sc")) receive_shot = callback;
    else if (!strcmp(name, "events/gauss.sc")) receive_gauss = callback;
    else if (!strcmp(name, "events/gaussspin.sc")) receive_gauss_spin = callback;
    else receive_unwrapped_event = callback;
}

static void stock_shot(EventArgs *args)
{
    last_shot = args;
}

static int stock_damage(const char *name, int size, void *data)
{
    return !strcmp(name, "Damage") && size == 18 && data ? 21 : 0;
}

static int stock_geiger(const char *name, int size, void *data)
{
    return !strcmp(name, "Geiger") && size >= 0 && data ? 23 : 0;
}

static bool check_geiger_messages(void)
{
    unsigned char packet[2] = {25, 255};
    if (!receive_geiger || receive_geiger("Geiger", 1, packet) != 23 ||
        vr_avatar_take_feedback().geiger_range != 100) return false;
    if (receive_geiger("Geiger", sizeof(packet), packet) != 23 ||
        vr_avatar_take_feedback().geiger_range != 100) return false;
    vr_avatar_reset_local_hud();
    if (vr_avatar_take_feedback().geiger_range) return false;
    receive_geiger("Geiger", 1, packet + 1);
    if (vr_avatar_take_feedback().geiger_range != 1020) return false;
    unsigned char dead[11] = {0, 255, 255};
    receive_weapon("CurWeapon", sizeof(dead), dead);
    return !vr_avatar_take_feedback().geiger_range;
}

static bool check_gameplay_feedback(void (*hook)(const char *, EventCallback))
{
    EventArgs remote = {.entity_index = 2}, local = {.entity_index = 1};
    hook("events/shotgun1.sc", stock_shot);
    hook("events/gauss.sc", stock_shot);
    hook("events/gaussspin.sc", stock_shot);
    hook("events/minigun.sc", stock_shot);
    if (!receive_shot || receive_shot == stock_shot || receive_unwrapped_event != stock_shot)
        return false;
    receive_shot(&remote);
    if (last_shot != &remote || vr_avatar_take_feedback().shot) return false;
    receive_shot(&local);
    if (last_shot != &local || vr_avatar_take_feedback().shot != VrShotShotgun ||
        vr_avatar_take_feedback().shot) return false;

    if (!receive_gauss_spin || !receive_gauss || receive_gauss_spin == stock_shot ||
        receive_gauss == stock_shot) return false;
    local.pitch = remote.pitch = 110;
    receive_gauss_spin(&remote);
    if (last_shot != &remote || vr_avatar_take_feedback().gauss_charging) return false;
    receive_gauss_spin(&local);
    receive_gauss(&remote);
    if (!vr_avatar_take_feedback().gauss_charging || last_shot != &remote) return false;
    receive_gauss(&local);
    VrGameplayFeedback stop = vr_avatar_take_feedback();
    if (stop.gauss_charging || stop.shot || last_shot != &local) return false;
    receive_gauss_spin(&local);
    local.damage = 125;
    receive_gauss(&local);
    VrGameplayFeedback fire = vr_avatar_take_feedback();
    if (fire.gauss_charging || fire.shot != VrShotGauss) return false;
    receive_gauss_spin(&local);
    Uint32 spin_ticks = ticks;
    ticks += 750;
    bool still_spinning = vr_avatar_take_feedback().gauss_charging;
    ticks = spin_ticks;
    if (still_spinning) return false;
    receive_gauss_spin(&local);
    unsigned char dead[11] = {0, 255, 255};
    receive_weapon("CurWeapon", sizeof(dead), dead);
    if (vr_avatar_take_feedback().gauss_charging) return false;

    unsigned char packet[18] = {99, 10, 1, 0, 0, 0, 0x80, 0xff, 0xff, 0xff, 8, 1};
    if (!receive_damage || receive_damage("Damage", sizeof(packet), packet) != 21) return false;
    packet[1] = 5;
    receive_damage("Damage", sizeof(packet), packet);
    VrGameplayFeedback damage = vr_avatar_take_feedback();
    if (damage.damage != 10 || damage.damage_origin[0] != -16 || damage.damage_origin[1] != 33 ||
        damage.damage_origin[2] != 0) return false;

    receive_damage("Damage", sizeof(packet)-1, packet);
    packet[1] = 0;
    receive_damage("Damage", sizeof(packet), packet);
    if (vr_avatar_take_feedback().damage) return false;

    receive_shot(&local);
    Uint32 saved_ticks = ticks;
    ticks += 251;
    VrGameplayFeedback expired = vr_avatar_take_feedback();
    ticks = saved_ticks;
    if (expired.shot) return false;
    receive_shot(&local);
    vr_avatar_reset_local_hud();
    return !vr_avatar_take_feedback().shot;
}

static bool check_flashlight_messages(void)
{
    unsigned char message[] = {1, 80};
    if (!receive_flashlight || receive_flashlight("Flashlight", sizeof(message), message) != 19 ||
        !vr_avatar_flashlight_on()) return false;
    message[0] = 0;
    receive_flashlight("Flashlight", sizeof(message)-1, message);
    if (!vr_avatar_flashlight_on()) return false;
    receive_flashlight("Flashlight", sizeof(message), message);
    return !vr_avatar_flashlight_on();
}

static bool check_weapon_messages(void)
{
    unsigned char message[11] = {1, 1, 2};
    if (!receive_weapon || receive_weapon("CurWeapon", sizeof(message), message) != 17 ||
        vr_avatar_active_weapon() != 513) return false;
    message[0] = 2;
    message[1] = 1;
    message[2] = 0;
    receive_weapon("CurWeapon", sizeof(message), message);
    if (vr_avatar_active_weapon() != 513) return false;
    message[0] = 1;
    receive_weapon("CurWeapon", sizeof(message)-1, message);
    if (vr_avatar_active_weapon() != 513) return false;
    receive_weapon("CurWeapon", sizeof(message), message);
    if (vr_avatar_active_weapon() != 1) return false;
    message[1] = message[2] = 255;
    receive_weapon("CurWeapon", sizeof(message), message);
    return vr_avatar_active_weapon() == 0;
}

static const Entity *current_entity(void)
{
    return drawing_weapon ? (const void *)weapon : &remote;
}
static VrBoneMatrix *bone_transform(void) { return reference_draw ? reference_world : world; }
static VrBoneMatrix *light_transform(void) { return reference_draw ? reference_light : light; }
static const VrBoneMatrix *rotation_matrix(void) { return &weapon_root; }
static void set_header(const void *header) { current_header = header; }
static const void *model_extradata(const void *name)
{
    if (name == attached_name) return &attached_model;
    return reference_held && name == reference_held_name ? reference_held->data : NULL;
}
static const void *get_model_by_index(int index)
{
    if (index == 41) return attached_name;
    return reference_held && index == 42 ? reference_held_name : NULL;
}
static int stock_top, stock_bottom;
static void stock_remap_colors(int top, int bottom)
{
    stock_top = top;
    stock_bottom = bottom;
}

static void setup_model(int part, void **bodypart, void **submodel)
{
    if (bodypart) *bodypart = NULL;
    if (!submodel) return;
    if (reference_draw) {
        *submodel = (void *)vr_studio_body_model(reference_draw->data, reference_draw->length, (unsigned)part, 0);
        return;
    }
    const StudioModel *header = current_header;
    *submodel = header ? (void *)header->submodel : NULL;
}

static void draw_points(void)
{
    if (reference_draw) {
        VrBoneMatrix *observed = reference_draw == reference_held ? held_observed : reference_observed;
        memcpy(observed, reference_world, reference_draw->count * sizeof(*reference_world));
    } else if (current_header == &attached_model) {
        memcpy(attached_drawn, world, sizeof(attached_drawn));
    } else {
        memcpy(drawn, world, sizeof(drawn));
        memcpy(drawn_light, light, sizeof(drawn_light));
    }
}

static void draw_reference_parts(const void *header)
{
    void *submodel = NULL;
    wrapped->set_header(header);
    for (unsigned part = 0; part < reference_draw->parts; ++part) {
        wrapped->setup_model((int)part, NULL, &submodel);
        wrapped->draw_points();
    }
}

static int draw_player(int flags, Player *state)
{
    (void)flags;
    void *submodel = NULL;
    if (reference_draw) {
        draw_reference_parts(reference_draw->data);
        player_vertices = captured.count;
        size_t length = reference_draw->count * sizeof(*reference_world);
        if (memcmp(reference_world, reference_draw->bones, length) ||
            memcmp(reference_light, reference_draw->bones, length)) return 0;
        if (reference_held && state && state->weapon_model) {
            const void *model = wrapped->get_model_by_index(state->weapon_model);
            const void *header = wrapped->model_extradata(model);
            reference_draw = reference_held;
            length = reference_held->count * sizeof(*reference_world);
            memcpy(reference_world, reference_held->bones, length);
            memcpy(reference_light, reference_held->bones, length);
            draw_reference_parts(header);
        }
        return 1;
    }
    wrapped->set_header(player_model);
    wrapped->setup_model(0, NULL, &submodel);
    wrapped->draw_points();
    if (state && state->weapon_model) {
        const void *name = wrapped->get_model_by_index(state->weapon_model);
        wrapped->set_header(wrapped->model_extradata(name));
        wrapped->setup_model(0, NULL, &submodel);
        memcpy(world, attached_stock, sizeof(world));
        memcpy(light, attached_stock, sizeof(light));
        wrapped->draw_points();
        attachment_restored = !memcmp(world, attached_stock, sizeof(world)) &&
            !memcmp(light, attached_stock, sizeof(light));
    }
    return 1;
}

static int draw_model(int flags)
{
    memcpy(&drawn_viewmodel, weapon + 0xb48, sizeof(drawn_viewmodel));
    memcpy(drawn_angles, weapon + 0x2cc, sizeof(drawn_angles));
    drawn_hand = hand_cvar.value;
    if (drawing_weapon && (flags & 1)) {
        const float *position = drawn_viewmodel.origin;
        weapon_root = (VrBoneMatrix){.row = {{1,0,0,position[0]},
            {0,1,0,position[1]}, {0,0,1,position[2]}}};
        world[2] = weapon_root;
        world[2].row[1][3] += fixture_wrist_side;
        draw_player(flags, NULL);
    }
    return flags;
}

static int load_studio(int version, void **studio_interface, const void *engine)
{
    static const StudioInterface studio = {
        .version = 1, .draw_model = draw_model, .draw_player = draw_player
    };
    if (version != 1) return 0;
    wrapped = engine;
    *studio_interface = (void *)&studio;
    return 1;
}

static bool check_scope_model(const StudioInterface *studio, const char *path, const char *bone,
    const float local[3], float width)
{
    StudioReference model;
    if (!studio_reference_load(&model, path, (const float[3]){0})) return false;
    int index = studio_reference_bone(&model, bone);
    if (index < 0) { free(model.data); return false; }
    bool passed = true;
    drawing_weapon = true;
    reference_draw = &model;
    for (unsigned sample = 0; sample < 3; ++sample) {
        bool mirrored = sample == 2;
        if (sample == 1) model.bones[index].row[2][3] += 2.f; /* A later animated pose. */
        memcpy(reference_world, model.bones, model.count * sizeof(*reference_world));
        memcpy(reference_light, reference_world, model.count * sizeof(*reference_light));
        vr_avatar_begin_scope_sample(true);
        vr_avatar_set_viewmodel(weapon, &(const VrViewmodelPose){0}, mirrored);
        float center[3], diameter;
        if (studio->draw_model(1) != 1 || !vr_avatar_scope_sample(center, &diameter) ||
            fabsf(diameter - width) > .0001f) { passed = false; break; }
        for (unsigned axis = 0; axis < 3; ++axis) {
            const float *row = model.bones[index].row[axis];
            float expected = row[3] + row[0]*local[0] + row[1]*local[1] + row[2]*local[2];
            if (mirrored && axis == 1) expected = -expected;
            if (fabsf(center[axis] - expected) > .0001f) passed = false;
        }
    }
    vr_avatar_begin_scope_sample(false);
    vr_avatar_set_viewmodel(NULL, NULL, false);
    reference_draw = NULL;
    drawing_weapon = false;
    free(model.data);
    return passed;
}

static float length_between(unsigned a, unsigned b)
{
    return hypotf(hypotf(drawn[a].row[0][3] - drawn[b].row[0][3],
        drawn[a].row[1][3] - drawn[b].row[1][3]), drawn[a].row[2][3] - drawn[b].row[2][3]);
}

static void simulate_render(const StudioInterface *studio)
{
    Player state = {.number = remote.index, .weapon_model = render_attachment ? 41 : 0};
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

static bool helper_arm_wave(const StudioInterface *studio)
{
    StudioModel custom = model;
    snprintf(custom.bones[7].name, sizeof(custom.bones[7].name), "Right upper-arm twist");
    custom.bones[7].parent = 0;
    custom.bones[1].parent = 7;
    custom.bones[6].parent = -1;
    player_model = &custom;
    stock[7].row[0][3] = 6;
    stock[7].row[1][3] = -2;
    stock[7].row[2][3] = 16;

    deliver_pose('5', "11800 2 7 1 2 0 0 0 0 8 8 20 0 0 0 0 0 0 -20 35");
    simulate_render(studio);
    bool lowered = fabsf(drawn[2].row[2][3] - 20) < .01f;
    ticks += 85;
    deliver_pose('5', "11800 2 7 2 2 0 0 0 0 8 8 26 0 30 0 0 0 0 -25 50");
    ticks += 85;
    simulate_render(studio);
    bool raised = fabsf(drawn[2].row[2][3] - 26) < .01f;
    bool fixed = true;
    for (unsigned bone = 0; bone < sizeof(stock) / sizeof(*stock); ++bone) {
        int parent = custom.bones[bone].parent;
        if (parent < 0) continue;
        float rest = hypotf(hypotf(stock[bone].row[0][3] - stock[parent].row[0][3],
            stock[bone].row[1][3] - stock[parent].row[1][3]), stock[bone].row[2][3] - stock[parent].row[2][3]);
        fixed &= fabsf(length_between(bone, parent) - rest) < .01f;
    }
    player_model = &model;
    if (!lowered || !raised || !fixed || memcmp(drawn, drawn_light, sizeof(drawn)) ||
        memcmp(&drawn[3], &stock[3], 3 * sizeof(*stock))) return false;
    puts("Network poses waved on a custom arm with an extra twist bone, preserving every joint length.");
    return true;
}

static bool stereo_pose_lifecycle(const StudioInterface *studio)
{
    deliver_pose('2', "11800 2 7 1 2 0 0 0 0 8 8 26");
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) return false;

    level_queries = 0;
    vr_avatar_begin_stereo_frame();
    simulate_render(studio);
    simulate_render(studio);
    simulate_render(studio);
    if (level_queries != 1) return false;
    char reset[] = "\002SVIZ 11800 2 7 2";
    ++ticks;
    receive_pose("TextMsg", sizeof(reset), reset);
    deliver_pose('2', "11800 2 7 3 2 0 0 0 0 8 8 24");
    remote.origin[0] = 500;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 15) > .01f) {
        fputs("A stale stereo pose survived the teleport reset.\n", stderr);
        return false;
    }
    vr_avatar_end_stereo_frame();
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 24) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) {
        fputs("Drawing the previous stereo pose discarded the fresh post-teleport sample.\n", stderr);
        return false;
    }

    vr_avatar_begin_stereo_frame();
    simulate_render(studio);
    char retire[] = "\002SVIR 11800 2 7";
    receive_pose("TextMsg", sizeof(retire), retire);
    StudioModel replacement = model;
    /* The replacement player spawns at the same position with a shorter custom rig. */
    strcpy(replacement.name, "replacement.mdl");
    player_model = &replacement;
    stock[1].row[0][3] = 9;
    stock[2].row[0][3] = 17;
    simulate_render(studio);
    if (fabsf(drawn[2].row[0][3] - 517) > .01f || fabsf(drawn[2].row[2][3] - 15) > .01f) {
        fputs("The new player inherited a retired player's stereo pose.\n", stderr);
        return false;
    }
    deliver_pose('2', "11800 2 7 4 2 0 0 0 0 8 8 26");
    deliver_pose('2', "11800 2 8 1 2 0 0 0 0 8 8 24");
    simulate_render(studio);
    if (fabsf(drawn[2].row[0][3] - 517) > .01f || fabsf(drawn[2].row[2][3] - 15) > .01f)
        return false;
    vr_avatar_end_stereo_frame();
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 24) > .01f ||
        fabsf(length_between(0, 1) - 9) > .01f || fabsf(length_between(1, 2) - 8) > .01f ||
        memcmp(drawn, drawn_light, sizeof(drawn))) return false;

    puts("Stereo resets preserved the new stream, and a reused player slot kept the replacement rig's joint lengths.");
    return true;
}

static TestSocket bind_loopback(struct sockaddr_in *address)
{
    *address = (struct sockaddr_in){.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    TestSocket fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == TestInvalidSocket) return TestInvalidSocket;
    socklen_t length = sizeof(*address);
    if (!bind(fd, (const struct sockaddr *)address, length) &&
        !getsockname(fd, (struct sockaddr *)address, &length)) return fd;
    close_socket(fd);
    return TestInvalidSocket;
}

static int receive_datagram(TestSocket fd, char *message, int length)
{
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(fd, &ready);
    struct timeval timeout = {.tv_usec = 500000};
#ifdef _WIN32
    int count = 0; /* Winsock ignores this argument. */
#else
    int count = fd + 1;
#endif
    if (select(count, &ready, NULL, NULL, &timeout) != 1) return -1;
    int bytes = (int)recv(fd, message, length, 0);
    return bytes > 0 && message[bytes-1] == 0 ? bytes : -1;
}

static bool deliver_datagram(TestSocket relay, const struct sockaddr_in *address, TestSocket receiver,
                             const char *payload)
{
    int length = (int)strlen(payload) + 1;
    if (sendto(relay, payload, length, 0, (const struct sockaddr *)address, sizeof(*address)) !=
        length) return false;
    char received[128];
    int bytes = receive_datagram(receiver, received, sizeof(received));
    return bytes > 0 && receive_pose("TextMsg", bytes, received) == 1;
}

static bool read_stock_payload(FILE *file, char payload[128])
{
    payload[0] = '\002';
    if (!fgets(payload + 1, 127, file)) return false;
    char *end = strchr(payload + 1, '\n');
    if (!end) return false;
    if (end > payload + 1 && end[-1] == '\r') --end;
    *end = 0;
    return true;
}

static bool read_engine_textmsg(FILE *file, char payload[128])
{
    int length = fgetc(file);
    return length >= 3 && length <= 128 && fread(payload, 1, (size_t)length, file) == (size_t)length &&
        payload[0] == '\002' && memchr(payload, '\0', (size_t)length) == payload + length - 1;
}

/* Verify the production relay envelope before applying simulated transport delays. */
static bool stock_wave_sample(const char *payload, int nonce, int slot, int generation, int sequence)
{
    if (nonce == 11800) {
        int fields[20];
        return vr_pose_unpack(payload, strlen(payload) + 1, fields) &&
            fields[0] == nonce && fields[1] == slot && fields[2] == generation && fields[3] == sequence;
    }
    int actual_nonce, actual_slot, actual_generation, actual_sequence;
    return sscanf(payload, "\002SVIK5 %d %d %d %d", &actual_nonce, &actual_slot, &actual_generation, &actual_sequence) == 4 &&
        actual_nonce == nonce && actual_slot == slot && actual_generation == generation && actual_sequence == sequence;
}

/* Model two 50 ms network legs on the fixture clock. UDP still carries
 * every submitted sample to the test relay and each surviving pose to Studio. */
static bool impaired_wave(const StudioInterface *studio, TestSocket relay, TestSocket observer,
    const struct sockaddr_in *observer_address, int nonce, int generation, FILE *recording)
{
    enum {
        Samples = 20, SendIntervalMs = 85, OneWayMs = 50, FrameMs = 5,
        FirstRise = 4, ReorderedSample = 8, FirstFall = 9, SecondRise = 14,
        DroppedSample = SecondRise, EndMs = Samples * SendIntervalMs + 700,
    };
    struct PendingPose {
        char payload[128];
        unsigned due;
    } pending[Samples] = {0};
    static const int jitter[] = {-15, 0, 15, 5, -5};
    const int twist[2] = {0, 30}, head[2] = {30, 0};
    int hands[2][3] = {{8, -8, 24}, {8, 8, 20}};
    unsigned start = ticks + SendIntervalMs, received = 0, highest = 0;
    unsigned reordered = 0, latency = 0, second_latency = 0;
    float last_wrist = 26;
    bool wrist_peaks[2] = {false, false};

    for (unsigned elapsed = 0; elapsed <= EndMs; elapsed += FrameMs) {
        ticks = start + elapsed;
        unsigned sample = elapsed / SendIntervalMs;
        if (sample < Samples && elapsed % SendIntervalMs == 0) {
            char payload[128];
            if (recording) {
                if (!read_stock_payload(recording, payload) ||
                    !stock_wave_sample(payload, nonce, remote.index, generation, (int)sample + 4))
                    return false;
            } else {
                bool raised = (sample >= FirstRise && sample < FirstFall) ||
                    (sample >= SecondRise && sample < Samples - 1);
                hands[1][2] = raised ? 26 : 20;
                vr_pose_net_send(ticks, 3, 0, hands, twist, head, NULL);
                char command[96];
                for (;;) {
                    if (receive_datagram(relay, command, sizeof(command)) < 0) return false;
                    if (!strcmp(command, ".svenvrpose 0")) continue;
                    if (strcmp(command, ".svenvrpose 0 3")) break;
                    if (!deliver_datagram(relay, observer_address, observer, "\002SVCP3")) return false;
                }
                if (strncmp(command, ".svenvrpose 3 ", 14)) {
                    fprintf(stderr, "Expected full pose at %u ms, got %s\n", elapsed, command);
                    return false;
                }
                int n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 8 %u %s", nonce, sample+2, command+14);
                if (n < 0 || (size_t)n >= sizeof(payload)) return false;
            }

            if (sample != DroppedSample) {
                strcpy(pending[sample].payload, payload);
                pending[sample].due = elapsed + (unsigned)(2 * OneWayMs +
                    jitter[sample % (sizeof(jitter)/sizeof(*jitter))]);
                if (sample == ReorderedSample) pending[sample].due += 110;
            }
        }

        for (unsigned i = 0; i < Samples; ++i) {
            if (!pending[i].due || pending[i].due != elapsed)
                continue;
            if (!deliver_datagram(relay, observer_address, observer, pending[i].payload))
                return false;
            ++received;
            if (i < highest) ++reordered;
            else highest = i;
        }

        simulate_render(studio);
        float wrist = drawn[2].row[2][3];
        for (unsigned arm = 0; arm < 6; arm += 3)
            if (!(fabsf(length_between(arm, arm+1) - 12) < .01f) ||
                !(fabsf(length_between(arm+1, arm+2) - 10) < .01f))
                return false;

        if (!latency && elapsed > FirstRise * SendIntervalMs && wrist >= 22)
            latency = elapsed - FirstRise * SendIntervalMs;
        if (highest >= FirstFall && elapsed < SecondRise * SendIntervalMs) {
            /* The held-back high pose must not reverse the falling wrist. */
            if (wrist > last_wrist + .01f) {
                fprintf(stderr, "Reordered pose reversed the falling wrist at %u ms\n", elapsed);
                return false;
            }
            last_wrist = wrist;
        }
        if (!second_latency && elapsed > SecondRise * SendIntervalMs && wrist >= 22)
            second_latency = elapsed - SecondRise * SendIntervalMs;
        if (recording) {
            float x = attached_drawn[2].row[0][3] - attached_drawn[1].row[0][3];
            float y = attached_drawn[2].row[1][3] - attached_drawn[1].row[1][3];
            float z = attached_drawn[2].row[2][3] - attached_drawn[1].row[2][3];
            if (!attachment_restored || fabsf(hypotf(hypotf(x, y), z) - 10) > .01f)
                return false;
            if (wrist > 25.99f && fabsf(drawn[2].row[2][2] - .42261826f) < .001f)
                wrist_peaks[elapsed >= SecondRise * SendIntervalMs] = true;
        }
    }
    if (recording && (!wrist_peaks[0] || !wrist_peaks[1] ||
        memcmp(attached_drawn, attached_stock, sizeof(attached_drawn))))
        return false;
    if (received != Samples - 1 || reordered != 1 ||
        !latency || latency > 200 || !second_latency || second_latency > 200 ||
        memcmp(drawn, stock, sizeof(stock))) {
        fprintf(stderr, "Impaired wave failed: %u poses, %u reordered, %u/%u ms, stock=%d\n",
            received, reordered, latency, second_latency, !memcmp(drawn, stock, sizeof(stock)));
        return false;
    }

    printf("%s UDP wave reached Studio in %u/%u ms with 1/%d dropped and %u reordered pose. "
        "Arm lengths held and stock animation recovered.\n",
        recording ? "Stock-server impaired" : "Impaired", latency, second_latency, Samples, reordered);
    return true;
}

/* The fixture bridges the game callbacks over UDP. Production client code handles
 * the endpoints, capability, serialization, observer parsing and Studio IK. */
static char player_report[512];

static void collect_player_report(const char *line)
{
    strncat(player_report, line, sizeof(player_report) - strlen(player_report) - 1);
}

static int set_test_env(const char *key, const char *value)
{
#ifdef _WIN32
    return _putenv_s(key, value ? value : "");
#else
    return value ? setenv(key, value, 1) : unsetenv(key);
#endif
}

static bool loopback_wave(const StudioInterface *studio, const void *api, WavePeer peer)
{
    struct sockaddr_in relay_address, observer_address;
    TestSocket relay = bind_loopback(&relay_address), observer = bind_loopback(&observer_address);
    sender_socket = socket(AF_INET, SOCK_DGRAM, 0);
    bool ok = false;
    if (relay == TestInvalidSocket || observer == TestInvalidSocket || sender_socket == TestInvalidSocket ||
        connect(sender_socket, (const struct sockaddr *)&relay_address, sizeof(relay_address))) goto done;
    connection_port = relay_address.sin_port;
    char endpoint[24];
    snprintf(endpoint, sizeof(endpoint), "localhost:%u", (unsigned)ntohs(connection_port));
    wave_peer = peer;
    const char *selected_endpoint = peer == WaveListen ? "loopback" :
        peer == WaveSteam ? "STEAM_1:1:12345678" : endpoint;
    if (set_test_env("SVENVR_POSE_SERVER", peer == WaveManual ? NULL : selected_endpoint)) goto done;
    vr_pose_net_bind(api);
    if (peer == WaveManual) {
        if (vr_pose_net_connection() || !vr_pose_net_select_current()) goto done;
        vr_avatar_request_viewing(true);
    }
    if (!vr_pose_net_connection()) goto done;
    vr_avatar_reset();
    ticks += 300;
    vr_avatar_poll(true);
    int nonce;
    if (sscanf(last_command, ".svenvrwatch 8 %d", &nonce) != 1 ||
        confirmation_nonce != nonce || compact_nonce != nonce) goto done;
    char status[384], reply[32];
    snprintf(reply, sizeof(reply), "\002SVIA %d", nonce == 99999 ? 10000 : nonce + 1);
    if (!deliver_datagram(relay, &observer_address, observer, reply)) goto done;
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "Viewer requested")) goto done;
    snprintf(reply, sizeof(reply), "\002SVIA %d", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, reply)) goto done;
    unsigned previous_commands = commands;
    ticks += 750;
    vr_avatar_poll(true);
    if (commands != previous_commands) goto done;
    ticks += 250;
    vr_avatar_poll(true);
    int checked_nonce;
    if (commands != previous_commands + 1 || sscanf(last_command, ".svenvrwatch 9 %d", &checked_nonce) != 1 ||
        checked_nonce != nonce || !deliver_datagram(relay, &observer_address, observer, reply)) goto done;

    const int twist[2] = {0, 30}, head[2] = {30, 0};
    int hands[2][3] = {{8, -8, 24}, {8, 8, 20}};
    char command[96], payload[128];
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, NULL);
    const char *initial[] = {".svenvrpose 0", ".svenvrpose 0 3", ".svenvrpose 1 3 0 8 -8 24 8 8 20"};
    for (unsigned i = 0; i < sizeof(initial)/sizeof(initial[0]); ++i)
        if (receive_datagram(relay, command, sizeof(command)) < 0 || strcmp(command, initial[i])) goto done;
    if (!deliver_datagram(relay, &observer_address, observer, "\002SVCP3")) goto done;

    const int wrist_z[] = {20, 26, 20};
    ticks += 85;
    for (unsigned i = 0; i < sizeof(wrist_z)/sizeof(wrist_z[0]); ++i) {
        hands[1][2] = wrist_z[i];
        vr_pose_net_send(ticks, 3, 0, hands, twist, head, NULL);
        if (receive_datagram(relay, command, sizeof(command)) < 0 ||
            strncmp(command, ".svenvrpose 3 ", 14)) goto done;
        /* Match the real relay's full-pose envelope. It prepends the
           observer nonce, authenticated sender slot, generation and sequence. */
        int n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 %u %s", nonce, i+1, command+14);
        if (n < 0 || (size_t)n >= sizeof(payload) ||
            !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
        ticks += 85;
        captured.count = 0;
        vr_avatar_capture_studio(&captured, NULL);
        simulate_render(studio);
        vr_avatar_capture_studio(NULL, NULL);
        if (captured.count != 3 || fabsf(captured.vertices[0].position[2] - wrist_z[i]) > .01f)
            goto done;
        if (fabsf(drawn[2].row[2][3] - wrist_z[i]) > .01f ||
            fabsf(drawn[5].row[2][3] - 24) > .01f ||
            fabsf(drawn[6].row[2][2] - .5f) > .001f) goto done;
        for (unsigned arm = 0; arm < 6; arm += 3)
            if (fabsf(length_between(arm, arm+1) - 12) > .01f ||
                fabsf(length_between(arm+1, arm+2) - 10) > .01f) goto done;
        if (memcmp(world, stock, sizeof(stock)) || memcmp(light, stock, sizeof(stock))) goto done;
    }
    simulate_render(studio);
    vr_avatar_format_pose_status(status, sizeof(status));
    const char *length_status = strstr(status, "max arm length delta ");
    float max_delta;
    if (!strstr(status, "endpoint matched, relay capability 3, sender recent queued pose") ||
        !strstr(status, "Viewer confirmed, fresh players 1, samples received 3, wrist samples applied 3") ||
        !strstr(status, "Left wrist samples 3, right wrist samples 3") || !length_status ||
        sscanf(length_status, "max arm length delta %f units", &max_delta) != 1 ||
        !(max_delta >= 0 && max_delta < .001f))
        goto done;
    player_report[0] = '\0';
    vr_avatar_report_pose_players(collect_player_report);
    if (!strstr(player_report, "Player slot 2 (userid 7), fresh pose: received 3, "
        "left wrist applied 3, right wrist applied 3") ||
        !strstr(player_report, "wrist height range left 0.00, right 6.00 units")) goto done;
    /* A delayed earlier sample must not put the hand back at its peak. */
    int n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 2 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (n < 0 || (size_t)n >= sizeof(payload) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 100;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) > .01f) goto done;

    ticks += 100;
    simulate_render(studio);
    player_report[0] = '\0';
    vr_avatar_report_pose_players(collect_player_report);
    if (!strstr(player_report, "wrist height range left 0.00, right 6.00 units")) goto done;

    ticks += 160;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    /* The old packet is also stale once the visible pose has expired. */
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "fresh players 0, samples received 3, wrist samples applied 3")) goto done;
    n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 4 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (n < 0 || (size_t)n >= sizeof(payload) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, 6*sizeof(*stock))) goto done;
    ticks += 42;
    simulate_render(studio);
    float wrist = drawn[2].row[2][3];
    if (!(wrist > stock[2].row[2][3] && wrist < 26) ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) goto done;

    /* Losing the wrist again during recovery starts its fade from the current
       blend. It must not snap to the most recent tracked target. */
    n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 5 1 0 8 -8 24 0 0 0 0 0 30 0", nonce);
    if (n < 0 || (size_t)n >= sizeof(payload) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - wrist) > .01f) goto done;
    ticks += 55;
    simulate_render(studio);
    if (!(drawn[2].row[2][3] < wrist && drawn[2].row[2][3] > stock[2].row[2][3]) ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) goto done;
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "wrist samples applied 5") ||
        !strstr(status, "Left wrist samples 5, right wrist samples 4")) goto done;

    n = snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 6 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (n < 0 || (size_t)n >= sizeof(payload) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) goto done;

    /* A separate held-model pass sees the solved wrist and its rigid child. */
    attached_model = model;
    strcpy(attached_model.bones[0].name, "Bip01 R UpperArm");
    strcpy(attached_model.bones[1].name, "Bip01 R Forearm");
    strcpy(attached_model.bones[3].name, "weapon_fixture");
    attached_model.bones[3].parent = 2;
    attached_model.vertex_bones[0] = attached_model.vertex_bones[1] = attached_model.vertex_bones[2] = 3;
    memcpy(attached_stock, stock, sizeof(attached_stock));
    attached_stock[3] = stock[2];
    attached_stock[3].row[0][3] += 4;
    captured.count = 0;
    render_attachment = true;
    vr_avatar_capture_studio(&captured, NULL);
    simulate_render(studio);
    vr_avatar_capture_studio(NULL, NULL);
    render_attachment = false;
    if (!attachment_restored || captured.count != 6 ||
        fabsf(attached_drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) goto done;
    for (unsigned bone = 0; bone < 3; ++bone)
        for (unsigned row = 0; row < 3; ++row)
            for (unsigned col = 0; col < 4; ++col)
                if (fabsf(attached_drawn[bone].row[row][col] - drawn[bone].row[row][col]) > .01f) goto done;
    float separation[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        separation[axis] = attached_drawn[3].row[axis][3] - attached_drawn[2].row[axis][3];
        if (fabsf(attached_drawn[2].row[axis][3] - drawn[2].row[axis][3]) > .01f ||
            fabsf(separation[axis] - 4 * drawn[2].row[axis][0]) > .01f ||
            fabsf(captured.vertices[3].position[axis] - attached_drawn[3].row[axis][3]) > .01f) goto done;
    }
    if (fabsf(hypotf(hypotf(separation[0], separation[1]), separation[2]) - 4) > .01f) goto done;

    /* A death clears a pose immediately, but the same connection may resume. */
    char reset[32];
    snprintf(reset, sizeof(reset), "\002SVIZ %d 2 7 7", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 8 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload) ||
        !deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) goto done;

    char retired[32];
    snprintf(retired, sizeof(retired), "\002SVIR %d 2 7", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, retired)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;

    /* A higher sequence from the departed player can arrive after its reliable
       disconnect notice. Even a fresh packet cannot revive that occupant. */
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 7 9 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;

    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 8 32767 3 0 8 -8 24 8 8 22 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload) ||
        !deliver_datagram(relay, &observer_address, observer, retired)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 22) > .01f) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 3 11 1 3 0 8 -8 24 8 8 22 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    player_report[0] = '\0';
    vr_avatar_report_pose_players(collect_player_report);
    if (!strstr(player_report, "Player slot 2 (userid 8), fresh pose: received 1, "
        "left wrist applied 1, right wrist applied 1") ||
        !strstr(player_report, "Player slot 3 (userid 11), fresh pose: received 1, "
        "left wrist applied 0, right wrist applied 0") ||
        strstr(player_report, "userid 7") || strstr(player_report, "right 6.00 units")) goto done;

    /* A reset can itself wrap the sequence without reopening an old pose. */
    snprintf(reset, sizeof(reset), "\002SVIZ %d 2 8 0", nonce);
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 8 32767 3 0 8 -8 24 8 8 22 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 8 1 3 0 8 -8 24 8 8 22 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 22) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f ||
        !impaired_wave(studio, relay, observer, &observer_address, nonce, 0, NULL)) goto done;

    /* The second hand first becomes tracked after a head-and-one-hand stream. */
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 9 1 1 0 8 -8 24 0 0 0 0 0 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (memcmp(drawn, stock, 3*sizeof(*stock))) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 9 2 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, 3*sizeof(*stock))) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) goto done;

    /* A packet arriving midway through the timeout fade preserves the
       displayed pose, then brings both hands back to full weight. */
    ticks += 210;
    simulate_render(studio);
    VrBoneMatrix fading_arms[6];
    memcpy(fading_arms, drawn, sizeof(fading_arms));
    if (!(drawn[2].row[2][3] > stock[2].row[2][3] && drawn[2].row[2][3] < 26)) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 9 3 3 0 8 -8 24 8 8 26 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, fading_arms, sizeof(fading_arms))) goto done;
    ticks += 42;
    simulate_render(studio);
    if (!(drawn[2].row[2][3] > fading_arms[2].row[2][3] && drawn[2].row[2][3] < 26)) goto done;
    for (unsigned arm = 0; arm < 6; arm += 3)
        if (fabsf(length_between(arm, arm+1) - 12) > .01f ||
            fabsf(length_between(arm+1, arm+2) - 10) > .01f) goto done;
    ticks += 43;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(drawn[5].row[2][3] - 24) > .01f) goto done;

    /* The unreliable pose can arrive before the reliable teleport reset.
       Keep the new wrist and head, and retire the other wrist immediately. */
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 10 32766 3 0 8 -8 24 8 8 20 0 0 0 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 85;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 10 0 2 0 0 0 0 8 8 26 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 10;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) < .01f ||
        !memcmp(drawn + 3, stock + 3, 3*sizeof(*stock))) goto done;
    snprintf(reset, sizeof(reset), "\002SVIZ %d 2 10 32767", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        memcmp(drawn + 3, stock + 3, 3*sizeof(*stock)) ||
        fabsf(drawn[6].row[2][2] - .5f) > .001f ||
        fabsf(length_between(0, 1) - 12) > .01f ||
        fabsf(length_between(1, 2) - 10) > .01f) goto done;

    /* A repeat of that reset leaves a subsequent interpolation intact. */
    ticks += 75;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 10 1 2 0 0 0 0 8 8 20 0 30 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    ticks += 42;
    simulate_render(studio);
    wrist = drawn[2].row[2][3];
    if (!(wrist > 20 && wrist < 26) ||
        !deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - wrist) >= .01f) goto done;

    /* Drop the first stop. A throttled resume and a rejected pose must leave
       the retry armed while the observer's pose is still fresh. */
    if (!deliver_datagram(relay, &observer_address, observer, "\002SVCP4")) goto done;
    const int wrist_angles[2][2] = {{0, 0}, {0, 0}};
    ticks += 85;
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist_angles);
    if (receive_datagram(relay, command, sizeof(command)) < 0) goto done;
    if (!strcmp(command, ".svenvrpose 0 4") &&
        receive_datagram(relay, command, sizeof(command)) < 0) goto done;
    if (strncmp(command, ".svenvrpose 4 ", 14)) goto done;
    vr_pose_net_suspend(++ticks);
    if (receive_datagram(relay, command, sizeof(command)) < 0 || strcmp(command, ".svenvrpose stop"))
        goto done;
    uint32_t paused_at = ticks;
    vr_pose_net_send(++ticks, 3, 0, hands, twist, head, wrist_angles);
    ticks = paused_at + 85;
    reject_next_pose = true;
    vr_pose_net_send(ticks, 3, 0, hands, twist, head, wrist_angles);
    if (reject_next_pose || vr_pose_net_status(ticks).recent_pose) goto done;
    ticks = paused_at + 125;
    vr_pose_net_poll(ticks);
    if (receive_datagram(relay, command, sizeof(command)) < 0 || strcmp(command, ".svenvrpose stop"))
        goto done;
    simulate_render(studio);
    if (!memcmp(drawn, stock, sizeof(stock))) goto done;
    snprintf(reset, sizeof(reset), "\002SVIZ %d 2 10 2", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    puts("The stop retry restored stock animation over UDP after a dropped stop and a rejected pose.");

    /* A head-only stream can expire before the first wrist is tracked. */
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 11 1 0 60 0 0 0 0 0 0 0 0 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (!memcmp(drawn, stock, sizeof(stock)) || memcmp(drawn, stock, 6*sizeof(*stock))) goto done;
    ticks += 360;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    snprintf(payload, sizeof(payload), "\002SVIK4 %d 2 11 2 2 60 0 0 0 8 8 26 0 0 30 0", nonce);
    if (!deliver_datagram(relay, &observer_address, observer, payload)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) goto done;
    ticks += 42;
    simulate_render(studio);
    if (!(drawn[2].row[2][3] > stock[2].row[2][3] && drawn[2].row[2][3] < 26) ||
        memcmp(drawn + 3, stock + 3, 3*sizeof(*stock)) ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f)
        goto done;
    ticks += 43;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) goto done;
    puts("The first tracked wrist blended from stock after a head-only stream expired.");
    ok = true;
done:
    vr_studio_frame_destroy(&captured);
    if (sender_socket != TestInvalidSocket) close_socket(sender_socket);
    if (observer != TestInvalidSocket) close_socket(observer);
    if (relay != TestInvalidSocket) close_socket(relay);
    if (ok) printf("%s wave reached Studio IK and native mesh capture with fixed arm lengths\n",
        peer == WaveListen ? "Simulated listen host" : peer == WaveSteam ? "Simulated Steam peer" :
        peer == WaveManual ? "Manually opted-in UDP" : "UDP loopback");
    return ok;
}

typedef struct {
    StudioReference model, held;
    char held_name[64];
    int left, right, held_right, held_left, head, held_head;
    float low_wrist;
    VrBoneMatrix stationary_hand, stationary_held, peak_left, peak_right, peak_held, neutral_head;
    bool left_wave;
    float (*low_mesh)[3];
    uint32_t mesh_count;
} WaveModel;

static float joint_distance(const VrBoneMatrix *parent, const VrBoneMatrix *child)
{
    return hypotf(hypotf(parent->row[0][3] - child->row[0][3], parent->row[1][3] - child->row[1][3]),
        parent->row[2][3] - child->row[2][3]);
}

typedef enum {
    WaveStart, WavePeak, WaveEnd, WaveReset, WaveHeadOnly, WaveRightLost, WaveRightRecovered,
    WaveHeadStart, WaveHeadEnd,
} WaveStage;

static bool rigid_transform(const VrBoneMatrix *transform)
{
    for (unsigned a = 0; a < 3; ++a)
        for (unsigned b = a; b < 3; ++b) {
            float dot = 0;
            for (unsigned row = 0; row < 3; ++row)
                dot += transform->row[row][a] * transform->row[row][b];
            if (!(fabsf(dot - (float)(a == b)) < .001f)) return false;
        }
    return true;
}

static bool fixed_rig(const StudioReference *reference, const VrBoneMatrix observed[])
{
    for (unsigned i = 0; i < reference->count; ++i) {
        if (!rigid_transform(&observed[i])) return false;
        int parent = reference->parents[i];
        if (parent < 0) continue;
        float original = joint_distance(&reference->bones[parent], &reference->bones[i]);
        float posed = joint_distance(&observed[parent], &observed[i]);
        if (!(fabsf(original - posed) < .01f)) return false;
    }
    return true;
}

static bool raised_vertices(const WaveModel *probe, uint32_t start, uint32_t end, float rise)
{
    for (uint32_t i = start; i < end; ++i)
        if (captured.vertices[i].position[2] - probe->low_mesh[i][2] > rise) return true;
    return false;
}

static bool same_transform(const VrBoneMatrix *a, const VrBoneMatrix *b)
{
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned col = 0; col < 4; ++col)
            if (!(fabsf(a->row[row][col] - b->row[row][col]) < .001f)) return false;
    return true;
}

static bool observe_head_model(WaveModel *probe, uint32_t start, WaveStage stage)
{
    const VrBoneMatrix *head = &reference_observed[probe->head];
    const VrBoneMatrix *held = &held_observed[probe->held_head];
    if (!same_transform(head, held) || captured.count != probe->mesh_count) return false;
    if (stage == WaveHeadStart) {
        probe->neutral_head = *head;
        return true;
    }
    if (stage == WaveHeadEnd) return same_transform(head, &probe->neutral_head);
    if (same_transform(head, &probe->model.bones[probe->head])) return false;
    if (stage == WaveHeadOnly &&
        (!same_transform(&reference_observed[probe->left], &probe->model.bones[probe->left]) ||
         !same_transform(&reference_observed[probe->right], &probe->model.bones[probe->right])))
        return false;
    for (uint32_t i = start; i < captured.count; ++i)
        for (unsigned axis = 0; axis < 3; ++axis)
            if (fabsf(captured.vertices[i].position[axis] - probe->low_mesh[i][axis]) > 1) return true;
    return false;
}

static bool observe_model(const StudioInterface *studio, WaveModel *probe, WaveStage stage)
{
    const StudioReference *reference = &probe->model, *held = &probe->held;
    size_t length = reference->count * sizeof(*reference_world);
    size_t held_length = held->count * sizeof(*reference_world);
    memcpy(reference_world, reference->bones, length);
    memcpy(reference_light, reference->bones, length);
    reference_draw = reference;
    reference_held = held;
    reference_held_name = probe->held_name;
    player_vertices = 0;
    captured.count = 0;
    vr_avatar_capture_studio(&captured, NULL);
    Player state = {.number = remote.index, .weapon_model = 42};
    bool drawn_pair = studio->draw_player(1, &state) == 1;
    vr_avatar_capture_studio(NULL, NULL);
    reference_draw = reference_held = NULL;
    reference_held_name = NULL;
    if (!drawn_pair || !player_vertices || captured.count <= player_vertices || memcmp(reference_world, held->bones, held_length) ||
        memcmp(reference_light, held->bones, held_length) || !fixed_rig(reference, reference_observed) ||
        !fixed_rig(held, held_observed)) return false;
    if (stage == WaveReset) {
        if (memcmp(reference_observed, reference->bones, length) ||
            memcmp(held_observed, held->bones, held_length)) return false;
        if (probe->held_head >= 0 && !probe->low_mesh) {
            probe->mesh_count = captured.count;
            probe->low_mesh = malloc(captured.count * sizeof(*probe->low_mesh));
            if (!probe->low_mesh) return false;
            for (uint32_t i = 0; i < captured.count; ++i)
                memcpy(probe->low_mesh[i], captured.vertices[i].position, sizeof(*probe->low_mesh));
        }
        return true;
    }
    if (stage == WaveRightLost)
        return same_transform(&reference_observed[probe->left], &probe->peak_left) &&
            same_transform(&reference_observed[probe->right], &reference->bones[probe->right]) &&
            (probe->held_right < 0 || same_transform(&held_observed[probe->held_right], &held->bones[probe->held_right]));
    if (stage == WaveRightRecovered)
        return same_transform(&reference_observed[probe->left], &probe->peak_left) &&
            same_transform(&reference_observed[probe->right], &probe->peak_right) &&
            (probe->held_right < 0 || same_transform(&held_observed[probe->held_right], &probe->peak_held));
    if (probe->held_head >= 0) return observe_head_model(probe, player_vertices, stage);
    if (stage == WaveHeadOnly)
        return same_transform(&reference_observed[probe->left], &reference->bones[probe->left]) &&
            same_transform(&reference_observed[probe->right], &reference->bones[probe->right]) &&
            same_transform(&held_observed[probe->held_right], &held->bones[probe->held_right]);

    if (!(joint_distance(&reference_observed[probe->left], &reference->bones[probe->left]) > 1 &&
          joint_distance(&reference_observed[probe->right], &reference->bones[probe->right]) > 1 &&
          joint_distance(&held_observed[probe->held_right], &held->bones[probe->held_right]) > 1))
        return false;
    if (probe->held_left >= 0 &&
        !(joint_distance(&held_observed[probe->held_left], &held->bones[probe->held_left]) > 1)) return false;

    int waving_hand = probe->left_wave ? probe->left : probe->right;
    float wrist = reference_observed[waving_hand].row[2][3];
    if (stage == WaveStart) {
        probe->mesh_count = captured.count;
        probe->low_wrist = wrist;
        probe->low_mesh = malloc(captured.count * sizeof(*probe->low_mesh));
        if (!probe->low_mesh) return false;
        for (uint32_t i = 0; i < captured.count; ++i)
            memcpy(probe->low_mesh[i], captured.vertices[i].position, sizeof(probe->low_mesh[i]));
        return true;
    }
    if (stage == WaveEnd) return fabsf(wrist - probe->low_wrist) < .01f;
    if (!(wrist > probe->low_wrist + 2) || captured.count != probe->mesh_count) {
        fprintf(stderr, "Expected the wrist to rise from %.2f, got %.2f. Mesh vertices %u -> %u.\n",
            probe->low_wrist, wrist, probe->mesh_count, captured.count);
        return false;
    }
    return raised_vertices(probe, 0, player_vertices, 2) &&
        (probe->left_wave || raised_vertices(probe, player_vertices, captured.count, 1));
}

static bool stock_relay_wave(const StudioInterface *studio, const char *recording,
    unsigned model_count, char *const paths[], bool monado, bool engine_textmsg)
{
    FILE *file = fopen(recording, engine_textmsg ? "rb" : "r");
    if (!file) return false;
    struct sockaddr_in relay_address, observer_address;
    TestSocket relay = bind_loopback(&relay_address), observer = bind_loopback(&observer_address);
    char last_pose[128], reset[128];
    bool ok = false;
    const char *wave_side = getenv("SVENVR_TEST_WAVE_HAND");
    bool left_wave = monado && wave_side && !strcmp(wave_side, "left");
    bool silent_reload = !monado && getenv("SVENVR_TEST_SILENT_RELOAD");
    bool (*read_wave)(FILE *, char *) = engine_textmsg ? read_engine_textmsg : read_stock_payload;
    const unsigned waving_bone = left_wave ? 5 : 2, stationary_bone = left_wave ? 2 : 5;
    WaveModel *models = model_count ? calloc(model_count, sizeof(*models)) : NULL;
    if (relay == TestInvalidSocket || observer == TestInvalidSocket || (model_count && !models)) goto done;
    if (engine_textmsg) {
        char status[384];
        if (!read_wave(file, last_pose) || strcmp(last_pose, "\002SVIA 11800") ||
            !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
        vr_avatar_format_pose_status(status, sizeof(status));
        if (!strstr(status, "Viewer confirmed")) goto done;
    }
    if (!monado &&
        (!read_wave(file, last_pose) || strcmp(last_pose, "\002SVIA 11800") ||
        (silent_reload && !deliver_datagram(relay, &observer_address, observer, last_pose)))) goto done;
    /* The player entity is centered in the standing hull. The model's reference origin is at its feet. */
    const float feet[] = {remote.origin[0], remote.origin[1], remote.origin[2] - 36};
    for (unsigned m = 0; m < model_count; ++m) {
        WaveModel *probe = &models[m];
        probe->left_wave = left_wave;
        if (!studio_reference_load(&probe->model, paths[2*m], feet)) {
            fprintf(stderr, "Could not load installed player model %s\n", paths[2*m]);
            goto done;
        }
        probe->left = studio_reference_bone(&probe->model, "Bip01 L Hand");
        probe->right = studio_reference_bone(&probe->model, "Bip01 R Hand");
        if (probe->left < 0 || probe->right < 0) goto done;
        if (!studio_reference_load(&probe->held, paths[2*m+1], feet)) {
            fprintf(stderr, "Could not load installed held model %s\n", paths[2*m+1]);
            goto done;
        }
        const char *filename = strrchr(paths[2*m+1], '/');
        filename = filename ? filename + 1 : paths[2*m+1];
        int written = snprintf(probe->held_name, sizeof(probe->held_name), "models/%s", filename);
        if (written < 0 || (size_t)written >= sizeof(probe->held_name)) goto done;
        studio_reference_merge(&probe->held, &probe->model);
        probe->held_left = studio_reference_bone(&probe->held, "Bip01 L Hand");
        probe->held_right = studio_reference_bone(&probe->held, "Bip01 R Hand");
        if (probe->held_right < 0) probe->held_right = studio_reference_bone(&probe->held, "Bip01 R Arm2");
        probe->held_head = -1;
        if (probe->held_right < 0) {
            probe->head = studio_reference_bone(&probe->model, "Bip01 Head");
            probe->held_head = studio_reference_bone(&probe->held, "Bip01 Head");
            if (probe->head < 0 || probe->held_head < 0 || !observe_model(studio, probe, WaveReset)) {
                fprintf(stderr, "%s with %s could not establish its stock head attachment\n", paths[2*m], paths[2*m+1]);
                goto done;
            }
        }
    }
    /* Fixture for a held rig such as the Egon, with no named wrist attachment. */
    attached_model = model;
    strcpy(attached_model.bones[1].name, "Bip01 R Forearm");
    strcpy(attached_model.bones[2].name, "weapon_fixture");
    memcpy(attached_stock, stock, sizeof(attached_stock));
    render_attachment = true;
    const float right_heights[] = {20, 26, 20};
    const float right_pitch[] = {0, -25, 15}, right_yaw[] = {-45, 50, 10};
    int sender_generation = 0;
    float low_wrist = 0;
    VrBoneMatrix stationary_hand, peak_hands[2];
    enum { MonadoLow, MonadoPeak, MonadoRightLost, MonadoRightRecovered, MonadoHeadOnly, MonadoReturn, MonadoSamples };
    unsigned wave_samples = monado ? MonadoSamples : sizeof(right_heights) / sizeof(*right_heights);
    for (unsigned i = 0; i < wave_samples; ++i) {
        int fields[20];
        if (!read_wave(file, last_pose) ||
            !vr_pose_unpack(last_pose, strlen(last_pose) + 1, fields) ||
            fields[0] != 11800 || fields[1] < 1 || fields[1] > 64 || fields[2] <= 0 ||
            fields[3] != (int)i + 1 || (i && (fields[1] != remote.index || fields[2] != sender_generation)))
            goto done;

        remote.index = fields[1];
        sender_generation = fields[2];
        if (!deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
        uint32_t delivered_at = ticks;
        if (monado && i == MonadoRightLost) {
            ticks += 55;
            simulate_render(studio);
            if (fields[4] != 1 || !same_transform(&peak_hands[0], &drawn[5]) ||
                same_transform(&peak_hands[1], &drawn[2]) || same_transform(&stock[2], &drawn[2]) ||
                fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) {
                fprintf(stderr, "Right-controller loss mid-fade: mask %d, left stayed %d, right at peak %d, right stock %d.\n",
                    fields[4], same_transform(&peak_hands[0], &drawn[5]),
                    same_transform(&peak_hands[1], &drawn[2]), same_transform(&stock[2], &drawn[2]));
                goto done;
            }
        }
        if (monado && i == MonadoRightRecovered) {
            simulate_render(studio);
            if (fields[4] != 3 || !same_transform(&peak_hands[0], &drawn[5]) ||
                !same_transform(&stock[2], &drawn[2])) {
                fputs("The returning right wrist did not start from stock with the left wrist still tracked.\n", stderr);
                goto done;
            }
            ticks += 42;
            simulate_render(studio);
            if (!same_transform(&peak_hands[0], &drawn[5]) ||
                same_transform(&stock[2], &drawn[2]) || same_transform(&peak_hands[1], &drawn[2]) ||
                fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) {
                fputs("The right wrist did not blend back to tracking with fixed joint lengths.\n", stderr);
                goto done;
            }
        }
        ticks = delivered_at + 200;
        captured.count = 0;
        vr_avatar_capture_studio(&captured, NULL);
        simulate_render(studio);
        vr_avatar_capture_studio(NULL, NULL);
        for (unsigned arm = 0; arm < 6; arm += 3)
            if (fabsf(length_between(arm, arm+1) - 12) > .01f ||
                fabsf(length_between(arm+1, arm+2) - 10) > .01f) goto done;
        if (monado) {
            if (i == MonadoRightLost) {
                if (!same_transform(&peak_hands[0], &drawn[5]) ||
                    memcmp(drawn, stock, 3 * sizeof(*drawn)) ||
                    memcmp(attached_drawn, attached_stock, 3 * sizeof(*attached_drawn))) {
                    fprintf(stderr, "After right-controller fade: left stayed %d, stock right arm %d, stock right attachment %d.\n",
                        same_transform(&peak_hands[0], &drawn[5]), !memcmp(drawn, stock, 3 * sizeof(*drawn)),
                        !memcmp(attached_drawn, attached_stock, 3 * sizeof(*attached_drawn)));
                    goto done;
                }
                for (unsigned m = 0; m < model_count; ++m) {
                    if (observe_model(studio, &models[m], WaveRightLost)) continue;
                    fprintf(stderr, "%s with %s failed the right-controller fade.\n", paths[2*m], paths[2*m+1]);
                    goto done;
                }
                continue;
            }
            if (i == MonadoRightRecovered) {
                if (!same_transform(&peak_hands[0], &drawn[5]) || !same_transform(&peak_hands[1], &drawn[2]))
                    goto done;
                for (unsigned m = 0; m < model_count; ++m) {
                    if (observe_model(studio, &models[m], WaveRightRecovered)) continue;
                    fprintf(stderr, "%s with %s failed the right-controller recovery.\n", paths[2*m], paths[2*m+1]);
                    goto done;
                }
                continue;
            }
            if (i == MonadoHeadOnly) {
                if (fields[4] != 0 || abs(fields[14]) < 15 ||
                    same_transform(&drawn[6], &stock[6]) || memcmp(drawn, stock, 6 * sizeof(*drawn)) ||
                    memcmp(attached_drawn, attached_stock, 6 * sizeof(*attached_drawn))) {
                    fprintf(stderr, "Head-only sample: mask %d, pitch %d, head stationary %d, stock arms %d, stock weapon %d.\n",
                        fields[4], fields[14], same_transform(&drawn[6], &stock[6]),
                        !memcmp(drawn, stock, 6 * sizeof(*drawn)),
                        !memcmp(attached_drawn, attached_stock, 6 * sizeof(*attached_drawn)));
                    goto done;
                }
                for (unsigned m = 0; m < model_count; ++m) {
                    if (observe_model(studio, &models[m], WaveHeadOnly)) continue;
                    fprintf(stderr, "%s with %s failed the head-only fade.\n", paths[2*m], paths[2*m+1]);
                    goto done;
                }
                continue;
            }
            if (i == MonadoPeak) {
                peak_hands[0] = drawn[5];
                peak_hands[1] = drawn[2];
            }
            float wrist = drawn[waving_bone].row[2][3];
            if (!attachment_restored || captured.count != 6 || fields[4] != 3 ||
                fabsf(captured.vertices[0].position[2] - drawn[2].row[2][3]) > .01f) goto done;
            if (i == 0) {
                low_wrist = wrist;
                stationary_hand = drawn[stationary_bone];
            } else if (!same_transform(&stationary_hand, &drawn[stationary_bone]) ||
                (i == MonadoPeak ? wrist <= low_wrist + 2 : fabsf(wrist - low_wrist) >= .01f)) {
                fprintf(stderr, "Monado sample %u moved the wrong hand or failed the wave: %.2f to %.2f\n",
                    i + 1, low_wrist, wrist);
                goto done;
            }
            for (unsigned m = 0; m < model_count; ++m) {
                WaveModel *probe = &models[m];
                WaveStage stage = i == MonadoReturn ? WaveEnd : (WaveStage)i;
                if (probe->held_head >= 0) {
                    if (i == MonadoLow) stage = WaveHeadStart;
                    if (i == MonadoReturn) stage = WaveHeadEnd;
                }
                if (!observe_model(studio, probe, stage)) {
                    fprintf(stderr, "%s with %s failed Monado wave sample %u\n", paths[2*m], paths[2*m+1], i + 1);
                    goto done;
                }
                const VrBoneMatrix *still = &reference_observed[left_wave ? probe->right : probe->left];
                const VrBoneMatrix *held = probe->held_right >= 0 ? &held_observed[probe->held_right] : NULL;
                if (i == MonadoPeak) {
                    probe->peak_left = reference_observed[probe->left];
                    probe->peak_right = reference_observed[probe->right];
                    if (held) probe->peak_held = *held;
                }
                if (!i) {
                    probe->stationary_hand = *still;
                    if (held) probe->stationary_held = *held;
                } else if (!same_transform(&probe->stationary_hand, still) ||
                    (left_wave && held && !same_transform(&probe->stationary_held, held))) {
                    fprintf(stderr, "Monado wave sample %u disturbed the resting hand or its attachment.\n", i + 1);
                    goto done;
                }
            }
            continue;
        }
        if (!attachment_restored || captured.count != 6 || fabsf(captured.vertices[0].position[2] - right_heights[i]) > .01f ||
            fabsf(drawn[2].row[2][3] - right_heights[i]) > .01f ||
            fabsf(drawn[5].row[2][3] - 24) > .01f || fabsf(drawn[6].row[2][2] - .5f) > .001f)
            goto done;
        const float radians = .01745329252f;
        float pitch = right_pitch[i]*radians, yaw = right_yaw[i]*radians;
        const float expected_thumb[] = {cosf(pitch)*cosf(yaw), cosf(pitch)*sinf(yaw), -sinf(pitch)};
        const float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
        const float cr = .86602540378f, sr = .5f;
        const float expected_fingers[] = {cr*sp*cy + sr*sy, cr*sp*sy - sr*cy, cr*cp};
        for (unsigned axis = 0; axis < 3; ++axis)
            if (fabsf(drawn[2].row[axis][2] - expected_thumb[axis]) > .001f ||
                fabsf(drawn[2].row[axis][0] - expected_fingers[axis]) > .001f) goto done;
        float held_span[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            held_span[axis] = attached_drawn[2].row[axis][3] - attached_drawn[1].row[axis][3];
            if (fabsf(attached_drawn[1].row[axis][3] - drawn[1].row[axis][3]) > .01f ||
                fabsf(attached_drawn[2].row[axis][3] - drawn[2].row[axis][3]) > .01f ||
                fabsf(captured.vertices[3].position[axis] - attached_drawn[2].row[axis][3]) > .01f) goto done;
        }
        if (fabsf(hypotf(hypotf(held_span[0], held_span[1]), held_span[2]) - 10) > .01f) goto done;
        for (unsigned m = 0; m < model_count; ++m) {
            if (observe_model(studio, &models[m], i)) continue;
            fprintf(stderr, "%s with %s failed wave sample %u\n", paths[2*m], paths[2*m+1], i);
            goto done;
        }
    }

    if (monado) {
        int nonce, slot, generation, sequence;
        if (!read_wave(file, reset) ||
            sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &generation, &sequence) != 4 ||
            nonce != 11800 || slot != remote.index || generation != sender_generation ||
            sequence != MonadoSamples + 1 ||
            !deliver_datagram(relay, &observer_address, observer, reset) ||
            !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
        simulate_render(studio);
        if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_stock)))
            goto done;
        for (unsigned m = 0; m < model_count; ++m)
            if (!observe_model(studio, &models[m], WaveReset)) goto done;
        ok = fgetc(file) == EOF && !ferror(file);
        goto done;
    }
    if (!impaired_wave(studio, relay, observer, &observer_address, 11800, sender_generation, file)) goto done;
    if (!read_stock_payload(file, last_pose) || !stock_wave_sample(last_pose, 11800, remote.index, sender_generation, 24) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f || !attachment_restored) goto done;

    int nonce, slot, generation, sequence;
    if (!read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &generation, &sequence) != 4 ||
        nonce != 11800 || slot != remote.index || generation != sender_generation || sequence != 25 ||
        !deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_drawn)))
        goto done;
    for (unsigned m = 0; m < model_count; ++m) {
        if (observe_model(studio, &models[m], WaveReset)) continue;
        fprintf(stderr, "%s with %s failed death reset\n", paths[2*m], paths[2*m+1]);
        goto done;
    }
    if (!deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_drawn)))
        goto done;

    if (!read_stock_payload(file, reset) || strcmp(reset, "\002SVIS 11800")) goto done;
    ticks += 4100;
    if (!silent_reload) {
        vr_avatar_poll(true);
        if (strcmp(last_command, ".svenvrwatch 9 11800") ||
            !deliver_datagram(relay, &observer_address, observer, reset)) goto done;
        ticks += 300;
    }
    vr_avatar_poll(true);
    if (strcmp(last_command, ".svenvrwatch 8 11801") ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || !read_stock_payload(file, last_pose) ||
        !stock_wave_sample(last_pose, 11801, remote.index, sender_generation, 1) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) >= .01f || fabsf(drawn[2].row[2][2] - .42261826f) >= .001f ||
        !read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIR %d %d %d", &nonce, &slot, &generation) != 3 ||
        nonce != 11801 || slot != remote.index || generation != sender_generation ||
        !deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_drawn)))
        goto done;

    char replacement[128];
    if (!read_stock_payload(file, replacement) ||
        sscanf(replacement, "\002SVIK5 %d %d %d %d", &nonce, &slot, &generation, &sequence) != 4 ||
        nonce != 11801 || slot != remote.index || generation <= sender_generation || sequence != 1 ||
        !deliver_datagram(relay, &observer_address, observer, replacement) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) >= .01f || fabsf(drawn[2].row[2][2] + .25881905f) >= .001f ||
        !read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &sender_generation, &sequence) != 4 ||
        nonce != 11801 || slot != remote.index || sender_generation != generation || sequence != 2 ||
        !read_stock_payload(file, last_pose) ||
        !stock_wave_sample(last_pose, 11801, remote.index, generation, 3) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    /* Replay the actual stock teleport packets with the reliable reset arriving last. */
    ticks += 10;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) < .01f ||
        !deliver_datagram(relay, &observer_address, observer, reset)) goto done;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) >= .01f || fabsf(drawn[2].row[2][2] - .42261826f) >= .001f)
        goto done;

    /* Cover resets the observer immediately and fences off a delayed visible pose. */
    if (!read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &sender_generation, &sequence) != 4 ||
        nonce != 11801 || slot != remote.index || sender_generation != generation || sequence != 3 ||
        !deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_drawn)))
        goto done;

    /* A new pose after uncovering the window restores both arms. */
    if (!read_stock_payload(file, last_pose) ||
        !stock_wave_sample(last_pose, 11801, remote.index, generation, 4) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) >= .01f || !attachment_restored) goto done;
    for (unsigned arm = 0; arm < 6; arm += 3)
        if (fabsf(length_between(arm, arm+1) - 12) >= .01f ||
            fabsf(length_between(arm+1, arm+2) - 10) >= .01f) goto done;

    /* The viewer leaves range. Losing that reset must not let an old pose cross maps. */
    if (!read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &sender_generation, &sequence) != 4 ||
        nonce != 11801 || slot != remote.index || sender_generation != generation || sequence != 4)
        goto done;

    /* The game connection stays up. A delayed active pose must never cross into the next level. */
    bool same_map = getenv("SVENVR_TEST_SAME_MAP") != NULL;
    if (same_map) {
        if (receive_init_hud("InitHUD", 0, NULL) != 29) goto done;
    } else level = "";
    if (!deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) {
        fputs("Stale wrist pose survived the map restart.\n", stderr);
        goto done;
    }
    unsigned previous_commands = commands;
    ticks += 300;
    vr_avatar_poll(!same_map);
    if (commands != previous_commands) goto done;
    if (!same_map) level = "maps/svencoop2.bsp";
    ticks += 300;
    vr_avatar_poll(true);
    if (strcmp(last_command, ".svenvrwatch 8 11802") ||
        !read_stock_payload(file, reset) || strcmp(reset, "\002SVIS 11801") ||
        !deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) ||
        !read_stock_payload(file, replacement) ||
        sscanf(replacement, "\002SVIK5 %d %d %d %d", &nonce, &slot, &generation, &sequence) != 4 ||
        nonce != 11802 || slot < 1 || slot > 64 || generation <= 0 || sequence != 1 ||
        !deliver_datagram(relay, &observer_address, observer, replacement)) goto done;
    remote.index = slot;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) >= .01f || fabsf(drawn[2].row[2][2] + .25881905f) >= .001f ||
        !attachment_restored) goto done;

    /* The production relay carries independent hand validity and head-only updates. */
    const int masks[] = {1, 0, 3};
    const float right_z[] = {stock[2].row[2][3], stock[2].row[2][3], 26};
    const float left_z[] = {24, stock[5].row[2][3], 24};
    for (unsigned i = 0; i < sizeof(masks)/sizeof(*masks); ++i) {
        int tracked_nonce, tracked_slot, tracked_generation, tracked_sequence, mask;
        VrBoneMatrix prior_arms[6];
        memcpy(prior_arms, drawn, sizeof(prior_arms));
        if (!read_stock_payload(file, replacement) ||
            sscanf(replacement, "\002SVIK5 %d %d %d %d %d", &tracked_nonce, &tracked_slot,
                &tracked_generation, &tracked_sequence, &mask) != 5 ||
            tracked_nonce != 11802 || tracked_slot != remote.index || tracked_generation != generation ||
            tracked_sequence != (int)i + 2 || mask != masks[i] ||
            !deliver_datagram(relay, &observer_address, observer, replacement)) goto done;
        simulate_render(studio);
        if (memcmp(drawn, prior_arms, sizeof(prior_arms))) goto done;
        ticks += 111;
        simulate_render(studio);
        if (fabsf(drawn[2].row[2][3] - right_z[i]) >= .01f ||
            fabsf(drawn[5].row[2][3] - left_z[i]) >= .01f ||
            fabsf(drawn[6].row[2][2] - .5f) >= .001f || !attachment_restored) goto done;
        for (unsigned arm = 0; arm < 6; arm += 3)
            if (fabsf(length_between(arm, arm+1) - 12) >= .01f ||
                fabsf(length_between(arm+1, arm+2) - 10) >= .01f) goto done;
        if (mask == 0) {
            for (unsigned m = 0; m < model_count; ++m) {
                if (models[m].held_head < 0 || observe_model(studio, &models[m], WaveHeadOnly)) continue;
                fprintf(stderr, "%s with %s failed head-only tracking\n", paths[2*m], paths[2*m+1]);
                goto done;
            }
        }
    }
    /* A pre-teleport packet that was newer than the last displayed sample
       still loses to the reliable reset. The next fresh sample moves the rig. */
    int tail_at = 0;
    if (sscanf(replacement, "\002SVIK5 %*d %*d %*d %*d%n", &tail_at) != 0 || tail_at <= 0 ||
        !read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &sender_generation, &sequence) != 4 ||
        nonce != 11802 || slot != remote.index || sender_generation != generation || sequence != 6)
        goto done;
    int length = snprintf(last_pose, sizeof(last_pose), "\002SVIK5 11802 %d %d 5%s",
        remote.index, generation, replacement+tail_at);
    if (length < 0 || (size_t)length >= sizeof(last_pose)) goto done;
    // The entity's new position is visible before the reliable reset packet.
    remote.origin[2] += 512;
    VrBoneMatrix teleported_stock[sizeof(stock) / sizeof(*stock)];
    memcpy(teleported_stock, stock, sizeof(stock));
    for (unsigned bone = 0; bone < sizeof(stock) / sizeof(*stock); ++bone)
        for (unsigned axis = 0; axis < 3; ++axis)
            teleported_stock[bone].row[axis][3] += remote.origin[axis];
    simulate_render(studio);
    bool used_stock = !memcmp(drawn, teleported_stock, sizeof(drawn)) &&
        !memcmp(attached_drawn, attached_stock, sizeof(attached_drawn));
    remote.origin[2] -= 512;
    if (!used_stock) {
        fputs("A cached pose survived the stock entity teleport before the relay reset.\n", stderr);
        goto done;
    }
    if (!deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, last_pose)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_stock)) ||
        !read_stock_payload(file, replacement) || !stock_wave_sample(replacement, 11802, remote.index, generation, 7) ||
        !deliver_datagram(relay, &observer_address, observer, replacement)) goto done;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) >= .01f || !attachment_restored) goto done;
    for (unsigned arm = 0; arm < 6; arm += 3)
        if (fabsf(length_between(arm, arm+1) - 12) >= .01f ||
            fabsf(length_between(arm+1, arm+2) - 10) >= .01f) goto done;
    /* A client that opens a panel or loses focus can stop publishing poses.
       Restore the stock rig and verify that the same player can resume. */
    if (!read_stock_payload(file, reset) ||
        sscanf(reset, "\002SVIZ %d %d %d %d", &nonce, &slot, &sender_generation, &sequence) != 4 ||
        nonce != 11802 || slot != remote.index || sender_generation != generation || sequence != 8 ||
        !deliver_datagram(relay, &observer_address, observer, reset) ||
        !deliver_datagram(relay, &observer_address, observer, replacement)) goto done;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock)) || memcmp(attached_drawn, attached_stock, sizeof(attached_stock)) ||
        !read_stock_payload(file, replacement) || !stock_wave_sample(replacement, 11802, remote.index, generation, 9) ||
        !deliver_datagram(relay, &observer_address, observer, replacement)) goto done;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) >= .01f || !attachment_restored) goto done;
    for (unsigned arm = 0; arm < 6; arm += 3)
        if (fabsf(length_between(arm, arm+1) - 12) >= .01f ||
            fabsf(length_between(arm+1, arm+2) - 10) >= .01f) goto done;
    ok = fgetc(file) == EOF && !ferror(file);
done:
    render_attachment = false;
    if (monado) {
        if (ok) printf("Monado tracking through the stock Sven relay and UDP replay drove the Studio model. "
            "The %s wrist rose and returned, the %s held still during tracking, and both arms preserved their joint lengths. "
            "The right arm and attachment faded during controller loss and blended back on recovery. "
            "Headset position loss restored both stock arms and the held model. "
            "The reliable stop reset the pose and rejected a late copy of the last sample.\n",
            left_wave ? "left" : "right", left_wave ? "right" : "left");
        else fputs("The Monado wave failed the stock Sven relay or observer IK check.\n", stderr);
    } else if (!ok) fputs("Stock-server payload failed the wave, reset, slot reuse, visibility, map transition, tracking or teleport check\n", stderr);
    else {
        if (silent_reload) puts("The observer recovered from a silent relay reload and rejected the old subscription's packets.");
        puts("Stock Sven relay payloads drove a fixed-length Studio wave over UDP. Death restored stock animation, the real plugin reload resumed full wrist IK, and the reused slot rejected the previous player's pose.");
        puts("The stock window reset the hidden avatar, blocked a delayed pose and restored fixed-length arms from a fresh visible pose.");
        puts(getenv("SVENVR_TEST_SAME_MAP") ?
            "A same-map restart rejected the old stream and restored fixed-length IK on the same connection." :
            "A level change rejected the old stream and restored fixed-length IK on the same connection.");
        puts("The stock relay preserved one-hand loss, head-only tracking, and both hands recovering with fixed arm lengths.");
        puts("Stock animation covered the teleport before the reset, and a fresh sample restored fixed-length IK.");
        puts("Explicit pose suspension reset the model and held weapon, then resumed on the same connection.");
        if (model_count)
            printf("Stock server wrist messages moved %u installed player and weapon pairs, preserved every joint length, and reset on death.\n",
                model_count);
    }
    if (models)
        for (unsigned m = 0; m < model_count; ++m) {
            free(models[m].low_mesh);
            free(models[m].model.data);
            free(models[m].held.data);
        }
    free(models);
    vr_studio_frame_destroy(&captured);
    if (observer != TestInvalidSocket) close_socket(observer);
    if (relay != TestInvalidSocket) close_socket(relay);
    fclose(file);
    return ok;
}

static void poll_avatar(bool in_world)
{
    ticks += 300;
    vr_avatar_poll(in_world);
}

static bool subscription_retry(void)
{
    char status[512], acknowledgement[12];
    configured_peer = true;
    refused_mode = 6;
    toggle();
    int nonce = refused_nonce;
    if (!nonce || commands != 4 || compact_commands || confirmation_nonce) return false;
    poll_avatar(false);
    if (commands != 4) return false;
    poll_avatar(true);
    if (commands != 7 || compact_commands != 1 || compact_nonce != nonce ||
        confirmation_nonce != nonce || strstr(second_command, ".svenvrwatch 6 ") != second_command)
        return false;
    snprintf(acknowledgement, sizeof(acknowledgement), "\002SVIA %d", nonce);
    receive_pose("TextMsg", sizeof(acknowledgement), acknowledgement);
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "Viewer confirmed")) return false;

    refused_mode = 9;
    ticks += 1000;
    vr_avatar_poll(true);
    if (refused_mode != -1 || commands != 7) return false;
    poll_avatar(true);
    if (commands != 8 || strstr(last_command, ".svenvrwatch 9 ") != last_command) return false;

    refused_mode = 11;
    vr_avatar_reset();
    poll_avatar(true);
    if (refused_nonce == nonce || commands != 15 || confirmation_nonce != nonce) return false;
    nonce = refused_nonce;
    if (receive_init_hud("InitHUD", 0, NULL) != 29) return false;
    poll_avatar(true);
    if (commands != 22 || confirmation_nonce == nonce || confirmation_nonce != compact_nonce)
        return false;

    nonce = confirmation_nonce;
    snprintf(acknowledgement, sizeof(acknowledgement), "\002SVIA %d", nonce);
    receive_pose("TextMsg", sizeof(acknowledgement), acknowledgement);
    ticks += 4000;
    char pose[96];
    snprintf(pose, sizeof(pose), "%d 2 7 3 2 0 0 0 0 8 8 26", nonce);
    deliver_pose('2', pose);
    vr_avatar_poll(true);
    if (commands != 23 || confirmation_nonce != nonce || strstr(last_command, ".svenvrwatch 9 ") != last_command)
        return false;

    /* A relay that loses its viewer table may also stop answering health checks. */
    ticks += 4000;
    vr_avatar_poll(false);
    if (commands != 23) return false;
    poll_avatar(true);
    if (commands != 30 || confirmation_nonce == nonce || confirmation_nonce != compact_nonce)
        return false;
    deliver_pose('2', pose);
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "samples received 0")) return false;
    nonce = confirmation_nonce;
    snprintf(pose, sizeof(pose), "%d 2 7 1 2 0 0 0 0 8 8 24", nonce);
    deliver_pose('2', pose);
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "samples received 1")) return false;

    ticks += 4000;
    vr_avatar_poll(true);
    if (commands != 31 || confirmation_nonce != nonce || strstr(last_command, ".svenvrwatch 9 ") != last_command)
        return false;

    refused_unsubscribes = 2;
    toggle();
    vr_avatar_format_pose_status(status, sizeof(status));
    if (unsubscribe_attempts != 1 || !strstr(status, "Viewer off")) return false;
    vr_avatar_poll(true);
    if (unsubscribe_attempts != 1) return false;
    poll_avatar(false);
    if (unsubscribe_attempts != 2 || commands != 31) return false;
    poll_avatar(true);
    if (unsubscribe_attempts != 3 || commands != 32 || strcmp(last_command, ".svenvrwatch 0"))
        return false;
    poll_avatar(true);
    if (unsubscribe_attempts != 3) return false;

    /* A refused opt-out from one connection must never reach the next. */
    toggle();
    refused_unsubscribes = 1;
    toggle();
    if (unsubscribe_attempts != 4) return false;
    configured_peer = false;
    if (vr_pose_net_connection()) return false;
    configured_peer = true;
    poll_avatar(true);
    if (unsubscribe_attempts != 4) return false;

    /* Re-enrolling before a retry must cancel the pending stop. */
    toggle();
    refused_unsubscribes = 1;
    toggle();
    toggle();
    poll_avatar(true);
    if (unsubscribe_attempts != 5) return false;

    /* A disconnect can also happen immediately before the opt-out command. */
    configured_peer = false;
    if (vr_pose_net_connection()) return false;
    configured_peer = true;
    toggle();
    if (unsubscribe_attempts != 5) return false;
    /* Three same-map sign-ons with the same low performance-counter digits
       used to alternate between two nonces, admitting poses from the first. */
    performance_counter_override = 1800;
    vr_avatar_request_viewing(true);
    poll_avatar(true);
    int oldest_nonce = confirmation_nonce;
    snprintf(pose, sizeof(pose), "%d 2 7 1 2 0 0 0 0 8 8 26", oldest_nonce);
    if (receive_init_hud("InitHUD", 0, NULL) != 29) return false;
    poll_avatar(true);
    int previous_nonce = confirmation_nonce;
    if (receive_init_hud("InitHUD", 0, NULL) != 29) return false;
    poll_avatar(true);
    deliver_pose('2', pose);
    vr_avatar_format_pose_status(status, sizeof(status));
    if (confirmation_nonce == oldest_nonce || confirmation_nonce == previous_nonce ||
        !strstr(status, "samples received 0")) {
        fputs("A repeated sign-on reused a recent subscription or accepted its delayed pose.\n", stderr);
        return false;
    }
    snprintf(pose, sizeof(pose), "%d 2 7 1 2 0 0 0 0 8 8 26", confirmation_nonce);
    deliver_pose('2', pose);
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!strstr(status, "samples received 1")) return false;
    puts("Avatar viewing recovered after queue rejection, same-map sign-on and a silent relay. "
        "A refused opt-out retried only until queued, re-enabled, or disconnected. "
        "Repeated sign-ons rejected a pose from the oldest subscription.");
    return true;
}

static bool packed_pose_boundaries(void)
{
    char packet[] = "\002SVIB Yaf_B_____H__DAABkBkB9BkBkB9AAAABaAABaAABaAA";
    const int expected[20] = {99999, 64, INT_MAX, 32767, 3, -180, -80, -80, -55,
        -80, -80, -55, -180, -180, -90, -180, -90, -180, -90, -180};
    int values[20];
    if (!vr_pose_unpack(packet, sizeof(packet), values) ||
        memcmp(values, expected, sizeof(values)) ||
        vr_pose_unpack(packet, sizeof(packet) - 1, values))
        return false;
    packet[10] = 'C'; /* Overflow the signed connection user ID. */
    if (vr_pose_unpack(packet, sizeof(packet), values)) return false;
    packet[10] = 'B';
    packet[16] = '+';
    return !vr_pose_unpack(packet, sizeof(packet), values);
}

static bool stock_crowd_wave(const StudioInterface *studio, const char *recording,
                            const char *other_recording, unsigned viewer)
{
    enum { LastSender = 32, Poses = 2 * (LastSender - 1) };
    FILE *file = fopen(recording, "r");
    if (!file) return false;
    FILE *other = fopen(other_recording, "r");
    char samples[2][LastSender + 1][128] = {0};
    struct sockaddr_in relay_address, observer_address;
    TestSocket relay = bind_loopback(&relay_address), observer = bind_loopback(&observer_address);
    bool ok = false;
    if (!other || relay == TestInvalidSocket || observer == TestInvalidSocket) goto finish;
    for (unsigned i = 0; i < Poses; ++i) {
        char packet[128];
        int fields[20];
        if (!read_stock_payload(file, packet) || !vr_pose_unpack(packet, strlen(packet) + 1, fields) ||
            fields[0] != confirmation_nonce || fields[1] == (int)viewer ||
            fields[1] < 1 || fields[1] > LastSender ||
            fields[2] <= 0 || fields[4] != 3)
            goto finish;
        bool wave_left = fields[1] % 2 != 0;
        int wave_height = fields[wave_left ? 8 : 11];
        int other_height = fields[wave_left ? 11 : 8];
        if ((wave_height != 20 && wave_height != 26) || other_height != 20) goto finish;
        unsigned stage = wave_height == 26;
        char *saved = samples[stage][fields[1]];
        if (*saved) goto finish;
        strcpy(saved, packet);
    }
    if (fgetc(file) != EOF || ferror(file)) goto finish;

    // Deliver the other recipient's genuine datagrams while our stream is empty.
    // Packets from a player common to both rosters must still be rejected.
    const int other_nonce = viewer == 1 ? 11801 : 11800;
    bool shared_sender = false;
    for (unsigned i = 0; i < Poses; ++i) {
        char packet[128];
        int fields[20];
        if (!read_stock_payload(other, packet) || !vr_pose_unpack(packet, strlen(packet) + 1, fields) ||
            fields[0] != other_nonce ||
            !deliver_datagram(relay, &observer_address, observer, packet)) goto finish;
        if (fields[1] >= 3) shared_sender = true;
    }
    char status[512];
    vr_avatar_format_pose_status(status, sizeof(status));
    if (!shared_sender || fgetc(other) != EOF || ferror(other) ||
        !strstr(status, "samples received 0")) goto finish;

    for (unsigned stage = 0; stage < 3; ++stage) {
        for (unsigned slot = 1; slot <= LastSender; ++slot) {
            if (slot == viewer || (stage && slot % 2 != stage - 1)) continue;
            if (!deliver_datagram(relay, &observer_address, observer, samples[stage != 0][slot])) goto finish;
        }
        ticks += 85;
        for (unsigned slot = 1; slot <= LastSender; ++slot) {
            if (slot == viewer) continue;
            remote.index = slot;
            simulate_render(studio);
            bool wave_left = slot % 2 != 0;
            bool raised = stage == 2 || (stage == 1 && !wave_left);
            if (fabsf(drawn[2].row[2][3] - (raised && !wave_left ? 26 : 20)) > .01f ||
                fabsf(drawn[2].row[2][2] - .42261826f) > .001f ||
                fabsf(drawn[5].row[2][3] - (raised && wave_left ? 26 : 20)) > .01f ||
                fabsf(drawn[6].row[2][2] - .5f) > .001f) goto finish;
            for (unsigned arm = 0; arm < 6; arm += 3)
                if (fabsf(length_between(arm, arm+1) - 12) > .01f ||
                    fabsf(length_between(arm+1, arm+2) - 10) > .01f) goto finish;
        }
    }
    /* Replay ten simulated seconds with alternating 15/16-sender batches.
       Keep actual relay payloads and advance only their sequence numbers. */
    const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char delayed[LastSender + 1][128] = {0};
    unsigned dropped = 0, reordered = 0;
    for (unsigned step = 0; step < 200; ++step) {
        ticks += 50;
        for (unsigned slot = 1; slot <= LastSender; ++slot) {
            if (slot == viewer || slot % 2 != step % 2) continue;
            unsigned round = step / 2, fault = (round + slot) % 20;
            char packet[128];
            strcpy(packet, samples[(round / 5) % 2][slot]);
            unsigned sequence = 32 + round;
            for (unsigned d = 0; d < 3; ++d)
                packet[16+d] = alphabet[(sequence >> (12-6*d)) & 63];
            if (fault == 0) { ++dropped; continue; }
            if (fault == 10) { strcpy(delayed[slot], packet); continue; }
            if (!deliver_datagram(relay, &observer_address, observer, packet)) goto finish;
            if (delayed[slot][0]) {
                if (!deliver_datagram(relay, &observer_address, observer, delayed[slot])) goto finish;
                delayed[slot][0] = 0;
                ++reordered;
            }
        }
        vr_avatar_begin_stereo_frame();
        for (unsigned slot = 1; slot <= LastSender; ++slot) {
            if (slot == viewer) continue;
            remote.index = slot;
            simulate_render(studio);
            if (!memcmp(drawn, stock, sizeof(stock))) goto finish;
            for (unsigned arm = 0; arm < 6; arm += 3)
                if (!(fabsf(length_between(arm, arm+1) - 12) <= .01f &&
                      fabsf(length_between(arm+1, arm+2) - 10) <= .01f)) goto finish;
            VrBoneMatrix first[sizeof(drawn)/sizeof(*drawn)];
            memcpy(first, drawn, sizeof(first));
            simulate_render(studio);
            if (memcmp(first, drawn, sizeof(first))) goto finish;
        }
        vr_avatar_end_stereo_frame();
    }
    if (dropped != 155 || reordered < 150) goto finish;
    printf("Viewer %u sustained 31 stereo teammates over 10 simulated seconds with %u dropped and %u reordered poses.\n",
        viewer, dropped, reordered);
    ticks += 350;
    for (unsigned slot = 1; slot <= LastSender; ++slot) {
        remote.index = slot;
        simulate_render(studio);
        if (memcmp(drawn, stock, sizeof(stock))) goto finish;
    }
    ok = true;
finish:
    if (relay != TestInvalidSocket) close_socket(relay);
    if (observer != TestInvalidSocket) close_socket(observer);
    if (other) fclose(other);
    fclose(file);
    if (ok)
        printf("Viewer %u rejected the other subscription and saw all 31 teammates wave at fixed arm lengths before returning to stock animation.\n",
            viewer);
    else fprintf(stderr, "Crowd recording failed for viewer %u.\n", viewer);
    return ok;
}

#ifdef _WIN32
static void cleanup_winsock(void) { WSACleanup(); }
#endif

int main(int argc, char **argv)
{
#ifdef _WIN32
    WSADATA sockets;
    if (WSAStartup(MAKEWORD(2, 2), &sockets)) return 101;
    if (atexit(cleanup_winsock)) {
        cleanup_winsock();
        return 101;
    }
#endif
    if (!packed_pose_boundaries()) return 100;
    if (set_test_env("SVENVR_AVATAR", "0") || set_test_env("SVENVR_VULKAN_WORLD", "1") ||
        set_test_env("SVENVR_VIEWMODEL_GRIP", NULL)) return 1;
    bool loopback = argc == 2 && !strcmp(argv[1], "--loopback");
    bool listen = argc == 2 && !strcmp(argv[1], "--listen-host");
    bool steam = argc == 2 && !strcmp(argv[1], "--steam-peer");
    bool manual = argc == 2 && !strcmp(argv[1], "--manual-peer");
    bool retry = argc == 2 && !strcmp(argv[1], "--subscription-retry");
    bool stereo_lifecycle = argc == 2 && !strcmp(argv[1], "--stereo-lifecycle");
    bool helper_arm = argc == 2 && !strcmp(argv[1], "--helper-arm");
    bool stock_relay = argc >= 3 && (argc - 3) % 2 == 0 && !strcmp(argv[1], "--stock-relay");
    bool engine_textmsg = argc == 5 && !strcmp(argv[1], "--stock-monado-textmsg");
    bool stock_monado = engine_textmsg || (argc == 5 && !strcmp(argv[1], "--stock-monado"));
    bool stock_crowd = argc == 5 && !strcmp(argv[1], "--stock-crowd") &&
        (!strcmp(argv[2], "1") || !strcmp(argv[2], "2"));
    unsigned crowd_viewer = stock_crowd ? (unsigned)(argv[2][0] - '0') : 0;
    bool scope_models = argc == 4 && !strcmp(argv[1], "--scope-models");
    if (argc != 1 && !loopback && !listen && !steam && !manual && !retry && !helper_arm && !stereo_lifecycle &&
        !stock_relay && !stock_monado && !stock_crowd && !scope_models) return 1;
    struct {
        void (*init)(void);
        void (*status)(NetStatus *);
    } net = {.status = connection_status};
    struct {
        void *before_register[14];
        struct ViewmodelCvar *(*register_var)(const char *, const char *, int);
        void *before_add[2];
        int (*add_command)(const char *, void (*)(void));
        int (*hook_message)(const char *, TextMessage);
        int (*server_command)(const char *);
        void *before_local_player[31];
        const void *(*local_player)(void);
        void *before_hook_event[17];
        void (*hook_event)(const char *, EventCallback);
        void *before_find[2];
        struct ViewmodelCvar *(*find_var)(const char *);
        void *before_level_name;
        const char *(*level_name)(void);
        void *before_net[11];
        void *net;
        void *before_send[10];
        int (*send)(const char *);
        void *remaining[36];
    } api = {.net = &net, .send = send_unreliable, .register_var = register_cvar, .find_var = find_cvar, .add_command = add_command, .hook_message = hook_message, .server_command = server_command, .level_name = level_name,
        .local_player = local_player, .hook_event = hook_event};
    if (set_test_env("SVENVR_POSE_SERVER", "localhost:27137") != 0) return 1;
    connection_port = htons(27137);
    vr_pose_net_bind(&api);
    const void *wrapped_engine = vr_avatar_prepare_engine(&api, 7, true);
    int (*hook_text)(const char *, TextMessage);
    memcpy(&hook_text, (const unsigned char *)wrapped_engine + 18 * sizeof(void *), sizeof(hook_text));
    if (!hook_text("TextMsg", stock_text) || !hook_text("InitHUD", stock_init_hud)) return 97;
    char pose_status[256];
    vr_avatar_format_pose_status(pose_status, sizeof(pose_status));
    if (!strstr(pose_status, "endpoint waiting for match, relay capability 0, sender idle")) return 88;
    char capability[] = "\002SVCP4";
    char notification[] = "\002Game notification";
    configured_peer = true;
    connection_port = htons(27138);
    if (receive_pose("TextMsg", sizeof(capability), capability) != 23) return 98;
    connection_port = htons(27137);
    if (receive_pose("TextMsg", sizeof(notification), notification) != 23 ||
        receive_pose("TextMsg", sizeof(capability), capability) != 1)
        return 99;
    vr_pose_net_reset();
    configured_peer = false;
    if (!hook_text("CurWeapon", stock_weapon) || !check_weapon_messages()) return 48;
    if (!hook_text("Flashlight", stock_flashlight) || !check_flashlight_messages()) return 49;
    void (*hook_shot)(const char *, EventCallback);
    memcpy(&hook_shot, (const unsigned char *)wrapped_engine + 69 * sizeof(void *), sizeof(hook_shot));
    if (!hook_text("Damage", stock_damage) || !check_gameplay_feedback(hook_shot)) return 57;
    if (!hook_text("Geiger", stock_geiger) || !check_geiger_messages()) return 76;
    vr_avatar_init();
    if (!toggle) return 2;
    if (retry) return subscription_retry() ? 0 : 102;
    toggle();
    if (commands) return 3;

    configured_peer = true;
    // The third subscription replays stock-server messages recorded as 11800.
    performance_counter_override = 1798;
    toggle();
    performance_counter_override = 0;
    if (compact_commands != 1 || compact_nonce != 11798 ||
        commands != 7 || strcmp(mode2_command, ".svenvrwatch 2 11798") ||
        strcmp(earliest_command, ".svenvrwatch 3 11798") || strcmp(oldest_command, ".svenvrwatch 4 11798") ||
        strcmp(first_command, ".svenvrwatch 5 11798") || strcmp(second_command, ".svenvrwatch 6 11798") ||
        strcmp(previous_command, ".svenvrwatch 7 11798") || strcmp(last_command, ".svenvrwatch 8 11798")) return 4;
    vr_avatar_reset();
    poll_avatar(false);
    if (commands != 7) return 5;
    poll_avatar(true);
    if (commands != 14 || strcmp(mode2_command, ".svenvrwatch 2 11799") ||
        strcmp(last_command, ".svenvrwatch 8 11799")) return 6;

    configured_peer = false;
    poll_avatar(true);
    poll_avatar(true);
    if (commands != 14) return 7;
    configured_peer = true;
    poll_avatar(false);
    if (commands != 14) return 8;
    poll_avatar(true);
    if (commands != 21 || strcmp(mode2_command, ".svenvrwatch 2 11800") ||
        strcmp(last_command, ".svenvrwatch 8 11800")) return 9;

    StudioApi engine = {.model_extradata = model_extradata, .get_model_by_index = get_model_by_index,
        .current_entity = current_entity, .bone_transform = bone_transform,
        .light_transform = light_transform, .rotation_matrix = rotation_matrix, .setup_model = setup_model,
        .set_header = set_header, .draw_points = draw_points, .set_remap_colors = stock_remap_colors};
    void *studio_interface = NULL;
    if (!receive_pose || !vr_avatar_studio_interface(load_studio, 1, &studio_interface, &engine, true))
        return 11;
    if (wrapped->set_remap_colors == stock_remap_colors || !wrapped->set_remap_colors) return 55;
    vr_avatar_capture_studio(&captured, NULL);
    wrapped->set_remap_colors(85, 170);
    vr_avatar_capture_studio(NULL, NULL);
    if (stock_top != 85 || stock_bottom != 170) return 55;
    const StudioInterface *studio = studio_interface;
    if (helper_arm) return helper_arm_wave(studio) ? 0 : 104;
    if (stereo_lifecycle) return stereo_pose_lifecycle(studio) ? 0 : 117;
    if (scope_models) {
        if (!check_scope_model(studio, argv[2], "crossbow parent", (const float[3]){-.01f, .75f, 2.975f}, .88f) ||
            !check_scope_model(studio, argv[3], "Stock", (const float[3]){9.99f, 5.68f, -5.765f}, 2.2f))
            return 103;
        puts("The installed crossbow and M40A1 eyepieces followed animated bones and left-hand mirroring.");
        return 0;
    }
    if (loopback || listen || steam || manual) {
        WavePeer peer = listen ? WaveListen : steam ? WaveSteam : manual ? WaveManual : WaveIPv4;
        return loopback_wave(studio, &api, peer) ? 0 : 40;
    }
    if (stock_relay || stock_monado)
        return stock_relay_wave(studio, argv[2], (unsigned)(argc - 3) / 2, argv + 3, stock_monado, engine_textmsg) ? 0 : 54;
    if (stock_crowd) {
        if (crowd_viewer == 2) {
            vr_avatar_reset();
            poll_avatar(true);
        }
        return stock_crowd_wave(studio, argv[3], argv[4], crowd_viewer) ? 0 : 101;
    }
    vr_avatar_capture_studio(&captured, NULL);
    remote.render_mode = 2;
    remote.render_amount = 128;
    simulate_render(studio);
    float opacity;
    if (captured.count != 3 ||
        vr_studio_vertex_blend(&captured.vertices[0], false, &opacity) != VrBrushAlpha ||
        opacity != 128.f/255) return 81;
    captured.count = 0;
    remote.render_amount = 0;
    simulate_render(studio);
    if (captured.count) return 82;
    remote.render_mode = 0;
    remote.index = 3;
    remote.origin[0] = 131064;
    remote.origin[1] = -131064;
    deliver_pose('1', "11800 3 6 1 2 0 0 0 0 131072 -131056 20");
    simulate_render(studio);
    if (captured.count != 3 || fabsf(drawn[2].row[2][3] - 20) > .03f ||
        fabsf(length_between(0, 1) - 12) > .03f || fabsf(length_between(1, 2) - 10) > .03f ||
        captured.vertices[0].position[0] < 131064 || captured.vertices[0].position[1] > -131040)
        return 83;
    captured.count = 0;
    /* A corrupt unused hand cannot push out an otherwise valid pose. */
    deliver_pose('1', "11800 3 6 2 2 0 0 -131201 0 131072 -131056 26");
    ticks += 85;
    simulate_render(studio);
    if (captured.count != 3 || fabsf(drawn[2].row[2][3] - 20) > .03f) return 84;
    captured.count = 0;
    deliver_pose('2', "11800 3 6 2 2 0 0 0 0 8 8 26");
    ticks += 85;
    simulate_render(studio);
    if (captured.count != 3 || fabsf(drawn[2].row[2][3] - 26) > .03f ||
        fabsf(length_between(0, 1) - 12) > .03f || fabsf(length_between(1, 2) - 10) > .03f)
        return 85;
    captured.count = 0;
    remote.index = 2;
    remote.origin[0] = remote.origin[1] = 0;
    vr_avatar_capture_studio(NULL, NULL);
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
    simulate_render(studio);
    if (fabsf(drawn[2].row[0][3] - (stock[2].row[0][3] + remote.origin[0])) > .01f ||
        fabsf(drawn[2].row[2][3] - stock[2].row[2][3]) > .01f) return 48;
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
    // A stock position update can arrive before the server's teleport reset.
    vr_avatar_begin_stereo_frame();
    deliver_pose('2', "11800 2 7 3 3 0 8 -8 26 8 8 26");
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 22;
    ticks += 85;
    deliver_pose('2', "11800 2 7 4 3 0 8 -8 26 8 8 26");
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 23;
    vr_avatar_end_stereo_frame();
    simulate_render(studio);
    if (fabsf(drawn[5].row[2][3] - 26) > .01f ||
        fabsf(length_between(3, 4) - 12) > .01f || fabsf(length_between(4, 5) - 10) > .01f)
        return 23;
    deliver_pose('2', "11800 2 7 5 2 0 0 0 0 8 8 26");
    ticks += 55;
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
    VrBoneMatrix arm_before_head_turn[3];
    memcpy(arm_before_head_turn, drawn, sizeof(arm_before_head_turn));
    deliver_pose('3', "11800 2 7 7 2 60 0 0 0 8 8 26 0 90");
    simulate_render(studio);
    if (memcmp(&drawn[6], &stock[6], sizeof(*stock))) return 28;
    ticks += 85;
    simulate_render(studio);
    if (memcmp(drawn, arm_before_head_turn, sizeof(arm_before_head_turn))) return 116;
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
    /* Resume a 15-degree stock head animation when an active stream drops to v3. */
    VrBoneMatrix level_head = stock[6];
    stock[6] = (VrBoneMatrix){{{.258819f,0,.965926f,0}, {0,1,0,0}, {-.965926f,0,.258819f,35}}};
    deliver_pose('3', "11800 2 7 12 2 0 0 0 0 8 8 26 0 0");
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f) return 49;
    ticks += 42;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .38316f) > .004f) return 53;
    ticks += 43;
    simulate_render(studio);
    if (memcmp(&drawn[6], &stock[6], sizeof(*stock))) return 50;
    deliver_pose('4', "11800 2 7 13 2 0 0 0 0 8 8 26 0 0 30 -30");
    simulate_render(studio);
    if (memcmp(&drawn[6], &stock[6], sizeof(*stock))) return 51;
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f) return 52;
    stock[6] = level_head;

    /* A packet during the fade resumes from exactly the pose already on screen. */
    ticks += 185;
    simulate_render(studio);
    VrBoneMatrix fading_head = drawn[6];
    if (fabsf(fading_head.row[2][2] - .37166f) > .002f) return 60;
    deliver_pose('4', "11800 2 7 14 2 0 0 0 0 8 8 26 0 0 30 -30");
    simulate_render(studio);
    if (memcmp(&drawn[6], &fading_head, sizeof(fading_head))) return 61;

    /* A fully expired pose starts at the stock neck and then blends both yaw and tilt. */
    ticks += 351;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 14;
    deliver_pose('4', "11800 2 7 15 2 60 0 0 0 8 8 26 0 0 30 -30");
    simulate_render(studio);
    if (memcmp(&drawn[6], &stock[6], sizeof(*stock))) return 62;
    ticks += 42;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .25584f) > .002f ||
        fabsf(drawn[6].row[2][3] - stock[6].row[2][3]) > .001f) return 63;
    /* A fresh sample at the relay's 75 ms cadence must not restart recovery. */
    ticks += 33;
    simulate_render(studio);
    VrBoneMatrix recovering_head = drawn[6];
    deliver_pose('4', "11800 2 7 16 2 60 0 0 0 8 8 26 0 0 30 -30");
    simulate_render(studio);
    if (memcmp(&drawn[6], &recovering_head, sizeof(recovering_head))) return 117;
    ticks += 10;
    simulate_render(studio);
    if (fabsf(drawn[6].row[2][2] - .5f) > .001f ||
        fabsf(drawn[6].row[2][3] - stock[6].row[2][3]) > .001f) return 64;

    /* Resubscribing can produce a visibility reset at the current sequence. */
    char same_sequence_reset[] = "\002SVIZ 11800 2 7 16";
    if (receive_pose("TextMsg", sizeof(same_sequence_reset), same_sequence_reset) != 1) return 118;
    deliver_pose('4', "11800 2 7 16 2 60 0 0 0 8 8 26 0 0 30 -30");
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 119;

    /* A wrist crossing +/-180 during a partial recovery should not flip
       around the forearm after only a few milliseconds. */
    for (unsigned version = 3; version <= 5; version += 2) {
        char wrapped_pose[96];
        const char *orientation = version == 5 ? " 0 0 0 0 0 0" : "";
        snprintf(wrapped_pose, sizeof(wrapped_pose), "11800 2 %u 1 2 0 0 0 0 8 8 26 0 175%s", 7 + version, orientation);
        deliver_pose('0' + version, wrapped_pose);
        ticks += 85;
        snprintf(wrapped_pose, sizeof(wrapped_pose), "11800 2 %u 2 1 0 8 -8 24 0 0 0 0 0%s", 7 + version, orientation);
        deliver_pose('0' + version, wrapped_pose);
        ticks += 66;
        snprintf(wrapped_pose, sizeof(wrapped_pose), "11800 2 %u 3 2 0 0 0 0 8 8 26 0 -175%s", 7 + version, orientation);
        deliver_pose('0' + version, wrapped_pose);
        ticks += 40;
        simulate_render(studio);
        VrBoneMatrix before_wrap = drawn[2];
        ticks += 4;
        simulate_render(studio);
        float wrist_dot = 0;
        for (unsigned axis = 0; axis < 3; ++axis)
            wrist_dot += before_wrap.row[axis][2] * drawn[2].row[axis][2];
        if (wrist_dot < .95f || fabsf(length_between(0, 1) - 12) > .01f ||
            fabsf(length_between(1, 2) - 10) > .01f) {
            fprintf(stderr, "SVIK%u wrist twist flipped in four milliseconds (similarity %.3f).\n", version, wrist_dot);
            return 120;
        }
    }

    /* Batched packets can add and lose wrist orientation in one tick.
       Compare with an otherwise identical loss of a legacy wrist. */
    deliver_pose('4', "11800 2 13 1 2 0 0 0 0 8 8 26 0 30 0 0");
    ticks += 85;
    deliver_pose('4', "11800 2 13 3 0 0 0 0 0 0 0 0 0 0 0 0");
    ticks += 55;
    simulate_render(studio);
    VrBoneMatrix legacy_fade = drawn[2];
    if (fabsf(legacy_fade.row[2][3] - stock[2].row[2][3]) < .01f) return 121;

    deliver_pose('4', "11800 2 14 1 2 0 0 0 0 8 8 26 0 30 0 0");
    ticks += 85;
    deliver_pose('5', "11800 2 14 2 2 0 0 0 0 8 8 26 0 30 0 0 0 0 75 90");
    deliver_pose('4', "11800 2 14 3 0 0 0 0 0 0 0 0 0 0 0 0");
    ticks += 55;
    simulate_render(studio);
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned col = 0; col < 4; ++col) {
            if (fabsf(legacy_fade.row[row][col] - drawn[2].row[row][col]) > .001f) {
                fputs("The lost wrist rotated toward an orientation that had never been displayed.\n", stderr);
                return 122;
            }
        }
    }
    if (fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f) return 123;
    ticks += 55;
    simulate_render(studio);
    if (memcmp(drawn, stock, 6*sizeof(*stock))) return 124;

    /* Replacing legacy roll with a full orientation can expose a wrapped
       roll again if a second sample arrives before the transition ends. */
    deliver_pose('4', "11800 2 15 1 2 0 0 0 0 8 8 26 0 175 0 0");
    ticks += 85;
    deliver_pose('5', "11800 2 15 2 2 0 0 0 0 8 8 26 0 -155 0 0 0 0 30 60");
    ticks += 42;
    simulate_render(studio);
    VrBoneMatrix transitioning_wrist = drawn[2];
    deliver_pose('5', "11800 2 15 3 2 0 0 0 0 8 8 26 0 -155 0 0 0 0 30 60");
    simulate_render(studio);
    if (!same_transform(&transitioning_wrist, &drawn[2])) {
        fputs("A fresh sample flipped the wrist during the legacy-to-full roll transition.\n", stderr);
        return 125;
    }
    if (fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f)
        return 126;

    toggle();
    vr_avatar_reset();
    poll_avatar(true);
    if (commands != 22 || strcmp(last_command, ".svenvrwatch 0")) return 10;

    set_test_env("SVENVR_AVATAR", NULL);
    vr_avatar_init();
    poll_avatar(false);
    if (commands != 22) return 42;
    poll_avatar(true);
    if (commands != 29 || strncmp(last_command, ".svenvrwatch 8 ", 15)) return 43;
    int old_nonce, fresh_nonce;
    if (sscanf(last_command, ".svenvrwatch 8 %d", &old_nonce) != 1) return 56;
    ticks += 4100;
    poll_avatar(false);
    if (commands != 29) return 57;
    poll_avatar(true);
    if (commands != 30 || sscanf(last_command, ".svenvrwatch 9 %d", &fresh_nonce) != 1 ||
        fresh_nonce != old_nonce) return 58;

    char status[32], packet[80];
    snprintf(status, sizeof(status), "\002SVIS %d", old_nonce == 99999 ? 10000 : old_nonce+1);
    if (receive_pose("TextMsg", (int)strlen(status)+1, status) != 1) return 59;
    poll_avatar(true);
    if (commands != 30) return 59;
    snprintf(packet, sizeof(packet), "%d 2 7 100 2 0 0 0 0 8 8 26", old_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) return 60;

    snprintf(status, sizeof(status), "\002SVIS %d", old_nonce);
    if (receive_pose("TextMsg", (int)strlen(status)+1, status) != 1) return 61;
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 61;
    poll_avatar(true);
    if (commands != 37 || sscanf(last_command, ".svenvrwatch 8 %d", &fresh_nonce) != 1 ||
        fresh_nonce == old_nonce) return 62;
    deliver_pose('2', packet);
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 63;
    snprintf(packet, sizeof(packet), "%d 2 7 1 2 0 0 0 0 8 8 26", fresh_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f ||
        fabsf(length_between(0, 1)-12) > .01f || fabsf(length_between(1, 2)-10) > .01f) return 64;
    /* The sender can observe a disconnect between two viewer polls. Rejoining the same
     * address must still discard the old observer subscription and its cached pose. */
    configured_peer = false;
    if (vr_pose_net_connection()) return 65;
    configured_peer = true;
    /* The first Studio draw can precede both the next viewer poll and any pose message. */
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 102;
    deliver_pose('2', packet);
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 66;
    poll_avatar(true);
    int rejoin_nonce;
    if (commands != 44 || sscanf(last_command, ".svenvrwatch 8 %d", &rejoin_nonce) != 1 ||
        rejoin_nonce == fresh_nonce) return 67;
    deliver_pose('2', packet);
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 68;
    snprintf(packet, sizeof(packet), "%d 2 7 1 2 0 0 0 0 8 8 26", rejoin_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) return 69;

    /* A single gap stays responsive. Repeated slow arrivals use their cadence. */
    snprintf(packet, sizeof(packet), "%d 2 8 1 2 0 0 0 0 8 8 20", rejoin_nonce);
    deliver_pose('2', packet);
    ticks += 160;
    snprintf(packet, sizeof(packet), "%d 2 8 2 2 0 0 0 0 8 8 26", rejoin_nonce);
    deliver_pose('2', packet);
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) return 85;
    ticks += 75;
    snprintf(packet, sizeof(packet), "%d 2 8 3 2 60 0 0 0 8 8 20", rejoin_nonce);
    deliver_pose('2', packet);
    ticks += 60;
    snprintf(packet, sizeof(packet), "%d 2 8 2 2 0 0 0 0 8 8 26", rejoin_nonce);
    deliver_pose('2', packet);
    ticks += 25;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - (26 - 6.f * 85/160)) > .01f ||
        fabsf(drawn[6].row[1][2] - sinf(1.04719755f * 85/160)) > .01f ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f)
        return 86;
    ticks += 75;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 20) > .01f) return 87;

    /* A slow second eye or scope pass can straddle pose expiry and an incoming sample. */
    vr_avatar_begin_stereo_frame();
    simulate_render(studio);
    VrBoneMatrix first_eye[sizeof(drawn) / sizeof(*drawn)];
    memcpy(first_eye, drawn, sizeof(first_eye));
    ticks += 351;
    simulate_render(studio);
    if (memcmp(first_eye, drawn, sizeof(first_eye))) return 103;
    snprintf(packet, sizeof(packet), "%d 2 8 4 2 60 0 0 0 8 8 26", rejoin_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (memcmp(first_eye, drawn, sizeof(first_eye)) ||
        fabsf(length_between(0, 1) - 12) > .01f || fabsf(length_between(1, 2) - 10) > .01f)
        return 104;
    vr_avatar_end_stereo_frame();
    ticks += 85;
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 26) > .01f) return 105;

    VrBoneMatrix inverted;
    for (int side = 0; side < 2; ++side) {
        snprintf(packet, sizeof(packet), "%d 2 8 %d 2 0 0 0 0 8 8 26 0 0 0 %d",
            rejoin_nonce, 5 + side, side ? -179 : 179);
        deliver_pose('4', packet);
        ticks += 100;
        simulate_render(studio);
        if (!side) inverted = drawn[6];
        else for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                if (fabsf(inverted.row[row][col] - drawn[6].row[row][col]) > .04f) return 120;
    }

    /* The server uses its connection user ID, including on long-running servers. */
    snprintf(packet, sizeof(packet), "%d 2 2147483647 1 2 0 0 0 0 8 8 24", rejoin_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (fabsf(drawn[2].row[2][3] - 24) > .01f) return 72;
    snprintf(packet, sizeof(packet), "\002SVIR %d 2 2147483647", rejoin_nonce);
    receive_pose("TextMsg", (int)strlen(packet)+1, packet);
    snprintf(packet, sizeof(packet), "%d 2 2147483647 2 2 0 0 0 0 8 8 26", rejoin_nonce);
    deliver_pose('2', packet);
    simulate_render(studio);
    if (memcmp(drawn, stock, sizeof(stock))) return 73;

    /* Desktop monitoring still requires an explicit opt-in. */
    vr_avatar_reset();
    vr_avatar_prepare_engine(&api, 7, false);
    vr_avatar_init();
    poll_avatar(true);
    if (commands != 44) return 70;
    if (set_test_env("SVENVR_AVATAR", "1")) return 41;
    vr_avatar_init();
    poll_avatar(true);
    if (commands != 51) return 71;

    set_test_env("SVENVR_AVATAR", NULL);
    set_test_env("SVENVR_POSE_SERVER", NULL);
    vr_avatar_reset();
    vr_avatar_prepare_engine(&api, 7, true);
    if (!vr_avatar_studio_interface(load_studio, 1, &studio_interface, &engine, true)) return 15;
    studio = studio_interface;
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
    memcpy(world, stock, sizeof(stock));
    vr_avatar_capture_studio(&captured, weapon);
    for (unsigned eye = 0; eye < 2; ++eye) {
        captured.count = 0;
        if (studio->draw_model(1) != 1 || memcmp(&drawn_viewmodel, &pose, sizeof(pose)) ||
            memcmp(drawn_angles, pose.angles, sizeof(drawn_angles)) ||
            memcmp(weapon + 0xb48, &stock_pose, sizeof(stock_pose)) ||
            memcmp(weapon + 0x2cc, stock_angles, sizeof(stock_angles)) ||
            drawn_hand != 1 || hand_cvar.value != .25f || strcmp(hand_cvar.string, "0.25") || hand_cvar.flags != 7)
            return 18;
        if (captured.count != 3 || captured.vertices[0].position[0] != pose.origin[0] ||
            captured.vertices[0].position[1] != pose.origin[1] - 4 ||
            captured.vertices[0].light_uv[VrStudioDrawGroup] >= 0)
            return 44;
    }
    vr_avatar_set_viewmodel(weapon, &pose, false);
    captured.count = 0;
    if (studio->draw_model(1) != 1 || drawn_hand != 0 || hand_cvar.value != .25f) return 37;
    if (captured.count != 3 || captured.vertices[0].position[1] != pose.origin[1] + 4) return 45;
    captured.count = 0;
    vr_avatar_hide_viewmodel(weapon);
    drawn_hand = -1;
    if (studio->draw_model(1) != 1 || drawn_hand != -1 || hand_cvar.value != .25f) return 38;
    if (studio->draw_model(3) != 2 || drawn_hand != .25f) return 39;
    if (captured.count) return 46;
    vr_avatar_hide_viewmodel(NULL);
    vr_avatar_set_viewmodel(NULL, NULL, false);
    if (studio->draw_model(1) != 1 || memcmp(&drawn_viewmodel, &stock_pose, sizeof(stock_pose)))
        return 19;
    if (captured.count != 3 || captured.vertices[0].position[1] != stock_pose.origin[1] - 4) return 47;
    if (set_test_env("SVENVR_VIEWMODEL_GRIP", "1") ||
        !vr_avatar_studio_interface(load_studio, 1, &studio_interface, &engine, true)) return 72;
    studio = studio_interface;
    vr_avatar_set_viewmodel(weapon, &pose, true);
    VrBoneMatrix original_light[8];
    memcpy(original_light, light, sizeof(light));
    captured.count = 0;
    if (studio->draw_model(1) != 1 || captured.count != 3 ||
        memcmp(captured.vertices[0].position, pose.origin, sizeof(pose.origin)) ||
        drawn[2].row[1][3] != pose.origin[1] || hand_cvar.value != .25f ||
        world[2].row[1][3] != pose.origin[1] + fixture_wrist_side ||
        drawn_light[2].row[1][3] != original_light[2].row[1][3] - fixture_wrist_side ||
        memcmp(light, original_light, sizeof(light))) return 73;

    vr_avatar_set_viewmodel(weapon, &pose, false);
    captured.count = 0;
    if (studio->draw_model(1) != 1 || captured.count != 3 ||
        memcmp(captured.vertices[0].position, pose.origin, sizeof(pose.origin)) ||
        drawn[2].row[1][3] != pose.origin[1] ||
        world[2].row[1][3] != pose.origin[1] + fixture_wrist_side) return 74;

    fixture_wrist_side = 49;
    captured.count = 0;
    if (studio->draw_model(1) != 1 || captured.count != 3 ||
        captured.vertices[0].position[1] != pose.origin[1] + fixture_wrist_side) return 75;

    vr_avatar_capture_studio(NULL, NULL);
    vr_studio_frame_destroy(&captured);
    return 0;
}
