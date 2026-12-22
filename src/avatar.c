#include "diagnostics.h"
#include "avatar.h"
#include "avatar_ik.h"
#include "game_files.h"
#include "grenade_command.h"
#include "ladder_command.h"
#include "pose_net.h"
#include "pose_wire.h"
#include "sven_world.h"
#include <SDL_timer.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PlayerSlots = 64, StudioVersion = 1, ClientApiVersion = 7 };
enum {
    PoseIntervalMs = 85, SlowPoseIntervalMs = 125, MaxPoseIntervalMs = 200,
    PoseFadeMs = 110, PoseTimeoutMs = 350,
    /* The relay allows offsets out to 85 units. Leave margin for render interpolation. */
    LegacyPoseRadius = 128,
    /* A relay can advance its 15-bit sequence once every 75 ms. */
    PoseHalfSequenceMs = 16384 * 75,
};
typedef int (*UserMessage)(const char *, int, void *);
typedef struct {
    int flags, entity_index;
    unsigned char before_damage[0x30 - 2 * sizeof(int)];
    float damage;
    float unused_fparam;
    int pitch;
} GameEventArgs;
_Static_assert(offsetof(GameEventArgs, damage) == 0x30 && offsetof(GameEventArgs, pitch) == 0x38,
    "Sven Gauss event argument ABI");
typedef void (*GameEvent)(GameEventArgs *);
typedef struct ViewmodelCvar {
    const char *name, *string;
    int flags;
    float value;
} ViewmodelCvar;
typedef ViewmodelCvar *(*FindCvar)(const char *);
typedef ViewmodelCvar *(*RegisterCvar)(const char *, const char *, int);
#if UINTPTR_MAX == UINT32_MAX
_Static_assert(offsetof(ViewmodelCvar, value) == 0xc, "Sven 5.26 cvar value ABI");
#endif
typedef struct {
    void *before_add_command[17];
    int (*add_command)(const char *, void (*)(void));
    int (*hook_message)(const char *, UserMessage);
    int (*server_command)(const char *);
    void *before_local_player[31];
    const void *(*local_player)(void);
    void *before_hook_event[17];
    void (*hook_event)(const char *, GameEvent);
    void *before_level_name[4];
    const char *(*level_name)(void);
    void *remaining[59];
} EngineTable;

typedef struct { int index, player; } EntityPrefix;
typedef struct {
    unsigned char before_state_angles[0x2cc];
    float state_angles[3];
    unsigned char before_render_pose[0xb48 - 0x2d8];
    VrViewmodelPose render;
} ViewEntity;
_Static_assert(offsetof(ViewEntity, render.angles) == 0xb54, "Sven 5.26 render angles ABI");
typedef struct {
    void *before_extradata[4];
    const void *(*model_extradata)(const void *);
    const void *(*get_model_by_index)(int index);
    const EntityPrefix *(*current_entity)(void);
    void *before_transforms[9];
    VrBoneMatrix *(*bone_transform)(void);
    VrBoneMatrix *(*light_transform)(void);
    void *alias_transform;
    const VrBoneMatrix *(*rotation_matrix)(void);
    void (*setup_model)(int, void **, void **);
    void *before_points[4];
    void (*draw_points)(void);
    void *before_remap[4];
    void (*set_remap_colors)(int top, int bottom);
    void *before_header[4];
    void (*set_header)(const void *);
    void *remaining[11];
} StudioTable;

typedef struct {
    int type, number;
    unsigned char before_weapon_model[0xb4 - 2*sizeof(int)];
    int weapon_model;
} PlayerState;
_Static_assert(offsetof(PlayerState, weapon_model) == 0xb4, "Sven 5.26 weapon model ABI");
typedef struct {
    int version;
    int (*draw_model)(int);
    int (*draw_player)(int, PlayerState *);
} StudioInterface;

typedef struct {
    uint32_t magic;
    int version;
    char name[64];
    int length;
    float bounds[15];
    int flags, bones, bone_offset;
} StudioHeader;

typedef struct {
    char name[32];
    int parent;
    unsigned char remaining[76];
} StudioBone;

_Static_assert(offsetof(EngineTable, hook_event) == 69 * sizeof(void *), "GoldSrc event hook slot");
_Static_assert(offsetof(EngineTable, level_name) == 74 * sizeof(void *), "GoldSrc level name slot");
_Static_assert(sizeof(EngineTable) == 134 * sizeof(void *), "Sven 5.26 client table");
_Static_assert(offsetof(StudioTable, set_remap_colors) == 30 * sizeof(void *), "GoldSrc Studio remap slot");
_Static_assert(sizeof(StudioTable) == 47 * sizeof(void *), "Sven 5.26 Studio API");
_Static_assert(sizeof(StudioHeader) == 148 && sizeof(StudioBone) == 112, "Studio v10 layout");

typedef struct {
    VrVec3 previous, target;
    float previous_twist, twist;
    VrWristRotation previous_rotation, rotation;
    float previous_orientation, orientation;
    uint32_t received, lost, regained, interval;
    float loss_from, recovery_from;
    bool valid, fading;
} RemoteHand;

typedef struct {
    unsigned received, applied[2];
    float max_length_delta;
    float wrist_height_low[2], wrist_height_high[2];
} PoseDrawStats;

typedef struct {
    VrVec3 origin;
    uint32_t at;
    bool known;
} PoseRenderPosition;

typedef struct {
    int generation, sequence, reset_sequence;
    float previous_yaw, yaw;
    VrHeadTilt previous_tilt, tilt;
    float previous_tilt_weight, tilt_weight, head_recovery_from;
    uint32_t received, reset_received, interval, last_gap, head_regained;
    bool relative, retired, active, reset_seen;
    unsigned applied_hands;
    PoseDrawStats draw_stats;
    RemoteHand hands[2];
    PoseRenderPosition render_position;
} RemotePose;

enum { ArmJoints = 3, HeadJoint = 2*ArmJoints };
_Static_assert(HeadJoint + 1 == VR_ATTACHMENT_JOINTS, "Avatar attachment joints");

typedef struct {
    int slot, weapon_index;
    const void *weapon_model;
    const StudioHeader *weapon_header;
    VrAttachmentJoint joints[VR_ATTACHMENT_JOINTS];
    unsigned solved_joints;
} PlayerDraw;

static EngineTable game_engine;
static StudioTable studio_engine;
static StudioInterface studio_client, studio_wrapped;
static UserMessage stock_text_message, stock_weapon_message, stock_flashlight_message,
    stock_damage_message, stock_geiger_message;
static VrGameplayFeedback feedback;
static uint32_t shot_at, damage_at, gauss_spin_at;
static bool gauss_spinning;
static unsigned geiger_range;
static int active_weapon;
static unsigned menu_slots;
static uint32_t menu_until;
static bool menu_expires;
static UserMessage stock_menu_message;
static bool watch_gameplay, flashlight_on;
static int subscription, last_subscription;
static const int subscription_modes[] = {2, 3, 4, 5, 6, 7, 8, 10, 11};
static unsigned subscription_next;
enum { SubscriptionModeCount = sizeof(subscription_modes) / sizeof(subscription_modes[0]) };
static uint32_t subscription_checked_at, subscription_confirmed_at, subscription_alive_at, avatar_connection;
static uint32_t unsubscribe_connection, unsubscribe_attempt_at;
static bool subscription_confirmed;
enum { ViewerPollMs = 250, ViewerCheckMs = 1000, LegacyViewerCheckMs = 4000,
    ViewerConfirmationMs = 2500, ViewerRetryMs = 4000 };
static PlayerDraw *active_player;
static bool enabled, viewing_requested, traced_pose, traced_mesh;
static unsigned char *tracked_weapon;
static void *hidden_weapon;
static VrViewmodelPose weapon_pose;
static ViewmodelCvar *viewmodel_hand;
static bool mirror_weapon, anchor_viewmodel_grip, drawing_tracked_weapon;
static const StudioHeader *active_header;
#ifdef SVENVR_HAVE_WORLD
static VrStudioFrame *studio_frame;
static const void *studio_viewmodel;
static const void *selected_submodel;
static const void *pending_header;
static const char *pending_model, *studio_model;
static uint32_t studio_colors;
#endif
static RemotePose poses[PlayerSlots+1];
static RemotePose stereo_poses[PlayerSlots+1];
static uint32_t stereo_pose_time;
static bool stereo_poses_valid;
static unsigned received_samples, applied_wrist_samples;
static unsigned applied_hand_samples[2];
static float max_arm_length_delta;
static char avatar_level[VrLevelNameSize];

void vr_avatar_reset(void)
{
    subscription = 0;
    subscription_next = 0;
    subscription_confirmed = false;
    stereo_poses_valid = false;
    memset(poses, 0, sizeof(poses));
    received_samples = applied_wrist_samples = 0;
    applied_hand_samples[0] = applied_hand_samples[1] = 0;
    max_arm_length_delta = 0;
    traced_pose = traced_mesh = false;
}

static bool avatar_peer(void);

void vr_avatar_begin_stereo_frame(void)
{
    /* Validate the endpoint and level once for the whole snapshot. Incoming
       messages and HUD resets still invalidate it immediately. */
    if (subscription) avatar_peer();
    stereo_poses_valid = subscription != 0;
    if (!stereo_poses_valid) return;
    /* Both eyes and the scope use the pose stream as it stood at the first view. */
    stereo_pose_time = SDL_GetTicks();
    memcpy(stereo_poses, poses, sizeof(stereo_poses));
}

void vr_avatar_end_stereo_frame(void)
{
    stereo_poses_valid = false;
}

static bool avatar_level_current(void)
{
    if (!game_engine.level_name) return true;
    const char *level = game_engine.level_name();
    size_t length = level ? strnlen(level, sizeof(avatar_level)) : 0;
    if (!length || length == sizeof(avatar_level)) {
        if (avatar_level[0]) vr_avatar_reset();
        avatar_level[0] = '\0';
        return false;
    }
    if (strcmp(avatar_level, level)) {
        vr_avatar_reset();
        memcpy(avatar_level, level, length + 1);
    }
    return true;
}

static bool avatar_check_peer(uint32_t connection)
{
    if (connection != avatar_connection) {
        vr_avatar_reset();
        avatar_connection = connection;
        avatar_level[0] = '\0';
    }
    return connection && avatar_level_current();
}

static bool avatar_peer(void)
{
    return avatar_check_peer(vr_pose_net_connection());
}

void vr_avatar_format_pose_status(char *out, size_t size)
{
    uint32_t now = SDL_GetTicks();
    VrPoseNetStatus net = vr_pose_net_status(now);
    bool in_level = avatar_check_peer(net.connection);
    unsigned fresh_players = 0;
    if (in_level)
        for (unsigned i = 1; i <= PlayerSlots; ++i)
            if (poses[i].active && now - poses[i].received < PoseTimeoutMs) ++fresh_players;
    const char *peer = net.connection ? "matched" : net.configured ? "waiting for match" : "unconfigured";
    const char *viewer = !viewing_requested || !net.configured ? "off" :
        !subscription ? "waiting" :
        subscription_confirmed && now-subscription_confirmed_at < ViewerConfirmationMs ? "confirmed" : "requested";
    const char *throws = !net.throws_enabled ? "off" : net.throws_confirmed ? "confirmed" : "waiting for server";
    const char *ladder = !net.ladder_enabled ? "off" : net.ladder_confirmed ? "confirmed" : "waiting for server";
    snprintf(out, size, "SvenVR pose status: endpoint %s, relay capability %u, sender %s\n"
        "Viewer %s, fresh players %u, samples received %u, wrist samples applied %u\n"
        "Left wrist samples %u, right wrist samples %u, max arm length delta %.5f units\n"
        "Physical grenade server support %s\n"
        "Independent ladder server support %s\n", peer,
        net.capability, net.recent_pose ? "recent queued pose" : "idle", viewer, fresh_players,
        received_samples, applied_wrist_samples,
        applied_hand_samples[0], applied_hand_samples[1], max_arm_length_delta, throws, ladder);
}

void vr_avatar_report_pose_players(void (*print)(const char *))
{
    if (!avatar_peer()) return;
    uint32_t now = SDL_GetTicks();
    for (unsigned slot = 1; slot <= PlayerSlots; ++slot) {
        const RemotePose *pose = &poses[slot];
        const PoseDrawStats *stats = &pose->draw_stats;
        if (!stats->received || pose->retired) continue;
        bool fresh = pose->active && now - pose->received < PoseTimeoutMs;
        char line[256];
        snprintf(line, sizeof(line), "Player slot %u (userid %d), %s: received %u, "
            "left wrist applied %u, right wrist applied %u, max arm length delta %.5f units, "
            "wrist height range left %.2f, right %.2f units\n",
            slot, pose->generation, fresh ? "fresh pose" : "idle", stats->received,
            stats->applied[0], stats->applied[1], stats->max_length_delta,
            stats->wrist_height_high[0] - stats->wrist_height_low[0],
            stats->wrist_height_high[1] - stats->wrist_height_low[1]);
        print(line);
    }
}

static void subscribe_avatar(uint32_t now)
{
    if (!subscription) {
        /* Seed once. Reusing a recent nonce after sign-on could admit an old pose. */
        if (!last_subscription)
            subscription = (int)(SDL_GetPerformanceCounter() % 90000) + 10000;
        else
            subscription = last_subscription == 99999 ? 10000 : last_subscription + 1;
        last_subscription = subscription;
    }
    char command[40];
    /* Older plugins retain the newest mode they understand. */
    for (; subscription_next < SubscriptionModeCount; ++subscription_next) {
        snprintf(command, sizeof(command), ".svenvrwatch %d %d", subscription_modes[subscription_next], subscription);
        if (game_engine.server_command(command) <= 0) return;
    }
    subscription_checked_at = now;
}

static void unsubscribe_avatar(uint32_t now)
{
    unsubscribe_attempt_at = now;
    if (vr_pose_net_connection() != unsubscribe_connection || !game_engine.server_command ||
        game_engine.server_command(".svenvrwatch 0") > 0)
        unsubscribe_connection = 0;
}

void vr_avatar_poll(bool in_world)
{
    static uint32_t last_check;
    uint32_t now = SDL_GetTicks();
    if (unsubscribe_connection && now - unsubscribe_attempt_at >= ViewerPollMs)
        unsubscribe_avatar(now);
    if (!viewing_requested || now-last_check < ViewerPollMs) return;
    last_check = now;
    if (avatar_peer() && in_world) {
        /* An older relay may ignore the health check after a live replacement.
           A fresh valid pose also proves the current subscription is alive. */
        if (subscription_confirmed && now - subscription_alive_at >= ViewerRetryMs)
            vr_avatar_reset();
        if (!subscription || subscription_next < SubscriptionModeCount) {
            subscribe_avatar(now);
        } else if (now-subscription_checked_at >= (subscription_confirmed ? ViewerCheckMs : LegacyViewerCheckMs)) {
            char command[40];
            snprintf(command, sizeof(command), ".svenvrwatch 9 %d", subscription);
            if (game_engine.server_command(command) > 0)
                subscription_checked_at = now;
        }
    }
}

static bool parse(const char *text, int *output, unsigned fields)
{
    for (unsigned i = 0; i < fields; ++i) {
        if (*text++ != ' ' || (*text != '-' && (*text < '0' || *text > '9'))) return false;
        char *end;
        errno = 0;
        long value = strtol(text, &end, 10);
        if (end == text || errno || value < INT_MIN || value > INT_MAX) return false;
        output[i] = (int)value;
        text = end;
    }
    return *text == '\0';
}

static float pose_fraction(uint32_t elapsed, uint32_t interval)
{
    return fminf(1, elapsed / (float)interval);
}

static VrVec3 hand_target(const RemoteHand *hand, uint32_t now)
{
    float blend = pose_fraction(now - hand->received, hand->interval);
    VrVec3 a = hand->previous, b = hand->target;
    return (VrVec3){a.x+(b.x-a.x)*blend, a.y+(b.y-a.y)*blend, a.z+(b.z-a.z)*blend};
}

static float hand_twist(const RemoteHand *hand, uint32_t now)
{
    float blend = pose_fraction(now - hand->received, hand->interval);
    return hand->previous_twist + blend * (hand->twist - hand->previous_twist);
}

static float wrist_orientation_weight(const RemoteHand *hand, uint32_t now)
{
    float blend = pose_fraction(now - hand->received, hand->interval);
    return hand->previous_orientation + blend*(hand->orientation - hand->previous_orientation);
}

static VrWristRotation wrist_rotation(const RemoteHand *hand, uint32_t now)
{
    float blend = pose_fraction(now - hand->received, hand->interval);
    return vr_wrist_interpolate(hand->previous_rotation, hand->rotation, blend);
}

static float hand_weight(const RemoteHand *hand, uint32_t now)
{
    if (!hand->valid) return 0;
    uint32_t age = now - hand->received;
    if (age >= PoseTimeoutMs) return 0;
    float timeout = (PoseTimeoutMs - age) / (float)PoseFadeMs;
    if (hand->fading) {
        uint32_t elapsed = now - hand->lost;
        if (elapsed >= PoseFadeMs) return 0;
        float remaining = (PoseFadeMs - elapsed) / (float)PoseFadeMs;
        return fminf(timeout, hand->loss_from * remaining);
    }
    float recovery = fminf(1, (now - hand->regained) / (float)PoseIntervalMs);
    return fminf(timeout, hand->recovery_from + (1 - hand->recovery_from) * recovery);
}

static float head_weight(const RemotePose *pose, uint32_t now)
{
    uint32_t age = now - pose->received;
    if (age >= PoseTimeoutMs) return 0;
    float recovery = pose_fraction(now - pose->head_regained, PoseIntervalMs);
    float timeout = (PoseTimeoutMs - age) / (float)PoseFadeMs;
    return fminf(timeout, pose->head_recovery_from + (1 - pose->head_recovery_from) * recovery);
}

static float pose_yaw(const RemotePose *pose, uint32_t now)
{
    float fraction = pose_fraction(now - pose->received, pose->interval);
    return pose->previous_yaw + fraction * remainderf(pose->yaw - pose->previous_yaw, 360);
}

static VrHeadTilt pose_tilt(const RemotePose *pose, float fraction)
{
    return (VrHeadTilt){
        pose->previous_tilt.pitch + fraction * (pose->tilt.pitch - pose->previous_tilt.pitch),
        pose->previous_tilt.roll + fraction * (pose->tilt.roll - pose->previous_tilt.roll),
    };
}

static bool sequence_after(int sequence, int previous)
{
    unsigned ahead = (unsigned)(sequence - previous) & 32767u;
    return ahead > 0 && ahead < 16384;
}

static bool pose_newer(const RemotePose *pose, uint32_t now, int generation, int sequence)
{
    if (generation != pose->generation) return generation > pose->generation;
    if (pose->retired) return false;
    return now - pose->received >= PoseHalfSequenceMs || sequence_after(sequence, pose->sequence);
}

static void pose_reset(RemotePose *pose, uint32_t now, int generation, int sequence)
{
    bool recent_reset = pose->generation == generation && pose->reset_seen &&
        now - pose->reset_received < PoseHalfSequenceMs;
    if (recent_reset && pose->reset_sequence == sequence) return;
    /* A viewer-specific visibility reset can fence a sample with the same
       sequence, for example when visibility is checked again after resubscribing. */
    bool at_current_pose = pose->active && pose->generation == generation && pose->sequence == sequence;
    if (at_current_pose || pose_newer(pose, now, generation, sequence)) {
        PoseDrawStats stats = pose->generation == generation ? pose->draw_stats : (PoseDrawStats){0};
        *pose = (RemotePose){.generation = generation, .sequence = sequence, .received = now};
        pose->draw_stats = stats;
    } else {
        if (pose->generation != generation || !pose->active ||
            now - pose->received >= PoseTimeoutMs || !sequence_after(pose->sequence, sequence) ||
            (recent_reset && !sequence_after(sequence, pose->reset_sequence)))
            return;

        /* The fresh pose arrived first. Drop any interpolation anchored to
           the old body and any wrist missing from the fresh sample. */
        for (unsigned i = 0; i < 2; ++i) {
            RemoteHand *hand = &pose->hands[i];
            if (hand->fading) {
                *hand = (RemoteHand){0};
            } else if (hand->valid) {
                hand->previous = hand->target;
                hand->previous_twist = hand->twist;
                hand->previous_rotation = hand->rotation;
                hand->previous_orientation = hand->orientation;
                hand->recovery_from = 1;
            }
        }
        pose->previous_yaw = pose->yaw;
        pose->previous_tilt = pose->tilt;
        pose->previous_tilt_weight = pose->tilt_weight;
        pose->head_recovery_from = 1;
        pose->last_gap = 0;
        pose->render_position.known = false;
    }
    pose->reset_seen = true;
    pose->reset_sequence = sequence;
    pose->reset_received = now;
}

static int text_message(const char *name, int length, void *message)
{
    const char *text = message;
    uint32_t connection = text && length >= 7 && !memcmp(text, "\002SV", 3) ?
        vr_pose_net_connection() : 0;
    if (!connection) return stock_text_message ? stock_text_message(name, length, message) : 1;
    if (length == 7 && !memcmp(text, "\002SVCP", 5) && !text[6] &&
        (text[5] >= '2' && text[5] <= '4')) {
        vr_pose_net_accept_capability(SDL_GetTicks(), (unsigned)(text[5] - '0'));
        return 1;
    }
    if (length == sizeof(SVENVR_GRENADE_REPLY) && !memcmp(text, SVENVR_GRENADE_REPLY, sizeof(SVENVR_GRENADE_REPLY))) {
        vr_pose_net_accept_throw(SDL_GetTicks());
        return 1;
    }
    if (length == sizeof(SVENVR_LADDER_REPLY) && !memcmp(text, SVENVR_LADDER_REPLY, sizeof(SVENVR_LADDER_REPLY))) {
        vr_pose_net_accept_ladder(SDL_GetTicks());
        return 1;
    }
    bool has_viewer_reply = length == 12 && text[11] == '\0' &&
        (!memcmp(text, "\002SVIS ", 6) || !memcmp(text, "\002SVIA ", 6));
    if (has_viewer_reply) {
        int nonce;
        if (avatar_check_peer(connection) && subscription && parse(text+5, &nonce, 1) && nonce == subscription) {
            if (text[4] == 'S') vr_avatar_reset();
            else {
                subscription_confirmed = true;
                subscription_confirmed_at = SDL_GetTicks();
                subscription_alive_at = subscription_confirmed_at;
            }
        }
        return 1;
    }
    if (length >= 8 && length <= 128 && !memcmp(text, "\002SVIR ", 6) &&
        memchr(text+1, '\0', (size_t)length-1) == text+length-1) {
        int v[3];
        if (avatar_check_peer(connection) && subscription && parse(text+5, v, 3) &&
            v[0] == subscription && v[1] >= 1 && v[1] <= PlayerSlots && v[2] >= 1 &&
            poses[v[1]].generation <= v[2])
            poses[v[1]] = (RemotePose){.generation = v[2], .retired = true};
        return 1;
    }
    if (length >= 8 && length <= 128 && !memcmp(text, "\002SVIZ ", 6) &&
        memchr(text+1, '\0', (size_t)length-1) == text+length-1) {
        int v[4];
        uint32_t now = SDL_GetTicks();
        if (avatar_check_peer(connection) && subscription && parse(text+5, v, 4) &&
            v[0] == subscription && v[1] >= 1 && v[1] <= PlayerSlots && v[2] >= 1 &&
            v[3] >= 0 && v[3] <= 32767)
            pose_reset(&poses[v[1]], now, v[2], v[3]);
        return 1;
    }
    bool packed = length >= 6 && !memcmp(text + 1, "SVIB ", 5);
    if (packed || (length >= 8 && length <= 128 &&
        memcmp(text + 1, "SVIK", 4) == 0 && text[5] >= '1' && text[5] <= '5' &&
        text[6] == ' ' && memchr(text+1, '\0', (size_t)length-1) == text+length-1)) {
        char version = packed ? '5' : text[5];
        bool relative = version >= '2', extended = version >= '3', head_tracking = version >= '4';
        bool wrists = version == '5';
        int v[20] = {0};
        int fields = wrists ? 20 : head_tracking ? 16 : extended ? 14 : 12;
        if (!avatar_check_peer(connection) || !subscription ||
            !(packed ? vr_pose_unpack(text, (size_t)length, v) : parse(text + 6, v, fields)) ||
            v[0] != subscription || v[1] < 1 || v[1] > PlayerSlots ||
            v[2] < 1 || v[3] < 0 || v[3] > 32767 || v[4] < (head_tracking ? 0 : 1) || v[4] > 3 ||
            v[5] < -180 || v[5] > 180 || v[12] < -180 || v[12] > 180 ||
            v[13] < -180 || v[13] > 180 || v[14] < -90 || v[14] > 90 ||
            v[15] < -180 || v[15] > 180 ||
            v[16] < -90 || v[16] > 90 || v[17] < -180 || v[17] > 180 ||
            v[18] < -90 || v[18] > 90 || v[19] < -180 || v[19] > 180)
            return 1;

        if (relative) {
            for (unsigned i = 0; i < 2; ++i) {
                const int *hand = &v[6+i*3];
                if (hand[0] < -80 || hand[0] > 80 || hand[1] < -80 || hand[1] > 80 ||
                    hand[2] < -55 || hand[2] > 80)
                    return 1;
                if ((v[4] & (1 << i)) &&
                    hand[0]*hand[0] + hand[1]*hand[1] + hand[2]*hand[2] > 85*85)
                    return 1;
            }
        } else {
            const int limit = VrSvenWorldLimit + LegacyPoseRadius;
            for (unsigned i = 6; i < 12; ++i)
                if (v[i] < -limit || v[i] > limit) return 1;
        }
        RemotePose *pose = &poses[v[1]];
        uint32_t now = SDL_GetTicks();
        if (!pose_newer(pose, now, v[2], v[3])) return 1;
        bool same_generation = pose->generation == v[2];
        uint32_t gap = now - pose->received;
        bool had_pose = same_generation && pose->active;
        bool same = had_pose && gap < PoseTimeoutMs;
        bool same_space = had_pose && pose->relative == relative;
        bool steady = same_space && gap < PoseTimeoutMs - PoseFadeMs;
        uint32_t interval = PoseIntervalMs;
        /* Use two slow gaps to distinguish a busy relay from one delayed packet. */
        if (steady && gap >= SlowPoseIntervalMs && pose->last_gap >= SlowPoseIntervalMs) {
            uint32_t shorter = gap < pose->last_gap ? gap : pose->last_gap;
            interval = shorter < MaxPoseIntervalMs ? shorter : MaxPoseIntervalMs;
        }
        if (!same_generation) *pose = (RemotePose){0};
        else if (pose->relative != relative) {
            memset(pose->hands, 0, sizeof(pose->hands));
            pose->render_position.known = false;
        }
        for (unsigned i = 0; i < 2; ++i) {
            RemoteHand *hand = &pose->hands[i];
            if (!(v[4] & (1 << i))) {
                if (hand->valid && !hand->fading) {
                    hand->target = hand_target(hand, now);
                    hand->previous = hand->target;
                    hand->twist = hand_twist(hand, now);
                    hand->previous_twist = hand->twist;
                    float orientation = wrist_orientation_weight(hand, now);
                    if (orientation > 0) {
                        hand->rotation = wrist_rotation(hand, now);
                        hand->previous_rotation = hand->rotation;
                    }
                    /* Freeze the weight even when the new rotation has yet to contribute. */
                    hand->orientation = hand->previous_orientation = orientation;
                    hand->loss_from = hand_weight(hand, now);
                    hand->lost = now;
                    hand->fading = true;
                }
                continue;
            }
            VrVec3 target = {(float)v[6+i*3], (float)v[7+i*3], (float)v[8+i*3]};
            bool continuous = hand->valid && now-hand->received < PoseTimeoutMs &&
                (!hand->fading || now-hand->lost < PoseFadeMs);
            VrVec3 previous = continuous ? hand_target(hand, now) : target;
            float twist = (float)v[12+i];
            float previous_twist = continuous ? hand_twist(hand, now) : twist;
            float old_weight = continuous ? wrist_orientation_weight(hand, now) : (float)wrists;
            /* Whole turns are interchangeable only when legacy twist contributes
               fully or not at all. A partial wrist orientation scales that turn. */
            if (continuous && (old_weight == 1 || (old_weight == 0 && hand_weight(hand, now) == 1)))
                previous_twist = remainderf(previous_twist, 360);
            twist = previous_twist + remainderf(twist - previous_twist, 360);
            float recovery_from = hand->recovery_from;
            uint32_t regained = hand->regained;
            if (!hand->valid) {
                /* Even an expired head-only stream can gain a tracked hand.
                   Start from stock if this stream has a compatible history. */
                recovery_from = same_space ? 0 : 1;
                regained = now;
            } else if (hand->fading || now-hand->received >= PoseTimeoutMs-PoseFadeMs) {
                /* Preserve the current weight even if reception resumes mid-fade. */
                recovery_from = hand_weight(hand, now);
                regained = now;
            }
            const float radians = .01745329252f;
            VrWristRotation rotation = {.w = 1};
            if (wrists)
                rotation = vr_wrist_rotation(i == 0, v[16+i*2]*radians, v[17+i*2]*radians, twist*radians);
            else if (old_weight > 0)
                rotation = wrist_rotation(hand, now);
            VrWristRotation old_rotation = continuous && old_weight > 0 ? wrist_rotation(hand, now) : rotation;
            *hand = (RemoteHand){.previous = previous, .target = target, .received = now, .valid = true,
                .interval = continuous ? interval : PoseIntervalMs,
                .previous_twist = previous_twist, .twist = twist, .regained = regained, .recovery_from = recovery_from,
                .previous_rotation = old_rotation, .rotation = rotation,
                .previous_orientation = old_weight, .orientation = (float)wrists};
        }
        if (!pose->active || gap >= PoseTimeoutMs - PoseFadeMs) {
            pose->head_recovery_from = pose->active ? head_weight(pose, now) : 1;
            pose->head_regained = now;
        }
        pose->generation = v[2];
        pose->retired = false;
        pose->active = true;
        pose->sequence = v[3];
        pose->previous_yaw = same ? pose_yaw(pose, now) : (float)v[5];
        pose->yaw = (float)v[5];
        pose->relative = relative;
        /* Taper the neck limit back to neutral near inversion. Otherwise
           crossing +179 to -179 swings the avatar through 90 degrees. */
        float roll = (float)v[15];
        float limit = fminf(45, 180 - fabsf(roll));
        VrHeadTilt tilt = {fmaxf(-60, fminf(60, (float)v[14])),
                           fmaxf(-limit, fminf(limit, roll))};
        float fraction = same ? pose_fraction(gap, pose->interval) : 1;
        float previous_weight = pose->previous_tilt_weight +
            fraction * (pose->tilt_weight - pose->previous_tilt_weight);
        VrHeadTilt previous_tilt = same && previous_weight > 0 ? pose_tilt(pose, fraction) : tilt;
        pose->previous_tilt = previous_tilt;
        pose->tilt = head_tracking ? tilt : previous_tilt;
        pose->tilt_weight = head_tracking ? 1 : 0;
        pose->previous_tilt_weight = same ? previous_weight : pose->tilt_weight;
        pose->received = now;
        pose->interval = interval;
        pose->last_gap = steady ? gap : 0;
        pose->applied_hands = 0;
        subscription_alive_at = now;
        ++received_samples;
        ++pose->draw_stats.received;
        if (!traced_pose) {
            vr_log("SvenVR: received network model pose for player %d\n", v[1]);
            traced_pose = true;
        }
        return 1;
    }
    return stock_text_message ? stock_text_message(name, length, message) : 1;
}

unsigned vr_avatar_menu_slots(void)
{
    if (menu_expires && (int32_t)(SDL_GetTicks() - menu_until) >= 0) menu_slots = 0;
    return menu_slots;
}

void vr_avatar_menu_answered(void)
{
    menu_slots = 0;
}

int vr_avatar_active_weapon(void)
{
    return active_weapon;
}

bool vr_avatar_flashlight_on(void)
{
    return flashlight_on;
}

int vr_avatar_local_flashlight_player(void)
{
    const EntityPrefix *player = game_engine.local_player ? game_engine.local_player() : NULL;
    if (!player || !player->player) return 0;
    uint32_t effects;
    /* The local client entity uses Sven 5.26's curstate.effects. */
    memcpy(&effects, (const unsigned char *)player + 0x2ec, sizeof(effects));
    return (effects & 12) == 8 ? player->index : 0;
}

void vr_avatar_reset_local_hud(void)
{
    active_weapon = 0;
    menu_slots = 0;
    flashlight_on = false;
    geiger_range = 0;
    gauss_spinning = false;
    feedback = (VrGameplayFeedback){0};
}

VrGameplayFeedback vr_avatar_take_feedback(void)
{
    VrGameplayFeedback result = feedback;
    uint32_t now = SDL_GetTicks();
    result.geiger_range = geiger_range;
    if (now - gauss_spin_at >= 750) gauss_spinning = false;
    result.gauss_charging = gauss_spinning;
    if (now - shot_at > 250) result.shot = VrShotNone;
    if (now - damage_at > 250) result.damage = 0;
    feedback = (VrGameplayFeedback){0};
    return result;
}

static int menu_message(const char *name, int length, void *message)
{
    /* Sven 5.26 ShowMenu has a 16-bit choice mask, a signed display time in
     * seconds, a flag byte and the text. A time of zero or less stays open. */
    const unsigned char *data = message;
    if (data && length >= 4) {
        int seconds = data[2] < 128 ? data[2] : data[2] - 256;
        menu_slots = ((unsigned)data[0] | (unsigned)data[1] << 8) & 0x3ffu;
        menu_expires = seconds > 0;
        menu_until = SDL_GetTicks() + (uint32_t)(seconds > 0 ? seconds : 0) * 1000u;
    }
    return stock_menu_message(name, length, message);
}

static int weapon_message(const char *name, int length, void *message)
{
    /* Sven 5.26 CurWeapon has a state byte, signed short ID and two 32-bit ammo fields. */
    const unsigned char *data = message;
    if (data && length >= 11) {
        unsigned id = (unsigned)data[1] | (unsigned)data[2] << 8;
        if (id == 0xffffu) geiger_range = 0;
        if (id == 0xffffu || (data[0] & 1 && id <= INT16_MAX)) {
            int next_weapon = id == 0xffffu ? 0 : (int)id;
            if (id == 0xffffu || next_weapon != active_weapon) gauss_spinning = false;
            active_weapon = next_weapon;
        }
    }
    return stock_weapon_message(name, length, message);
}

static int flashlight_message(const char *name, int length, void *message)
{
    const unsigned char *data = message;
    if (data && length == 2 && data[0] <= 1) flashlight_on = data[0] != 0;
    return stock_flashlight_message(name, length, message);
}

static int damage_message(const char *name, int length, void *message)
{
    const unsigned char *data = message;
    /* Sven 5.26 uses two bytes for armor/health, a 32-bit damage mask, and
     * three signed 32-bit READ_COORD values divided by eight. */
    if (data && length == 18 && data[1] > 0 && data[1] >= feedback.damage) {
        feedback.damage = data[1];
        damage_at = SDL_GetTicks();
        for (unsigned axis = 0; axis < 3; ++axis) {
            const unsigned char *coord = data + 6 + 4*axis;
            uint32_t bits = (uint32_t)coord[0] | (uint32_t)coord[1] << 8 |
                (uint32_t)coord[2] << 16 | (uint32_t)coord[3] << 24;
            int32_t value;
            memcpy(&value, &bits, sizeof(value));
            feedback.damage_origin[axis] = value * .125f;
        }
    }
    return stock_damage_message(name, length, message);
}

static int geiger_message(const char *name, int length, void *message)
{
    const unsigned char *distance = message;
    if (distance && length == 1) geiger_range = (unsigned)*distance * 4;
    return stock_geiger_message(name, length, message);
}

static bool local_event(const GameEventArgs *args)
{
    if (!args || args->entity_index <= 0) return false;
    const EntityPrefix *player = game_engine.local_player();
    return player && args->entity_index == player->index;
}

static void queue_shot(VrShotCue cue)
{
    if (cue < feedback.shot) return;
    feedback.shot = cue;
    shot_at = SDL_GetTicks();
}

static GameEvent stock_gauss, stock_gauss_spin;

static void event_gauss(GameEventArgs *args)
{
    if (local_event(args)) {
        gauss_spinning = false;
        /* Sven uses the same event with zero damage to stop the spin sound. */
        if (args->damage > 0 && isfinite(args->damage)) queue_shot(VrShotGauss);
    }
    stock_gauss(args);
}

static void event_gauss_spin(GameEventArgs *args)
{
    if (local_event(args) && args->pitch >= 80 && args->pitch <= 255) {
        gauss_spin_at = SDL_GetTicks();
        gauss_spinning = true;
    }
    stock_gauss_spin(args);
}

#define WEAPON_EVENTS(X) \
    X(glock, "glock2", VrShotLight) \
    X(python, "python", VrShotHeavy) \
    X(deagle, "deagle", VrShotHeavy) \
    X(shotgun, "shotgun1", VrShotShotgun) \
    X(double_shotgun, "shotgun2", VrShotShotgun) \
    X(mp5, "mp5", VrShotAutomatic) \
    X(m16, "m16a2", VrShotAutomatic) \
    X(saw, "m249", VrShotAutomatic) \
    X(saw_legacy, "m249_LEGACY", VrShotAutomatic) \
    X(uzi, "uzi", VrShotAutomatic) \
    X(akimbo, "uziakimbo", VrShotAutomatic) \
    X(sniper, "sniperrifle", VrShotHeavy)

#define WRAP_EVENT(id, path, cue) \
    static GameEvent stock_##id; \
    static void event_##id(GameEventArgs *args) { \
        if (local_event(args)) queue_shot(cue); \
        stock_##id(args); \
    }
WEAPON_EVENTS(WRAP_EVENT)
#undef WRAP_EVENT

static void hook_event(const char *name, GameEvent original)
{
    static const struct {
        const char *name;
        GameEvent *stock, wrapper;
    } events[] = {
#define ENTRY(id, path, cue) {"events/" path ".sc", &stock_##id, event_##id},
        WEAPON_EVENTS(ENTRY)
#undef ENTRY
        {"events/gauss.sc", &stock_gauss, event_gauss},
        {"events/gaussspin.sc", &stock_gauss_spin, event_gauss_spin},
    };
    if (original && name)
        for (unsigned i = 0; i < sizeof(events)/sizeof(*events); ++i)
            if (!strcmp(name, events[i].name)) {
                *events[i].stock = original;
                game_engine.hook_event(name, events[i].wrapper);
                return;
            }
    game_engine.hook_event(name, original);
}
#undef WEAPON_EVENTS

/* A new sign-on can reload the same BSP while retaining the server address. */
static UserMessage stock_init_hud_message;
static int init_hud_message(const char *name, int length, void *message)
{
    if (length == 0) {
        vr_pose_net_reset();
        vr_avatar_reset();
    }
    return stock_init_hud_message(name, length, message);
}

static int hook_message(const char *name, UserMessage original)
{
    if (enabled && !strcmp(name, "TextMsg")) {
        stock_text_message = original;
        return game_engine.hook_message(name, text_message);
    }
    if (enabled && original && !strcmp(name, "InitHUD")) {
        stock_init_hud_message = original;
        return game_engine.hook_message(name, init_hud_message);
    }
    if (watch_gameplay && original && !strcmp(name, "CurWeapon")) {
        stock_weapon_message = original;
        return game_engine.hook_message(name, weapon_message);
    }
    if (watch_gameplay && original && !strcmp(name, "ShowMenu")) {
        stock_menu_message = original;
        return game_engine.hook_message(name, menu_message);
    }
    if (watch_gameplay && original && !strcmp(name, "Flashlight")) {
        stock_flashlight_message = original;
        return game_engine.hook_message(name, flashlight_message);
    }
    if (watch_gameplay && original && !strcmp(name, "Damage")) {
        stock_damage_message = original;
        return game_engine.hook_message(name, damage_message);
    }
    if (watch_gameplay && original && !strcmp(name, "Geiger")) {
        stock_geiger_message = original;
        return game_engine.hook_message(name, geiger_message);
    }
    return game_engine.hook_message(name, original);
}

const void *vr_avatar_prepare_engine(const void *engine, int version, bool monitor_gameplay)
{
    bool compatible = engine && version == ClientApiVersion;
    enabled = compatible;
    watch_gameplay = compatible && monitor_gameplay;
    vr_avatar_reset_local_hud();
    if (!compatible) return engine;
    memcpy(&game_engine, engine, sizeof(game_engine));
    static EngineTable wrapped;
    wrapped = game_engine;
    wrapped.hook_message = hook_message;
    if (watch_gameplay && game_engine.hook_event && game_engine.local_player)
        wrapped.hook_event = hook_event;
    return &wrapped;
}

uint32_t vr_avatar_request_viewing(bool viewing)
{
    if (viewing) unsubscribe_connection = 0;
    else if (viewing_requested && avatar_peer() && subscription && game_engine.server_command) {
        unsubscribe_connection = avatar_connection;
        unsubscribe_avatar(SDL_GetTicks());
    }
    viewing_requested = viewing && enabled && game_engine.server_command;
    vr_avatar_reset();
    return unsubscribe_connection;
}

static void toggle_avatar(void)
{
    if (viewing_requested && vr_pose_net_configured()) {
        vr_avatar_request_viewing(false);
        return;
    }
    if (!avatar_peer()) {
        vr_log("SvenVR: use svenvr_pose_share or configure SVENVR_POSE_SERVER before subscribing to model IK\n");
        return;
    }
    vr_avatar_request_viewing(true);
    subscribe_avatar(SDL_GetTicks());
}

void vr_avatar_init(void)
{
    if (!enabled || !game_engine.server_command || !game_engine.add_command) return;
    const char *view = getenv("SVENVR_AVATAR");
    viewing_requested = getenv("SVENVR_POSE_SERVER") && (view ? !strcmp(view, "1") : watch_gameplay);
    if (viewing_requested) unsubscribe_connection = 0;
    game_engine.add_command("svenvr_avatar", toggle_avatar);
}

static const void *get_model_by_index(int index)
{
    const void *model = studio_engine.get_model_by_index(index);
    if (active_player && index > 0 && index == active_player->weapon_index)
        active_player->weapon_model = model;
    return model;
}

static const void *model_extradata(const void *model)
{
    const void *header = studio_engine.model_extradata(model);
    if (active_player && model && model == active_player->weapon_model)
        active_player->weapon_header = header;
#ifdef SVENVR_HAVE_WORLD
    if (studio_frame) {
        pending_header = header;
        pending_model = model; /* model_t begins with its engine-relative name. */
    }
#endif
    return header;
}

static void set_header(const void *header)
{
    active_header = header;
#ifdef SVENVR_HAVE_WORLD
    selected_submodel = NULL;
    studio_model = header == pending_header ? pending_model : NULL;
    studio_colors = 0;
#endif
    studio_engine.set_header(header);
}

static int draw_player(int flags, PlayerState *state)
{
#ifdef SVENVR_HAVE_WORLD
    if (!subscription && !studio_frame) return studio_client.draw_player(flags, state);
#else
    if (!subscription) return studio_client.draw_player(flags, state);
#endif
    PlayerDraw *saved_player = active_player;
    const StudioHeader *saved_header = active_header;
#ifdef SVENVR_HAVE_WORLD
    const void *saved_submodel = selected_submodel;
    const char *saved_model = studio_model;
    uint32_t saved_colors = studio_colors;
    studio_colors = 0;
    selected_submodel = NULL;
    studio_model = NULL;
#endif
    PlayerDraw player = {0};
    active_player = NULL;
    if (state && state->number >= 1 && state->number <= PlayerSlots) {
        player.slot = state->number;
        player.weapon_index = state->weapon_model;
        active_player = &player;
    }
    active_header = NULL;
    int result = studio_client.draw_player(flags, state);
    active_player = saved_player;
    active_header = saved_header;
#ifdef SVENVR_HAVE_WORLD
    selected_submodel = saved_submodel;
    studio_model = saved_model;
    studio_colors = saved_colors;
#endif
    return result;
}

#ifdef SVENVR_HAVE_WORLD
const char *vr_avatar_model_name(int index)
{
    /* The stock model_t begins with its engine-relative name. */
    return studio_engine.get_model_by_index ? studio_engine.get_model_by_index(index) : NULL;
}

void vr_avatar_capture_studio(VrStudioFrame *frame, const void *viewmodel)
{
    studio_frame = frame;
    studio_viewmodel = frame ? viewmodel : NULL;
    active_header = NULL;
    selected_submodel = NULL;
    pending_header = NULL;
    pending_model = studio_model = NULL;
    studio_colors = 0;
}

static void set_remap_colors(int top, int bottom)
{
    if (studio_frame) {
        /* GoldSrc passes player hue values on the 0–255 palette scale. */
        unsigned primary = (unsigned)fminf(fmaxf(top, 0), 255);
        unsigned secondary = (unsigned)fminf(fmaxf(bottom, 0), 255);
        studio_colors = VrStudioRemapColors | primary | (secondary << 8);
    }
    studio_engine.set_remap_colors(top, bottom);
}

static void setup_model(int part, void **bodypart, void **model)
{
    studio_engine.setup_model(part, bodypart, model);
    selected_submodel = model ? *model : NULL;
}

static void capture_studio_points(void)
{
    if (!studio_frame || !active_header || !selected_submodel) return;
    const EntityPrefix *entity = studio_engine.current_entity();
    if (!entity || (const void *)entity == hidden_weapon) return;
    bool viewmodel = (const void *)entity == studio_viewmodel;
    if (!viewmodel && entity->index <= 0) return;
    uint32_t render_mode;
    int32_t render_amount;
    memcpy(&render_mode, (const unsigned char *)entity + 0x2f8, sizeof(render_mode));
    memcpy(&render_amount, (const unsigned char *)entity + 0x2fc, sizeof(render_amount));
    const StudioHeader *header = active_header;
    enum { MaxStudioFile = 32 * 1024 * 1024 };
    if (header->length < 244 || header->length > MaxStudioFile) return;
    const VrBoneMatrix *bones = studio_engine.bone_transform();
    VrBoneMatrix mirrored[VR_STUDIO_BONES];
    bool left_handed = (const void *)entity == tracked_weapon ? mirror_weapon :
        viewmodel_hand && viewmodel_hand->value > 0;
    if (viewmodel && left_handed && studio_engine.rotation_matrix &&
        vr_studio_mirror_pose(mirrored, bones, (unsigned)header->bones, studio_engine.rotation_matrix()))
        bones = mirrored;
    /* Sven 5.26 curstate.skin is the short immediately before curstate.solid. */
    uint16_t skin;
    memcpy(&skin, (const unsigned char *)entity + 0x2e8, sizeof(skin));
    const VrStudioSkin *material = vr_studio_skin_load(studio_frame, studio_model);
    uint32_t first = studio_frame->count;
    vr_studio_append(studio_frame, header, (size_t)header->length, selected_submodel,
        bones, (unsigned)header->bones, material, skin, studio_colors);
    vr_studio_mark_entity(studio_frame, first, render_mode, render_amount, viewmodel);
}
#endif

static struct {
    float center[3], diameter;
    bool enabled;
} scope_sample;

void vr_avatar_begin_scope_sample(bool enabled)
{
    scope_sample.enabled = enabled;
    scope_sample.diameter = 0;
}

bool vr_avatar_scope_sample(float center[3], float *diameter)
{
    if (!scope_sample.diameter) return false;
    memcpy(center, scope_sample.center, sizeof(scope_sample.center));
    *diameter = scope_sample.diameter;
    return true;
}

static bool valid_studio_bones(const StudioHeader *header);

static void record_scope_sample(void)
{
    if (!scope_sample.enabled || scope_sample.diameter || !tracked_weapon ||
        (const void *)studio_engine.current_entity() != tracked_weapon ||
        !valid_studio_bones(active_header) || !studio_engine.bone_transform) return;
    /* Eyepiece centers measured in the optical mesh's bone space. */
    static const struct {
        const char *model, *bone;
        int length, bone_count, index;
        float center[3], diameter;
    } lenses[] = {
        {"v_crossbow.mdl", "crossbow parent", 642340, 57, 11, {-.01f, .75f, 2.975f}, .88f},
        {"v_m40a1.mdl", "Stock", 2173812, 45, 3, {9.99f, 5.68f, -5.765f}, 2.2f},
        {"v_m40a1.mdl", "Stock", 2013972, 45, 3, {9.99f, 5.68f, -5.765f}, 2.2f},
    };
    const StudioBone *bones = (const void *)((const unsigned char *)active_header + active_header->bone_offset);
    const VrBoneMatrix *world = studio_engine.bone_transform();
    if (!world) return;
    for (unsigned i = 0; i < sizeof(lenses)/sizeof(*lenses); ++i) {
        int index = lenses[i].index;
        if (active_header->length != lenses[i].length || active_header->bones != lenses[i].bone_count ||
            strncmp(active_header->name, lenses[i].model, sizeof(active_header->name)) ||
            strncmp(bones[index].name, lenses[i].bone, sizeof(bones[index].name))) continue;
        float center[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            const float *row = world[index].row[axis];
            center[axis] = row[3] + row[0]*lenses[i].center[0] +
                row[1]*lenses[i].center[1] + row[2]*lenses[i].center[2];
        }
        if (!(isfinite(center[0]) && isfinite(center[1]) && isfinite(center[2]))) return;

        /* Native captures and the stock Studio draw mirror around the weapon's lateral axis. */
        const float (*root)[4] = world[0].row;
        float determinant = root[0][0]*(root[1][1]*root[2][2] - root[1][2]*root[2][1]) -
            root[0][1]*(root[1][0]*root[2][2] - root[1][2]*root[2][0]) +
            root[0][2]*(root[1][0]*root[2][1] - root[1][1]*root[2][0]);
        if (mirror_weapon && determinant > 0) {
            const VrBoneMatrix *entity = studio_engine.rotation_matrix ? studio_engine.rotation_matrix() : NULL;
            if (!entity) return;
            float normal[3], distance = 0, squared = 0;
            for (unsigned axis = 0; axis < 3; ++axis) {
                normal[axis] = entity->row[axis][1];
                squared += normal[axis]*normal[axis];
                distance += normal[axis]*(center[axis] - entity->row[axis][3]);
            }
            if (!(squared > .000001f) || !isfinite(squared) || !isfinite(distance)) return;
            for (unsigned axis = 0; axis < 3; ++axis)
                center[axis] -= 2*normal[axis]*distance/squared;
        }
        memcpy(scope_sample.center, center, sizeof(center));
        scope_sample.diameter = lenses[i].diameter;
        return;
    }
}

static void render_studio_points(void)
{
    record_scope_sample();
#ifdef SVENVR_HAVE_WORLD
    capture_studio_points();
#endif
    studio_engine.draw_points();
}

static void studio_joints(int parents[], int joints[], const StudioBone *bones, int count,
    int slot, bool weapon)
{
    static const char *const names[VR_ATTACHMENT_JOINTS][2] = {
        {"Bip01 L Arm1", "Bip01 L UpperArm"}, {"Bip01 L Arm2", "Bip01 L Forearm"}, {"Bip01 L Hand"},
        {"Bip01 R Arm1", "Bip01 R UpperArm"}, {"Bip01 R Arm2", "Bip01 R Forearm"}, {"Bip01 R Hand"},
        {"Bip01 Head"},
    };
    /* GoldSrc can recycle model addresses. Compare the actual joint names,
       and always read the live hierarchy, even on a cache hit. */
    typedef struct {
        int count, indices[VR_ATTACHMENT_JOINTS];
        char names[VR_STUDIO_BONES][sizeof(bones->name)];
    } JointMap;
    static JointMap maps[PlayerSlots + 1][2];
    JointMap *map = &maps[slot][weapon];
    bool same = map->count == count;
    for (int i = 0; i < count; ++i) {
        parents[i] = bones[i].parent;
        if (same && memcmp(map->names[i], bones[i].name, sizeof(bones->name))) same = false;
    }
    if (same) {
        memcpy(joints, map->indices, sizeof(map->indices));
        return;
    }
    for (unsigned j = 0; j < VR_ATTACHMENT_JOINTS; ++j) joints[j] = -1;
    for (int i = 0; i < count; ++i) {
        memcpy(map->names[i], bones[i].name, sizeof(bones->name));
        for (unsigned j = 0; j < VR_ATTACHMENT_JOINTS; ++j)
            if (!strncmp(bones[i].name, names[j][0], sizeof(bones[i].name)) ||
                (names[j][1] && !strncmp(bones[i].name, names[j][1], sizeof(bones[i].name))))
                joints[j] = i;
    }
    memcpy(map->indices, joints, sizeof(map->indices));
    map->count = count;
}

static void remember_joint(PlayerDraw *player, unsigned joint, int bone,
    const VrBoneMatrix before[], const VrBoneMatrix after[])
{
    player->joints[joint] = (VrAttachmentJoint){.bone = bone, .before = before[bone], .after = after[bone]};
    player->solved_joints |= 1u << joint;
}

static void draw_held_weapon(const StudioHeader *header, const StudioBone *bones,
    VrBoneMatrix *world, VrBoneMatrix *light, const PlayerDraw *player)
{
    if (!player->solved_joints) {
        render_studio_points();
        return;
    }
    int parents[VR_STUDIO_BONES], indices[VR_ATTACHMENT_JOINTS];
    studio_joints(parents, indices, bones, header->bones, player->slot, true);
    VrAttachmentJoint joints[VR_ATTACHMENT_JOINTS];
    unsigned count = 0;
    for (unsigned j = 0; j < VR_ATTACHMENT_JOINTS; ++j) {
        if (indices[j] < 0 || !(player->solved_joints & (1u << j))) continue;
        joints[count] = player->joints[j];
        joints[count++].bone = indices[j];
    }
    VrBoneMatrix original[VR_STUDIO_BONES], original_light[VR_STUDIO_BONES];
    size_t size = (size_t)header->bones * sizeof(*world);
    memcpy(original, world, size);
    memcpy(original_light, light, size);
    vr_attachment_apply(world, light, parents, header->bones, joints, count);
    render_studio_points();
    memcpy(world, original, size);
    memcpy(light, original_light, size);
}

static bool valid_studio_bones(const StudioHeader *header)
{
    return header && header->magic == 0x54534449u && header->version == 10 &&
        header->bones > 0 && header->bones <= VR_STUDIO_BONES && header->bone_offset >= 244 &&
        header->length >= header->bone_offset &&
        header->bones <= (header->length-header->bone_offset) / (int)sizeof(StudioBone);
}

static bool draw_grip_anchored_viewmodel(const StudioHeader *header)
{
    if (!drawing_tracked_weapon || !anchor_viewmodel_grip || !valid_studio_bones(header)) return false;
    static const char *const wrist_names[] = {
        "Bip01 R Hand", "R_Hand", "r_wrist", "Hands biped R Hand", "Xbow biped R Hand",
    };
    const StudioBone *bones = (const void *)((const unsigned char *)header + header->bone_offset);
    int wrist = -1;
    for (int i = 0; i < header->bones && wrist < 0; ++i)
        for (unsigned j = 0; j < sizeof(wrist_names)/sizeof(*wrist_names); ++j)
            if (!strncmp(bones[i].name, wrist_names[j], sizeof(bones[i].name))) {
                wrist = i;
                break;
            }
    if (wrist < 0) return false;
    VrBoneMatrix *world = studio_engine.bone_transform(), *light = studio_engine.light_transform();
    if (!world || !light) return false;

    float offset[3];
    for (unsigned axis = 0; axis < 3; ++axis)
        offset[axis] = weapon_pose.origin[axis] - world[wrist].row[axis][3];
    if (!(hypotf(hypotf(offset[0], offset[1]), offset[2]) <= 48)) return false;

    /* Move the skinned model as a unit. Both the native capture and stock Studio draw
     * use these matrices. Restore them before the engine uses them for later draws. */
    VrBoneMatrix original[VR_STUDIO_BONES], original_light[VR_STUDIO_BONES];
    size_t size = (size_t)header->bones * sizeof(*world);
    memcpy(original, world, size);
    if (light != world) memcpy(original_light, light, size);
    for (int i = 0; i < header->bones; ++i)
        for (unsigned axis = 0; axis < 3; ++axis) {
            world[i].row[axis][3] += offset[axis];
            if (light != world) light[i].row[axis][3] += offset[axis];
        }
    render_studio_points();
    memcpy(world, original, size);
    if (light != world) memcpy(light, original_light, size);
    return true;
}

static float arm_span(const VrBoneMatrix bones[], int a, int b)
{
    float x = bones[a].row[0][3] - bones[b].row[0][3];
    float y = bones[a].row[1][3] - bones[b].row[1][3];
    float z = bones[a].row[2][3] - bones[b].row[2][3];
    return sqrtf(x*x + y*y + z*z);
}

static VrVec3 shoulder_axis(const VrBoneMatrix bones[], const int joints[], float body_yaw)
{
    int left = joints[0], right = joints[ArmJoints];
    if (left >= 0 && right >= 0) {
        float x = bones[right].row[0][3] - bones[left].row[0][3];
        float y = bones[right].row[1][3] - bones[left].row[1][3];
        float span = hypotf(x, y);
        if (span > .1f && isfinite(span)) return (VrVec3){x/span, y/span, 0};
    }
    if (!isfinite(body_yaw)) body_yaw = 0;
    return (VrVec3){sinf(body_yaw), -cosf(body_yaw), 0};
}

static void record_wrist_draw(RemotePose *pose, uint32_t now, unsigned hand, VrArmChain arm,
    const VrBoneMatrix original[], const VrBoneMatrix solved[])
{
    float upper = fabsf(arm_span(original, arm.upper, arm.lower) - arm_span(solved, arm.upper, arm.lower));
    float lower = fabsf(arm_span(original, arm.lower, arm.hand) - arm_span(solved, arm.lower, arm.hand));
    float delta = isfinite(upper) && isfinite(lower) ? fmaxf(upper, lower) : INFINITY;
    max_arm_length_delta = fmaxf(max_arm_length_delta, delta);
    PoseDrawStats *stats = &pose->draw_stats;
    stats->max_length_delta = fmaxf(stats->max_length_delta, delta);

    if (pose->hands[hand].fading || now - pose->hands[hand].received >= PoseTimeoutMs - PoseFadeMs)
        return;
    /* Measure the rendered wrist relative to its shoulder so player
       translation and head movement alone do not count as a wave. */
    float height = solved[arm.hand].row[2][3] - solved[arm.upper].row[2][3];
    if (!stats->applied[hand]) {
        stats->wrist_height_low[hand] = stats->wrist_height_high[hand] = height;
    } else {
        stats->wrist_height_low[hand] = fminf(stats->wrist_height_low[hand], height);
        stats->wrist_height_high[hand] = fmaxf(stats->wrist_height_high[hand], height);
    }

    unsigned bit = 1u << hand;
    if (pose->applied_hands & bit) return;
    if (pose->applied_hands == 0) ++applied_wrist_samples;
    pose->applied_hands |= bit;
    ++applied_hand_samples[hand];
    ++stats->applied[hand];
}

static bool pose_snapshot_current(const RemotePose *snapshot, const RemotePose *live)
{
    /* Ordinary packets can wait until the next stereo frame. A reset or slot
       reuse invalidates the old snapshot before it can draw or change the stream. */
    return snapshot == live || (!live->retired && snapshot->generation == live->generation &&
        snapshot->reset_seen == live->reset_seen &&
        (!live->reset_seen || (snapshot->reset_sequence == live->reset_sequence &&
            snapshot->reset_received == live->reset_received)));
}

static bool track_pose_render_position(RemotePose *pose, RemotePose *live, VrVec3 origin, uint32_t now)
{
    if (!pose->relative) return true;
    PoseRenderPosition previous = pose->render_position;
    uint32_t elapsed = now - previous.at;
    if (previous.known && elapsed < PoseTimeoutMs) {
        float dx = origin.x - previous.origin.x;
        float dy = origin.y - previous.origin.y;
        float dz = origin.z - previous.origin.z;
        float limit = 128.f + 2.f * elapsed; /* Same movement allowance as the relay. */
        if (dx*dx + dy*dy + dz*dz > limit*limit) {
            /* The stock entity can jump before the relay's reliable reset arrives.
               Discard the current sample from this stereo frame and the live stream. */
            if (live->active && live->generation == pose->generation)
                pose_reset(live, SDL_GetTicks(), live->generation, live->sequence);
            if (pose != live) pose_reset(pose, now, pose->generation, pose->sequence);
            return false;
        }
    }
    pose->render_position = (PoseRenderPosition){.origin = origin, .at = now, .known = true};
    if (live != pose && live->active && live->generation == pose->generation)
        live->render_position = pose->render_position;
    return true;
}

static void draw_points(void)
{
    const StudioHeader *header = active_header;
    if (draw_grip_anchored_viewmodel(header)) return;
    PlayerDraw *player = active_player;
    const EntityPrefix *entity = player ? studio_engine.current_entity() : NULL;
    if (!subscription || !entity || entity->index != player->slot || !entity->player ||
        !valid_studio_bones(header)) {
        render_studio_points();
        return;
    }

    RemotePose *live_pose = &poses[player->slot];
    RemotePose *pose = stereo_poses_valid ? &stereo_poses[player->slot] : live_pose;
    uint32_t now = stereo_poses_valid ? stereo_pose_time : SDL_GetTicks();
    /* The first draw after a peer change can precede both the poll and the next message. */
    if (!pose->active || now-pose->received >= PoseTimeoutMs ||
        (!stereo_poses_valid && !avatar_peer()) || !subscription ||
        !pose_snapshot_current(pose, live_pose)) {
        render_studio_points();
        return;
    }

    const StudioBone *bones = (const void *)((const unsigned char *)header + header->bone_offset);
    VrBoneMatrix *world = studio_engine.bone_transform(), *light = studio_engine.light_transform();
    if (!world || !light) { render_studio_points(); return; }
    if (header == player->weapon_header) {
        draw_held_weapon(header, bones, world, light, player);
        return;
    }
    VrVec3 render_origin;
    memcpy(&render_origin, (const unsigned char *)entity + offsetof(ViewEntity, render.origin),
           sizeof(render_origin));
    if (!track_pose_render_position(pose, live_pose, render_origin, now)) {
        render_studio_points();
        return;
    }
    int parents[VR_STUDIO_BONES], indices[VR_ATTACHMENT_JOINTS];
    studio_joints(parents, indices, bones, header->bones, player->slot, false);

    VrBoneMatrix original[VR_STUDIO_BONES], original_light[VR_STUDIO_BONES];
    size_t size = (size_t)header->bones * sizeof(*world);
    memcpy(original, world, size);
    memcpy(original_light, light, size);
    const float radians = .01745329252f;
    float head_yaw = pose_yaw(pose, now) * radians;
    float body_yaw;
    memcpy(&body_yaw, (const unsigned char *)entity + offsetof(ViewEntity, render.angles[1]),
           sizeof(body_yaw));
    body_yaw *= radians;
    /* The stock torso supplies the elbow direction. The tracked yaw only turns the head. */
    VrVec3 right = shoulder_axis(original, indices, body_yaw);
    bool solved = false;
    for (unsigned i = 0; i < 2; ++i) {
        const RemoteHand *hand = &pose->hands[i];
        float blend = hand_weight(hand, now);
        if (blend <= 0) continue;
        float side = i ? 1 : -1;
        VrVec3 target = hand_target(hand, now);
        if (pose->relative) {
            target.x += render_origin.x;
            target.y += render_origin.y;
            target.z += render_origin.z;
        } else {
            /* A legacy world-space wrist can still refer to the pre-teleport body. */
            float dx = target.x - render_origin.x, dy = target.y - render_origin.y;
            float dz = target.z - render_origin.z;
            if (!(dx*dx + dy*dy + dz*dz <= LegacyPoseRadius * LegacyPoseRadius)) continue;
        }
        VrVec3 pole = {side*right.x, side*right.y, -.8f};
        float orientation = wrist_orientation_weight(hand, now);
        /* A full wrist rotation already includes roll. Only use the legacy
           forearm twist in the portion without an absolute orientation. */
        float twist = hand_twist(hand, now) * radians * (1 - orientation);
        unsigned start = i * ArmJoints;
        VrArmChain arm = {indices[start], indices[start+1], indices[start+2]};
        if (vr_arm_apply(world, light, parents, header->bones, arm, target, pole, blend, twist)) {
            if (orientation > 0)
                vr_wrist_apply(world, light, parents, header->bones, arm.hand, wrist_rotation(hand, now), orientation*blend);
            for (unsigned j = start; j < start + ArmJoints; ++j)
                remember_joint(player, j, indices[j], original, world);
            if (live_pose->active && live_pose->generation == pose->generation &&
                live_pose->sequence == pose->sequence && live_pose->received == pose->received)
                record_wrist_draw(live_pose, now, i, arm, original, world);
            solved = true;
        }
    }
    int head = indices[HeadJoint];
    if (head >= 0) {
        float head_blend = head_weight(pose, now);
        float fraction = pose_fraction(now - pose->received, pose->interval);
        float tilt_weight = pose->previous_tilt_weight +
            fraction * (pose->tilt_weight - pose->previous_tilt_weight);
        VrHeadTilt tilt = pose_tilt(pose, fraction);
        tilt.pitch *= radians;
        tilt.roll *= radians;
        if (vr_head_apply(world, light, parents, header->bones, head, body_yaw,
                          head_yaw, &tilt, head_blend, tilt_weight)) {
            remember_joint(player, HeadJoint, head, original, world);
            solved = true;
        }
    }
    if (solved && !traced_mesh) {
        vr_log("SvenVR: applied network pose to Studio mesh for player %d\n", player->slot);
        traced_mesh = true;
    }
    render_studio_points();
    memcpy(world, original, size);
    memcpy(light, original_light, size);
}

void vr_avatar_bind_viewmodel(const void *engine, int version, bool tracked_stereo)
{
    viewmodel_hand = NULL;
    if (!engine || version != ClientApiVersion) return;
    const unsigned char *table = engine;
    FindCvar find;
    RegisterCvar register_cvar;
    enum { RegisterVariableSlot = 14, GetCvarPointerSlot = 72 };
    memcpy(&find, table + GetCvarPointerSlot*sizeof(void *), sizeof(find));
    memcpy(&register_cvar, table + RegisterVariableSlot*sizeof(void *), sizeof(register_cvar));
    if (find) viewmodel_hand = find("cl_righthand");
    /* The stock renderer looks up the cvar once after the client's HUD_Init. */
    if (tracked_stereo && !viewmodel_hand && find && register_cvar)
        viewmodel_hand = register_cvar("cl_righthand", "0", 0);
}

void vr_avatar_set_viewmodel(void *entity, const VrViewmodelPose *pose, bool left_handed)
{
    tracked_weapon = pose ? entity : NULL;
    if (tracked_weapon) {
        weapon_pose = *pose;
        mirror_weapon = left_handed;
    }
}

void vr_avatar_hide_viewmodel(void *entity)
{
    hidden_weapon = entity;
}

static int draw_model(int flags)
{
    const int studio_render = 1;
    if (!(flags & studio_render) || (!tracked_weapon && !hidden_weapon))
        return studio_client.draw_model(flags);
    const void *current = studio_engine.current_entity();
    if (hidden_weapon && current == hidden_weapon) {
        int events = flags & ~studio_render;
        return events ? studio_client.draw_model(events) : 1;
    }
    unsigned char *entity = tracked_weapon;
    if (!entity || current != entity) return studio_client.draw_model(flags);

    unsigned char *render = entity + offsetof(ViewEntity, render);
    unsigned char *state_angles = entity + offsetof(ViewEntity, state_angles);
    VrViewmodelPose saved_pose;
    float saved_state_angles[3];
    memcpy(&saved_pose, render, sizeof(saved_pose));
    memcpy(saved_state_angles, state_angles, sizeof(saved_state_angles));
    memcpy(render, &weapon_pose, sizeof(weapon_pose));
    memcpy(state_angles, weapon_pose.angles, sizeof(saved_state_angles));
    /* Sven tests this numeric field directly. Keep its console value and flags. */
    ViewmodelCvar *hand = viewmodel_hand;
    float saved_hand = hand ? hand->value : 0;
    if (hand) hand->value = mirror_weapon ? 1 : 0;
    bool saved_drawing = drawing_tracked_weapon;
    const StudioHeader *saved_header = active_header;
    drawing_tracked_weapon = anchor_viewmodel_grip;
    if (drawing_tracked_weapon) active_header = NULL;
    int result = studio_client.draw_model(flags);
    if (drawing_tracked_weapon) active_header = saved_header;
    drawing_tracked_weapon = saved_drawing;
    if (hand) hand->value = saved_hand;
    memcpy(render, &saved_pose, sizeof(saved_pose));
    memcpy(state_angles, saved_state_angles, sizeof(saved_state_angles));
    static bool traced;
    if (result && !traced) {
        traced = true;
        const char *trace = getenv("SVENVR_TRACE");
        if (trace && !strcmp(trace, "1"))
            vr_log("SvenVR: drew the first-person model at the tracked grip pose\n");
    }
    return result;
}

int vr_avatar_studio_interface(VrStudioInit original, int version, void **interface,
    const void *engine, bool viewmodel)
{
    bool native = false;
#ifdef SVENVR_HAVE_WORLD
    const char *world = getenv("SVENVR_VULKAN_WORLD");
    native = world && !strcmp(world, "1");
#endif
    if ((!enabled && !viewmodel && !native) || version != StudioVersion || !interface || !engine)
        return original(version, interface, engine);

    memcpy(&studio_engine, engine, sizeof(studio_engine));
    if (!studio_engine.current_entity)
        return original(version, interface, engine);
    bool animated_bones = studio_engine.draw_points && studio_engine.set_header &&
        studio_engine.bone_transform && studio_engine.light_transform;
    bool ik = enabled && animated_bones;
    bool capture_mesh = native && studio_engine.draw_points && studio_engine.set_header &&
        studio_engine.setup_model && studio_engine.bone_transform;
    const char *grip = getenv("SVENVR_VIEWMODEL_GRIP");
    anchor_viewmodel_grip = viewmodel && animated_bones && grip && !strcmp(grip, "1");
    bool wrap_points = ik || capture_mesh || anchor_viewmodel_grip;
    static StudioTable wrapped;
    wrapped = studio_engine;
#ifdef SVENVR_HAVE_WORLD
    if (capture_mesh) {
        wrapped.setup_model = setup_model;
        if (studio_engine.set_remap_colors) wrapped.set_remap_colors = set_remap_colors;
    }
#endif
    if (ik && studio_engine.get_model_by_index && studio_engine.model_extradata)
        wrapped.get_model_by_index = get_model_by_index;
    if ((ik || capture_mesh) && studio_engine.model_extradata)
        wrapped.model_extradata = model_extradata;
    if (wrap_points) {
        wrapped.set_header = set_header;
        wrapped.draw_points = draw_points;
    }
    int result = original(version, interface, wrap_points ? &wrapped : engine);
    if (result && *interface) {
        const StudioInterface *loaded = *interface;
        if (loaded->version == StudioVersion) {
            studio_client = *loaded;
            studio_wrapped = studio_client;
            if (ik && loaded->draw_player) studio_wrapped.draw_player = draw_player;
            if (viewmodel && loaded->draw_model) studio_wrapped.draw_model = draw_model;
            *interface = &studio_wrapped;
        }
    }
    return result;
}
