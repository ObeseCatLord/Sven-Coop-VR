#include "diagnostics.h"
#include "desktop_adapter.h"
#include "weapon_inventory.h"
#include "aim_beam_gl.h"
#include "session.h"
#include "external_keyboard.h"
#include "grenade_command.h"
#include "ladder_move.h"
#include "scope_view.h"
#include "pose_net.h"
#include "pose_tracking.h"
#include "avatar.h"
#include "locomotion.h"
#include "studio_gl.h"
#include "stock_flashlight.h"
#include "view_axes.h"
#ifdef SVENVR_HAVE_WORLD
#include "vulkan_scene.h"
#include "game_files.h"
#include "world_camera.h"
#endif
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Sven 5.26 i386 matches Valve ref_params_t at these verified offsets. */
typedef struct {
    float origin[3], angles[3];
    float forward[3], right[3], up[3];
    float frametime, time;
    int intermission, paused, spectator;
    int on_ground, water_level;
    unsigned char before_sim_origin[12];
    float sim_origin[3];
    float view_height[3];
    float ideal_pitch, client_angles[3];
    unsigned char before_punch[20];
    float punch_angles[3];
    int max_clients, view_entity;
    unsigned char before_movevars[24];
    uint32_t movevars_address;
    int viewport[4];
    int next_view, only_client_draw;
} RefParams;
_Static_assert(offsetof(RefParams, movevars_address) == 0xcc, "GoldSrc movevars ABI");
_Static_assert(offsetof(RefParams, viewport) == 0xd0, "GoldSrc viewport ABI");
_Static_assert(offsetof(RefParams, next_view) == 0xe0, "Sven 5.26 refdef ABI");
_Static_assert(offsetof(RefParams, water_level) == 0x54, "GoldSrc water level ABI");
_Static_assert(offsetof(RefParams, sim_origin) == 0x64, "GoldSrc simulation origin ABI");
_Static_assert(offsetof(RefParams, view_height) == 0x70, "GoldSrc view-height ABI");
_Static_assert(offsetof(RefParams, client_angles) == 0x80, "GoldSrc client angles ABI");
_Static_assert(offsetof(RefParams, punch_angles) == 0xa0, "GoldSrc punch angles ABI");
_Static_assert(offsetof(RefParams, max_clients) == 0xac &&
    offsetof(RefParams, view_entity) == 0xb0, "Sven 5.26 camera ABI");

typedef struct {
    unsigned char timing[4];
    float angles[3], forward, side, up;
    uint8_t light, pad;
    uint16_t buttons;
    uint8_t impulse;
    uint8_t weapon, impact_pad[2];
    int32_t impact_index;
    float impact_position[3];
} UserCmd;
_Static_assert(offsetof(UserCmd, buttons) == 30, "GoldSrc usercmd ABI");
_Static_assert(offsetof(UserCmd, impulse) == 32, "Sven 5.26 usercmd impulse ABI");
_Static_assert(offsetof(UserCmd, weapon) == 33, "Sven 5.26 usercmd weapon selection ABI");
_Static_assert(offsetof(UserCmd, impact_index) == 36 && offsetof(UserCmd, impact_position) == 40 &&
    sizeof(UserCmd) == 52, "Sven 5.26 usercmd impact ABI");
enum { SVEN_FLASHLIGHT_IMPULSE = 100, SVEN_USE_BUTTON = 1u << 5,
    SVEN_TERTIARY_BUTTON = 1u << 14 /* +alt1 */ };
enum { SVEN_RPG_WEAPON = 8, SVEN_GRENADE_WEAPON = 12,
    SVEN_TRIPMINE_WEAPON = 13, SVEN_SATCHEL_WEAPON = 14, SVEN_SNARK_WEAPON = 15 };

typedef int (*Initialize)(const void *, int);
typedef void (*CalcRefdef)(RefParams *);
typedef void (*CreateMove)(float, UserCmd *, int);
/* Prefix of the trace returned by the Sven 5.26 client engine API. */
typedef struct {
    int all_solid, start_solid, in_open, in_water;
    float fraction;
} MoveTrace;
_Static_assert(offsetof(MoveTrace, fraction) == 0x10, "Sven 5.26 trace ABI");
typedef const MoveTrace *(*TraceLine)(float *, float *, int, int, int);

static Initialize real_initialize;
static VrStudioInit real_studio_init;
static void (*real_hud_reset)(void);
static void (*real_client_disconnect)(void);
static CalcRefdef real_refdef;
static const void *event_punch_angles;
static bool weapon_recoil, physical_melee, physical_grenade;
static bool crowbar_throw = true;
static bool scope_follow_aim;
static float scope_mount[4];
static bool scope_mount_stock;
static float camera_punch[3];
static CreateMove real_move;
static void (*real_player_move)(void *, int);
static bool ladder_enabled, ladder_hand_aim;
static int (*real_update_client_data)(void *, float);
static float (*get_cvar_float)(const char *);
static float (*get_client_maxspeed)(void);
static void (*get_view_angles)(float *), (*set_view_angles)(float *);
static void (*real_transfer_prediction)(void *, const void *, void *, const void *, void *, const void *);
static int observer_mode;
static int (*client_command)(const char *), (*server_command)(const char *);
static void (*console_print)(const char *);
static double scope_tangent;
static VrScopeAim scope_aim;
static VrScopeStick scope_stick;
typedef enum { AimSightOff, AimSightBeam, AimSightDot, AimSightCount } AimSight;
static AimSight aim_sight;
static VrSightShortcut sight_shortcut;
static unsigned beam_drawn;
static VrStudioFrame gl_hand_frame;
static VrStudioGl gl_hands;
static unsigned hands_drawn;
static bool hand_model;
static bool head_flashlight, reverse_flashlight, flashlight_model;
static int (*real_hud_redraw)(float, int);
static void (*real_transparent_triangles)(void);
static bool scope_default_stable = true, scope_proximity_enabled = true;
static VrScopeProximity scope_proximity;
static float scope_origin[3], scope_angles[3];
static VrScopeZoom scope_zoom;
static float nominal_fov = 90;
static bool capture_right;
enum { ScopePass = 2 };
static void *(*get_viewmodel)(void);
static bool enable_tracked_viewmodel;
static float weapon_pitch, crowbar_pitch, viewmodel_offset[3];
static TraceLine trace_line;
#ifdef SVENVR_HAVE_WORLD
static const char *(*get_level_name)(void);
static char native_level[VrLevelNameSize], native_map_path[VrGamePathSize];
static uint32_t native_map_checked_at;
static void *(*entity_by_index)(int);
static int (*real_add_entity)(int, void *, const char *);
static VrBrushFrame brushes;
static VrSpriteFrame sprites;
static VrStudioFrame studio_frame;
static bool enable_native_world, native_frame, native_scope;
static bool scope_capture_attempted;
static float native_matrices[2][16];
static float native_scope_matrix[16];
static const int32_t *engine_light_styles;
static const VrEngineLight *engine_dynamic_lights;
static const void *engine_light_time;
static const void *engine_beam_pool, *engine_active_beams;
static const void *engine_particle_pool, *engine_particle_count, *engine_active_particles, *engine_active_tracers;

typedef struct {
    float physics[14], zmax, wave_height;
    int32_t footsteps;
    char sky_name[32];
} EngineMovevars;
_Static_assert(offsetof(EngineMovevars, zmax) == 56 &&
    offsetof(EngineMovevars, sky_name) == 68, "GoldSrc movevars ABI");

void vr_desktop_set_light_styles(const int32_t *light_styles)
{
    engine_light_styles = light_styles;
}

void vr_desktop_set_dynamic_lights(const void *lights, const void *time)
{
    engine_dynamic_lights = lights;
    engine_light_time = time;
}

void vr_desktop_set_beam_pool(const void *pool_pointer, const void *active_pointer)
{
    engine_beam_pool = pool_pointer;
    engine_active_beams = active_pointer;
}

void vr_desktop_set_particle_pool(const void *pool_pointer, const void *count_pointer,
    const void *active_pointer, const void *tracer_pointer)
{
    engine_particle_pool = pool_pointer;
    engine_particle_count = count_pointer;
    engine_active_particles = active_pointer;
    engine_active_tracers = tracer_pointer;
}
#endif
static VrStockFlashlight stock_flashlight;
static VrEngineLight *const *stock_world_light, *const *stock_entity_light;
static VrEngineLight *stock_world_pool, *stock_entity_pool;
static const void *stock_light_time;

void vr_desktop_set_stock_flashlight(VrEngineLight *const *world, VrEngineLight *const *entity,
    VrEngineLight *world_pool, VrEngineLight *entity_pool, const void *time)
{
    vr_stock_flashlight_restore(&stock_flashlight);
    stock_world_light = world;
    stock_entity_light = entity;
    stock_world_pool = world_pool;
    stock_entity_pool = entity_pool;
    stock_light_time = time;
}

static VrSession vr;
static RefParams base;
static SDL_Window *window;
static bool tried, enable_stereo, enable_trace, enable_openxr, restart_requested;
static bool capture_left, projection_pending, seen_menu, seen_stereo, seen_refdef;
static bool warned_stereo;
static bool centered, position_centered, snap_held, world_input, menu_down, trigger_consumed;
static bool scripted_camera, saw_refdef;
static VrCinema cinema;
static float cinema_fade = .2f;
static bool menu_screen, relative_play, menu_released_mouse;
static uint32_t pending_menu_window;
static VrPanelInput menu_input;
static int panel_hand = -1;
static struct {
    uint32_t window_id;
    int x, y;
} menu_click;
static SDL_Event keyboard_release;
static uint32_t keyboard_window, keyboard_cancel_window;
static struct {
    VrExternalKeyboardResult result;
    char text[1024];
    size_t sent;
} keyboard_reply;
static VrScoreboard scoreboard;
static bool scoreboard_stick_armed;
static float panel_width, panel_distance, panel_offset;
static bool panel_follow_head;
static bool smooth_turn;
static bool comfort_moving;
static float comfort_strength;
static bool physical_crouch, head_crouched;
static VrCrouchView crouch_view;
static float physical_crouch_drop, physical_crouch_ratio;
static bool clip_head = true;
static bool quick_crouch_jump = true;
static bool gameplay_haptics = true;
static VrQuickJump jump;
static VrAimBrace aim_brace;
static VrWeaponInput weapon_input;
static VrMeleeSwing melee_swing, crowbar_swing;
static VrGrenadeThrow grenade_throw;
static VrOneHandInput one_hand_input;
static uint32_t one_hand_offhand_armed;
static VrOneHandStick one_hand_stick;
static VrWandShortcut wand_shortcut;
static VrWandAction wand_action;
static VrGriplessMenu gripless_menu;
static VrGriplessActions gripless_actions;
static bool one_hand;
static VrControlLayout control_layout;
static VrHandRoles roles;
static VrWeaponChooser chooser;
typedef enum { ConfirmIdle, ConfirmPressed, ConfirmReleasing } WeaponConfirm;
static WeaponConfirm weapon_confirm;
static uint32_t weapon_confirm_at;
static VrInventoryStick inventory_stick;
static VrInventorySelection inventory_selection;
static uint32_t inventory_hold_ms = 150;
static bool inventory_up_next;
static VrBackpack backpack;
static const char *backpack_weapon_name = "weapon_crowbar";
static const void *weapon_slots;
static VrWeaponGrid weapon_grid;
static XrPosef weapon_grid_mount;
static VrGridChoice weapon_grid_choice;
static struct { uint32_t since; bool used, duck_first; } solo_grid;
static const VrSvenAction *armed_action;
static uint32_t armed_at, tertiary_from;
static bool tertiary_held;
static bool weapon_grid_enabled = true, weapon_grid_button_consumed;
static uint32_t weapon_bits;
static VrSupportButton support_button;
static bool flashlight_pending;
static bool flashlight_requires_head;
static uint32_t reload_window_ms = VR_RELOAD_WINDOW_MS;
static bool gesture_use;
static float gesture_boundary;
static VrUseReach reach_use[2];
static unsigned dominant_hand = 1;
static VrMoveDirection move_direction;
static VrRoomScale room_motion;
static bool room_scale;
static bool swim_look = true;
static float positional_factor;
static float lean_radius;
static bool lean_paused, lean_resume_center;
static int eye = -1;
static float center_yaw, network_yaw, turn_yaw, turn_degrees;
static float view_yaw = NAN; /* The engine yaw this client last produced. */
static float eye_origins[2][3];
static float standing_view_height;
static float crouch_compensation, eye_height_adjust;
static XrVector3f center_position;
static const float pi = 3.14159265358979323846f;
static bool controller_menu_pressed(void);
static bool keyboard_pressed(void);

static void drawable(int *width, int *height)
{
    SDL_GL_GetDrawableSize(window, width, height);
}

static float body_yaw(void)
{
    return network_yaw * pi / 180 + turn_yaw - center_yaw;
}

static XrVector3f head_position(void)
{
    XrVector3f a = vr.views[0].pose.position, b = vr.views[1].pose.position;
    return (XrVector3f){(a.x+b.x)*.5f, (a.y+b.y)*.5f, (a.z+b.z)*.5f};
}

static float pose_yaw(XrQuaternionf orientation)
{
    float angles[3];
    return vr_controls_heading_angles(orientation, angles) ? angles[1] * pi / 180 : NAN;
}

static void request_flashlight(unsigned hand_index)
{
    const VrHand *hand = &vr.hands[hand_index];
    if (flashlight_requires_head) {
        if (!vr.position_tracked || !hand->grip_valid ||
            !vr_controls_hand_at_head(head_position(), vr.views[0].pose.orientation, hand->grip.position))
            return;
        vr_controls_pulse(&vr.controls, vr.session, hand_index, SDL_GetTicks());
    }
    flashlight_pending = !flashlight_pending;
}

enum { VoiceHold, AttackHold, ScoresHold, HoldCount };
static const char *const release_commands[HoldCount] = {"-voicerecord", "-attack -3", "-showscores -2"};
static unsigned release_retries[HoldCount];

static void held_command(unsigned hold, const char *press)
{
    /* A new press supersedes an unqueued release. Bound retries for engines
       that do not report command acceptance reliably. */
    release_retries[hold] = 0;
    if (client_command(press ? press : release_commands[hold]) <= 0 && !press)
        release_retries[hold] = 3;
}

static void retry_releases(void)
{
    for (unsigned i = 0; i < HoldCount; ++i) {
        if (!release_retries[i]) continue;
        --release_retries[i];
        if (!client_command || client_command(release_commands[i]) > 0) release_retries[i] = 0;
    }
}

static void update_support_action(bool available, bool pressed, float squeeze, unsigned hand_index)
{
    VrSupportAction action = vr_controls_support_button(&support_button, available,
        pressed, client_command ? squeeze : 0);
    if (action == VR_SUPPORT_TOGGLE_LIGHT) request_flashlight(hand_index);
    if (client_command) {
        if (action == VR_SUPPORT_VOICE_START) held_command(VoiceHold, "+voicerecord");
        if (action == VR_SUPPORT_VOICE_STOP) held_command(VoiceHold, NULL);
    }
}

static void update_support_button(const VrHand *hand, unsigned hand_index)
{
    bool available = hand && hand->grip_valid && vr_hand_button_ready(hand, VR_SECONDARY);
    update_support_action(available, available && hand->secondary, available ? hand->squeeze : 0, hand_index);
}

static VrHand support_button_input(VrHand hand, VrOneHandActions solo)
{
    if (one_hand) {
        hand = vr_controls_one_hand_light(hand);
        if (solo.voice_available) {
            hand.buttons_ready |= 1u << VR_SECONDARY;
            if (solo.voice) {
                hand.secondary = true;
                hand.squeeze = 1;
            }
        }
    } else if (roles.light_first) {
        hand.secondary = hand.primary;
        hand.buttons_ready &= ~(1u << VR_SECONDARY);
        if (vr_hand_button_ready(&hand, VR_PRIMARY)) hand.buttons_ready |= 1u << VR_SECONDARY;
    }
    return hand;
}

/* Give the stock HUD a short input pulse to select its highlighted weapon.
 * The command adapter strips the pulse from server-bound usercmds. */
static void update_weapon_confirm(uint32_t now, bool gameplay)
{
    if (!client_command) weapon_confirm = ConfirmIdle;
    if (weapon_confirm == ConfirmPressed && (!gameplay || now - weapon_confirm_at >= 80)) {
        held_command(AttackHold, NULL);
        weapon_confirm = ConfirmReleasing;
        weapon_confirm_at = now;
    } else if (weapon_confirm == ConfirmReleasing && now - weapon_confirm_at >= 80) {
        weapon_confirm = ConfirmIdle;
    }
}

static void confirm_weapon(uint32_t now)
{
    weapon_confirm = ConfirmPressed;
    weapon_confirm_at = now;
    held_command(AttackHold, "+attack -3");
}

static void reset_controller_gestures(void)
{
    vr_controls_chooser(&chooser, false, false, 0);
    update_weapon_confirm(SDL_GetTicks(), false);
    vr_quick_jump(&jump, false, false, 0);
    vr_controls_weapon(&weapon_input, NULL, false, 0, reload_window_ms);
    melee_swing = crowbar_swing = (VrMeleeSwing){0};
    grenade_throw = (VrGrenadeThrow){0};
    vr_controls_one_hand(&one_hand_input, NULL, false, 0);
    one_hand_offhand_armed = 0;
    one_hand_stick = (VrOneHandStick){0};
    inventory_stick = (VrInventoryStick){0};
    inventory_selection = (VrInventorySelection){0};
    room_motion.valid = false;
    snap_held = true;
    update_support_button(NULL, 0);
    flashlight_pending = false;
    memset(reach_use, 0, sizeof(reach_use));
}

static bool scope_zoomed(void)
{
    return vr_session_has_scope(&vr) &&
        vr_scope_weapon_tangent(&scope_zoom, vr_avatar_active_weapon(), nominal_fov) > 0;
}

static bool scoreboard_pressed(void)
{
    if (gripless_actions.scoreboard || vr.hands[0].scoreboard || vr.hands[1].scoreboard) return true;
    const VrHand *hand = &vr.hands[one_hand ? dominant_hand : 1-dominant_hand];
    if (control_layout == VR_LAYOUT_ALT2 && vr.hands[dominant_hand].secondary) return true;
    if (!one_hand) return scoreboard_stick_armed && hand->stick_click;
    return hand->grip_valid && hand->squeeze > .75f &&
        ((hand->stick_click && hand->secondary) || (hand->pad_left && hand->pad_gripped));
}

static void update_scoreboard(bool available)
{
    available = available && client_command;
    const VrHand *support = &vr.hands[1-dominant_hand];
    /* An off-hand click used for scope stabilization needs a real release
       before it can become a scoreboard hold. */
    if (!available || one_hand || scope_zoomed() || !vr_hand_has_pose(support) ||
        !vr_hand_button_ready(support, VR_STICK_CLICK))
        scoreboard_stick_armed = false;
    else if (!support->stick_click) scoreboard_stick_armed = true;
    VrScoreboardEvent event = vr_scoreboard_input(&scoreboard, available,
        scoreboard_pressed(), SDL_GetTicks());
    if (event == VR_SCOREBOARD_NONE || !client_command) return;
    /* Give the controller its own token in Sven’s held-command state. */
    held_command(ScoresHold, event == VR_SCOREBOARD_SHOW ? "+showscores -2" : NULL);
}

static bool release_keyboard_key(void)
{
    if (!keyboard_release.type) return true;
    if (SDL_GetWindowFromID(keyboard_release.key.windowID) && SDL_PushEvent(&keyboard_release) != 1)
        return false;
    keyboard_release.type = 0;
    return true;
}

typedef enum { InputQueued, InputRetry, InputRejected } InputQueueResult;

static InputQueueResult queue_key(SDL_Window *win, SDL_Keycode key, SDL_Scancode scan)
{
    if (!win) return InputRejected;
    if (!release_keyboard_key()) return InputRetry;
    SDL_Event event = {.type = SDL_KEYDOWN};
    event.key.windowID = SDL_GetWindowID(win);
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = key;
    event.key.keysym.scancode = scan;
    int result = SDL_PushEvent(&event);
    if (result != 1) return result < 0 ? InputRetry : InputRejected;

    keyboard_release = event;
    keyboard_release.type = SDL_KEYUP;
    keyboard_release.key.state = SDL_RELEASED;
    release_keyboard_key();
    return InputQueued;
}

static bool push_key(SDL_Window *win, SDL_Keycode key, SDL_Scancode scan)
{
    return queue_key(win, key, scan) == InputQueued;
}

static void close_keyboard(SDL_Window *win, bool cancel_chat)
{
    uint32_t window_id = win ? SDL_GetWindowID(win) : 0;
    if (!cancel_chat || keyboard_cancel_window != window_id) keyboard_cancel_window = 0;
    if (vr.keyboard.chat && cancel_chat && window_id && window_id == keyboard_window)
        keyboard_cancel_window = queue_key(win, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE) == InputRetry ? window_id : 0;
    if (vr.keyboard.external) vr_external_keyboard_close();
    vr.keyboard.visible = vr.keyboard.chat = vr.keyboard.ready = vr.keyboard.external = false;
    keyboard_window = 0;
    memset(&keyboard_reply, 0, sizeof(keyboard_reply));
}

static void reset_panel_pointer_input(void)
{
    menu_input = (VrPanelInput){0};
    vr_keyboard_press(&vr.keyboard, -1, NAN, 0);
}

static void cancel_weapon_grid(void)
{
    vr_weapon_grid_step(&weapon_grid, NULL, false, false, NAN, NAN, (VrPanelHit){0}, 0, 0);
    weapon_grid_choice = (VrGridChoice){0};
}

static void recenter(void)
{
    cancel_weapon_grid();
    vr_avatar_set_viewmodel(NULL, NULL, false);
    centered = position_centered = lean_paused = false;
    pending_menu_window = 0;
    if (vr.panel_anchor.active) reset_panel_pointer_input();
    vr.panel_anchor.active = false;
    scope_aim.valid = false;
    turn_yaw = 0;
    aim_brace = (VrAimBrace){.grip_down = true};
    reset_controller_gestures();
    head_crouched = false;
    crouch_view = (VrCrouchView){0};
    standing_view_height = NAN;
    crouch_compensation = vr.eye_height_adjust = 0;
}

static void tracking_origin(float origin[3], XrVector3f position, float body)
{
    float x = position.x - center_position.x;
    float y = position.y - center_position.y;
    float z = position.z - center_position.z;
    vr_tracking_offset(origin, x, y, z, body);
    for (unsigned i = 0; i < 3; ++i) origin[i] += base.origin[i];
    origin[2] += crouch_compensation;
}

static float trace_head(float start[3], float end[3])
{
    /* Solid movement entities, point hull, and no extra ignored physent. */
    const MoveTrace *hit = trace_line(start, end, 0, 2, -1);
    if (!hit || hit->all_solid || hit->start_solid) return 0;
    return hit->fraction;
}

static void calibrate_tracking_position(void)
{
    if (position_centered || !vr.position_tracked || !vr.focused) return;
    XrVector3f head = head_position();
    if (!isfinite(head.x) || !isfinite(head.y) || !isfinite(head.z)) return;
    /* An inferred startup pose can draw stereo, but it cannot calibrate
       physical movement. Keep heading and position calibration independent. */
    center_position = head;
    position_centered = true;
    lean_paused = false;
}

static void prepare_eye_origins(void)
{
    if (!centered) {
        if (!position_centered) center_position = head_position();
        center_yaw = pose_yaw(vr.views[0].pose.orientation);
        centered = true;
        lean_paused = false;
    }
    float body = body_yaw();
    for (unsigned i = 0; i < 2; ++i)
        tracking_origin(eye_origins[i], vr.views[i].pose.position, body);
    if (clip_head && trace_line && vr.position_tracked) {
        bool clipped = vr_clip_stereo_view(base.origin, eye_origins, trace_head);
        static bool traced;
        if (clipped && enable_trace && !traced) {
            vr_log("SvenVR: clipped physical headset motion against Sven collision geometry\n");
            traced = true;
        }
    }
    vr.eye_height_adjust = vr.position_tracked ? vr_adjust_stereo_height(eye_origins, eye_height_adjust,
        clip_head && trace_line ? trace_head : NULL) : 0;
    if (enable_trace && eye_height_adjust != 0 && vr.position_tracked) {
        static bool reported;
        if (!reported) {
            reported = true;
            vr_log("SvenVR: applied %.3f m of %.3f m gameplay eye height adjustment\n",
                vr.eye_height_adjust, eye_height_adjust);
        }
    }
}

static void world_axis(float out[3], XrVector3f vector, float body)
{
    vr_tracking_offset(out, vector.x, vector.y, vector.z, body);
    for (unsigned i = 0; i < 3; ++i) out[i] /= 40;
}

static bool prepare_flashlight(VrStudioFrame *frame, VrFlashlight *light, const XrVector3f *braced_direction)
{
    if (!vr_avatar_flashlight_on() || !trace_line) return false;
    const VrHand *light_hand = &vr.hands[one_hand ? dominant_hand : 1-dominant_hand];
    float eye[3], hand[3], direction[3];
    for (unsigned i = 0; i < 3; ++i) eye[i] = (eye_origins[0][i] + eye_origins[1][i]) * .5f;
    memcpy(hand, eye, sizeof(hand));
    const float body = body_yaw();
    const XrVector3f forward = {0, 0, -1};
    XrVector3f beam = vr_tracking_rotate(vr.views[0].pose.orientation, forward);
    bool held = false;
    if (!head_flashlight && vr.position_tracked && light_hand->aim_valid && light_hand->grip_valid) {
        tracking_origin(hand, light_hand->grip.position, body);
        /* Like Lambda1VR, follow the two-hand weapon aim while braced. */
        beam = braced_direction ? *braced_direction : vr_tracking_rotate(light_hand->aim.orientation, forward);
        held = flashlight_model && !one_hand && !braced_direction && vr.focused;
    }
    world_axis(direction, beam, body);
    if (reverse_flashlight)
        for (unsigned i = 0; i < 3; ++i) direction[i] = -direction[i];
    if (held) {
        float up[3];
        world_axis(up, vr_tracking_rotate(light_hand->aim.orientation, (XrVector3f){0, 1, 0}), body);
        held = vr_studio_append_flashlight(frame, hand, direction, up, hand);
    }
    vr_world_flashlight(light, eye, hand, direction, trace_head);
    return held;
}

static VrEngineLight *stock_light_slot(VrEngineLight *const *slot, const VrEngineLight *pool)
{
    if (!slot || !*slot || !pool) return NULL;
    uintptr_t offset = (uintptr_t)*slot - (uintptr_t)pool;
    if (offset >= VrEngineLightCount * sizeof(*pool) || offset % sizeof(*pool)) return NULL;
    return *slot;
}

#ifdef SVENVR_HAVE_WORLD
static const VrEngineLight *replaced_stock_light(const VrFlashlight *beam)
{
    if (!stock_light_time || beam->range <= 0) return NULL;
    const VrEngineLight *world = stock_light_slot(stock_world_light, stock_world_pool);
    const VrEngineLight *entity = stock_light_slot(stock_entity_light, stock_entity_pool);
    double time;
    memcpy(&time, stock_light_time, sizeof(time));
    return vr_stock_flashlight_matches(world, entity, vr_avatar_local_flashlight_player(), time) ? world : NULL;
}
#endif

static bool relocate_stock_flashlight(const XrVector3f *braced_direction)
{
    if (!stock_light_time || !vr_avatar_flashlight_on() || !trace_line) return false;
    VrEngineLight *world = stock_light_slot(stock_world_light, stock_world_pool);
    VrEngineLight *entity = stock_light_slot(stock_entity_light, stock_entity_pool);
    if (!world || !entity) return false;
    int player = vr_avatar_local_flashlight_player();
    if (player <= 0) return false;
    VrFlashlight beam = {0};
    bool held = prepare_flashlight(&gl_hand_frame, &beam, braced_direction);
    double time;
    memcpy(&time, stock_light_time, sizeof(time));
    if (vr_stock_flashlight_apply(&stock_flashlight, world, entity, player, time, &beam)) return held;
    gl_hand_frame.count = 0;
    return false;
}

static void prepare_free_hands(VrStudioFrame *frame, bool braced, bool holding_flashlight, bool weapon_visible)
{
    if (!hand_model || !vr.focused || !vr.position_tracked) return;
    float body = body_yaw();
    for (unsigned i = 0; i < 2; ++i) {
        const VrHand *hand = &vr.hands[i];
        bool occupied = i == dominant_hand ? weapon_visible : one_hand || braced || holding_flashlight;
        if (occupied || !hand->grip_valid) continue;
        float angles[3], origin[3], up[3], right[3], forward[3];
        if (!vr_controls_aim_angles(hand->grip.orientation, NULL, body, angles)) continue;
        tracking_origin(origin, hand->grip.position, body);
        vr_world_view_axes(angles[0]*pi/180, angles[1]*pi/180, angles[2]*pi/180, right, up, forward);
        VrBoneMatrix pose;
        float side = i == 0 ? -1 : 1;
        /* Bip01 +X runs from wrist to fingers. Center the palm on the grip. */
        for (unsigned axis = 0; axis < 3; ++axis) {
            pose.row[axis][0] = up[axis];
            pose.row[axis][1] = side * right[axis];
            pose.row[axis][2] = side * forward[axis];
            pose.row[axis][3] = origin[axis] - 3*up[axis];
        }
        vr_studio_append_hand(frame, i == 0, &pose);
    }
}

#ifdef SVENVR_HAVE_WORLD
static bool prepare_native_frame(float far_plane)
{
    if (!enable_native_world || !vr.vulkan.binding.device || !get_level_name) return false;
    const char *map = get_level_name();
    if (!map || !*map || strlen(map) >= sizeof(native_level)) return false;
    uint32_t now = SDL_GetTicks();
    if (strcmp(map, native_level) || (!native_map_path[0] && now-native_map_checked_at >= 1000)) {
        strcpy(native_level, map);
        native_map_checked_at = now;
        if (!vr_game_map_path(map, native_map_path)) native_map_path[0] = 0;
    }
    if (!native_map_path[0] || !vr_vulkan_scene_prepare(&vr, native_map_path, now)) return false;

    for (unsigned i = 0; i < 2; ++i) {
        const XrView *view = &vr.views[i];
        float angles[3], right[3], up[3], forward[3];
        if (!vr_controls_eye_angles(view->pose.orientation, body_yaw(), camera_punch, angles))
            return false;
        vr_world_view_axes(angles[0] * pi/180, angles[1] * pi/180, angles[2] * pi/180,
            right, up, forward);
        if (!vr_world_view_projection(native_matrices[i], eye_origins[i], right, up, forward,
                tanf(view->fov.angleLeft), tanf(view->fov.angleRight), tanf(view->fov.angleDown),
                tanf(view->fov.angleUp), 2, far_plane))
            return false;
    }
    vr.depth_near = 2.f / GameUnitsPerMetre;
    vr.depth_far = far_plane / GameUnitsPerMetre;
    return true;
}
#endif

static void eye_camera(RefParams *params, unsigned index)
{
    memcpy(params->origin, eye_origins[index], sizeof(params->origin));
    vr_controls_eye_angles(vr.views[index].pose.orientation, body_yaw(), camera_punch, params->angles);
}

static bool weapon_aim_angles(XrQuaternionf aim, const XrVector3f *brace, float body, float angles[3])
{
    int weapon = vr_avatar_active_weapon();
    float pitch = weapon == SVENVR_WEAPON_CROWBAR ? crowbar_pitch : weapon_pitch;
    if (!weapon || weapon == SVEN_GRENADE_WEAPON || weapon == SVEN_TRIPMINE_WEAPON ||
        weapon == SVEN_SATCHEL_WEAPON || weapon == SVEN_SNARK_WEAPON)
        pitch = 0;
    if (!vr_controls_weapon_angles(aim, brace, pitch, angles)) {
        scope_aim.valid = false;
        return false;
    }
    vr_scope_filter(&scope_aim, scope_zoomed(), angles, vr.time);
    angles[1] += body * 57.295779513f;
    return true;
}

static bool sample_weapon_aim(float body, float angles[3])
{
    const VrHand *hand = &vr.hands[dominant_hand];
    VrAimBrace brace = aim_brace;
    XrVector3f direction;
    bool braced = !one_hand && vr_controls_brace_aim(&brace, hand, &vr.hands[1-dominant_hand], &direction);
    return weapon_aim_angles(hand->aim.orientation, braced ? &direction : NULL, body, angles);
}

static bool track_viewmodel(VrViewmodelPose *pose)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    if (!enable_tracked_viewmodel || !get_viewmodel || !vr.focused || !vr.position_tracked ||
        !hand->grip_valid || !hand->aim_valid) return false;
    void *model = get_viewmodel();
    if (!model) return false;

    float body = body_yaw(), angles[3];
    if (!sample_weapon_aim(body, angles)) return false;
    bool left_handed = dominant_hand == 0;
    tracking_origin(pose->origin, hand->grip.position, body);
    vr_controls_mount_viewmodel(pose->origin, pose->angles, angles, viewmodel_offset, left_handed);
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(pose->origin[i]) || fabsf(pose->origin[i] - base.origin[i]) > 100) return false;
    vr_avatar_set_viewmodel(model, pose, left_handed);
    return true;
}

static double prepare_scope(const VrViewmodelPose *model)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    vr.scope_placement = (VrScopePlacement){0};
    vr_avatar_begin_scope_sample(false);
    if (!vr.focused || !vr_session_has_scope(&vr)) return 0;
    double tangent = vr_scope_weapon_tangent(&scope_zoom, vr_avatar_active_weapon(), nominal_fov);
    if (tangent <= 0 || !vr_scope_origin(scope_origin, base.sim_origin, base.view_height)) return 0;
    float body = body_yaw();
    bool tracked_aim = hand->aim_valid && sample_weapon_aim(body, scope_angles);
    if (!tracked_aim) {
        /* CL_CreateMove is using Sven's ordinary aim while the controller is unavailable. */
        scope_aim.valid = false;
        if (!isfinite(base.client_angles[0]) || !isfinite(base.client_angles[1])) return 0;
        scope_angles[0] = base.client_angles[0];
        scope_angles[1] = base.client_angles[1];
    }
    scope_angles[2] = 0;
    if (scope_mount_stock && model && tracked_aim) vr_avatar_begin_scope_sample(true);
    XrVector3f head = head_position();
    if (model && scope_mount[3] > 0) {
        float viewer[3];
        for (unsigned i = 0; i < 3; ++i)
            viewer[i] = (eye_origins[0][i] + eye_origins[1][i]) * .5f;
        vr.scope_placement = vr_scope_mount(head, viewer, model->origin, model->angles,
            body, scope_mount, dominant_hand == 0);
        if (vr.scope_placement.width > 0)
            tangent = vr_scope_mount_tangent(vr.scope_placement, head, tangent);
    }
    if (!vr.scope_placement.width && tracked_aim && scope_follow_aim && vr.position_tracked && hand->grip_valid) {
        XrVector3f grip = hand->grip.position;
        grip.y -= vr.eye_height_adjust;
        vr.scope_placement = vr_scope_follow(head, grip, scope_angles, body);
    }
    return vr_scope_lens_tangent(&scope_stick, vr_avatar_active_weapon(), tangent);
}

static bool apply_stock_scope_mount(void)
{
    float center[3], diameter;
    if (!scope_mount_stock || !vr_avatar_scope_sample(center, &diameter)) return false;
    float viewer[3];
    for (unsigned i = 0; i < 3; ++i)
        viewer[i] = (eye_origins[0][i] + eye_origins[1][i]) * .5f;
    XrVector3f head = head_position();
    VrScopePlacement placement = vr_scope_mount_world(head, viewer, center, scope_angles, body_yaw(), diameter);
    if (!(placement.width > 0)) return false;
    vr.scope_placement = placement;
    scope_tangent = vr_scope_mount_tangent(placement, head, scope_tangent);
    return true;
}

static void prepare_aim_sight(void)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    int weapon = vr_avatar_active_weapon();
    if ((aim_sight == AimSightOff && !armed_action) || !vr.focused || !hand->aim_valid || !trace_line ||
        weapon <= 0 || weapon == SVEN_RPG_WEAPON || scope_zoomed())
        return;

    float shot[3], origin[3], point[3];
    if (!sample_weapon_aim(body_yaw(), shot) ||
        !vr_scope_origin(origin, base.sim_origin, base.view_height))
        return;
    if (aim_sight == AimSightBeam || armed_action) {
        vr.aim_beam = vr_aim_beam(origin, shot, trace_head);
        return;
    }
    if (!vr_aim_impact(point, origin, shot, trace_head)) return;
    for (unsigned i = 0; i < 2; ++i) {
        float angles[3];
        if (!vr_controls_eye_angles(vr.views[i].pose.orientation, body_yaw(), camera_punch, angles))
            continue;
        XrFovf fov = vr.views[i].fov;
        const float tangents[4] = {tanf(fov.angleLeft), tanf(fov.angleRight),
            tanf(fov.angleDown), tanf(fov.angleUp)};
        vr.aim_dot[i] = vr_aim_project(point, eye_origins[i], angles, tangents, trace_head);
    }
}

static void start_scope_pass(RefParams *params, bool render_scope)
{
    if (render_scope) {
        int width, height;
        drawable(&width, &height);
        vr_save_desktop_view(&vr, width, height);
#ifdef SVENVR_HAVE_WORLD
        if (native_frame && vr.focused && stock_light_time) {
            VrAimBrace brace = aim_brace;
            XrVector3f direction;
            bool braced = !one_hand && vr_controls_brace_aim(&brace, &vr.hands[dominant_hand],
                &vr.hands[1-dominant_hand], &direction);
            /* Use the same lens position as native stereo, without drawing the prop in the inset. */
            relocate_stock_flashlight(braced ? &direction : NULL);
            gl_hand_frame.count = 0;
        }
#endif
    }
    *params = base;
    eye = ScopePass;
    projection_pending = render_scope;
    if (render_scope) apply_stock_scope_mount();
    vr_avatar_hide_viewmodel(render_scope && get_viewmodel ? get_viewmodel() : NULL);
    vr_avatar_set_viewmodel(NULL, NULL, false);
    if (render_scope) {
        memcpy(params->origin, scope_origin, sizeof(scope_origin));
        memcpy(params->angles, scope_angles, sizeof(scope_angles));
    }
}

static bool stock_cursor_menu(bool relative)
{
    return !relative && SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE;
}

static void update_trigger_ownership(bool ui)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    if (!vr.focused || !hand->aim_valid || !isfinite(hand->trigger)) trigger_consumed = true;
    else if (hand->trigger <= .45f) trigger_consumed = false;
    else if (ui) trigger_consumed = true;
}

static void refdef(RefParams *params)
{
    if (!seen_refdef) {
        vr_log("SvenVR: called Sven V_CalcRefdef\n");
        seen_refdef = true;
    }
    static bool traced_second;
    if (eye == 0 && !traced_second && enable_trace) {
        vr_log("SvenVR: refdef repeated with nextView=%d\n", params->next_view);
        traced_second = true;
    }
    if (eye == 0 && params->next_view == 1) {
#ifdef SVENVR_HAVE_WORLD
        if (native_frame) {
            /* The first desktop pass already supplied the animated meshes for both eyes. */
            vr_avatar_capture_studio(NULL, NULL);
            start_scope_pass(params, true);
            return;
        }
#endif
        int width, height;
        drawable(&width, &height);
        capture_left = !projection_pending && vr_capture(&vr, &vr.eyes[0], 0, width, height);
        *params = base;
        eye = 1;
        projection_pending = capture_left;
        if (capture_left) {
            eye_camera(params, 1);
            params->next_view = scope_tangent > 0;
        } else vr_avatar_set_viewmodel(NULL, NULL, false);
        return;
    }
    if (eye == 1 && scope_tangent > 0 && params->next_view == 1) {
        int width, height;
        drawable(&width, &height);
        capture_right = !projection_pending && vr_capture(&vr, &vr.eyes[1], 0, width, height);
        start_scope_pass(params, capture_right);
        return;
    }
    vr_avatar_set_viewmodel(NULL, NULL, false);
    float event_punch[3] = {0};
    /* The stock refdef decays event punch after applying it. */
    if (weapon_recoil && event_punch_angles)
        memcpy(event_punch, event_punch_angles, sizeof(event_punch));
    real_refdef(params);
    saw_refdef = true;
    /* Use the same entity boundary as Sven's own scripted-camera branch. */
    scripted_camera = vr_scripted_camera(params->max_clients, params->view_entity, params->spectator != 0);
    world_input = !scripted_camera && !params->paused && !params->intermission &&
        !params->spectator && !params->only_client_draw;
    bool relative = SDL_GetRelativeMouseMode() == SDL_TRUE;
    if (world_input && relative && !menu_screen) relative_play = true;
    if (menu_screen && relative_play) {
        if (!relative) menu_released_mouse = true;
        else if (menu_released_mouse) menu_screen = menu_released_mouse = false;
    }
    bool stock_menu = !scoreboard.visible && !vr.keyboard.visible &&
        stock_cursor_menu(relative);
    if (stock_menu) {
        update_trigger_ownership(true);
        vr_pose_net_suspend(SDL_GetTicks());
    }
    vr_cinema_update(&cinema, enable_stereo && vr.session && !vr.stopping && !menu_screen &&
        !stock_menu && !scoreboard.visible && !vr.keyboard.visible && !params->intermission &&
        !params->spectator && params->max_clients > 0 && params->view_entity > 0,
        scripted_camera, SDL_GetTicks(), cinema_fade);
    vr.world_dark = cinema.world_dark;
    world_input = world_input && !menu_screen && !stock_menu && !cinema.panel_light;
    if (lean_radius > 0 && !room_scale) {
        if (!vr.focused || !world_input || scoreboard.visible || vr.keyboard.visible ||
            menu_down || controller_menu_pressed() || keyboard_pressed()) {
            lean_paused = true;
        } else if (eye == -1 && vr.render && position_centered && vr.position_tracked) {
            XrVector3f head = head_position();
            vr_lean_limit(head.x, head.z, lean_paused && lean_resume_center ? 0 : lean_radius,
                &center_position.x, &center_position.z);
            lean_paused = false;
        }
    }
    if (eye == -1) {
        float clean_yaw = params->client_angles[1];
        /* The server can turn an observer with their target. Keep the headset's heading. */
        if (!observer_mode) network_yaw = isfinite(clean_yaw) ? clean_yaw : params->angles[1];
    }
    static int traced = -1;
    int flags = (vr.render ? 1 : 0) | (vr.focused ? 2 : 0) | (world_input ? 4 : 0) |
        (params->paused ? 8 : 0) | (params->intermission ? 16 : 0) |
        (params->spectator ? 32 : 0) | (params->only_client_draw ? 64 : 0) |
        (params->next_view ? 128 : 0) | (scripted_camera ? 256 : 0);
    if (enable_trace && traced != flags) {
        vr_log("SvenVR: refdef flags=%d nextView=%d pass=%d\n", flags, params->next_view, eye);
        traced = flags;
    }
    if (!enable_stereo || !vr.render || !world_input || scoreboard.visible ||
        vr.keyboard.visible || params->next_view || eye != -1)
        return;
    base = *params;
    calibrate_tracking_position();
    vr_controls_camera_punch(camera_punch, weapon_recoil, base.punch_angles, event_punch);
    crouch_compensation = 0;
    if (physical_crouch) {
        float game_height = base.view_height[2];
        if (!crouch_view.active && vr.position_tracked && !head_crouched && isfinite(game_height) && game_height > 20)
            standing_view_height = game_height;
        crouch_compensation = vr_crouch_view_step(&crouch_view, head_crouched, vr.position_tracked,
            SDL_GetTicks(), head_position().y - center_position.y, standing_view_height, game_height);
    }
    eye = 0;
    vr_avatar_begin_stereo_frame();
    projection_pending = true;
    params->next_view = 1;
    vr.comfort_level = vr.focused ?
        vr_comfort_step(vr.comfort_level, comfort_strength, comfort_moving, params->frametime) : 0;
    prepare_eye_origins();
    eye_camera(params, 0);
    VrViewmodelPose model;
    bool tracked_model = track_viewmodel(&model);
    scope_tangent = prepare_scope(tracked_model ? &model : NULL);
    prepare_aim_sight();
#ifdef SVENVR_HAVE_WORLD
    const EngineMovevars *movevars = (const void *)(uintptr_t)base.movevars_address;
    float far_plane = vr_world_far_clip(movevars ? movevars->zmax : 0);
    native_frame = prepare_native_frame(far_plane);
    if (native_frame && scope_tangent > 0) {
        native_scope = vr_vulkan_scope_prepare(&vr, SDL_GetTicks()) &&
            vr_world_scope_projection(native_scope_matrix, scope_origin,
                scope_angles[0] * pi/180, scope_angles[1] * pi/180, (float)scope_tangent, far_plane);
    }
    if (native_frame) {
        /* Capture animated geometry during the stock desktop pass. */
        studio_frame.count = 0;
        vr_studio_trim_materials(&studio_frame);
        vr_avatar_capture_studio(&studio_frame, get_viewmodel ? get_viewmodel() : NULL);
        params->next_view = scope_tangent > 0 && !native_scope && !vr.stopping;
        return;
    }
#endif
    gl_hand_frame.count = 0;
    if (vr.focused && (hand_model || stock_light_time)) {
        VrAimBrace brace = aim_brace;
        XrVector3f direction;
        bool braced = !one_hand && vr_controls_brace_aim(&brace, &vr.hands[dominant_hand],
            &vr.hands[1-dominant_hand], &direction);
        bool holding_flashlight = relocate_stock_flashlight(braced ? &direction : NULL);
        prepare_free_hands(&gl_hand_frame, braced, holding_flashlight, vr_avatar_active_weapon() > 0);
    }
}

static void restart_openxr(void)
{
    /* Keep session changes on the thread with the current graphics context. */
    restart_requested = true;
}

static void cycle_aim_sight(void)
{
    aim_sight = (aim_sight + 1) % AimSightCount;
    static const char *names[] = {"off", "beam", "dot"};
    vr_log("SvenVR: aim sight %s\n", names[aim_sight]);
}

static void print_pose_status(const char *line)
{
    if (console_print) console_print(line);
    vr_log("%s", line);
}

static void show_pose_status(void)
{
    char status[384];
    vr_avatar_format_pose_status(status, sizeof(status));
    print_pose_status(status);
    vr_avatar_report_pose_players(print_pose_status);
}

static void toggle_pose_share(void)
{
    const char *message;
    if (vr_pose_net_connection()) {
        uint32_t viewer_connection = vr_avatar_request_viewing(false);
        vr_pose_net_stop_sharing(SDL_GetTicks(), server_command, viewer_connection);
        message = "SvenVR: pose sharing disabled\n";
    } else if (vr_pose_net_select_current()) {
        vr_avatar_request_viewing(true);
        message = "SvenVR: pose sharing enabled for the current connection\n";
    } else {
        message = "SvenVR: join a supported pose server before enabling pose sharing\n";
    }
    if (console_print) console_print(message);
    vr_log("%s", message);
}

static void draw_transparent_triangles(void)
{
    bool capture = eye >= 0 && eye < 2 && !projection_pending;
#ifdef SVENVR_HAVE_WORLD
    capture = capture && !native_frame;
#endif
    if (capture && gl_hand_frame.count && !(hands_drawn & (1u << eye))) {
        hands_drawn |= 1u << eye;
        vr_studio_gl_draw(&gl_hands, &gl_hand_frame, eye_origins[eye]);
    }
    if (capture && vr.aim_beam.valid && !(beam_drawn & (1u << eye))) {
        beam_drawn |= 1u << eye;
        vr_draw_aim_beam_gl(&vr.aim_beam, eye_origins[eye]);
    }
    real_transparent_triangles();
}

static int initialize(const void *engine, int version)
{
    const char *stereo = getenv("SVENVR_STEREO");
    const char *openxr = getenv("SVENVR_OPENXR");
    bool vr_gameplay = stereo && !strcmp(stereo, "1") && (!openxr || strcmp(openxr, "0"));
    int result = real_initialize(vr_avatar_prepare_engine(engine, version, vr_gameplay), version);
    if (result) {
        vr_pose_net_bind(version == 7 ? engine : NULL);
        vr_avatar_init();
        get_viewmodel = NULL;
        const char *track_model = getenv("SVENVR_TRACKED_VIEWMODEL");
        enable_tracked_viewmodel = !track_model || strcmp(track_model, "0");
        get_cvar_float = NULL;
        get_client_maxspeed = NULL;
        get_view_angles = set_view_angles = NULL;
        memset(release_retries, 0, sizeof(release_retries));
        client_command = NULL;
        server_command = NULL;
        console_print = NULL;
        trace_line = NULL;
#ifdef SVENVR_HAVE_WORLD
        get_level_name = NULL;
        native_level[0] = native_map_path[0] = 0;
        vr_game_files_bind(NULL);
        entity_by_index = NULL;
#endif
        if (engine && version == 7) {
            int (*add_command)(const char *, void (*)(void));
            memcpy(&add_command, (const unsigned char *)engine + 17*sizeof(void *), sizeof(add_command));
            if (add_command) {
                add_command("svenvr_recenter", recenter);
                add_command("svenvr_restart_openxr", restart_openxr);
                add_command("svenvr_cycle_aim_sight", cycle_aim_sight);
                add_command("svenvr_pose_status", show_pose_status);
                add_command("svenvr_pose_share", toggle_pose_share);
            }
            /* pfnClientCmd queues stock inventory commands on the local client. */
            memcpy(&client_command, (const unsigned char *)engine + 20*sizeof(void *), sizeof(client_command));
            memcpy(&server_command, (const unsigned char *)engine + 19*sizeof(void *), sizeof(server_command));
            memcpy(&console_print, (const unsigned char *)engine + 30*sizeof(void *), sizeof(console_print));
            memcpy(&get_cvar_float, (const unsigned char *)engine + 15*sizeof(void *), sizeof(get_cvar_float));
            /* GetClientMaxspeed returns the current player-specific limit from Sven. */
            memcpy(&get_client_maxspeed, (const unsigned char *)engine + 46*sizeof(void *),
                sizeof(get_client_maxspeed));
            memcpy(&get_view_angles, (const unsigned char *)engine + 34*sizeof(void *), sizeof(get_view_angles));
            memcpy(&set_view_angles, (const unsigned char *)engine + 35*sizeof(void *), sizeof(set_view_angles));
            memcpy(&trace_line, (const unsigned char *)engine + 59*sizeof(void *), sizeof(trace_line));
#ifdef SVENVR_HAVE_WORLD
            memcpy(&get_level_name, (const unsigned char *)engine + 74*sizeof(void *), sizeof(get_level_name));
            /* COM_ExpandFilename, used by the stock client to find loose game files. */
            VrExpandGamePath expand;
            memcpy(&expand, (const unsigned char *)engine + 91*sizeof(void *), sizeof(expand));
            vr_game_files_bind(expand);
            memcpy(&entity_by_index, (const unsigned char *)engine + 53*sizeof(void *), sizeof(entity_by_index));
#endif
            /* GetViewModel in the stock Sven 5.26 i386 client table. */
            memcpy(&get_viewmodel, (const unsigned char *)engine + 52*sizeof(void *),
                   sizeof(get_viewmodel));
        }
        vr_avatar_bind_viewmodel(engine, version, enable_tracked_viewmodel && get_viewmodel && vr_gameplay);
    }
    return result;
}

static int studio_init(int version, void **interface, const void *engine)
{
    return vr_avatar_studio_interface(real_studio_init, version, interface, engine, get_viewmodel != NULL);
}

static void reset_scope(void)
{
    scope_zoom = (VrScopeZoom){0};
    scope_proximity = (VrScopeProximity){0};
    scope_stick = (VrScopeStick){0};
    scope_aim = (VrScopeAim){.stable = scope_default_stable};
}

static void reset_hud(void)
{
    vr_stock_flashlight_restore(&stock_flashlight);
    gl_hand_frame.count = 0;
    wand_action = vr_controls_wand_shortcut(&wand_shortcut, NULL, 0);
    gripless_menu = (VrGriplessMenu){0};
    gripless_actions = (VrGriplessActions){0};
    update_scoreboard(false);
    sight_shortcut = (VrSightShortcut){0};
    close_keyboard(window, false);
    vr_avatar_reset();
    vr_pose_net_reset();
    vr_avatar_reset_local_hud();
    weapon_bits = 0;
    observer_mode = 0;
    view_yaw = NAN;
    armed_action = NULL;
    tertiary_held = false;
    backpack = (VrBackpack){0};
    reset_scope();
    world_input = false;
    scripted_camera = false;
    saw_refdef = false;
    cinema = (VrCinema){0};
    vr.world_dark = 0;
    vr.cinema_cached = false;
    vr.comfort_level = 0;
    comfort_moving = false;
    recenter();
    menu_screen = relative_play = menu_released_mouse = false;
#ifdef SVENVR_HAVE_WORLD
    brushes.count = 0;
    sprites.count = 0;
    sprites.trail_count = 0;
    sprites.particle_count = 0;
    sprites.tracer_count = 0;
    studio_frame.count = 0;
    native_level[0] = native_map_path[0] = 0;
    vr_studio_clear_materials(&studio_frame);
#endif
    real_hud_reset();
}

static void client_disconnect(void)
{
    pending_menu_window = 0;
    update_support_button(NULL, 0);
    vr_stock_flashlight_restore(&stock_flashlight);
    gl_hand_frame.count = 0;
    vr_avatar_reset_local_hud();
    reset_scope();
    cancel_weapon_grid();
    observer_mode = 0;
    view_yaw = NAN;
    armed_action = NULL;
    tertiary_held = false;
    close_keyboard(NULL, false);
    inventory_selection.pending = false;
    update_weapon_confirm(SDL_GetTicks(), false);
    vr_pose_net_disconnect();
    vr_avatar_reset();
    real_client_disconnect();
}

static void transmit_pose(void)
{
    uint32_t now = SDL_GetTicks();
    if (vr.head_orientation_lost) {
        vr_pose_net_suspend(now);
        return;
    }
    XrVector3f tracking_center = position_centered ? center_position : head_position();
    float eye_height = centered ? base.view_height[2] + crouch_compensation : 26;
    float yaw_reference = centered ? body_yaw() : network_yaw * pi / 180;
    VrTrackedPose sample;
    if (vr_pose_track_sample(vr.hands, vr.views[0].pose.orientation,
        vr.position_tracked ? &tracking_center : NULL,
        centered, yaw_reference, eye_height, &sample))
        vr_pose_net_send(now, sample.mask, sample.yaw, sample.hands,
                         sample.twist, sample.head_tilt, sample.wrist);
    else vr_pose_net_suspend(now);
}

static bool gripless_controller(void)
{
    return one_hand && vr.controls.pico_g3_profile &&
        vr.controls.profiles[dominant_hand] == vr.controls.pico_g3_profile;
}

static bool one_hand_menu_keyboard(void)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    return one_hand && hand->menu && hand->grip_valid && hand->squeeze > .75f;
}

static bool controller_menu_pressed(void)
{
    const VrHand *hand = &vr.hands[dominant_hand];
    return wand_action == VR_WAND_MENU || gripless_actions.shortcut == VR_WAND_MENU ||
        (hand->menu && !gripless_controller() && !one_hand_menu_keyboard()) || vr.hands[1-dominant_hand].menu ||
        (vr.hands[0].stick_click && vr.hands[1].stick_click) ||
        (one_hand && hand->grip_valid && hand->squeeze > .75f && hand->primary && hand->secondary);
}

static bool keyboard_pressed(void)
{
    if (vr.hands[0].keyboard || vr.hands[1].keyboard) return true;
    const VrHand *hand = &vr.hands[one_hand ? dominant_hand : 1-dominant_hand];
    return wand_action == VR_WAND_KEYBOARD || gripless_actions.shortcut == VR_WAND_KEYBOARD ||
        one_hand_menu_keyboard() ||
        (hand->grip_valid && hand->squeeze > .75f && hand->stick_click &&
            (!one_hand || hand->primary));
}

static int backpack_owned_weapon(void)
{
    if (!backpack_weapon_name) return 0;
    if (weapon_slots && server_command) return vr_weapon_inventory_find(weapon_slots, backpack_weapon_name);
    if (!strcmp(backpack_weapon_name, "weapon_crowbar") && (weapon_bits & (1u << SVENVR_WEAPON_CROWBAR)))
        return SVENVR_WEAPON_CROWBAR;
    if (!strcmp(backpack_weapon_name, "weapon_pipewrench") && (weapon_bits & (1u << SVENVR_WEAPON_PIPEWRENCH)))
        return SVENVR_WEAPON_PIPEWRENCH;
    return 0;
}

/* One hand holds the panel open and points at it, so a trigger pull chooses a tile. */
static bool solo_grid_button(const VrHand *hand)
{
    uint32_t now = SDL_GetTicks();
    bool pulled = !isfinite(hand->trigger) || hand->trigger > .55f;
    if (weapon_grid.open) return !pulled;
    /* Menu stands in for the grip, and a downward diagonal for the face button. */
    if (gripless_controller()) {
        if (!gripless_actions.grid) solo_grid.used = false;
        return gripless_actions.grid && !pulled && !solo_grid.used;
    }
    if (!hand->primary) solo_grid.used = false;
    bool chord = hand->primary && hand->squeeze > .75f && !hand->secondary && !hand->stick_click &&
        !pulled && !solo_grid.used;
    if (!chord) {
        solo_grid.since = 0;
        return false;
    }
    if (!solo_grid.since) {
        solo_grid.since = now ? now : 1;
        solo_grid.duck_first = one_hand_input.duck_first;
    }
    return now - solo_grid.since >= 400;
}

static void update_weapon_grid(bool available)
{
    unsigned support_hand = one_hand ? dominant_hand : 1 - dominant_hand;
    const VrHand *support = &vr.hands[support_hand], *dominant = &vr.hands[dominant_hand];
    VrAction action = control_layout == VR_LAYOUT_ALT ? VR_SECONDARY : VR_PRIMARY;
    bool button = action == VR_SECONDARY ? support->secondary : support->primary;
    bool gripless = gripless_controller();
    bool face_ready = gripless ? support->aim_valid && vr_hand_button_ready(support, VR_MENU) :
        support->aim_valid && support->grip_valid && vr_hand_button_ready(support, action);
    float grip = gripless ? support->menu : support->squeeze;
    if (face_ready && !button) weapon_grid_button_consumed = false;
    int active_weapon = vr_avatar_active_weapon();
    /* A dead player has no weapon but can still call for a medic. */
    /* The gripless PICO G3 reports rotation only, and its grid needs no tracked position. */
    if (!available || !weapon_grid_enabled || !seen_stereo || (!vr.position_tracked && !gripless) ||
        !server_command || vr.max_layers < 2 || vr.weapon_grid_unavailable ||
        !face_ready || !dominant->aim_valid || active_weapon < 0) {
        cancel_weapon_grid();
        solo_grid.since = 0;
        return;
    }
    XrPosef mount;
    if (one_hand) {
        button = solo_grid_button(dominant);
        mount = weapon_grid.open ? weapon_grid_mount :
            vr_weapon_grid_mount_ahead(head_position(), pose_yaw(vr.views[0].pose.orientation));
    } else mount = vr_weapon_grid_mount(support, support_hand);
    VrPanelHit hit = vr_weapon_grid_ray(mount, dominant->aim);
    float page_axis = dominant->stick_active && fabsf(dominant->stick.x) < .5f ? dominant->stick.y : NAN;
    bool was_open = weapon_grid.open;
    VrGridChoice choice = vr_weapon_grid_step(&weapon_grid, weapon_slots, true,
        button, grip, page_axis, hit, (unsigned)active_weapon, vr_avatar_menu_slots());
    if (choice.weapon || choice.action) weapon_grid_choice = choice;
    if (one_hand && was_open && !weapon_grid.open) {
        trigger_consumed = true;
        reset_controller_gestures();
    }
    if (weapon_grid.open) {
        weapon_grid_mount = mount;
        weapon_grid_choice = (VrGridChoice){0};
        weapon_grid_button_consumed = !one_hand;
        if (!was_open) {
            armed_action = NULL;
            if (one_hand) {
                /* The same buttons swap jump and crouch when tapped. */
                solo_grid.used = true;
                one_hand_input.duck_first = solo_grid.duck_first;
            }
            reset_controller_gestures();
            aim_brace = (VrAimBrace){.grip_down = true};
        }
    }
}

static void update_tracked_gestures(bool gameplay)
{
    const VrHand *dominant = &vr.hands[dominant_hand];
    XrVector3f direction;
    if (!gameplay) aim_brace = (VrAimBrace){.grip_down = true};
    bool braced = gameplay && !one_hand && vr_controls_brace_aim(&aim_brace, dominant,
        &vr.hands[1-dominant_hand], &direction);
    /* An OpenXR sample can interrupt a gesture without a Sven movement command. */
    bool position_available = gameplay && vr.position_tracked && dominant->aim_valid;
    bool weapon_position = position_available && dominant->grip_valid;
    if (!weapon_position) melee_swing = crowbar_swing = (VrMeleeSwing){0};
    if (!weapon_position || !isfinite(dominant->trigger)) grenade_throw = (VrGrenadeThrow){0};
    if (!gesture_use) return;

    bool can_reach = position_available && !braced;
    for (unsigned hand = 0; hand < 2; ++hand)
        if (!can_reach || !vr.hands[hand].grip_valid) reach_use[hand] = (VrUseReach){0};
}

static void maintain_support_button(bool gameplay, uint32_t now)
{
    unsigned hand_index = one_hand ? dominant_hand : roles.light;
    if (!gameplay) {
        update_support_button(NULL, hand_index);
        return;
    }

    VrHand raw = vr.hands[hand_index];
    VrOneHandActions solo = {0};
    if (gripless_controller()) {
        bool available = raw.aim_valid && raw.stick_active && vr_hand_button_ready(&raw, VR_MENU);
        update_support_action(available, gripless_actions.voice, 1.f, hand_index);
        return;
    }
    if (one_hand) {
        /* Preview the stick chord without consuming movement or flashlight edges. */
        VrWeaponInput weapon = weapon_input;
        VrOneHandInput input = one_hand_input;
        VrHand grip = raw;
        if (raw.bumper || backpack.held) grip.grip_valid = false;
        bool shifted = vr_controls_weapon(&weapon, &grip, true, now, reload_window_ms).shifted;
        solo = vr_controls_one_hand(&input, &raw, shifted, now);
        if (!solo.voice_available) one_hand_input.extra_ready = one_hand_input.stick_voice = false;
    }
    VrHand sample = support_button_input(raw, solo);
    if (!sample.grip_valid || !vr_hand_button_ready(&sample, VR_SECONDARY) ||
        (client_command && !isfinite(sample.squeeze))) {
        update_support_button(NULL, hand_index);
    } else if (support_button == VR_SUPPORT_RECORDING) {
        /* Sven can skip CL_CreateMove, so stop a released voice chord at the sample. */
        update_support_button(&sample, hand_index);
    }
}

static bool jump_input_available(void)
{
    const VrHand *hand = &vr.hands[roles.jump];
    VrAction button = roles.jump_second ? VR_SECONDARY : VR_PRIMARY;
    return vr_hand_has_pose(hand) && vr_hand_button_ready(hand, button);
}

/* Teleports and spawns set the engine's yaw between two movement commands. Point the
   headset view that way, wherever the player has turned in their room. */
static void follow_server_yaw(void)
{
    if (!get_view_angles || !set_view_angles) return;
    const float forced_degrees = 10;
    float angles[3] = {0};
    get_view_angles(angles);
    if (!isfinite(angles[1]) || !isfinite(view_yaw) || !centered || !vr.render || vr.head_orientation_lost ||
        observer_mode || scripted_camera || fabsf(remainderf(angles[1] - view_yaw, 360)) <= forced_degrees)
        return;
    float heading = pose_yaw(vr.views[0].pose.orientation);
    if (!isfinite(heading)) return;
    XrVector3f head = head_position();
    if (position_centered && vr.position_tracked)
        vr_turn_pivot(head.x, head.z, center_yaw - heading, &center_position.x, &center_position.z);
    center_yaw = heading;
    network_yaw = angles[1];
    turn_yaw = 0;
    room_motion.valid = false;
}

static void remember_view_yaw(void)
{
    if (!get_view_angles) return;
    float angles[3] = {0};
    get_view_angles(angles);
    view_yaw = angles[1];
}

/* Store a stick turn in the engine's own yaw, which the server can then replace. */
static float turn_view(float turn)
{
    if (!get_view_angles || !set_view_angles) {
        turn_yaw = remainderf(turn_yaw + turn, 2*pi);
        return 0;
    }
    float angles[3] = {0};
    get_view_angles(angles);
    if (!isfinite(angles[1])) return 0;
    angles[1] = remainderf(angles[1] + turn * 180/pi, 360);
    set_view_angles(angles);
    view_yaw = angles[1];
    network_yaw = remainderf(network_yaw + turn * 180/pi, 360);
    return turn;
}

/* Aim the command with the headset while the weapon hand points at the panel. */
static void look_with_head(UserCmd *cmd)
{
    float angles[3];
    if (!centered || vr.head_orientation_lost ||
        !vr_controls_aim_angles(vr.views[0].pose.orientation, NULL, body_yaw(), angles)) return;
    VrMoveAxes desktop = vr_move_to_command((VrMoveAxes){cmd->forward, cmd->side},
        cmd->angles[1] * pi/180, angles[1] * pi/180);
    cmd->forward = desktop.forward;
    cmd->side = desktop.side;
    cmd->angles[0] = fminf(89, fmaxf(-89, angles[0]));
    cmd->angles[1] = angles[1];
}

static void choose_action(const VrSvenAction *action, uint32_t now)
{
    if (!client_command) return;
    if (action->kind != VrActionNow) {
        armed_action = action;
        armed_at = now;
    } else {
        client_command(action->command);
        if (!strncmp(action->command, "slot", 4)) vr_avatar_menu_answered();
    }
    vr_controls_pulse(&vr.controls, vr.session, dominant_hand, now);
}

static void move(float frametime, UserCmd *cmd, int active)
{
    comfort_moving = false;
    const VrHand *input_hand = &vr.hands[dominant_hand];
    bool wand_panel = one_hand && input_hand->pad_right && input_hand->pad_gripped;
    /* Sven can open a VGUI modal after the last refdef and before building this command. */
    bool cursor_menu = enable_stereo && vr.running &&
        stock_cursor_menu(SDL_GetRelativeMouseMode() == SDL_TRUE);
    bool ui = cursor_menu || menu_screen || menu_down || pending_menu_window || controller_menu_pressed() ||
        scoreboard.visible || vr.keyboard.visible || keyboard_cancel_window || keyboard_pressed() || wand_panel;
    if (enable_stereo && vr.running) update_trigger_ownership(ui || menu_click.window_id);
    bool gameplay = active && vr.focused && world_input && vr.running && vr.render && !vr.local_origin_changed &&
        !ui && !(one_hand && scoreboard_pressed());
    uint32_t now = SDL_GetTicks();
    update_weapon_confirm(now, gameplay);
    follow_server_yaw();
    real_move(frametime, cmd, active);
    remember_view_yaw();
    if (weapon_confirm != ConfirmIdle || menu_click.window_id) cmd->buttons &= ~1u;
    int weapon_id = vr_avatar_active_weapon();
    int backpack_weapon = backpack_owned_weapon();
    const char *owned_weapon = backpack_weapon ? backpack_weapon_name : NULL;
    bool backpack_selected = backpack_weapon && weapon_id == backpack_weapon;
    if (!gameplay) {
        cancel_weapon_grid();
        if (!active) vr_pose_net_suspend(now);
        if (scope_proximity.stage == VrProximityApproach) scope_proximity.stage = VrProximityIdle;
        vr_scope_stick(&scope_stick, weapon_id, scope_zoomed(), false, (VrMoveAxes){NAN, NAN});
        vr_controls_backpack(&backpack, NULL, false, owned_weapon, backpack_selected, weapon_id > 0, now);
        head_crouched = false;
        crouch_view = (VrCrouchView){0};
        aim_brace = (VrAimBrace){.grip_down = true};
        reset_controller_gestures();
        return;
    }
    if (centered) calibrate_tracking_position();
    if (!seen_stereo) {
        transmit_pose();
        return;
    }
    if (weapon_grid.open || weapon_grid_choice.weapon || weapon_grid_choice.action) {
        const VrWeaponEntry *choice = weapon_grid_choice.weapon;
        const VrSvenAction *action = weapon_grid_choice.action;
        weapon_grid_choice = (VrGridChoice){0};
        look_with_head(cmd);
        if (action) choose_action(action, now);
        if (choice && !cmd->weapon && (unsigned)weapon_id != choice->id &&
            (unsigned)vr_weapon_inventory_find(weapon_slots, choice->name) == choice->id &&
            server_command && server_command(choice->name))
            cmd->weapon = (uint8_t)choice->id;
        cmd->buttons &= ~(1u | (1u << 11) | (1u << 13));
        transmit_pose();
        return;
    }
    const VrHand *support = &vr.hands[1-dominant_hand];
    const VrHand *dominant = &vr.hands[dominant_hand];
    const VrHand *turn_hand = &vr.hands[roles.turn];
    const VrHand *walk_hand = &vr.hands[roles.walk];
    VrHand button_hands[2] = {vr.hands[0], vr.hands[1]};
    if (weapon_grid_button_consumed) {
        if (control_layout == VR_LAYOUT_ALT) button_hands[1-dominant_hand].secondary = false;
        else button_hands[1-dominant_hand].primary = false;
    }
    VrMovementButtons movement_buttons = vr_controls_movement_buttons(roles, button_hands);
    bool quick_jump_enabled = !one_hand && quick_crouch_jump && base.water_level < 2;
    VrJumpAction jump_action = vr_quick_jump(&jump, quick_jump_enabled && jump_input_available(),
                                           movement_buttons.jump, now);
    XrVector3f head = head_position();
    float tracking_yaw = body_yaw();
    VrMoveAxes room_metres = {0};
    if (room_scale && position_centered && vr.position_tracked && base.water_level < 2) {
        room_metres = vr_room_scale_step(&room_motion, head.x, head.z, vr.time,
            &center_position.x, &center_position.z);
    } else {
        room_motion.valid = false;
    }
    XrVector3f forward = vr_tracking_rotate(vr.views[0].pose.orientation, (XrVector3f){0, 0, -1});
    bool over_shoulder = backpack_weapon_name && vr.position_tracked && dominant->grip_valid &&
        vr_controls_backpack_zone(head, forward, dominant->grip.position, control_layout != VR_LAYOUT_ALT2);
    VrBackpackAction grab = vr_controls_backpack(&backpack, client_command ? dominant : NULL,
        over_shoulder, owned_weapon, backpack_selected, weapon_id > 0, now);
    if (grab.command) {
        if (grab.command == owned_weapon && weapon_slots && server_command) {
            /* Sven's HUD uses the stock classname command and prediction's weapon byte. */
            if (server_command(grab.command) && !cmd->weapon) cmd->weapon = (uint8_t)backpack_weapon;
        } else client_command(grab.command);
    }
    if (grab.pulse) vr_controls_pulse(&vr.controls, vr.session, dominant_hand, SDL_GetTicks());
    VrHand weapon_hand = *dominant;
    if (grab.consume_grip || (one_hand && dominant->bumper)) weapon_hand.grip_valid = false;
    VrChooserActions select = {0};
    bool manual_switch = client_command && get_cvar_float && get_cvar_float("hud_fastswitch") == 0;
    if (control_layout == VR_LAYOUT_ALT) {
        select = vr_controls_chooser(&chooser,
            support->grip_valid && dominant->aim_valid && client_command && vr_hand_button_ready(support, VR_SECONDARY),
            button_hands[1-dominant_hand].secondary, dominant->stick_active ? dominant->stick.x : NAN);
        if (select.confirm && manual_switch && weapon_confirm == ConfirmIdle) confirm_weapon(now);
    }
    if (cmd->buttons & 1u) inventory_selection.pending = false;
    float inventory_trigger = manual_switch && centered && dominant->aim_valid && !trigger_consumed &&
        !armed_action && !grab.command && weapon_confirm == ConfirmIdle ? dominant->trigger : NAN;
    if (vr_controls_inventory_confirm(&inventory_selection, inventory_trigger, now))
        confirm_weapon(now);
    bool selection_active = chooser.choosing || select.confirm || weapon_confirm != ConfirmIdle;
    if (selection_active) cmd->buttons &= ~1u;
    if (armed_action && now - armed_at >= 10000) armed_action = NULL;
    bool send_armed = armed_action && !trigger_consumed && !selection_active && dominant->trigger > .55f;
    VrWeaponActions weapon = vr_controls_weapon(&weapon_input, &weapon_hand,
        trigger_consumed || armed_action || selection_active || inventory_selection.pending, now, reload_window_ms);
    bool gripless_shift = gripless_controller() && gripless_actions.shifted;
    bool shifted = weapon.shifted || gripless_shift;
    VrOneHandActions solo = {0};
    if (one_hand) {
        VrHand solo_hand = *dominant;
        if (gripless_shift && gripless_actions.stick_consumed) solo_hand.stick_active = false;
        solo = vr_controls_one_hand(&one_hand_input, &solo_hand, shifted, now);
    }
    bool can_cycle = client_command && weapon_confirm == ConfirmIdle && !grab.consume_grip && !grab.command;
    const char *inventory = one_hand ? solo.inventory : control_layout == VR_LAYOUT_ALT ?
        select.inventory : vr_controls_inventory_step(&inventory_stick, can_cycle ? turn_hand : NULL,
                                                      now, inventory_hold_ms, inventory_up_next);
    if (inventory && can_cycle) {
        client_command(inventory);
        if (manual_switch && control_layout != VR_LAYOUT_ALT) {
            inventory_selection = (VrInventorySelection){.last_step = now,
                .pending = true, .trigger_ready = inventory_trigger <= .45f};
            weapon.fire = weapon_input.fire = VR_FIRE_NONE;
            weapon_input.trigger_blocked = true;
        }
    }
    bool vr_jump = one_hand ? solo.jump : jump_action == VR_JUMP_NORMAL ||
        (!quick_jump_enabled && movement_buttons.jump);
    bool vr_duck = solo.duck || jump_action == VR_JUMP_DUCK || (!one_hand && movement_buttons.duck);
    if (vr_jump) cmd->buttons |= SVENVR_IN_JUMP;
    if (vr_duck) cmd->buttons |= SVENVR_IN_DUCK;
    float stock_up = cmd->up;
    cmd->up = vr_swim_upmove(stock_up, base.water_level, vr_duck, cmd->buttons);
    bool vr_motion = cmd->up != stock_up;
    XrVector3f braced_aim;
    bool braced = !one_hand && vr_controls_brace_aim(&aim_brace, dominant, support, &braced_aim);
    bool turn_available = centered && !one_hand && !select.blocks_turn && turn_hand->stick_active;
    float turn = vr_turn_delta(turn_available ? turn_hand->stick.x : NAN,
        frametime, turn_degrees, smooth_turn, &snap_held);
    float engine_turn = 0;
    if (turn) {
        if (position_centered && vr.position_tracked)
            vr_turn_pivot(head.x, head.z, turn, &center_position.x, &center_position.z);
        engine_turn = turn_view(turn);
    }
    transmit_pose();
    const float stock_angles[3] = {cmd->angles[0], cmd->angles[1], cmd->angles[2]};
    float stock_yaw = stock_angles[1] * pi/180;
    float command_yaw = stock_yaw;
    bool aim_valid = false, primary = false;
    bool desktop_attack = (cmd->buttons & 1u) != 0;
    if (dominant->aim_valid) {
        if (centered) {
            float body = body_yaw();
            float angles[3];
            aim_valid = weapon_aim_angles(dominant->aim.orientation,
                braced ? &braced_aim : NULL, body, angles);
            if (observer_mode && vr_controls_aim_angles(vr.views[0].pose.orientation, NULL, body, angles)) {
                /* Fly where the headset looks. Hold a chase camera level behind its target. */
                aim_valid = true;
                if (observer_mode < 3) {
                    angles[0] = 0;
                    angles[1] = network_yaw + turn_yaw * 180/pi;
                }
            }
            if (aim_valid) {
                cmd->angles[0] = angles[0];
                cmd->angles[1] = angles[1];
                command_yaw = angles[1] * pi/180;
            }
        }
        primary = !gripless_shift && (weapon.fire == VR_FIRE_PRIMARY || (one_hand && weapon.fire != VR_FIRE_NONE));
        bool secondary = one_hand ? solo.secondary || (gripless_shift && weapon.fire != VR_FIRE_NONE) :
            weapon.fire == VR_FIRE_SECONDARY ||
            (control_layout == VR_LAYOUT_DEFAULT && dominant->secondary && !weapon.shifted);
        bool tertiary = control_layout == VR_LAYOUT_DEFAULT && dominant->secondary && weapon.shifted;
        if (aim_valid && send_armed) {
            if (armed_action->kind == VrActionTertiary) {
                tertiary_held = true;
                tertiary_from = now;
            } else client_command(armed_action->command);
            vr_controls_pulse(&vr.controls, vr.session, dominant_hand, now);
            armed_action = NULL;
            trigger_consumed = true;
        }
        if (tertiary_held && now - tertiary_from >= 100) tertiary_held = false;
        if (aim_valid && (tertiary || tertiary_held)) cmd->buttons |= SVEN_TERTIARY_BUTTON;
        if (aim_valid && primary) cmd->buttons |= 1u; /* attack */
        if (aim_valid && secondary && !inventory_selection.pending && !selection_active)
            cmd->buttons |= 1u << 11; /* attack2 */
        if (weapon.reload || (gripless_shift && solo.voice) || (!one_hand && dominant->bumper))
            cmd->buttons |= 1u << 13; /* reload */
        if (one_hand ? solo.use : dominant->stick_click) cmd->buttons |= SVEN_USE_BUTTON;
    } else {
        scope_aim.valid = false;
    }
    bool can_throw = physical_grenade && weapon_id == SVEN_GRENADE_WEAPON && aim_valid &&
        vr.position_tracked && dominant->grip_valid && isfinite(dominant->trigger) &&
        !selection_active && !inventory_selection.pending && !inventory && !grab.command &&
        !grab.consume_grip && !trigger_consumed && !shifted && !desktop_attack &&
        !(cmd->buttons & (1u << 11)) && (primary || dominant->trigger <= .45f);
    XrVector3f throw_velocity;
    const XrVector3f *tracked_velocity = dominant->grip_velocity_valid ? &dominant->grip_velocity : NULL;
    float throw_angles[3];
    if (vr_controls_grenade_throw(&grenade_throw, can_throw, primary, head, dominant->grip.position,
            tracked_velocity, vr.time, &throw_velocity) &&
        vr_controls_aim_angles(dominant->aim.orientation, &throw_velocity, body_yaw(), throw_angles)) {
        /* Undo the built-in launch pitch offset and scaling. Sven still launches the grenade. */
        float pitch = (throw_angles[0] + 10.f) * (throw_angles[0] < -10.f ? 90.f / 80.f : 90.f / 100.f);
        cmd->angles[0] = fminf(89.f, fmaxf(-89.f, pitch));
        cmd->angles[1] = throw_angles[1];
        command_yaw = throw_angles[1] * pi / 180.f;
        if (vr_pose_net_throw_ready(now) && !cmd->impact_index &&
            !cmd->impact_position[0] && !cmd->impact_position[1] && !cmd->impact_position[2]) {
            float offset[3], speed[3], packed[3];
            XrVector3f grip = dominant->grip.position;
            float body = body_yaw();
            vr_tracking_offset(offset, grip.x - head.x, grip.y - head.y, grip.z - head.z, body);
            /* Lambda1VR uses two-thirds of the controller velocity plus server player velocity. */
            vr_tracking_offset(speed, throw_velocity.x * (2.f/3.f), throw_velocity.y * (2.f/3.f),
                throw_velocity.z * (2.f/3.f), body);
            if (vr_grenade_pack(offset, speed, packed)) {
                cmd->impact_index = SVENVR_GRENADE_MARKER;
                memcpy(cmd->impact_position, packed, sizeof(packed));
            }
        }
    }
    bool backpack_melee = backpack.held && backpack.equipped && backpack_selected;
    bool swing_ready = physical_melee && aim_valid && vr.position_tracked && dominant->grip_valid &&
        !selection_active && !inventory_selection.pending && !inventory &&
        !grab.command && (!grab.consume_grip || backpack_melee) && !over_shoulder &&
        !trigger_consumed && !shifted && !(cmd->buttons & (1u | (1u << 11)));
    if (vr_controls_melee(&melee_swing, swing_ready ? weapon_id : 0, head, dominant->grip.position, vr.time))
        cmd->buttons |= 1u;
    /* Swing with the grip held to throw the crowbar along the swing. */
    bool throw_ready = physical_melee && crowbar_throw && aim_valid && vr.position_tracked && dominant->grip_valid &&
        shifted && weapon_id == SVENVR_WEAPON_CROWBAR && !backpack.held && !over_shoulder && !selection_active &&
        !inventory && !trigger_consumed && !(cmd->buttons & (1u | (1u << 11)));
    XrVector3f swing_from = crowbar_swing.position;
    if (vr_controls_melee(&crowbar_swing, throw_ready ? weapon_id : 0, head, dominant->grip.position, vr.time)) {
        XrVector3f at = crowbar_swing.position;
        XrVector3f swing = {at.x - swing_from.x, at.y - swing_from.y, at.z - swing_from.z};
        float along = swing.x*forward.x + swing.y*forward.y + swing.z*forward.z;
        float angles[3];
        /* Ignore the backswing. */
        if (along >= .5f * hypotf(hypotf(swing.x, swing.y), swing.z) &&
            vr_controls_aim_angles(dominant->aim.orientation, &swing, body_yaw(), angles)) {
            cmd->angles[0] = fminf(89, fmaxf(-89, angles[0]));
            cmd->angles[1] = angles[1];
            command_yaw = angles[1] * pi/180;
            cmd->buttons |= SVEN_TERTIARY_BUTTON;
        }
    }
    if (scope_proximity_enabled && !one_hand && vr_session_has_scope(&vr)) {
        float distance = NAN;
        /* Distance comes from the head and dominant grip. Only entry needs the brace. */
        if (vr.position_tracked && dominant->grip_valid) {
            XrVector3f grip = dominant->grip.position;
            distance = hypotf(hypotf(grip.x-head.x, grip.y-head.y), grip.z-head.z);
        }
        const uint16_t attack2 = 1u << 11;
        VrScopeProximityInput proximity = {
            .weapon = weapon_id, .distance = distance,
            .fov = scope_zoom.weapon == weapon_id ? scope_zoom.fov : 0, .default_fov = nominal_fov,
            .braced = braced, .released = support->squeeze <= .55f,
            .can_toggle = !selection_active && !inventory && !grab.command && !grab.consume_grip &&
                !(cmd->buttons & (1u | (1u << 13))),
            .manual = (cmd->buttons & attack2) != 0,
        };
        if (vr_scope_proximity(&scope_proximity, proximity, now)) cmd->buttons |= attack2;
    }
    bool swimming = base.water_level >= 2;
    VrMoveAxes desktop = {cmd->forward, cmd->side};
    if (!swimming || !swim_look) {
        desktop = vr_move_to_command(desktop, stock_yaw, command_yaw);
    } else if ((desktop.forward || desktop.side) &&
        (stock_angles[0] != cmd->angles[0] || stock_angles[1] != cmd->angles[1])) {
        desktop = vr_reorient_move(desktop, stock_angles, cmd->angles, &cmd->up);
    }
    cmd->forward = desktop.forward;
    cmd->side = desktop.side;
    unsigned voice_hand = one_hand ? dominant_hand : roles.light;
    if (solo.flashlight) request_flashlight(dominant_hand);
    if (!gripless_controller()) {
        VrHand extra_button = support_button_input(button_hands[voice_hand], solo);
        update_support_button(&extra_button, voice_hand);
    }
    if (flashlight_pending && cmd->impulse == 0) {
        cmd->impulse = SVEN_FLASHLIGHT_IMPULSE;
        flashlight_pending = false;
    }
    bool walk_tracked = walk_hand->stick_active && vr_hand_has_pose(walk_hand);
    VrMoveAxes walk_axes = walk_tracked ? (VrMoveAxes){walk_hand->stick.y, walk_hand->stick.x} :
        (VrMoveAxes){NAN, NAN};
    bool walk_allowed = vr_scope_stick(&scope_stick, weapon_id, scope_zoomed(),
        aim_valid && !selection_active && !inventory && !(one_hand && shifted), walk_axes);
    VrMoveAxes solo_walk = {0};
    if (one_hand)
        solo_walk = vr_move_one_hand(&one_hand_stick, walk_allowed ? walk_axes : (VrMoveAxes){NAN, NAN});
    if (walk_allowed && walk_tracked) {
        uint16_t desktop_buttons = cmd->buttons;
        float reference_yaw = stock_yaw;
        if (centered) {
            float body = body_yaw();
            reference_yaw = stock_yaw + engine_turn + turn_yaw;
            if (move_direction != VR_MOVE_BODY) {
                /* Lambda1VR uses the headset heading if the movement hand loses aim. */
                XrQuaternionf heading = move_direction == VR_MOVE_HAND && walk_hand->aim_valid ?
                    walk_hand->aim.orientation : vr.views[0].pose.orientation;
                reference_yaw = body + pose_yaw(heading);
            }
        }
        VrMoveAxes stick = vr_move_stick(walk_axes.forward, walk_axes.side);
        VrMoveAxes analog = one_hand ? solo_walk : vr_move_fine_control(stick);
        VrMoveAxes walk;
        float swim_up = 0;
        if (swim_look && swimming) {
            /* The stock movement reorientation can also write upmove, without a depth input. */
            bool manual_depth = stock_up != 0 || (cmd->buttons & (SVENVR_IN_JUMP | SVENVR_IN_DUCK));
            walk = vr_swim_move(analog, reference_yaw, command_yaw, manual_depth ? 0 : forward.y,
                cmd->angles[0], cmd->angles[2], &swim_up);
        } else {
            walk = vr_move_to_command(analog, reference_yaw, command_yaw);
        }
        float speed = one_hand ? solo.speed : 240;
        if ((control_layout == VR_LAYOUT_ALT || control_layout == VR_LAYOUT_ALT2) && support->trigger > .55f) {
            float scale = get_cvar_float ? get_cvar_float("cl_movespeedkey") : 0;
            speed *= scale > 0 && scale <= 1 ? scale : .3f;
        }
        if (speed > 0) cmd->buttons = vr_move_buttons(cmd->buttons, stick);
        bool climb_with_hand = ladder_hand_aim && !one_hand;
        bool climb_tracked = climb_with_hand ? support->aim_valid : !vr.head_orientation_lost;
        if (sizeof(void *) == 4 && real_player_move && centered && climb_tracked &&
            !(desktop_buttons & SVENVR_LADDER_DIRECTION_BUTTONS) &&
            (cmd->buttons & SVENVR_LADDER_DIRECTION_BUTTONS) && !(cmd->buttons & SVENVR_IN_JUMP) &&
            !cmd->impact_index && !cmd->impact_position[0] && !cmd->impact_position[1] &&
            !cmd->impact_position[2] && vr_pose_net_ladder_ready(now)) {
            XrVector3f climb = climb_with_hand ?
                vr_tracking_rotate(support->aim.orientation, (XrVector3f){0, 0, -1}) : forward;
            if (isfinite(climb.y) && isfinite(climb.x) && isfinite(climb.z)) {
                float pitch = atan2f(-climb.y, hypotf(climb.x, climb.z)) * 180.f/pi;
                if (vr_ladder_pack(fminf(89.f, fmaxf(-89.f, pitch)),
                        reference_yaw * 180.f/pi, cmd->impact_position))
                    cmd->impact_index = SVENVR_LADDER_MARKER;
            }
        }
        vr_motion |= speed > 0 && (analog.forward != 0 || analog.side != 0);
        cmd->forward += walk.forward * speed;
        cmd->side += walk.side * speed;
        cmd->up += swim_up * speed;
    }
    if (!one_hand && vr_hand_has_pose(support) &&
        (support->bumper || (control_layout == VR_LAYOUT_DEFAULT && support->trigger > .55f)))
        cmd->buttons |= SVEN_USE_BUTTON;
    if (gesture_use) {
        bool available = vr.position_tracked && dominant->aim_valid && !braced;
        bool reach_with_weapon = vr_controls_reach_use(&reach_use[dominant_hand],
            available && dominant->grip_valid && !grab.consume_grip && !over_shoulder,
            head, dominant->grip.position, gesture_boundary);
        bool reach_with_support = vr_controls_reach_use(&reach_use[1-dominant_hand],
            available && !one_hand && support->grip_valid, head, support->grip.position, gesture_boundary);
        if (reach_with_weapon || reach_with_support) cmd->buttons |= SVEN_USE_BUTTON;
    }
    if (aim_valid && !scope_zoomed()) vr_pose_net_request_use_cue(now);
    if (physical_crouch) {
        bool before = head_crouched;
        bool tracked = vr.position_tracked && position_centered;
        float height_delta = head.y - center_position.y;
        head_crouched = physical_crouch_ratio > 0 ?
            vr_head_crouch_ratio(before, tracked, height_delta, physical_crouch_ratio) :
            vr_head_crouch(before, tracked, height_delta, physical_crouch_drop);
        if (head_crouched && !before && !(cmd->buttons & SVENVR_IN_DUCK) && isfinite(standing_view_height))
            crouch_view = (VrCrouchView){.active = true};
        if (head_crouched) cmd->buttons |= SVENVR_IN_DUCK;
        if (enable_trace && before != head_crouched)
            vr_log("SvenVR: physical crouch %s, head offset %.2f m\n",
                head_crouched ? "pressed" : "released", height_delta);
    }
    comfort_moving = fabsf(cmd->forward) + fabsf(cmd->side) > 2.4f ||
        (smooth_turn && turn != 0);
    /* Physical walking uses the analog axes without contributing to artificial movement masking. */
    VrMoveAxes room = vr_room_scale_velocity(room_metres, frametime, positional_factor,
        tracking_yaw, command_yaw);
    cmd->forward += room.forward;
    cmd->side += room.side;
    if (get_client_maxspeed && (vr_motion || room.forward != 0 || room.side != 0))
        vr_move_limit(&cmd->forward, &cmd->side, &cmd->up, get_client_maxspeed());
}

static void transfer_prediction(void *state, const void *server_state, void *client,
    const void *server_client, void *weapons, const void *server_weapons)
{
    /* clientdata_t.iuser1 in Sven 5.26: 0 playing, 1-2 chasing, 3 roaming, 4 looking through a player. */
    if (server_client) memcpy(&observer_mode, (const unsigned char *)server_client + 0x18c, sizeof(observer_mode));
    real_transfer_prediction(state, server_state, client, server_client, weapons, server_weapons);
}

static void player_move(void *movement, int server)
{
    VrLadderMove ladder;
    bool apply = sizeof(void *) == 4 && ladder_enabled && !server && vr_ladder_begin(&ladder, movement);
    real_player_move(movement, server);
    if (apply) vr_ladder_end(&ladder);
}

void vr_desktop_projection(double *left, double *right, double *bottom, double *top, double near)
{
    if (!projection_pending || eye < 0) return;
    static bool traced;
    if (enable_trace && !traced) {
        vr_log("SvenVR: world glFrustum observed after refdef\n");
        traced = true;
    }
    projection_pending = false;
    if (eye == ScopePass) {
        *right = *top = near * scope_tangent;
        *left = *bottom = -*right;
        return;
    }
    XrFovf fov = vr.views[eye].fov;
    *left = near * tan(fov.angleLeft);
    *right = near * tan(fov.angleRight);
    *bottom = near * tan(fov.angleDown);
    *top = near * tan(fov.angleUp);
}

#ifdef SVENVR_HAVE_WORLD
static int add_entity(int type, void *entity, const char *name)
{
    int accepted = real_add_entity(type, entity, name);
    if (accepted && enable_native_world && vr.vulkan.binding.device && vr.render && eye != ScopePass) {
        if (!vr_brush_capture(&brushes, type, entity, name))
            vr_sprite_capture(&sprites, type, entity, name);
    }
    return accepted;
}

static void capture_scope_for_native_eyes(int width, int height)
{
    if (eye != ScopePass || projection_pending || scope_capture_attempted) return;
    scope_capture_attempted = true;
    vr.scope_ready = vr_capture(&vr, &vr.scope, 0, width, height);
}
#endif

static int hud_redraw(float time, int intermission)
{
    if (!vr.hud.swapchain) return real_hud_redraw(time, intermission);
    int width, height;
    drawable(&width, &height);
#ifdef SVENVR_HAVE_WORLD
    if (native_frame) {
        capture_scope_for_native_eyes(width, height);
        if ((native_scope || vr.scope_ready) && (vr.max_layers < 3 || vr.scope_layer_exclusive))
            return real_hud_redraw(time, intermission);
    } else
#endif
    {
        unsigned overlays = (scope_tangent > 0) + weapon_grid.open;
        if (!vr.captured_hud || eye < 0 || projection_pending || !world_input ||
            vr.max_layers < 2u + overlays || (scope_tangent > 0 && vr.scope_layer_exclusive))
            return real_hud_redraw(time, intermission);
    }
    vr.hud_weapon_hand = dominant_hand;
    vr.hud_docked = one_hand || aim_brace.engaged;
    return vr_capture_hud(&vr, width, height, real_hud_redraw, time, intermission);
}

static int update_client_data(void *data, float time)
{
    int updated = real_update_client_data(data, time);
    /* Sven's GoldSrc client_data_t stores its weapon flags immediately before the FOV. */
    if (updated && data) {
        const unsigned char *bytes = data;
        memcpy(&weapon_bits, bytes + 0x18, sizeof(weapon_bits));
        unsigned char *fov = (unsigned char *)data + 0x1c;
        float stock_fov;
        memcpy(&stock_fov, fov, sizeof(stock_fov));
        nominal_fov = vr_scope_default_fov(get_cvar_float ? get_cvar_float("default_fov") : 90);
        int weapon = vr_avatar_active_weapon();
        int prior_scope_weapon = scope_zoom.weapon;
        vr_scope_observe_zoom(&scope_zoom, weapon, stock_fov, nominal_fov);
        bool zoomed = scope_zoomed();
        if (!zoomed || prior_scope_weapon != scope_zoom.weapon)
            scope_aim = (VrScopeAim){.stable = scope_default_stable, .switch_armed = scope_aim.switch_armed};
        if (enable_stereo && vr.focused && world_input && !scoreboard.visible &&
            !vr.keyboard.visible && vr_session_has_scope(&vr) && (zoomed || scope_zoom.stale)) {
            /* Keep the engine culling frustum wide, including the peripheral passes. */
            memcpy(fov, &nominal_fov, sizeof(nominal_fov));
        }
        if (!zoomed)
            vr_scope_stick(&scope_stick, weapon, false, false, (VrMoveAxes){NAN, NAN});
    }
    return updated;
}

void vr_desktop_set_event_punch(const void *angles)
{
    event_punch_angles = angles;
}

void vr_desktop_set_weapon_slots(const void *slots)
{
    weapon_slots = slots;
}

void *vr_desktop_client_export(const char *name, void *address)
{
    if (!address) return NULL;
    if (!strcmp(name, "HUD_Redraw")) {
        real_hud_redraw = (int (*)(float, int))address;
        return (void *)hud_redraw;
    }
#ifdef SVENVR_HAVE_WORLD
    if (!strcmp(name, "HUD_AddEntity")) {
        real_add_entity = (int (*)(int, void *, const char *))address;
        return (void *)add_entity;
    }
#endif
    if (!strcmp(name, "HUD_DrawTransparentTriangles")) {
        real_transparent_triangles = (void (*)(void))address;
        return (void *)draw_transparent_triangles;
    }
    if (!strcmp(name, "HUD_GetStudioModelInterface")) {
        real_studio_init = (VrStudioInit)address;
        return (void *)studio_init;
    }
    if (!strcmp(name, "HUD_UpdateClientData")) {
        real_update_client_data = (int (*)(void *, float))address;
        return (void *)update_client_data;
    }
    if (!strcmp(name, "HUD_Reset")) {
        real_hud_reset = (void (*)(void))address;
        return (void *)reset_hud;
    }
    if (!strcmp(name, "HUD_OnClientDisconnect")) {
        real_client_disconnect = (void (*)(void))address;
        return (void *)client_disconnect;
    }
    if (!strcmp(name, "Initialize")) {
        real_initialize = (Initialize)address;
        return (void *)initialize;
    }
    if (sizeof(void *) == 4 && !strcmp(name, "HUD_TxferPredictionData")) {
        real_transfer_prediction = (void (*)(void *, const void *, void *, const void *, void *, const void *))address;
        return (void *)transfer_prediction;
    }
    if (!strcmp(name, "V_CalcRefdef")) {
        real_refdef = (CalcRefdef)address;
        return (void *)refdef;
    }
    if (!strcmp(name, "CL_CreateMove")) {
        real_move = (CreateMove)address;
        return (void *)move;
    }
    if (sizeof(void *) == 4 && !strcmp(name, "HUD_PlayerMove")) {
        real_player_move = (void (*)(void *, int))address;
        return (void *)player_move;
    }
    return address;
}

static VrPanelHit menu_hit(VrPanelLayout layout, unsigned hand_index)
{
    const VrHand *hand = &vr.hands[hand_index];
    if (!vr.focused || !hand->aim_valid || !(layout.height > 0))
        return (VrPanelHit){0};
    XrPosef aim = hand->aim;
    if (!vr.panel_anchor.active &&
        !vr_controls_locate_aim(vr.controls.aim[hand_index], vr.head, vr.time, &aim))
        return (VrPanelHit){0};
    XrVector3f ray = vr_tracking_rotate(aim.orientation, (XrVector3f){0, 0, -1});
    XrVector3f from = aim.position;
    const float origin[3] = {from.x, from.y, from.z};
    const float direction[3] = {ray.x, ray.y, ray.z};
    if (vr.panel_anchor.active)
        return vr_panel_anchor_hit(layout, &vr.panel_anchor, origin, direction);
    return vr_panel_hit(layout, origin, direction);
}

static VrPanelHit update_panel_pointer(bool available)
{
    VrPanelHit hits[2] = {0};
    if (available) {
        hits[dominant_hand] = menu_hit(vr.panel_layout, dominant_hand);
        if (!one_hand) hits[1-dominant_hand] = menu_hit(vr.panel_layout, 1-dominant_hand);
    }
    float triggers[2] = {vr.hands[0].trigger, vr.hands[1].trigger};
    int hand = panel_hand;
    /* Use the drag owner's final coordinates before allowing another pointer to take over. */
    if (!menu_input.pressed || hand < 0 || !hits[hand].valid || !isfinite(triggers[hand]))
        hand = vr_panel_pointer_hand(panel_hand, dominant_hand, hits, triggers);
    if (hand != panel_hand) {
        /* Finish the old SDL drag and require a release before clicking with the new pointer. */
        reset_panel_pointer_input();
        panel_hand = hand;
    }
    return hand < 0 ? (VrPanelHit){0} : hits[hand];
}

static void update_panel_anchor(bool stereo, bool watch_only)
{
    static bool previous_watch_only;
    bool anchored = vr.panel_anchor.active;
    bool context_changed = watch_only != previous_watch_only;
    if (context_changed) vr.panel_anchor.active = false;
    previous_watch_only = watch_only;
    bool place = !stereo && !scoreboard.visible && !panel_follow_head;
    XrVector3f head = head_position();
    float yaw = pose_yaw(vr.views[0].pose.orientation);
    vr_panel_anchor_update(&vr.panel_anchor, place,
        vr.position_tracked ? (float[3]){head.x, head.y, head.z} : NULL,
        yaw, centered ? center_yaw : NAN);
    if (context_changed || anchored != vr.panel_anchor.active) reset_panel_pointer_input();
}

static InputQueueResult queue_text(SDL_Window *win, const char *text, size_t *sent)
{
    if (!win) return InputRejected;
    text += *sent;
    if (!*text) return InputQueued;
    SDL_version version;
    SDL_GetVersion(&version);
    /* sdl2-compat uses patch numbers from 50, or reports 2.0.<minor> in legacy mode.
       Its SDL_PushEvent path cannot convert an injected SDL_TEXTINPUT event. */
    if (version.major == 2 && (version.patch >= 50 || (version.minor == 0 && version.patch >= 28))) {
        static bool warned;
        if (!warned)
            vr_log("SvenVR: synthetic text input requires the game's bundled SDL2\n");
        warned = true;
        return InputRejected;
    }
    while (*text) {
        SDL_Event event = {.type = SDL_TEXTINPUT};
        event.text.windowID = SDL_GetWindowID(win);
        size_t bytes = strlen(text);
        if (bytes >= sizeof(event.text.text)) {
            bytes = sizeof(event.text.text)-1;
            while (bytes && ((unsigned char)text[bytes] & 0xc0) == 0x80) --bytes;
        }
        if (!bytes) return InputRejected;
        memcpy(event.text.text, text, bytes);
        event.text.text[bytes] = '\0';
        int result = SDL_PushEvent(&event);
        if (result != 1) return result < 0 ? InputRetry : InputRejected;
        *sent += bytes;
        text += bytes;
    }
    return InputQueued;
}

static void poll_keyboard(SDL_Window *win, bool focused)
{
    if (keyboard_cancel_window) {
        if (!win || SDL_GetWindowID(win) != keyboard_cancel_window)
            keyboard_cancel_window = 0;
        else if ((focused || (!vr.session && SDL_GetKeyboardFocus() == win)) &&
                 queue_key(win, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE) != InputRetry)
            keyboard_cancel_window = 0;
    }
    /* Provider events and helper cleanup continue while an overlay owns focus. */
    if (!vr.keyboard.external) {
        vr_external_keyboard_poll(NULL, 0);
        return;
    }
    if (keyboard_reply.result == VR_EXTERNAL_PENDING)
        keyboard_reply.result = vr_external_keyboard_poll(keyboard_reply.text, sizeof(keyboard_reply.text));
    VrExternalKeyboardResult result = keyboard_reply.result;
    if (result == VR_EXTERNAL_FAILED) {
        memset(&keyboard_reply, 0, sizeof(keyboard_reply));
        vr.keyboard.external = false;
        vr.keyboard.ready = false;
    } else if (result == VR_EXTERNAL_DISMISSED) {
        close_keyboard(win, false);
    } else if (focused && result == VR_EXTERNAL_CANCELED) {
        close_keyboard(win, true);
    } else if (focused && result == VR_EXTERNAL_ACCEPTED) {
        InputQueueResult queued = queue_text(win, keyboard_reply.text, &keyboard_reply.sent);
        if (queued == InputQueued && vr.keyboard.chat)
            queued = queue_key(win, SDLK_RETURN, SDL_SCANCODE_RETURN);
        if (queued != InputRetry) close_keyboard(win, queued == InputRejected);
    }
}

static void keyboard_action(SDL_Window *win, int key)
{
    static const struct { SDL_Keycode key; SDL_Scancode scan; } editing[] = {
        {SDLK_HOME, SDL_SCANCODE_HOME}, {SDLK_LEFT, SDL_SCANCODE_LEFT},
        {SDLK_UP, SDL_SCANCODE_UP}, {SDLK_DOWN, SDL_SCANCODE_DOWN},
        {SDLK_RIGHT, SDL_SCANCODE_RIGHT}, {SDLK_END, SDL_SCANCODE_END},
        {SDLK_DELETE, SDL_SCANCODE_DELETE}, {SDLK_TAB, SDL_SCANCODE_TAB},
    };
    if (key == VR_KEY_DONE) {
        close_keyboard(win, true);
    } else if (key == VR_KEY_ENTER) {
        if (push_key(win, SDLK_RETURN, SDL_SCANCODE_RETURN)) close_keyboard(win, false);
    } else if (key == VR_KEY_BACK) {
        push_key(win, SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE);
    } else if (key >= VR_KEY_HOME && key <= VR_KEY_TAB) {
        push_key(win, editing[key-VR_KEY_HOME].key, editing[key-VR_KEY_HOME].scan);
    } else if (key >= 32 && key <= 126) {
        size_t sent = 0;
        queue_text(win, (const char[2]){(char)key, 0}, &sent);
    }
}

static bool queue_menu_button(uint32_t window_id, bool pressed, int x, int y)
{
    SDL_Event event = {.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP};
    event.button.windowID = window_id;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.state = pressed ? SDL_PRESSED : SDL_RELEASED;
    event.button.x = x;
    event.button.y = y;
    if (SDL_PushEvent(&event) != 1) return false;
    if (enable_trace) vr_log("SvenVR: panel click %s at %d,%d\n", pressed ? "pressed" : "released", x, y);
    return true;
}

static void release_menu_click(void)
{
    if (!menu_click.window_id) return;
    if (!SDL_GetWindowFromID(menu_click.window_id) ||
        queue_menu_button(menu_click.window_id, false, menu_click.x, menu_click.y))
        menu_click.window_id = 0;
}

static void menu_events(SDL_Window *win, bool panel)
{
    uint32_t window_id = SDL_GetWindowID(win);
    if (menu_click.window_id && menu_click.window_id != window_id)
        menu_input = (VrPanelInput){0};
    bool down = vr.focused && controller_menu_pressed();
    bool keyboard = vr.keyboard.visible || keyboard_cancel_window;
    if (!vr.focused || keyboard || pending_menu_window != window_id) pending_menu_window = 0;
    if (down && !menu_down) {
        if (vr.keyboard.visible) close_keyboard(win, true);
        else if (!keyboard_cancel_window) pending_menu_window = window_id;
    }
    menu_down = down;
    bool menu_action = down || pending_menu_window;
    if (pending_menu_window) {
        InputQueueResult result = queue_key(win, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
        if (result != InputRetry) pending_menu_window = 0;
        if (result == InputQueued && (menu_screen || world_input || scripted_camera || cinema.panel_light)) {
            menu_screen = !menu_screen;
            menu_released_mouse = false;
            if (enable_trace) vr_log("SvenVR: controller menu %s\n", menu_screen ? "opened" : "closed");
        }
    }

    update_trigger_ownership(panel || !world_input || menu_screen || menu_action || keyboard || scoreboard.visible);

    if (!menu_input.pressed && menu_click.window_id) {
        release_menu_click();
        if (menu_click.window_id) return;
    }
    VrPanelHit hit = vr.panel_pointer;
    float trigger = panel_hand < 0 ? NAN : vr.hands[panel_hand].trigger;
    const VrHand *scroll_hand = &vr.hands[one_hand ? dominant_hand : 1-dominant_hand];
    if (!scroll_hand->stick_active && panel_hand >= 0) scroll_hand = &vr.hands[panel_hand];
    uint32_t now = SDL_GetTicks();
    if (vr.keyboard.visible && !vr.keyboard.external) keyboard_action(win,
        vr_keyboard_press(&vr.keyboard, vr_keyboard_hit(hit), panel && vr.focused ? trigger : NAN, now));
    VrPanelEvents events = vr_panel_input(&menu_input,
        panel && vr.focused && !scoreboard.visible && !keyboard && !menu_action, hit,
        trigger, scroll_hand->stick.y, now);
    int x = 0, y = 0;
    if (events.move) {
        int width, height;
        SDL_GetWindowSize(win, &width, &height);
        x = (int)(width * hit.u);
        y = (int)(height * hit.v);
        SDL_WarpMouseInWindow(win, x, y);
        if (menu_click.window_id == window_id && events.button <= 0 &&
            (menu_input.pressed || events.button < 0)) {
            menu_click.x = x;
            menu_click.y = y;
        }
    }
    if (!menu_input.pressed || events.button > 0) release_menu_click();
    if (events.button > 0) {
        if (!menu_click.window_id && window_id && queue_menu_button(window_id, true, x, y)) {
            menu_click.window_id = window_id;
            menu_click.x = x;
            menu_click.y = y;
            vr_controls_pulse(&vr.controls, vr.session, (unsigned)panel_hand, now);
        } else {
            menu_input.pressed = false;
        }
    }
    if (events.scroll && !menu_click.window_id) {
        SDL_Event event = {.type = SDL_MOUSEWHEEL};
        event.wheel.windowID = window_id;
        event.wheel.y = events.scroll;
        event.wheel.preciseY = (float)events.scroll;
        event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        if (SDL_PushEvent(&event) == 1 && enable_trace)
            vr_log("SvenVR: panel scroll %d\n", events.scroll);
    }
}

static float float_setting(const char *key, float fallback, float minimum, float maximum)
{
    const char *value = getenv(key);
    if (!value || !*value) return fallback;
    char *end;
    float parsed = strtof(value, &end);
    return *end || !isfinite(parsed) || parsed < minimum || parsed > maximum ? fallback : parsed;
}

static void stop_openxr_input(SDL_Window *win)
{
    vr_pose_net_suspend(SDL_GetTicks());
    vr.focused = false;
    wand_action = vr_controls_wand_shortcut(&wand_shortcut, NULL, 0);
    gripless_menu = (VrGriplessMenu){0};
    gripless_actions = (VrGriplessActions){0};
    update_scoreboard(false);
    close_keyboard(win, true);
    recenter();
    update_panel_pointer(false);
    menu_events(win, false);
    menu_screen = menu_released_mouse = false;
    cinema = (VrCinema){0};
    seen_stereo = seen_menu = warned_stereo = false;
    scope_proximity = (VrScopeProximity){0};
#ifdef SVENVR_HAVE_WORLD
    vr_studio_frame_destroy(&studio_frame);
#endif
    vr_studio_gl_destroy(&gl_hands);
    vr_studio_frame_destroy(&gl_hand_frame);
}

/* Let xrWaitFrame pace the game while XR owns presentation. Never make a
   different context current just to change its interval. */
static void pace_mirror(SDL_Window *win, bool active)
{
    typedef struct { SDL_GLContext context; Uint32 window_id; int saved; } Mirror;
    static Mirror mirrors[4];
    if (!win || SDL_GL_GetCurrentWindow() != win) return;
    SDL_GLContext current = SDL_GL_GetCurrentContext();
    if (!current) return;
    Uint32 id = SDL_GetWindowID(win);
    Mirror *free_slot = NULL;
    for (unsigned i = 0; i < sizeof(mirrors) / sizeof(*mirrors); ++i) {
        Mirror *entry = &mirrors[i];
        if (entry->context == current && entry->window_id == id) {
            if (!active) {
                if (entry->saved && SDL_GL_GetSwapInterval() == 0 &&
                    SDL_GL_SetSwapInterval(entry->saved) != 0)
                    vr_log("SvenVR: could not restore desktop swap interval\n");
                *entry = (Mirror){0};
            }
            return;
        }
        if (!entry->context || (entry->window_id != id && !SDL_GetWindowFromID(entry->window_id)))
            free_slot = entry;
    }
    if (active && free_slot) {
        *free_slot = (Mirror){current, id, 0};
        int interval = SDL_GL_GetSwapInterval();
        if (interval && SDL_GL_SetSwapInterval(0) == 0) free_slot->saved = interval;
    }
}

void vr_desktop_swap(SDL_Window *win, void (*original)(SDL_Window *))
{
    retry_releases();
    bool paced = vr.begun && vr.running;
    window = win;
    uint32_t window_id = win ? SDL_GetWindowID(win) : 0;
    if (pending_menu_window != window_id) pending_menu_window = 0;
    release_keyboard_key();
    if (vr.keyboard.visible && window_id != keyboard_window)
        close_keyboard(NULL, false);
    /* Spectators and scripted cameras can draw teammates without gameplay input. */
    vr_pose_net_poll(SDL_GetTicks());
    vr_avatar_poll(saw_refdef);
    VrGameplayFeedback feedback = vr_avatar_take_feedback();
    if (!saw_refdef) {
        /* Menus and loading screens can swap without calling V_CalcRefdef. */
        lean_paused = true;
        world_input = false;
        scripted_camera = false;
        cinema = (VrCinema){0};
        vr.world_dark = 0;
        vr.cinema_cached = false;
    }
    saw_refdef = false;
    if (!world_input) vr_pose_net_suspend(SDL_GetTicks());
    if (!vr.begun && menu_click.window_id) {
        menu_input = (VrPanelInput){0};
        trigger_consumed = true;
        release_menu_click();
    }
    if (vr.begun) {
        int width, height;
        drawable(&width, &height);
        bool stereo = eye == 1 && capture_left && !projection_pending &&
            vr_capture(&vr, &vr.eyes[1], 0, width, height);
        if (eye == ScopePass
#ifdef SVENVR_HAVE_WORLD
            && !native_frame
#endif
        ) {
            stereo = capture_left && capture_right;
            vr.scope_ready = stereo && !projection_pending && vr_capture(&vr, &vr.scope, 0, width, height);
        }
        bool expected_second_view = eye == 0;
#ifdef SVENVR_HAVE_WORLD
        if (native_frame) {
            /* Some stock frames do not invoke HUD_Redraw. */
            capture_scope_for_native_eyes(width, height);
            const EngineMovevars *movevars = (const void *)(uintptr_t)base.movevars_address;
            if (native_scope && apply_stock_scope_mount())
                vr_world_scope_projection(native_scope_matrix, scope_origin,
                    scope_angles[0] * pi/180, scope_angles[1] * pi/180, (float)scope_tangent,
                    vr_world_far_clip(movevars ? movevars->zmax : 0));
            if (movevars) {
                char sky[sizeof(movevars->sky_name)+1] = {0};
                memcpy(sky, movevars->sky_name, sizeof(movevars->sky_name));
                vr_vulkan_scene_set_sky(&vr, sky);
            }
            VrFlashlight light = {0};
            VrAimBrace brace = aim_brace;
            XrVector3f brace_direction;
            bool braced = !one_hand && vr.hands[dominant_hand].aim_valid &&
                vr_controls_brace_aim(&brace, &vr.hands[dominant_hand], &vr.hands[1-dominant_hand],
                    &brace_direction);
            uint32_t captured_vertices = studio_frame.count;
            bool holding_flashlight = prepare_flashlight(&studio_frame, &light, braced ? &brace_direction : NULL);
            bool weapon_visible = vr_avatar_active_weapon() > 0;
            for (uint32_t i = 0; !weapon_visible && i < captured_vertices; i += 3)
                weapon_visible = studio_frame.vertices[i].light_uv[VrStudioDrawGroup] < 0;
            prepare_free_hands(&studio_frame, braced, holding_flashlight, weapon_visible);
            double time = base.time;
            if (engine_light_time) memcpy(&time, engine_light_time, sizeof(time));
            VrDynamicLights dynamic;
            vr_world_dynamic_lights(&dynamic, engine_dynamic_lights, VrEngineLightCount, time,
                base.origin, replaced_stock_light(&light));
            VrEngineParticlePool particles = {0};
            if (engine_particle_pool && engine_particle_count) {
                memcpy(&particles.address, engine_particle_pool, sizeof(particles.address));
                memcpy(&particles.count, engine_particle_count, sizeof(particles.count));
                particles.items = (const void *)particles.address;
            }
            if (engine_active_particles) {
                uintptr_t active;
                memcpy(&active, engine_active_particles, sizeof(active));
                vr_sprite_capture_particles(&sprites, &particles, active, time);
            }
            if (engine_active_tracers) {
                uint32_t active;
                memcpy(&active, engine_active_tracers, sizeof(active));
                if (active) {
                    const char *names[] = {"tracerred", "tracergreen", "tracerblue", "traceralpha"};
                    float custom_color[] = {.8f, .8f, .4f, .5f};
                    if (get_cvar_float)
                        for (unsigned channel = 0; channel < 4; ++channel)
                            custom_color[channel] = get_cvar_float(names[channel]);
                    vr_sprite_capture_tracers(&sprites, &particles, active, time, custom_color);
                }
            }
            if (engine_beam_pool && engine_active_beams) {
                uintptr_t pool, active_beam;
                memcpy(&pool, engine_beam_pool, sizeof(pool));
                memcpy(&active_beam, engine_active_beams, sizeof(active_beam));
                vr_sprite_capture_beams(&sprites, (const void *)pool, pool, active_beam, time,
                    vr_avatar_model_name, &particles);
            }
            vr_sprite_resolve_beams(&sprites, entity_by_index);
            stereo = vr_vulkan_scene_draw(&vr, native_matrices, eye_origins, &brushes, &sprites, &studio_frame,
                native_scope ? native_scope_matrix : NULL, scope_origin, base.time, movevars ? movevars->wave_height : 0,
                engine_light_styles, &light, &dynamic);
            expected_second_view = false;
        }
#endif
        if (expected_second_view && !warned_stereo) {
            vr_log("SvenVR: Sven did not complete a second view; submitting the panel\n");
            warned_stereo = true;
        }
        bool fading_panel = cinema.camera || cinema.panel_light > 0;
        /* A dropped projection still belongs to gameplay. Keep its input
           active while the session repeats the last stereo pair. */
        bool gameplay_view = stereo || (vr.stereo_wait_deferred && world_input &&
            !vr.stopping && !menu_screen && !scoreboard.visible && !vr.keyboard.visible);
        if (!gameplay_view) {
            if (!scoreboard.visible && !vr.keyboard.visible) world_input = false;
            vr.comfort_level = 0;
            comfort_moving = false;
            if (cinema.camera || !fading_panel)
                vr.panel_layout = (VrPanelLayout){panel_width,
                    width > 0 ? panel_width * (float)height / (float)width : 0,
                    panel_distance, panel_offset};
        }
        bool watch_only = (scripted_camera || fading_panel) && !menu_screen && !vr.keyboard.visible;
        if (vr.render) update_panel_anchor(gameplay_view, watch_only);
        vr.panel_pointer = update_panel_pointer(!gameplay_view && !watch_only && !scoreboard.visible && !vr.keyboard.external);
        vr_restore_desktop_view(&vr, width, height);
        bool panel = !gameplay_view && (fading_panel ?
            vr_capture_cinema(&vr, cinema.camera, width, height, cinema.panel_light) :
            vr_capture(&vr, &vr.panel, 0, width, height));
        uint32_t haptic_time = SDL_GetTicks();
        bool haptic_play = gameplay_haptics && gameplay_view && world_input && !menu_down && !weapon_grid.open &&
            !scoreboard.visible && !vr.keyboard.visible && !controller_menu_pressed();
        vr_controls_update_haptics(&vr.controls, vr.session, vr.hands,
            vr.focused && !vr.stopping, haptic_play, haptic_time);
        menu_events(win, panel);
        if (!vr.focused || scripted_camera || menu_screen || menu_down || pending_menu_window ||
            scoreboard.visible || vr.keyboard.visible)
            vr_pose_net_suspend(haptic_time);
        if (!gameplay_view || !vr.focused || menu_down) {
            cancel_weapon_grid();
            reset_controller_gestures();
        }
        if (haptic_play && vr.focused && !vr.stopping &&
            (feedback.shot || feedback.damage || feedback.geiger_range || vr.controls.geiger_pulsed ||
             feedback.gauss_charging || vr.controls.haptics[dominant_hand].kind == VrHapticGaussCharge)) {
            float listener[3];
            for (unsigned axis = 0; axis < 3; ++axis)
                listener[axis] = (eye_origins[0][axis] + eye_origins[1][axis]) * .5f;
            VrAimBrace brace = aim_brace;
            XrVector3f direction;
            bool braced = !one_hand && vr_controls_brace_aim(&brace, &vr.hands[dominant_hand],
                &vr.hands[1 - dominant_hand], &direction);
            vr_controls_gameplay_haptics(&vr.controls, vr.session, vr.hands, dominant_hand, braced,
                &feedback, listener, body_yaw() + pose_yaw(vr.views[0].pose.orientation), haptic_time);
        }
        bool scope_captured = vr.scope_ready;
        if (weapon_grid.open && gameplay_view && !vr.world_dark)
            vr_capture_weapon_grid(&vr, &weapon_grid, weapon_grid_mount);
        bool submitted = vr_end_frame(&vr, stereo, panel);
        vr_weapon_grid_presented(&weapon_grid, vr.weapon_grid_submitted);
        static bool logged_scope;
        if (scope_captured && submitted && !logged_scope) {
            vr_log("SvenVR: submitted the zoomed scope inset over stereo gameplay\n");
            logged_scope = true;
        }
        if (stereo && submitted && !seen_stereo) {
            vr_log("SvenVR: submitted separate Sven eye passes\n");
            seen_stereo = true;
        }
        if (panel && submitted && !seen_menu) {
            vr_log("SvenVR: submitted %s Sven panel\n", vr.panel_anchor.active ? "room-anchored" : "head-relative");
            seen_menu = true;
        }
    }
    vr_stock_flashlight_restore(&stock_flashlight);
    vr_avatar_end_stereo_frame();
    eye = -1;
    gl_hand_frame.count = hands_drawn = 0;
#ifdef SVENVR_HAVE_WORLD
    vr_avatar_capture_studio(NULL, NULL);
    native_frame = native_scope = scope_capture_attempted = false;
    brushes.count = 0;
    sprites.count = 0;
    sprites.trail_count = 0;
    sprites.particle_count = 0;
    sprites.tracer_count = 0;
#endif
    vr_avatar_set_viewmodel(NULL, NULL, false);
    vr_avatar_hide_viewmodel(NULL);
    capture_left = capture_right = projection_pending = false;
    scope_tangent = 0;
    memset(vr.aim_dot, 0, sizeof(vr.aim_dot));
    vr.aim_beam.valid = false;
    beam_drawn = 0;
    pace_mirror(win, paced && !vr.stopping);
    Uint64 swap_start = enable_trace ? SDL_GetPerformanceCounter() : 0;
    original(win);
    Uint64 swap_end = enable_trace ? SDL_GetPerformanceCounter() : 0;
    if (!tried) {
        tried = true;
        enable_stereo = getenv("SVENVR_STEREO") && !strcmp(getenv("SVENVR_STEREO"), "1");
        enable_trace = getenv("SVENVR_TRACE") && !strcmp(getenv("SVENVR_TRACE"), "1");
        panel_width = float_setting("SVENVR_PANEL_WIDTH", 2, .75f, 4);
        panel_distance = float_setting("SVENVR_PANEL_DISTANCE", 2, .75f, 5);
        panel_offset = float_setting("SVENVR_PANEL_OFFSET", 0, -1, 1);
        const char *follow_head = getenv("SVENVR_PANEL_FOLLOW_HEAD");
        panel_follow_head = follow_head && !strcmp(follow_head, "1");
        cinema_fade = float_setting("SVENVR_CINEMA_FADE", .2f, 0, 2);
        comfort_strength = float_setting("SVENVR_COMFORT_MASK", 0, 0, 1);
        eye_height_adjust = float_setting("SVENVR_HEIGHT_ADJUST", 0, -1, 1);
        const char *crouch = getenv("SVENVR_PHYSICAL_CROUCH");
        physical_crouch = crouch && !strcmp(crouch, "1");
        physical_crouch_drop = float_setting("SVENVR_CROUCH_THRESHOLD", .32f, .15f, .70f);
        float crouch_ratio = float_setting("SVENVR_CROUCH_HEIGHT_RATIO", 0, 0, .98f);
        physical_crouch_ratio = crouch_ratio < .98f ? crouch_ratio : 0;
        const char *clip = getenv("SVENVR_HEAD_COLLISION");
        clip_head = !clip || strcmp(clip, "0");
        const char *light_gesture = getenv("SVENVR_FLASHLIGHT_REQUIRES_HEAD");
        flashlight_requires_head = light_gesture && !strcmp(light_gesture, "1");
        reload_window_ms = (uint32_t)float_setting("SVENVR_RELOAD_TIMEOUT_MS", VR_RELOAD_WINDOW_MS, 0, 1000);
        const char *hands = getenv("SVENVR_HAND_MODEL");
        hand_model = !hands || strcmp(hands, "0");
        const char *headlamp = getenv("SVENVR_HEAD_FLASHLIGHT");
        head_flashlight = headlamp && !strcmp(headlamp, "1");
        const char *torch = getenv("SVENVR_FLASHLIGHT_MODEL");
        flashlight_model = !torch || strcmp(torch, "0");
        const char *reversed = getenv("SVENVR_REVERSE_FLASHLIGHT");
        reverse_flashlight = reversed && !strcmp(reversed, "1");
#ifdef SVENVR_HAVE_WORLD
        const char *native = getenv("SVENVR_VULKAN_WORLD");
        enable_native_world = native && !strcmp(native, "1");
#endif
        const char *reach = getenv("SVENVR_GESTURE_USE");
        gesture_use = reach && !strcmp(reach, "1");
        gesture_boundary = float_setting("SVENVR_GESTURE_USE_DISTANCE", .35f, .20f, .70f);
        inventory_hold_ms = (uint32_t)float_setting("SVENVR_WEAPON_STICK_HOLD_MS", 150, 0, 1000);
        const char *stick_up_next = getenv("SVENVR_WEAPON_STICK_UP_NEXT");
        inventory_up_next = stick_up_next && !strcmp(stick_up_next, "1");
        const char *grid_setting = getenv("SVENVR_WEAPON_GRID");
        weapon_grid_enabled = !grid_setting || strcmp(grid_setting, "0");
        const char *sight = getenv("SVENVR_AIM_SIGHT"), *dot = getenv("SVENVR_AIM_DOT");
        if (sight && !strcmp(sight, "beam")) aim_sight = AimSightBeam;
        else if ((sight && !strcmp(sight, "dot")) || (!sight && dot && !strcmp(dot, "1")))
            aim_sight = AimSightDot;
        weapon_pitch = float_setting("SVENVR_WEAPON_PITCH", 0, -45, 45);
        crowbar_pitch = float_setting("SVENVR_CROWBAR_PITCH", weapon_pitch, -45, 45);
        viewmodel_offset[0] = float_setting("SVENVR_VIEWMODEL_FORWARD_CM", 0, -30, 30);
        viewmodel_offset[1] = float_setting("SVENVR_VIEWMODEL_SIDE_CM", 0, -30, 30);
        viewmodel_offset[2] = float_setting("SVENVR_VIEWMODEL_UP_CM", 0, -30, 30);
        const char *recoil = getenv("SVENVR_WEAPON_RECOIL");
        weapon_recoil = recoil && !strcmp(recoil, "1");
        const char *haptics = getenv("SVENVR_GAMEPLAY_HAPTICS");
        gameplay_haptics = !haptics || strcmp(haptics, "0");
        const char *melee = getenv("SVENVR_PHYSICAL_MELEE");
        const char *backpack_setting = getenv("SVENVR_BACKPACK_WEAPON");
        if (backpack_setting && *backpack_setting)
            backpack_weapon_name = vr_weapon_command_name(backpack_setting) ? backpack_setting : NULL;
        physical_melee = !melee || strcmp(melee, "0");
        const char *thrown = getenv("SVENVR_CROWBAR_THROW");
        crowbar_throw = !thrown || strcmp(thrown, "0");
        const char *grenade = getenv("SVENVR_PHYSICAL_GRENADE");
        physical_grenade = !grenade || strcmp(grenade, "0");
        const char *scope_stable = getenv("SVENVR_SCOPE_STABILIZE");
        scope_default_stable = !scope_stable || strcmp(scope_stable, "0");
        const char *scope_follow = getenv("SVENVR_SCOPE_FOLLOW_AIM");
        scope_follow_aim = !scope_follow || strcmp(scope_follow, "0");
        const char *scope_mount_setting = getenv("SVENVR_SCOPE_MOUNT");
        scope_mount_stock = scope_mount_setting && !strcmp(scope_mount_setting, "stock");
        if (scope_mount_setting && *scope_mount_setting && !scope_mount_stock) {
            char extra;
            if (sscanf(scope_mount_setting, "%f %f %f %f %c", &scope_mount[0], &scope_mount[1],
                &scope_mount[2], &scope_mount[3], &extra) != 4 ||
                !(fabsf(scope_mount[0]) <= 100 && fabsf(scope_mount[1]) <= 100 &&
                    fabsf(scope_mount[2]) <= 100 && scope_mount[3] >= .4f && scope_mount[3] <= 20)) {
                scope_mount[3] = 0;
                vr_log("SvenVR: SVENVR_SCOPE_MOUNT requires forward, right, up and a lens diameter in game units\n");
            }
        }
        const char *proximity_zoom = getenv("SVENVR_SCOPE_PROXIMITY");
        scope_proximity_enabled = !proximity_zoom || strcmp(proximity_zoom, "0");
        const char *quick_jump = getenv("SVENVR_QUICK_CROUCH_JUMP");
        quick_crouch_jump = !quick_jump || strcmp(quick_jump, "0");
        standing_view_height = NAN;
        const char *handedness = getenv("SVENVR_HANDEDNESS");
        control_layout = vr_controls_layout(getenv("SVENVR_CONTROLS"));
        one_hand = control_layout == VR_LAYOUT_ONE_HAND;
        const char *turn = getenv("SVENVR_TURN");
        const char *direction = getenv("SVENVR_MOVE_DIRECTION");
        dominant_hand = handedness && !strcmp(handedness, "left") ? 0u : 1u;
        const char *swap_jump_duck = getenv("SVENVR_SWAP_JUMP_DUCK");
        roles = vr_controls_roles(control_layout, dominant_hand, swap_jump_duck && !strcmp(swap_jump_duck, "1"));
        smooth_turn = turn && !strcmp(turn, "smooth");
        const char *physical_walk = getenv("SVENVR_ROOM_SCALE");
        room_scale = physical_walk && !strcmp(physical_walk, "1");
        const char *swim_direction = getenv("SVENVR_SWIM_LOOK");
        swim_look = !swim_direction || strcmp(swim_direction, "0");
        const char *ladder_aim = getenv("SVENVR_LADDER_AIM");
        ladder_hand_aim = ladder_aim && !strcmp(ladder_aim, "hand");
        ladder_enabled = ladder_hand_aim || (ladder_aim && !strcmp(ladder_aim, "head"));
        positional_factor = float_setting("SVENVR_POSITIONAL_FACTOR", 1, .25f, 2);
        lean_radius = float_setting("SVENVR_LEAN_RADIUS", 0, 0, 2);
        const char *resume_center = getenv("SVENVR_LEAN_RESUME_CENTER");
        lean_resume_center = !resume_center || strcmp(resume_center, "0");
        turn_degrees = float_setting("SVENVR_TURN_ANGLE", smooth_turn ? 15 : 30, 0, 180);
        move_direction = direction && !strcmp(direction, "head") ? VR_MOVE_HEAD :
            (direction && !strcmp(direction, "hand") ? VR_MOVE_HAND :
                (!direction && one_hand ? VR_MOVE_HEAD : VR_MOVE_BODY));
        const char *openxr = getenv("SVENVR_OPENXR");
        enable_openxr = !openxr || strcmp(openxr, "0");
        if (enable_openxr && !restart_requested) vr_session_create(&vr);
    }
    if (restart_requested) {
        restart_requested = false;
        if (!enable_openxr) {
            vr_log("SvenVR: OpenXR is disabled by SVENVR_OPENXR=0\n");
        } else if (vr.session && !vr.stopping) {
            vr_log("SvenVR: OpenXR session is already active\n");
        } else {
            stop_openxr_input(win);
            if (!vr_session_restart(&vr))
                vr_log("SvenVR: OpenXR restart failed, continuing in desktop mode\n");
        }
    }
    if (vr.stopping) {
        stop_openxr_input(win);
        vr_log("SvenVR: runtime lost, continuing in desktop mode\n");
        vr_session_destroy(&vr);
    } else {
        bool anchored = vr.panel_anchor.active;
        Uint64 begin_start = enable_trace ? SDL_GetPerformanceCounter() : 0;
        bool frame = vr_begin_frame(&vr);
        if (!frame || vr.stopping) pace_mirror(win, false);
        if (enable_trace && swap_start && paced) {
            static unsigned samples;
            static Uint64 swap_ticks, begin_ticks;
            swap_ticks += swap_end - swap_start;
            begin_ticks += SDL_GetPerformanceCounter() - begin_start;
            if (++samples == 180) {
                double ms = 1000.0 / SDL_GetPerformanceFrequency() / samples;
                vr_log("SvenVR: mean mirror swap %.2f ms, XR frame start %.2f ms\n",
                    swap_ticks * ms, begin_ticks * ms);
                samples = 0;
                swap_ticks = begin_ticks = 0;
            }
        }
        /* Sven may issue no movement commands while positional tracking is unavailable. */
        if (!frame || !vr.render || !vr.focused || !vr.position_tracked) room_motion.valid = false;
        if (!vr.focused) lean_paused = true;
        if (!frame || !vr.render || !vr.focused) pending_menu_window = 0;
        if (!one_hand && quick_crouch_jump && (!frame || !vr.render || !vr.focused || !jump_input_available()))
            vr_quick_jump(&jump, false, false, 0);
        if (vr.local_origin_changed) {
            /* Reset tracking-space history and retain the player's artificial turn. */
            float saved_turn_yaw = turn_yaw;
            recenter();
            turn_yaw = saved_turn_yaw;
            vr_pose_net_suspend(SDL_GetTicks());
            reset_panel_pointer_input();
        } else if (anchored && !vr.panel_anchor.active) reset_panel_pointer_input();
        poll_keyboard(win, frame && vr.focused && !vr.stopping);
        if (!frame || !vr.render || !vr.focused || vr.head_orientation_lost)
            vr_pose_net_suspend(SDL_GetTicks());
        if (!frame)
            vr_controls_update_haptics(&vr.controls, vr.session, (VrHand[2]){0},
                vr.focused && !vr.stopping, false, SDL_GetTicks());
        wand_action = vr_controls_wand_shortcut(&wand_shortcut,
            one_hand && frame && vr.render && vr.focused ? &vr.hands[dominant_hand] : NULL, SDL_GetTicks());
        VrGriplessActions next_gripless = vr_controls_gripless_menu(&gripless_menu,
            gripless_controller() && frame && vr.render && vr.focused ? &vr.hands[dominant_hand] : NULL,
            SDL_GetTicks());
        if (next_gripless.shifted != gripless_actions.shifted) {
            weapon_input.fire = VR_FIRE_NONE;
            weapon_input.trigger_blocked = true;
        }
        gripless_actions = next_gripless;
        bool active = frame && enable_stereo && vr.render && vr.focused && world_input &&
            !menu_screen && !menu_down && !pending_menu_window && !controller_menu_pressed() &&
            !stock_cursor_menu(SDL_GetRelativeMouseMode() == SDL_TRUE);
        bool keyboard_held = keyboard_pressed();
        bool zoomed = scope_zoomed();
        unsigned offhand = 1 - dominant_hand;
        const VrHand *support = &vr.hands[offhand];
        bool offhand_stick = !one_hand && (support->grip_valid || support->aim_valid) &&
            vr_hand_button_ready(support, VR_STICK_CLICK);
        bool shortcuts = active && !keyboard_held && !vr.keyboard.visible && !keyboard_cancel_window;
        vr_scope_select(&scope_aim, zoomed, shortcuts && !scoreboard.visible && vr.hands[dominant_hand].aim_valid,
            offhand_stick, support->stick_click, scope_default_stable);
        update_scoreboard(shortcuts);
        shortcuts &= !scoreboard.visible;
        update_tracked_gestures(shortcuts);
        if (one_hand) {
            uint32_t pressed = vr_controls_one_hand_offhand(&one_hand_offhand_armed, shortcuts ? support : NULL);
            if (pressed & (1u << VR_STICK_CLICK)) cycle_aim_sight();
            if (pressed & (1u << VR_SECONDARY)) request_flashlight(offhand);
        }
        if (vr_sight_shortcut(&sight_shortcut,
                shortcuts && offhand_stick && !zoomed,
                support->stick_click, SDL_GetTicks()))
            cycle_aim_sight();
        bool keyboard_available = window_id && frame && vr.render && vr.focused && !scoreboard.visible &&
            !keyboard_cancel_window &&
            ((!scripted_camera && !cinema.panel_light) || menu_screen || vr.keyboard.visible) &&
            !menu_down && !pending_menu_window && !controller_menu_pressed();
        if (vr_keyboard_toggle(&vr.keyboard, keyboard_available, keyboard_held)) {
            if (!vr.keyboard.visible) close_keyboard(win, true);
            else {
                keyboard_window = window_id;
                if (world_input && !menu_screen && client_command)
                    vr.keyboard.chat = client_command("messagemode") != 0;
                vr.keyboard.external = vr_external_keyboard_open(getenv("SVENVR_KEYBOARD"), !vr.keyboard.chat);
            }
        }
        update_weapon_grid(shortcuts && !vr.keyboard.visible && !zoomed && !vr.local_origin_changed);
        maintain_support_button(shortcuts && !vr.keyboard.visible, SDL_GetTicks());
    }
}
