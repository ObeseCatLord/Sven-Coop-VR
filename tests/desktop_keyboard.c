#define _POSIX_C_SOURCE 200809L
#include "desktop_adapter.h"
#include "avatar.h"
#include "external_keyboard.h"
#include "ladder_move.h"
#include "locomotion.h"
#include "pose_net.h"
#include "pose_net_fixture.h"
#include "session.h"
#include "studio_gl.h"
#include "weapon_inventory.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char first_window, second_window;
static bool focused = true, shortcut, open;
static VrExternalKeyboardResult provider_result;
static unsigned opens, closes, completions, text_events, unexpected_events, stock_disconnects;
static Uint32 text_window;
static const char *keyboard_answer = "foo";
static bool text_retry_fixture, text_queue_blocked;
static unsigned text_refusals, chat_commands, chat_enters, chat_enter_refusals;
static bool chat_enter_blocked;
static bool chat_escape_blocked;
static unsigned chat_escapes, chat_escape_refusals;
static char queued_text[128];
static bool stereo_dropout, fail_right, submitted_stereo, submitted_panel;
static unsigned panel_captures;
static float trigger;
static bool offhand_secondary, origin_changed;
static float headset_x, headset_y, first_eye_y, first_eye_z, first_eye_yaw;
static bool walk_fixture, walk_aim = true, walk_grip = true;
static unsigned walk_fixture_hand;
static bool swim_fixture, swim_duck;
static float swim_head_pitch, swim_weapon_pitch;
static bool headset_turned, ladder_pose_active;
static bool room_scale_fixture, reach_fixture, reach_support_tracked;
static bool voice_fixture;
static unsigned voice_hand;
static VrHand voice_sample;
static float reach_weapon_z, reach_support_z, reach_squeeze;
static int motion_weapon;
static bool motion_grip = true;
static float motion_x = .1f, motion_z = -.2f, motion_squeeze;
static bool digital_movement_fixture, movement_jump_ready, movement_jump, movement_support;
static unsigned movement_jump_poses, movement_support_poses;
static bool head_orientation_lost, frame_unavailable, frame_hidden;
static unsigned pose_samples, pose_stops;
static int pose_mask;
static bool scope_fixture, lost_poses, scope_captured;
static bool scope_layer_unavailable, scope_aim_lost, scope_offhand_click;
static int scope_weapon = 23;
static bool stock_lens_enabled, stock_lens_sample;
static VrScopePlacement submitted_lens;
static float support_squeeze, dominant_depth = -.4f;
static Uint32 scope_time;
static bool pico_g3_fixture;
static VrHand pico_g3_hand;
static unsigned pico_g3_inventory;
static bool menu_drag_fixture;
static float menu_x[2] = {-.5f, 3}, menu_trigger[2];
static SDL_MouseButtonEvent menu_buttons[4];
static unsigned menu_button_count, menu_haptic_count;
static XrPath menu_haptic_hand;
static bool backpack_fixture;
static float backpack_squeeze;
static int backpack_active_weapon;
static unsigned backpack_draws, backpack_returns, backpack_wrong_commands;
static const char backpack_classname[] = "weapon_custom_42";
static bool grid_fixture, grid_alt, grid_button, grid_accept = true, grid_miss;
static unsigned desktop_view_saves, desktop_view_restores;
static bool restored_after_scope;
static float grid_grip, grid_axis;
static unsigned menu_fixture;
static float grid_x = -1/3.f, grid_y = .3f;
static bool actions_fixture, actions_solo, actions_alive, actions_secondary, actions_turned;
static float actions_squeeze, actions_turn;
static unsigned grid_support, grid_frames, grid_hover, grid_page;
static const char grid_last_weapon[] = "weapon_grid_54";
static bool hands_fixture, right_grip_lost;
static int hands_weapon;
static unsigned hands_built, hands_draws, hands_drawn, stock_triangles;
static unsigned hud_layers, hud_captures, stock_hud_calls;
static bool flashlight_fixture, flashlight_local;
static bool modal_fixture, modal_relative, modal_fail_capture, modal_mouse_down;

SDL_bool SDLCALL SDL_GetRelativeMouseMode(void)
{
    return !modal_fixture || modal_relative ? SDL_TRUE : SDL_FALSE;
}

int SDLCALL SDL_ShowCursor(int toggle)
{
    (void)toggle;
    return modal_fixture && !modal_relative ? SDL_ENABLE : SDL_DISABLE;
}

bool vr_studio_append_hand(VrStudioFrame *frame, bool left, const VrBoneMatrix *pose)
{
    if (!hands_fixture || fabsf(pose->row[0][3] - 16) > .01f ||
        fabsf(pose->row[1][3] - (left ? 8 : -8)) > .01f) return false;
    ++frame->count;
    hands_built |= left ? 1 : 2;
    return true;
}

bool vr_studio_gl_draw(VrStudioGl *gl, const VrStudioFrame *frame, const float eye[3])
{
    (void)gl;
    (void)eye;
    unsigned expected_count = hands_built == 3 ? 2 : 1;
    if (hands_fixture && frame->count == expected_count) {
        ++hands_draws;
        hands_drawn |= hands_built;
        return true;
    }
    return false;
}

Uint32 SDLCALL SDL_GetTicks(void) { return scope_time; }
int vr_avatar_active_weapon(void)
{
    if (actions_fixture) return actions_alive ? SVENVR_WEAPON_CROWBAR : 0;
    if (hands_fixture) return hands_weapon;
    if (motion_weapon) return motion_weapon;
    return backpack_fixture ? backpack_active_weapon : scope_fixture ? scope_weapon : grid_fixture ? 2 : 0;
}
unsigned vr_avatar_menu_slots(void) { return menu_fixture; }
void vr_avatar_menu_answered(void) { menu_fixture = 0; }
bool vr_avatar_flashlight_on(void) { return flashlight_fixture; }
int vr_avatar_local_flashlight_player(void) { return flashlight_local ? 1 : 0; }
void vr_avatar_begin_scope_sample(bool enabled) { stock_lens_enabled = enabled; }
bool vr_avatar_scope_sample(float center[3], float *diameter)
{
    if (!stock_lens_enabled || !stock_lens_sample) return false;
    memcpy(center, (const float[3]){20, -2, 3}, 3 * sizeof(*center));
    *diameter = 4;
    return true;
}

Uint32 SDLCALL SDL_GetWindowID(SDL_Window *window)
{
    if (window == (SDL_Window *)&first_window) return 1;
    return window == (SDL_Window *)&second_window ? 2 : 0;
}

SDL_Window *SDLCALL SDL_GetWindowFromID(Uint32 id)
{
    return id == 1 ? (SDL_Window *)&first_window : id == 2 ? (SDL_Window *)&second_window : NULL;
}

void SDLCALL SDL_GetWindowSize(SDL_Window *window, int *width, int *height)
{
    SDL_GL_GetDrawableSize(window, width, height);
}

void SDLCALL SDL_WarpMouseInWindow(SDL_Window *window, int x, int y)
{
    (void)window;
    (void)x;
    (void)y;
}

void SDLCALL SDL_GL_GetDrawableSize(SDL_Window *window, int *width, int *height)
{
    (void)window;
    *width = 640;
    *height = 480;
}

void SDLCALL SDL_GetVersion(SDL_version *version)
{
    *version = (SDL_version){2, 0, 26};
}

int SDLCALL SDL_PushEvent(SDL_Event *event)
{
    if (menu_drag_fixture && (event->type == SDL_MOUSEBUTTONDOWN || event->type == SDL_MOUSEBUTTONUP)) {
        if (menu_button_count >= sizeof(menu_buttons) / sizeof(menu_buttons[0])) return 0;
        menu_buttons[menu_button_count++] = event->button;
        if (modal_fixture) modal_mouse_down = event->type == SDL_MOUSEBUTTONDOWN;
        return 1;
    }
    if (text_retry_fixture && event->type == SDL_TEXTINPUT) {
        if (text_queue_blocked && text_events) {
            ++text_refusals;
            return -1;
        }
        size_t used = strlen(queued_text), bytes = strlen(event->text.text);
        if (used + bytes >= sizeof(queued_text)) return 0;
        memcpy(queued_text + used, event->text.text, bytes + 1);
        ++text_events;
        text_window = event->text.windowID;
        return 1;
    }
    if (text_retry_fixture && event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_RETURN) {
        if (chat_enter_blocked) {
            ++chat_enter_refusals;
            return -1;
        }
        ++chat_enters;
        return 1;
    }
    if (text_retry_fixture && event->key.keysym.sym == SDLK_ESCAPE) {
        if (event->type == SDL_KEYUP) return 1;
        if (event->type == SDL_KEYDOWN) {
            if (chat_escape_blocked) {
                ++chat_escape_refusals;
                return -1;
            }
            ++chat_escapes;
            return 1;
        }
    }
    if (event->type == SDL_TEXTINPUT && !strcmp(event->text.text, "foo")) {
        ++text_events;
        text_window = event->text.windowID;
    } else ++unexpected_events;
    return 1;
}

bool vr_session_create(VrSession *vr)
{
    (void)vr;
    return true;
}

bool vr_begin_frame(VrSession *vr)
{
    vr->focused = focused;
    if (frame_unavailable || frame_hidden) {
        vr->begun = !frame_unavailable;
        vr->render = vr->position_tracked = vr->head_orientation_lost = false;
        memset(vr->hands, 0, sizeof(vr->hands));
        return !frame_unavailable;
    }
    vr->render = true;
    vr->head_orientation_lost = head_orientation_lost;
    vr->hands[0].keyboard = shortcut && focused;
    if (stereo_dropout) {
        vr->begun = vr->running = true;
        vr->local_origin_changed = origin_changed;
        for (unsigned i = 0; i < 2; ++i) {
            vr->views[i].pose.orientation.w = 1;
            vr->views[i].pose.position.x = headset_x;
            vr->views[i].pose.position.y = headset_y;
            vr->hands[i].aim_valid = vr->hands[i].grip_valid = true;
            vr->hands[i].aim.orientation.w = vr->hands[i].grip.orientation.w = 1;
            vr->hands[i].trigger = trigger;
        }
        vr->hands[0].buttons_ready |= 1u << VR_SECONDARY;
        vr->hands[0].secondary = offhand_secondary;
        if (scope_fixture) {
            vr->scope.swapchain = (XrSwapchain)(uintptr_t)1;
            vr->max_layers = 3;
            vr->scope_layer_unavailable = scope_layer_unavailable;
            vr->position_tracked = !lost_poses;
            vr->hands[1].aim_valid = !scope_aim_lost;
            vr->hands[0].stick_click = scope_offhand_click;
            vr->hands[0].buttons_ready |= 1u << VR_STICK_CLICK;
            vr->hands[1].grip.position.z = dominant_depth;
            vr->hands[0].grip.position = (XrVector3f){.25f, 0, dominant_depth};
            vr->hands[0].squeeze = support_squeeze;
            if (lost_poses) {
                vr->hands[1].grip_valid = false;
                vr->hands[0].grip_valid = vr->hands[0].aim_valid = false;
            }
        }
    }
    if (menu_drag_fixture) {
        vr->position_tracked = true;
        vr->controls.actions[VR_HAPTIC] = (XrAction)(uintptr_t)1;
        for (unsigned hand = 0; hand < 2; ++hand) {
            vr->controls.hands[hand] = hand + 1;
            vr->hands[hand].aim.position.x = menu_x[hand];
            vr->hands[hand].trigger = menu_trigger[hand];
        }
    }
    if (walk_fixture) {
        if (headset_turned)
            for (unsigned eye = 0; eye < 2; ++eye)
                vr->views[eye].pose.orientation = (XrQuaternionf){.y = .70710678f, .w = .70710678f};
        VrHand *walk = &vr->hands[walk_fixture_hand];
        vr->hands[0].trigger = 0;
        walk->aim_valid = walk_aim;
        walk->grip_valid = walk_grip;
        walk->stick_active = true;
        walk->stick = (XrVector2f){.y = 1};
    }
    if (ladder_pose_active) {
        for (unsigned eye = 0; eye < 2; ++eye)
            vr->views[eye].pose.orientation = (XrQuaternionf){.y = 1};
        vr->hands[0].aim.orientation = (XrQuaternionf){.x = .258819045f, .w = .965925826f};
    }
    if (swim_fixture) {
        for (unsigned eye = 0; eye < 2; ++eye)
            vr->views[eye].pose.orientation = (XrQuaternionf){
                .x = .258819045f * swim_head_pitch, .w = swim_head_pitch ? .965925826f : 1};
        vr->hands[1].aim.orientation = (XrQuaternionf){
            .x = -.258819045f * swim_weapon_pitch, .w = .965925826f};
        vr->hands[0].buttons_ready |= 1u << VR_PRIMARY;
        vr->hands[0].primary = swim_duck;
    }
    if (room_scale_fixture) {
        vr->position_tracked = !lost_poses;
        vr->time = (XrTime)scope_time * 1000000;
    }
    if (voice_fixture) {
        vr->hands[0] = (VrHand){0};
        vr->hands[1] = (VrHand){.aim_valid = true, .aim.orientation.w = 1};
        vr->hands[voice_hand] = voice_sample;
    }
    if (motion_weapon) {
        vr->hands[1].grip_valid = motion_grip;
        vr->hands[1].grip.position = (XrVector3f){motion_x, 0, motion_z};
        if (motion_squeeze) vr->hands[1].squeeze = motion_squeeze;
        vr->hands[0].trigger = 0;
    }
    if (reach_fixture) {
        vr->position_tracked = true;
        vr->hands[1].grip.position = (XrVector3f){.10f, 0, reach_weapon_z};
        vr->hands[0].grip.position = (XrVector3f){-.10f, 0, reach_support_z};
        vr->hands[0].grip_valid = reach_support_tracked;
        vr->hands[0].squeeze = reach_squeeze;
    }
    if (digital_movement_fixture) {
        VrHand *jump = &vr->hands[1], *support = &vr->hands[0];
        jump->aim_valid = (movement_jump_poses & 1u) != 0;
        jump->grip_valid = (movement_jump_poses & 2u) != 0;
        jump->buttons_ready = movement_jump_ready ? 1u << VR_PRIMARY : 0;
        jump->primary = movement_jump_ready && movement_jump;
        support->aim_valid = (movement_support_poses & 1u) != 0;
        support->grip_valid = (movement_support_poses & 2u) != 0;
        support->buttons_ready = 1u << VR_PRIMARY;
        support->primary = movement_support;
        support->trigger = movement_support ? 1 : 0;
    }
    if (backpack_fixture) {
        vr->position_tracked = true;
        vr->hands[1].grip.position = (XrVector3f){.12f, 0, .24f};
        vr->hands[1].squeeze = backpack_squeeze;
    }
    if (hands_fixture) {
        vr->position_tracked = true;
        vr->hands[0].grip.position = (XrVector3f){-.2f, 0, -.4f};
        vr->hands[1].grip.position = (XrVector3f){.2f, 0, -.4f};
        vr->hands[1].grip_valid = !right_grip_lost;
    }
    if (hud_layers) {
        vr->hud.swapchain = (XrSwapchain)(uintptr_t)9;
        vr->captured_hud = true;
        vr->max_layers = hud_layers;
    }
    if (grid_fixture) {
        vr->position_tracked = true;
        vr->max_layers = 2;
        VrHand *support = &vr->hands[grid_support], *dominant = &vr->hands[1-grid_support];
        support->buttons_ready |= 1u << (grid_alt ? VR_SECONDARY : VR_PRIMARY);
        if (grid_alt) support->secondary = grid_button;
        else support->primary = grid_button;
        support->squeeze = grid_grip;
        support->grip.position = (XrVector3f){grid_support == 0 ? -.20f : .20f, -.12f, -.35f};
        XrPosef mount = vr_weapon_grid_mount(support, grid_support);
        if (actions_solo) mount = vr_weapon_grid_mount_ahead((XrVector3f){0}, 0);
        float x = grid_miss ? VR_GRID_WIDTH_METRES : VR_GRID_WIDTH_METRES*grid_x;
        XrVector3f offset = vr_tracking_rotate(mount.orientation, (XrVector3f){x, VR_GRID_HEIGHT_METRES * grid_y, .4f});
        dominant->aim.orientation = mount.orientation;
        dominant->aim.position = (XrVector3f){mount.position.x + offset.x, mount.position.y + offset.y,
            mount.position.z + offset.z};
        dominant->stick_active = true;
        dominant->stick = (XrVector2f){.y = grid_axis};
        if (actions_fixture) {
            dominant->stick.x = actions_turn;
            dominant->grip_valid = true;
            dominant->buttons_ready |= 1u << VR_SECONDARY | 1u << VR_PRIMARY;
            dominant->secondary = actions_secondary;
            dominant->squeeze = actions_squeeze;
            if (actions_solo) dominant->primary = grid_button;
            for (unsigned eye = 0; eye < 2; ++eye)
                vr->views[eye].pose.orientation = actions_turned ?
                    (XrQuaternionf){.y = .707106781f, .w = .707106781f} : (XrQuaternionf){.w = 1};
        }
    }
    if (pico_g3_fixture) {
        vr->controls.pico_g3_profile = 83;
        vr->controls.profiles[1] = vr->controls.pico_g3_profile;
        vr->hands[0] = (VrHand){0};
        if (grid_fixture) {
            pico_g3_hand.aim = vr->hands[1].aim;
            if (grid_axis) pico_g3_hand.stick = (XrVector2f){.y = grid_axis};
            else if (grid_button) pico_g3_hand.stick = (XrVector2f){0};
            /* This controller only tracks rotation. */
            vr->position_tracked = false;
        }
        vr->hands[1] = pico_g3_hand;
    }
    return true;
}

XrResult XRAPI_CALL xrApplyHapticFeedback(XrSession session, const XrHapticActionInfo *info,
    const XrHapticBaseHeader *feedback)
{
    (void)session;
    if (!menu_drag_fixture || feedback->type != XR_TYPE_HAPTIC_VIBRATION) return XR_ERROR_VALIDATION_FAILURE;
    ++menu_haptic_count;
    menu_haptic_hand = info->subactionPath;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrLocateSpace(XrSpace space, XrSpace base, XrTime time, XrSpaceLocation *location)
{
    (void)space;
    (void)base;
    (void)time;
    location->locationFlags = 0;
    return XR_SUCCESS;
}

bool vr_capture(VrSession *vr, VrImage *image, unsigned source, int width, int height)
{
    if (!stereo_dropout || source || width != 640 || height != 480) return false;
    if (image == &vr->panel) {
        ++panel_captures;
        if (modal_fail_capture) return false;
    }
    if (image == &vr->scope) scope_captured = true;
    if (image != &vr->eyes[1] || !fail_right) return true;
    vr->stereo_wait_deferred = true;
    return false;
}

void vr_save_desktop_view(VrSession *vr, int width, int height)
{
    vr->mirror_saved = width == 640 && height == 480;
    if (vr->mirror_saved) ++desktop_view_saves;
}

void vr_restore_desktop_view(VrSession *vr, int width, int height)
{
    if (vr->mirror_saved && width == 640 && height == 480) {
        ++desktop_view_restores;
        restored_after_scope = scope_captured;
    }
    vr->mirror_saved = false;
}

bool vr_end_frame(VrSession *vr, bool stereo, bool panel)
{
    submitted_stereo = stereo;
    submitted_panel = panel;
    submitted_lens = vr->scope_ready ? vr->scope_placement : (VrScopePlacement){0};
    vr->weapon_grid_submitted = stereo && vr->weapon_grid_ready && grid_accept;
    vr->weapon_grid_ready = false;
    vr->begun = vr->stereo_wait_deferred = false;
    return stereo || panel;
}

bool vr_capture_weapon_grid(VrSession *vr, const VrWeaponGrid *grid, XrPosef pose)
{
    if (!grid_fixture || !grid->open || !isfinite(pose.position.z)) return false;
    ++grid_frames;
    grid_hover = grid->hover;
    grid_page = grid->page;
    vr->weapon_grid_ready = true;
    return true;
}

bool vr_external_keyboard_open(const char *provider, bool password)
{
    if (!provider || (strcmp(provider, "steamvr") && strcmp(provider, "wayvr")) ||
        (!text_retry_fixture && !password) || open)
        return false;
    open = true;
    provider_result = VR_EXTERNAL_PENDING;
    ++opens;
    return true;
}

VrExternalKeyboardResult vr_external_keyboard_poll(char *text, size_t size)
{
    if (!open || provider_result == VR_EXTERNAL_PENDING) return VR_EXTERNAL_PENDING;
    if (provider_result == VR_EXTERNAL_ACCEPTED && size) snprintf(text, size, "%s", keyboard_answer);
    ++completions;
    open = false;
    return provider_result;
}

void vr_external_keyboard_close(void)
{
    if (open) ++closes;
    open = false;
}

static void swap(SDL_Window *window) { (void)window; }
static void stock_disconnect(void) { ++stock_disconnects; }

static void show_keyboard(SDL_Window *window)
{
    shortcut = false;
    vr_desktop_swap(window, swap);
    shortcut = true;
    vr_desktop_swap(window, swap);
    shortcut = false;
}

typedef struct {
    float origin[3], angles[3];
    unsigned char camera[0x54 - sizeof(float)*6];
    int water_level;
    unsigned char view[0xac - 0x58];
    int max_clients, view_entity;
    unsigned char remaining[0xe0 - 0xb4];
    int next_view, only_client_draw;
} TestRefdef;

typedef struct {
    unsigned char timing[4];
    float angles[3], forward, side, up;
    unsigned char light, pad;
    uint16_t buttons;
    unsigned char impulse, weapon, impact_pad[2];
    int32_t impact_index;
    float impact_position[3];
} TestMove;

_Static_assert(sizeof(TestRefdef) == 0xe8, "Sven test refdef ABI");
_Static_assert(offsetof(TestMove, impact_position) == 40 && sizeof(TestMove) == 52, "Sven test movement ABI");

static void stock_refdef(void *camera) { (void)camera; }
static void stock_move(float time, void *cmd, int active) { (void)time; (void)cmd; (void)active; }
static void stock_draw_transparent(void) { ++stock_triangles; }

static bool draw_hand_frame(void (*refdef)(void *), void (*triangles)(void), unsigned expected)
{
    TestRefdef camera = {.max_clients = 4, .view_entity = 1};
    hands_built = hands_draws = hands_drawn = stock_triangles = 0;
    for (unsigned pass = 0; pass < 2; ++pass) {
        double left, right, down, up;
        refdef(&camera);
        if (camera.next_view != !pass) return false;
        vr_desktop_projection(&left, &right, &down, &up, 1);
        triangles();
        triangles();
    }
    return hands_built == expected && hands_drawn == expected &&
        hands_draws == (expected ? 2u : 0u) && stock_triangles == 4;
}

static int test_gl_hands(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HAND_MODEL", "1", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1)) return 1;
    hands_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*triangles)(void) = vr_desktop_client_export("HUD_DrawTransparentTriangles", (void *)stock_draw_transparent);
    if (!refdef || !triangles) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_hand_frame(refdef, triangles, 3)) return 3;
    hands_weapon = 2;
    vr_desktop_swap(window, swap);
    if (!draw_hand_frame(refdef, triangles, 1)) return 4;
    hands_weapon = 0;
    right_grip_lost = true;
    vr_desktop_swap(window, swap);
    if (!draw_hand_frame(refdef, triangles, 1)) return 5;
    right_grip_lost = false;
    vr_desktop_swap(window, swap);
    if (!draw_hand_frame(refdef, triangles, 3)) return 6;
    vr_desktop_swap(window, swap);
    hands_draws = 0;
    TestRefdef menu = {.only_client_draw = 1};
    refdef(&menu);
    triangles();
    if (hands_draws) return 7;
    puts("Both OpenGL eyes drew the free hands once, hid an occupied or untracked hand, and left the menu clear.");
    return 0;
}

static bool draw_stereo(void (*refdef)(void *))
{
    TestRefdef camera = {.max_clients = 4, .view_entity = 1, .water_level = swim_fixture ? 3 : 0};
    double left, right, down, up;
    refdef(&camera);
    if (camera.next_view != 1) return false;
    first_eye_y = camera.origin[1];
    first_eye_z = camera.origin[2];
    first_eye_yaw = camera.angles[1];
    vr_desktop_projection(&left, &right, &down, &up, 1);
    refdef(&camera);
    vr_desktop_projection(&left, &right, &down, &up, 1);
    if (camera.next_view && scope_fixture) {
        refdef(&camera);
        vr_desktop_projection(&left, &right, &down, &up, 1);
    }
    return camera.next_view == 0;
}

static int test_lean_resume(bool resume_center)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_ROOM_SCALE", "0", 1) ||
        setenv("SVENVR_LEAN_RADIUS", "0.75", 1) ||
        setenv("SVENVR_LEAN_RESUME_CENTER", resume_center ? "1" : "0", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    if (!refdef) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    headset_x = .25f;
    headset_y = .125f;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef) || fabsf(first_eye_y + 10) > .01f || fabsf(first_eye_z - 5) > .01f)
        return 4;
    vr_desktop_swap(window, swap);

    /* The front end can swap without calling the game's view callback. */
    headset_x = .50f;
    lost_poses = true;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 5;
    lost_poses = false;
    vr_desktop_swap(window, swap);
    float expected_y = resume_center ? 0 : -20;
    if (!draw_stereo(refdef) || fabsf(first_eye_y - expected_y) > .01f || fabsf(first_eye_z - 5) > .01f) {
        fprintf(stderr, "Resumed eye origin: y=%f (expected %f), z=%f (expected 5)\n",
            first_eye_y, expected_y, first_eye_z);
        return 6;
    }
    return 0;
}

static int test_first_tracked_crouch(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_ROOM_SCALE", "0", 1) ||
        setenv("SVENVR_LEAN_RADIUS", "0", 1) || setenv("SVENVR_PHYSICAL_CROUCH", "1", 1) ||
        setenv("SVENVR_CROUCH_THRESHOLD", "0.32", 1)) return 1;
    room_scale_fixture = walk_fixture = stereo_dropout = true;
    lost_poses = true;
    headset_x = .50f;
    headset_y = 1.7f;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef) || fabsf(first_eye_yaw) > .01f) return 3;

    /* The inferred startup pose differs from the first tracked sample.
       Sven can build a movement command before drawing the next view. */
    lost_poses = false;
    headset_turned = true;
    headset_x = .25f;
    headset_y = 1.25f;
    scope_time = 20;
    vr_desktop_swap(window, swap);
    TestMove command = {0};
    move(.01f, &command, 1);
    const unsigned duck = 1u << 2;
    if (command.buttons & duck) {
        fputs("The first tracked headset pose crouched relative to the inferred startup pose.\n", stderr);
        return 4;
    }
    if (!draw_stereo(refdef) || fabsf(first_eye_y) > .01f || fabsf(first_eye_z) > .01f ||
        fabsf(fabsf(first_eye_yaw) - 90) > .01f) return 5;

    headset_y = .86f;
    scope_time = 40;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (!(command.buttons & duck) || !draw_stereo(refdef) || fabsf(first_eye_z + 15.6f) > .01f) return 6;

    lost_poses = true;
    scope_time = 60;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & duck || !draw_stereo(refdef)) return 7;
    lost_poses = false;
    scope_time = 80;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (!(command.buttons & duck) || !draw_stereo(refdef) || fabsf(first_eye_z + 15.6f) > .01f) return 8;
    return 0;
}

static int test_crouch_height_ratio(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_PHYSICAL_CROUCH", "1", 1) ||
        setenv("SVENVR_CROUCH_THRESHOLD", "0.70", 1) ||
        setenv("SVENVR_CROUCH_HEIGHT_RATIO", "0.85", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    const float starting_height = 1.2f;
    headset_y = starting_height;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);

    const struct { float drop; bool lost, crouched; } steps[] = {
        {.23f, false, false}, {.27f, false, true}, {.24f, false, true},
        {.21f, false, false}, {.24f, false, false}, {.27f, false, true},
        {.31f, true, false}, {.27f, false, true},
    };
    for (unsigned i = 0; i < sizeof(steps)/sizeof(steps[0]); ++i) {
        if (!draw_stereo(refdef)) return 3;
        headset_y = starting_height - steps[i].drop;
        lost_poses = steps[i].lost;
        scope_time += 20;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        move(.01f, &command, 1);
        if (((command.buttons & SVENVR_IN_DUCK) != 0) != steps[i].crouched) {
            fprintf(stderr, "Crouch ratio at %.2f m drop: buttons=%u expected crouch=%d\n",
                steps[i].drop, (unsigned)command.buttons, steps[i].crouched);
            return 4;
        }
    }
    return 0;
}

static int test_reach_tracking_gap(bool solo)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", solo ? "one-hand" : "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_GESTURE_USE", "1", 1) ||
        setenv("SVENVR_GESTURE_USE_DISTANCE", ".35", 1)) return 1;
    reach_fixture = stereo_dropout = true;
    reach_support_tracked = true;
    reach_weapon_z = reach_support_z = -.10f;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;

    const struct {
        float weapon_z, support_z, squeeze;
        bool support_tracked, command, use, braced;
    } steps[] = {
        {-.10f, -.10f, 0, true,  true,  false, false},
        {-.10f, -.43f, 0, true,  true,  true,  false},
        {-.10f, -.43f, 0, false, false, false, false},
        {-.10f, -.43f, 0, true,  true,  false, false},
        {-.10f, -.10f, 0, true,  true,  false, false},
        {-.10f, -.43f, 0, true,  true,  true,  false},
        {-.10f, -.10f, 0, true,  true,  false, false},
        {-.42f, -.10f, 0, true,  true,  true,  false},
        {-.42f, -.10f, 0, false, false, false, false},
        {-.42f, -.10f, 0, true,  true,  true,  false},
        {-.42f, -.10f, 1, true,  false, false, false},
        {-.42f, -.10f, 0, true,  true,  false, false},
        {-.10f, -.10f, 0, true,  true,  false, false},
        {-.42f, -.10f, 0, true,  true,  true,  false},
        {-.42f, -.10f, 1, true,  true,  false, true},
        {-.42f, -.10f, 1, false, false, false, false},
        {-.42f, -.10f, 1, true,  true,  false, false},
    };
    vr_desktop_swap(window, swap);
    for (unsigned i = 0; i < sizeof(steps)/sizeof(steps[0]); ++i) {
        if (!draw_stereo(refdef)) return 3;
        reach_weapon_z = steps[i].weapon_z;
        reach_support_z = steps[i].support_z;
        reach_squeeze = steps[i].squeeze;
        reach_support_tracked = steps[i].support_tracked;
        scope_time += 20;
        vr_desktop_swap(window, swap);
        if (!steps[i].command) continue;
        TestMove command = {0};
        move(.01f, &command, 1);
        const unsigned use = 1u << 5;
        if (solo) {
            if (fabsf(command.angles[1]) > .1f ||
                (steps[i].weapon_z == -.10f && (command.buttons & use))) return 5;
            continue;
        }
        if (((command.buttons & use) != 0) != steps[i].use ||
            (fabsf(command.angles[1]) > .1f) != steps[i].braced) {
            fprintf(stderr, "Reach step %u: buttons=%u expected Use=%d, aim yaw=%.1f expected brace=%d\n",
                i, (unsigned)command.buttons, steps[i].use, command.angles[1], steps[i].braced);
            return 4;
        }
    }
    return 0;
}

static int test_weapon_motion_gap(bool grenade)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_PHYSICAL_MELEE", "1", 1) ||
        setenv("SVENVR_PHYSICAL_GRENADE", "1", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    motion_weapon = grenade ? 12 : SVENVR_WEAPON_CROWBAR;
    scope_time = 10;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;

    struct MotionStep {
        Uint32 time;
        float x, trigger;
        bool grip, command, attack, throw_aim;
    };
    const struct MotionStep melee[] = {
        { 40, .10f, 0, true,  true,  false, false},
        { 60, .10f, 0, true,  true,  false, false},
        { 80, .10f, 0, false, false, false, false},
        {100, .18f, 0, true,  true,  false, false},
        {120, .18f, 0, true,  true,  false, false},
        {140, .24f, 0, true,  true,  true,  false},
    };
    const struct MotionStep throws[] = {
        {  40, .10f, 0, true,  true,  false, false},
        {  60, .10f, 1, true,  true,  true,  false},
        { 500, .10f, 1, true,  true,  true,  false},
        { 600, .19f, 1, true,  true,  true,  false},
        { 620, .19f, 1, false, false, false, false},
        { 640, .19f, 0, true,  true,  false, false},
        { 660, .19f, 1, true,  true,  true,  false},
        {1160, .19f, 1, true,  true,  true,  false},
        {1240, .28f, 1, true,  true,  true,  false},
        {1260, .28f, 0, true,  true,  false, true },
    };
    const struct MotionStep *steps = grenade ? throws : melee;
    size_t count = grenade ? sizeof(throws)/sizeof(*throws) : sizeof(melee)/sizeof(*melee);
    vr_desktop_swap(window, swap);
    for (size_t i = 0; i < count; ++i) {
        if (!draw_stereo(refdef)) return 3;
        motion_x = steps[i].x;
        trigger = steps[i].trigger;
        motion_grip = steps[i].grip;
        scope_time = steps[i].time;
        vr_desktop_swap(window, swap);
        if (!steps[i].command) continue;

        TestMove command = {0};
        move(.01f, &command, 1);
        if (((command.buttons & 1u) != 0) != steps[i].attack ||
            (fabsf(command.angles[1]) > 45) != steps[i].throw_aim) {
            fprintf(stderr, "%s at %u ms: buttons=%u expected attack=%d, yaw=%.1f expected throw aim=%d\n",
                grenade ? "Grenade" : "Melee", scope_time, (unsigned)command.buttons, steps[i].attack,
                command.angles[1], steps[i].throw_aim);
            return 4;
        }
    }
    return 0;
}

/* A gripped forward swing throws the crowbar along the swing. Other swings do not. */
static int test_crowbar_throw(bool enabled)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_PHYSICAL_MELEE", "1", 1) ||
        setenv("SVENVR_CROWBAR_THROW", enabled ? "1" : "0", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    motion_weapon = SVENVR_WEAPON_CROWBAR;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    enum { Attack = 1, Tertiary = 1 << 14 };
    static const struct { Uint32 time; float x, z, squeeze; unsigned buttons; } steps[] = {
        /* An ordinary swing attacks. */
        {  40, .10f, -.20f, 0, 0}, {  60, .10f, -.20f, 0, 0}, {  80, .10f, -.26f, 0, Attack},
        /* Hold the grip past the reload tap, then swing forward and to the right. */
        { 100, .10f, -.26f, 1, 0}, { 400, .10f, -.26f, 1, 0}, { 420, .10f, -.26f, 1, 0},
        { 440, .13f, -.32f, 1, Tertiary},
        /* The follow-through does not throw again. */
        { 460, .16f, -.38f, 1, 0}, { 480, .16f, -.38f, 1, 0}, { 500, .16f, -.38f, 1, 0},
        /* Pulling back for the next throw, and a sideways swing, are ignored. */
        { 520, .16f, -.32f, 1, 0}, { 540, .16f, -.32f, 1, 0}, { 560, .16f, -.32f, 1, 0},
        { 580, .10f, -.32f, 1, 0},
    };
    vr_desktop_swap(window, swap);
    for (size_t i = 0; i < sizeof(steps)/sizeof(*steps); ++i) {
        if (!draw_stereo(refdef)) return 3;
        motion_x = steps[i].x;
        motion_z = steps[i].z;
        motion_squeeze = steps[i].squeeze;
        scope_time = steps[i].time;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        move(.01f, &command, 1);
        unsigned expected = enabled || steps[i].buttons != Tertiary ? steps[i].buttons : 0;
        bool thrown = expected == Tertiary;
        /* A swing 3 cm right for every 6 cm forward turns the throw 26.6 degrees right. */
        if ((command.buttons & (Attack | Tertiary)) != expected ||
            (thrown && fabsf(remainderf(command.angles[1] + 26.565f, 360)) > .1f)) {
            fprintf(stderr, "Crowbar at %u ms: buttons=%#x expected=%#x, yaw=%.1f\n",
                scope_time, (unsigned)command.buttons, expected, command.angles[1]);
            return 4;
        }
    }
    return 0;
}

static int test_room_scale_tracking_gap(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_ROOM_SCALE", "1", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    TestMove command = {0};
    move(.01f, &command, 1);
    if (command.forward || command.side || !submitted_stereo) return 4;

    if (!draw_stereo(refdef)) return 5;
    headset_x = .01f;
    scope_time = 10;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (fabsf(command.forward) > .01f || fabsf(fabsf(command.side) - 40) > .01f) return 6;
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.forward || command.side) return 7;

    /* The renderer observes one frame without position tracking. Sven can build
       no movement commands at all during that interval. */
    if (!draw_stereo(refdef)) return 8;
    lost_poses = true;
    scope_time = 20;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 9;
    headset_x = .06f;
    lost_poses = false;
    scope_time = 30;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.forward || command.side) {
        fprintf(stderr, "Tracking recovery sent catch-up movement (%g, %g).\n", command.forward, command.side);
        return 10;
    }

    if (!draw_stereo(refdef) || fabsf(first_eye_y) > .01f) return 11;
    headset_x = .07f;
    scope_time = 40;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (fabsf(command.forward) > .01f || fabsf(fabsf(command.side) - 40) > .01f) return 12;

    TestRefdef menu = {.only_client_draw = 1};
    refdef(&menu);
    headset_x = .12f;
    scope_time = 50;
    vr_desktop_swap(window, swap);
    if (!submitted_panel || !draw_stereo(refdef)) return 13;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.forward || command.side) return 14;
    puts("Room-scale movement rebased after a tracking gap and a menu pause without replaying motion.");
    return 0;
}

static int test_digital_movement_tracking(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_QUICK_CROUCH_JUMP", "1", 1) ||
        setenv("SVENVR_GESTURE_USE", "0", 1) || setenv("SVENVR_PHYSICAL_CROUCH", "0", 1)) return 1;
    stereo_dropout = digital_movement_fixture = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;

    enum { Aim = 1, Grip = 2, Use = 1u << 5, Movement = SVENVR_IN_JUMP | SVENVR_IN_DUCK | Use };
    const struct {
        uint32_t tick;
        unsigned jump_poses, support_poses;
        bool jump_ready, jump, support;
        uint16_t expected;
    } steps[] = {
        {0, Grip, Aim, true, false, false, 0},
        {10, Grip, Aim, true, true, true, Movement},
        {50, Grip, Aim, false, true, false, 0},
        {60, Grip, Aim, true, true, false, 0},
        {70, Grip, Aim, true, false, false, 0},
        {100, Grip, Aim, true, true, false, SVENVR_IN_JUMP},
        {140, Grip, Aim, true, false, false, 0},
        {180, Grip, Aim, true, true, false, SVENVR_IN_DUCK},
        {205, 0, 0, true, true, true, 0},
    };
    vr_desktop_swap(window, swap);
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i) {
        scope_time = steps[i].tick;
        movement_jump_poses = steps[i].jump_poses;
        movement_support_poses = steps[i].support_poses;
        movement_jump_ready = steps[i].jump_ready;
        movement_jump = steps[i].jump;
        movement_support = steps[i].support;
        if (!draw_stereo(refdef)) return 3;
        vr_desktop_swap(window, swap);
        // Sven issues no movement command during this simulated action outage.
        if (!steps[i].jump_ready) continue;
        TestMove command = {0};
        move(.01f, &command, 1);
        if (!submitted_stereo || (command.buttons & Movement) != steps[i].expected) {
            fprintf(stderr, "Movement step %u produced buttons %#x, expected %#x\n",
                i, (unsigned)(command.buttons & Movement), (unsigned)steps[i].expected);
            return 4;
        }
    }
    puts("The remaining controller pose kept digital gameplay available, and a disabled jump action reset double-press timing.");
    return 0;
}

static int test_stereo_dropout(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "one-hand", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_FLASHLIGHT_REQUIRES_HEAD", "0", 1))
        return 1;
    stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    trigger = 1;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || submitted_panel) return 3;
    TestMove command = {0};
    move(.01f, &command, 1);
    if (!(command.buttons & 1)) return 3;

    fail_right = true;
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    if (submitted_stereo || submitted_panel || panel_captures) return 4;
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (!(command.buttons & 1)) return 5;

    fail_right = false;
    if (!draw_stereo(refdef)) return 6;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || submitted_panel || panel_captures) return 7;

    TestRefdef menu = {.only_client_draw = 1};
    refdef(&menu);
    vr_desktop_swap(window, swap);
    if (submitted_stereo || !submitted_panel || panel_captures != 1) return 8;
    puts("A late eye left the trigger active, then stereo recovered and the real menu still got a panel.");

    trigger = 0;
    if (!draw_stereo(refdef)) return 9;
    vr_desktop_swap(window, swap); /* Rearm after the menu frame. */
    offhand_secondary = true;
    if (!draw_stereo(refdef)) return 10;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.impulse != 100) return 11;

    if (!draw_stereo(refdef)) return 12;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.impulse) return 13;
    puts("The optional off-hand face button emitted one stock flashlight impulse in one-controller mode.");

    headset_x = .25f;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef) || fabsf(first_eye_y + 10) > .01f) return 14;
    headset_x = 1;
    origin_changed = true;
    trigger = 1;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & 1) return 15;
    if (!draw_stereo(refdef) || fabsf(first_eye_y) > .01f) return 16;
    origin_changed = false;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo) return 17;
    puts("A new OpenXR tracking origin reset the gameplay center and suppressed the held trigger.");
    return 0;
}

static int stock_client_data(void *data, float time) { (void)data; (void)time; return 1; }

static int stock_initialize(const void *engine, int version) { return engine && version == 7; }

static const void *trace_flashlight(float *start, float *end, int flags, int hull, int ignore)
{
    static struct { int flags[4]; float fraction; } trace;
    if (flags != 0 || hull != 2 || ignore != -1) return NULL;
    trace.fraction = fabsf(end[0] - start[0]) > 1000 ? .5f : 1;
    return &trace;
}

static int test_stock_flashlight(bool head, bool reverse)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HAND_MODEL", "0", 1) ||
        setenv("SVENVR_FLASHLIGHT_MODEL", "0", 1) ||
        setenv("SVENVR_HEAD_FLASHLIGHT", head ? "1" : "0", 1) ||
        setenv("SVENVR_REVERSE_FLASHLIGHT", reverse ? "1" : "0", 1)) return 1;
    stereo_dropout = scope_fixture = flashlight_fixture = flashlight_local = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)stock_initialize);
    int (*update)(void *, float) = vr_desktop_client_export("HUD_UpdateClientData", (void *)stock_client_data);
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    const void *engine[140] = {[59] = trace_flashlight};
    if (!refdef || !initialize || !update || !disconnect || !initialize(engine, 7)) return 2;

    static VrEngineLight worlds[VrEngineLightCount], entities[VrEngineLightCount];
    const VrEngineLight world = {.radius = 80, .expires = 1.2f, .key = 1};
    const VrEngineLight entity = {.radius = 128, .expires = 1.2f, .key = 65};
    VrEngineLight *world_slot = &worlds[3], *entity_slot = &entities[7];
    double time = 1;
    vr_desktop_set_stock_flashlight(&world_slot, &entity_slot, worlds, entities, &time);
    *world_slot = world;
    *entity_slot = entity;
    vr_desktop_swap(window, swap);
    float x = (head ? 0 : 16) + (reverse ? -1000 : 1000), y = head ? 0 : -10;
    if (!draw_stereo(refdef) || fabsf(world_slot->origin[0] - x) > .01f ||
        fabsf(world_slot->origin[1] - y) > .01f || world_slot->color[0] != 63 ||
        fabsf(entity_slot->origin[0] - ((head ? 0 : 16) + (reverse ? -18 : 18))) > .01f) return 3;
    vr_desktop_swap(window, swap);
    if (memcmp(world_slot, &world, sizeof(world)) || memcmp(entity_slot, &entity, sizeof(entity))) return 4;

    float client_data[8] = {[7] = 40};
    if (!update(client_data, .01f) || !draw_stereo(refdef) ||
        fabsf(world_slot->origin[0] - x) > .01f) return 9;
    vr_desktop_swap(window, swap);
    if (!scope_captured || memcmp(world_slot, &world, sizeof(world))) return 10;

    if (!draw_stereo(refdef) || fabsf(world_slot->origin[0] - x) > .01f) return 11;
    disconnect();
    if (stock_disconnects != 1 || memcmp(world_slot, &world, sizeof(world)) ||
        memcmp(entity_slot, &entity, sizeof(entity))) return 12;
    vr_desktop_swap(window, swap);

    flashlight_local = false;
    if (!draw_stereo(refdef) || memcmp(world_slot, &world, sizeof(world))) return 5;
    vr_desktop_swap(window, swap);
    flashlight_local = true;
    world_slot = &entities[7];
    if (!draw_stereo(refdef) || memcmp(entity_slot, &entity, sizeof(entity))) return 6;
    vr_desktop_swap(window, swap);

    world_slot = &worlds[3];
    if (!draw_stereo(refdef)) return 7;
    /* Sven can reuse a light after a view callback. Leave its newer data alone. */
    world_slot->origin[0] = 56;
    world_slot->key = 2;
    vr_desktop_swap(window, swap);
    if (world_slot->origin[0] != 56 || world_slot->key != 2 || memcmp(entity_slot, &entity, sizeof(entity))) return 8;
    vr_desktop_set_stock_flashlight(NULL, NULL, NULL, NULL, NULL);
    puts("The flashlight followed its selected VR pose and restored only the local stock lights it changed.");
    return 0;
}

static int stock_hud(float time, int intermission)
{
    (void)time;
    (void)intermission;
    ++stock_hud_calls;
    return 1;
}

int vr_capture_hud(VrSession *vr, int width, int height, int (*redraw)(float, int),
    float time, int intermission)
{
    if (width != 640 || height != 480 || !vr->captured_hud) return 0;
    ++hud_captures;
    return redraw(time, intermission);
}

static int test_gl_wrist_hud(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1)) return 1;
    stereo_dropout = scope_fixture = true;
    hud_layers = 2;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    int (*hud)(float, int) = vr_desktop_client_export("HUD_Redraw", (void *)stock_hud);
    int (*update)(void *, float) = vr_desktop_client_export("HUD_UpdateClientData", (void *)stock_client_data);
    if (!refdef || !hud || !update) return 2;

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef) || !hud(0, 0) || hud_captures != 1 || stock_hud_calls != 1) return 3;
    vr_desktop_swap(window, swap);
    float client_data[8] = {[7] = 40};
    if (!update(client_data, .01f) || !draw_stereo(refdef) || !hud(0, 0) ||
        hud_captures != 1 || stock_hud_calls != 2) return 4;
    vr_desktop_swap(window, swap);
    if (!scope_captured || !submitted_stereo) return 5;

    hud_layers = 3;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef) || !hud(0, 0) || hud_captures != 2 || stock_hud_calls != 3) return 6;
    vr_desktop_swap(window, swap);
    TestRefdef menu = {.only_client_draw = 1};
    refdef(&menu);
    if (!hud(0, 0) || hud_captures != 2 || stock_hud_calls != 4) return 7;
    puts("OpenGL HUD capture left stock menus alone and reserved the last available layer for the scope.");
    return 0;
}

static int test_walk_heading(bool alt2)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HANDEDNESS", "right", 1) ||
        setenv("SVENVR_MOVE_DIRECTION", "hand", 1) ||
        setenv("SVENVR_CONTROLS", alt2 ? "alt2" : "default", 1)) return 1;
    walk_fixture = stereo_dropout = true;
    walk_fixture_hand = alt2 ? 1 : 0;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo) return 3;

    headset_turned = true;
    if (!draw_stereo(refdef)) return 4;
    vr_desktop_swap(window, swap);
    TestMove command = {0};
    move(.01f, &command, 1);
    if (fabsf(command.forward - 240) > .01f || fabsf(command.side) > .01f) return 4;

    walk_aim = false;
    trigger = alt2 ? 1 : 0;
    if (!draw_stereo(refdef)) return 5;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (fabsf(command.forward) > .01f || fabsf(command.side + 240) > .01f ||
        (command.buttons & 1u)) return 6;

    walk_grip = false;
    if (!draw_stereo(refdef)) return 7;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.forward || command.side) return 8;

    walk_aim = true;
    if (!draw_stereo(refdef)) return 9;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (fabsf(command.forward - 240) > .01f || fabsf(command.side) > .01f ||
        (command.buttons & 1u)) return 10;
    puts("Hand-relative walking followed the head during aim loss and stopped when the movement hand lost both poses.");
    return 0;
}

static int print_swim_commands(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HANDEDNESS", "right", 1) ||
        setenv("SVENVR_MOVE_DIRECTION", "head", 1) || setenv("SVENVR_ROOM_SCALE", "0", 1) ||
        setenv("SVENVR_CONTROLS", "default", 1) || setenv("SVENVR_SWIM_LOOK", "1", 1)) return 1;
    swim_fixture = walk_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;

    const float head_pitch[] = {1, 1, -1, 1};
    const float weapon_pitch[] = {1, -1, -1, 1};
    puts("void RunSwimCommand(CBasePlayer@ bot, uint trial) {");
    for (unsigned i = 0; i < sizeof(head_pitch) / sizeof(head_pitch[0]); ++i) {
        swim_head_pitch = head_pitch[i];
        swim_weapon_pitch = weapon_pitch[i];
        swim_duck = i == 3;
        walk_grip = !swim_duck; /* The crouch button still has tracked aim. */
        vr_desktop_swap(window, swap);
        if (!draw_stereo(refdef)) return 4;
        TestMove cmd = {0};
        move(.05f, &cmd, 1);
        if (!(fabsf(cmd.angles[0] - 30 * weapon_pitch[i]) < .01f) ||
            ((cmd.buttons & SVENVR_IN_DUCK) != 0) != swim_duck ||
            !isfinite(cmd.angles[1]) || !isfinite(cmd.angles[2]) || !isfinite(cmd.forward) ||
            !isfinite(cmd.side) || !isfinite(cmd.up)) {
            fprintf(stderr, "Swim command %u had angles %.2f %.2f %.2f, movement %.2f %.2f %.2f, buttons %u\n",
                i, cmd.angles[0], cmd.angles[1], cmd.angles[2],
                cmd.forward, cmd.side, cmd.up, (unsigned)cmd.buttons);
            return 5;
        }
        printf("    if (trial == %u) g_EngineFuncs.RunPlayerMove(bot.edict(), "
            "Vector(%.6ff, %.6ff, %.6ff), %.6ff, %.6ff, %.6ff, %u, 0, 50);\n",
            i, cmd.angles[0], cmd.angles[1], cmd.angles[2],
            cmd.forward, cmd.side, cmd.up, (unsigned)cmd.buttons);
    }
    puts("}");
    return 0;
}

static int test_menu_drag(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HANDEDNESS", "right", 1) ||
        setenv("SVENVR_PANEL_WIDTH", "2", 1) || setenv("SVENVR_PANEL_FOLLOW_HEAD", "0", 1))
        return 1;
    menu_drag_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    menu_trigger[0] = 1;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    if (menu_button_count != 1 || menu_buttons[0].type != SDL_MOUSEBUTTONDOWN ||
        menu_buttons[0].x != 160 || menu_haptic_count != 1) return 2;
    XrPath first_haptic = menu_haptic_hand;

    menu_x[0] = 2;
    menu_trigger[0] = 0;
    menu_x[1] = .5f;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    if (menu_button_count != 2 || menu_buttons[1].type != SDL_MOUSEBUTTONUP ||
        menu_buttons[1].x != 639) return 3;
    if (first_haptic != 1) return 4;

    vr_desktop_swap(window, swap);
    menu_trigger[1] = 1;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    if (menu_button_count != 3 || menu_buttons[2].type != SDL_MOUSEBUTTONDOWN ||
        menu_buttons[2].x != 480 || menu_haptic_count != 2 || menu_haptic_hand != 2) return 5;
    menu_x[0] = -.5f;
    menu_trigger[0] = 1;
    menu_x[1] = NAN;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    if (menu_button_count != 4 || menu_buttons[3].type != SDL_MOUSEBUTTONUP ||
        menu_buttons[3].x != 480 || menu_haptic_count != 2) return 6;
    puts("The menu preserved the edge release, pulsed the clicking hand, and ended a drag on tracking loss.");
    return 0;
}

static void modal_stock_move(float time, void *cmd, int active)
{
    (void)time;
    (void)active;
    if (modal_mouse_down) ((TestMove *)cmd)->buttons |= 1u;
}

static int test_stock_modal(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1)) return 1;
    modal_fixture = menu_drag_fixture = stereo_dropout = true;
    menu_x[0] = 3;
    menu_x[1] = 0;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)modal_stock_move);
    if (!refdef || !move) return 2;
    vr_desktop_swap(window, swap);

    /* Welcome dialog takes the cursor before Sven ever enters relative mode. */
    TestRefdef camera = {.max_clients = 4, .view_entity = 1};
    refdef(&camera);
    vr_desktop_swap(window, swap);
    if (camera.next_view || submitted_stereo || !submitted_panel) return 3;
    menu_trigger[1] = 1;
    vr_desktop_swap(window, swap);
    vr_desktop_swap(window, swap);
    if (menu_button_count != 1 || menu_buttons[0].type != SDL_MOUSEBUTTONDOWN) return 4;
    modal_relative = true;
    if (!draw_stereo(refdef)) return 5;
    TestMove command = {0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 6;
    vr_desktop_swap(window, swap);
    if (menu_button_count != 2 || menu_buttons[1].type != SDL_MOUSEBUTTONUP) return 7;
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 8;

    menu_trigger[1] = 0;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 9;
    vr_desktop_swap(window, swap);
    menu_trigger[1] = 1;
    vr_desktop_swap(window, swap);

    /* A second modal appears after refdef. It still owns the trigger if its panel drops. */
    if (!draw_stereo(refdef)) return 10;
    modal_relative = false;
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 11;
    vr_desktop_swap(window, swap);
    modal_fail_capture = true;
    camera = (TestRefdef){.max_clients = 4, .view_entity = 1};
    refdef(&camera);
    vr_desktop_swap(window, swap);
    if (camera.next_view || submitted_panel) return 12;
    modal_relative = true;
    if (!draw_stereo(refdef)) return 13;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 14;

    menu_trigger[1] = 0;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 15;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 15;
    menu_trigger[1] = 1;
    if (!draw_stereo(refdef)) return 15;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (!(command.buttons & 1u)) return 16;
    puts("The initial welcome dialog claimed the trigger, a late modal blocked attack through a dropped panel, and a new press fired after release.");
    return 0;
}

static int test_scope_release(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_SCOPE_PROXIMITY", "1", 1))
        return 1;
    scope_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    int (*update)(void *, float) = vr_desktop_client_export("HUD_UpdateClientData", (void *)stock_client_data);
    if (!refdef || !move || !update) return 2;

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo) return 3;
    TestMove command = {0};
    move(.01f, &command, 1); /* Observe neutral grip before rising into a brace. */

    dominant_depth = -.26f;
    support_squeeze = 1;
    scope_time = 100;
    if (!draw_stereo(refdef)) return 4;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    const uint16_t secondary_attack = 1u << 11;
    if (!(command.buttons & secondary_attack)) return 5;

    float client_data[8] = {[7] = 40};
    if (!update(client_data, .01f) || client_data[7] != 90 || !draw_stereo(refdef)) return 6;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || !scope_captured) return 7;
    command = (TestMove){0};
    move(.01f, &command, 1); /* Sven acknowledged the zoom. */

    lost_poses = true;
    support_squeeze = NAN;
    scope_time = 701;
    if (!draw_stereo(refdef)) return 8;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & secondary_attack) return 9;

    support_squeeze = 0;
    if (!draw_stereo(refdef)) return 10;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (!(command.buttons & secondary_attack)) return 11;
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.buttons & secondary_attack) return 12;
    client_data[7] = 90;
    scope_captured = false;
    if (!update(client_data, .01f) || !draw_stereo(refdef)) return 13;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || scope_captured) return 14;
    puts("A real off-hand grip release sent one stock zoom-out command without tracked poses.");

    client_data[7] = 20;
    if (!update(client_data, .01f) || !draw_stereo(refdef)) return 15;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || !scope_captured) return 16;
    scope_weapon = 2;
    for (float residual = 40; residual <= 60; residual += 20) {
        client_data[7] = residual;
        scope_captured = false;
        if (!update(client_data, .01f) || client_data[7] != 90 || !draw_stereo(refdef)) return 17;
        vr_desktop_swap(window, swap);
        if (!submitted_stereo || scope_captured) return 18;
    }

    /* A fresh connection can begin with the same FOV as the last one. */
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    if (!disconnect) return 19;
    disconnect();
    scope_weapon = 6;
    client_data[7] = 60;
    if (!update(client_data, .01f) || !draw_stereo(refdef)) return 20;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || !scope_captured) return 21;
    puts("Switching weapons kept the peripheral stereo views wide, and a new connection could zoom on its first FOV.");
    return 0;
}

static int chat_initialize(const void *engine, int version) { return engine && version == 7; }

static void pose_status(TestStatus *status)
{
    *status = (TestStatus){.connected = true, .remote.type = 1};
}

static int pose_command(const char *command)
{
    if (!strcmp(command, ".svenvrpose stop")) ++pose_stops;
    else if (sscanf(command, ".svenvrpose 4 %d", &pose_mask) == 1) ++pose_samples;
    return 1;
}

static unsigned ladder_probes;

static int ladder_command(const char *command)
{
    if (!strcmp(command, SVENVR_LADDER_PROBE)) ++ladder_probes;
    return 1;
}

static float predicted_climb[3];

static float ladder_model_trace(void *entity, float *start, float *end, void *trace)
{
    (void)entity;
    (void)start;
    (void)end;
    float fraction = .5f;
    memcpy((unsigned char *)trace + LadderTraceFraction, &fraction, sizeof(fraction));
    return fraction;
}

static void stock_player_move(void *movement, int server)
{
    (void)server;
    unsigned char *data = movement;
    VrLadderTrace trace_model;
    memcpy(&trace_model, data + LadderModelTrace, sizeof(trace_model));
    float end[3] = {0};
    unsigned char trace[LadderTraceFraction + sizeof(float)] = {0};
    trace_model(data + LadderEntities, (float *)(data + LadderOrigin), end, trace);
    memcpy(predicted_climb, data + LadderAngles, sizeof(predicted_climb));
}

static bool test_ladder_prediction(void (*predict)(void *, int), const TestMove *command, const float climb[3])
{
    static _Alignas(float) unsigned char movement[LadderModelTrace + sizeof(VrLadderTrace)];
    const uint32_t count = 1;
    const int32_t type = LadderMovementFly, skin = LadderBrushContents;
    VrLadderTrace trace_model = ladder_model_trace, restored;
    memcpy(movement + LadderEntityCount, &count, sizeof(count));
    memcpy(movement + LadderMoveType, &type, sizeof(type));
    memcpy(movement + LadderEntities + LadderEntitySkin, &skin, sizeof(skin));
    memcpy(movement + LadderModelTrace, &trace_model, sizeof(trace_model));
    memcpy(movement + LadderAngles, command->angles, sizeof(command->angles));
    memcpy(movement + LadderCmdButtons, &command->buttons, sizeof(command->buttons));
    memcpy(movement + LadderCmdMarker, &command->impact_index, sizeof(command->impact_index));
    memcpy(movement + LadderCmdData, command->impact_position, sizeof(command->impact_position));
    predict(movement, 0);
    memcpy(&restored, movement + LadderModelTrace, sizeof(restored));
    return !memcmp(predicted_climb, climb, sizeof(predicted_climb)) &&
        !memcmp(movement + LadderAngles, command->angles, sizeof(command->angles)) && restored == trace_model;
}

static int test_ladder_command(bool hand)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HANDEDNESS", "right", 1) ||
        setenv("SVENVR_CONTROLS", "default", 1) || setenv("SVENVR_MOVE_DIRECTION", "head", 1) ||
        setenv("SVENVR_LADDER_AIM", hand ? "hand" : "head", 1) ||
        setenv("SVENVR_POSE_SERVER", "loopback", 1)) return 1;
    walk_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    static const TestNetApi network = {.status = pose_status};
    const void *engine[134] = {[86] = &network, [97] = (void *)ladder_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    void (*predict)(void *, int) = vr_desktop_client_export("HUD_PlayerMove", (void *)stock_player_move);
    if (!initialize || !refdef || !move || predict == stock_player_move || !initialize(engine, 7)) return 2;
    vr_pose_net_accept_capability(scope_time, 4);
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    ladder_pose_active = true;
    vr_desktop_swap(window, swap);

    TestMove command = {0};
    move(.01f, &command, 1);
    if (ladder_probes != 1 || command.impact_index || !(command.buttons & (1 << 3))) return 4;
    vr_pose_net_accept_ladder(scope_time);
    command = (TestMove){0};
    move(.01f, &command, 1);
    float climb[3];
    if (command.impact_index != SVENVR_LADDER_MARKER ||
        !vr_ladder_unpack(command.impact_position, climb) ||
        fabsf(climb[0] - (hand ? -30.f : 0.f)) > .01f || fabsf(climb[1] - 180) > .01f ||
        fabsf(command.angles[0]) > .01f || fabsf(command.angles[1]) > .01f) {
        fprintf(stderr, "Ladder sample: marker %d, packed %.3f %.3f, weapon %.3f %.3f\n",
            command.impact_index, command.impact_position[0], command.impact_position[1],
            command.angles[0], command.angles[1]);
        return 5;
    }
    if (!test_ladder_prediction(predict, &command, climb)) return 8;
    printf("SVENVR_LADDER_COMMAND %d %.3f %.3f %.3f\n", command.impact_index,
        command.impact_position[0], command.impact_position[1], command.impact_position[2]);

    head_orientation_lost = !hand;
    walk_aim = !hand;
    if (!draw_stereo(refdef)) return 6;
    vr_desktop_swap(window, swap);
    command = (TestMove){0};
    move(.01f, &command, 1);
    if (command.impact_index || !(command.buttons & (1 << 3))) {
        fprintf(stderr, "Ladder command during steering-tracking loss: %d\n", command.impact_index);
        return 7;
    }
    return 0;
}

static int test_pose_head_tracking_gap(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_ROOM_SCALE", "0", 1) ||
        setenv("SVENVR_POSE_SERVER", "loopback", 1)) return 1;
    room_scale_fixture = stereo_dropout = true;
    static const TestNetApi network = {.status = pose_status};
    const void *engine[134] = {[86] = &network, [97] = (void *)pose_command};
    SDL_Window *window = (SDL_Window *)&first_window;
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(engine, 7)) return 2;
    vr_pose_net_accept_capability(scope_time, 4);

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    TestMove command = {0};
    move(.01f, &command, 1);
    if (!submitted_stereo || pose_samples != 1 || pose_stops || pose_mask != 3) return 4;

    if (!draw_stereo(refdef)) return 5;
    head_orientation_lost = true;
    scope_time = 90;
    vr_desktop_swap(window, swap);
    // Stop on tracking loss even if Sven builds no movement command.
    if (!submitted_stereo || pose_stops != 1 || pose_samples != 1) return 6;
    scope_time = 210;
    move(.01f, &command, 1);
    if (pose_samples != 1 || pose_stops != 1) return 7;

    // Orientation can recover while position tracking still has no live sample.
    if (!draw_stereo(refdef)) return 8;
    head_orientation_lost = false;
    lost_poses = true;
    scope_time = 214;
    vr_desktop_swap(window, swap);
    move(.01f, &command, 1);
    if (!submitted_stereo || pose_samples != 2 || pose_mask != 0 || pose_stops != 1) return 9;

    if (!draw_stereo(refdef)) return 10;
    lost_poses = false;
    scope_time = 310;
    vr_desktop_swap(window, swap);
    move(.01f, &command, 1);
    if (!submitted_stereo || pose_samples != 3 || pose_mask != 3 || pose_stops != 1) return 11;
    scope_time = 430;
    vr_desktop_swap(window, swap); /* Loading screen with no view or movement callback. */
    if (pose_samples != 3 || pose_stops != 2) {
        fprintf(stderr, "Loading screen kept the avatar live: %u poses, %u stops\n", pose_samples, pose_stops);
        return 12;
    }

    scope_time = 530;
    if (!draw_stereo(refdef)) return 13;
    vr_desktop_swap(window, swap);
    move(.01f, &command, 1);
    if (!submitted_stereo || pose_samples != 4 || pose_mask != 3 || pose_stops != 2) return 14;
    scope_time = 650;
    if (!draw_stereo(refdef)) return 15;
    frame_unavailable = true;
    vr_desktop_swap(window, swap);
    if (pose_samples != 4 || pose_stops != 3) {
        fprintf(stderr, "Missing OpenXR frame kept the avatar live: %u poses, %u stops\n",
            pose_samples, pose_stops);
        return 16;
    }
    frame_unavailable = false;
    TestRefdef camera = {.max_clients = 4, .view_entity = 1};
    refdef(&camera);
    scope_time = 660;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 17;
    scope_time = 775;
    vr_desktop_swap(window, swap);
    if (pose_samples != 4 || pose_stops != 4) {
        fprintf(stderr, "The pose stop was not retried after rendering resumed: %u poses, %u stops\n",
            pose_samples, pose_stops);
        return 18;
    }

    scope_time = 860;
    move(.01f, &command, 1);
    if (pose_samples != 5 || pose_stops != 4 || pose_mask != 3) return 19;
    if (!draw_stereo(refdef)) return 20;
    frame_hidden = true;
    scope_time = 950;
    vr_desktop_swap(window, swap);
    if (pose_samples != 5 || pose_stops != 5) return 21;

    puts("Avatar tracking recovered after orientation loss and loading, and stopped during missing OpenXR frames.");
    return 0;
}

static int backpack_server_command(const char *command)
{
    if (!strcmp(command, backpack_classname) || (grid_fixture && !strcmp(command, grid_last_weapon))) ++backpack_draws;
    else ++backpack_wrong_commands;
    return 1;
}

static int test_weapon_grid(bool left_handed, bool alt)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", alt ? "alt" : "default", 1) ||
        setenv("SVENVR_WEAPON_GRID", "1", 1) || setenv("SVENVR_HANDEDNESS", left_handed ? "left" : "right", 1))
        return 1;
    const void *symbols[134] = {[19] = (void *)backpack_server_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(symbols, 7)) return 2;
    static struct {
        unsigned char records[SvenWeaponRecords][SvenWeaponRecordSize];
        uint32_t slots[SvenWeaponSlots][SvenWeaponPositions];
    } weapons;
    for (unsigned i = 0; i <= VrGridPageSize; ++i) {
        uint32_t id = 42 + i;
        char *name = (char *)weapons.records[id];
        if (!i) strcpy(name, backpack_classname);
        else snprintf(name, SvenWeaponNameLength, "weapon_grid_%u", id);
        memcpy(weapons.records[id] + 0x9c, &id, sizeof(id));
        weapons.slots[0][i] = (uint32_t)(uintptr_t)weapons.records[id];
    }
    uint32_t first = weapons.slots[0][0];
    vr_desktop_set_weapon_slots(weapons.slots);
    stereo_dropout = grid_fixture = true;
    grid_alt = alt;
    grid_support = left_handed ? 1 : 0;
    SDL_Window *window = (SDL_Window *)&first_window;
    vr_desktop_swap(window, swap);
    static const struct {
        bool button, grip, accepted, miss, owns, fire;
        float axis;
        unsigned selected, hover, page;
    } steps[] = {
        {false, true,  true, false, true,  false,  0,  0,  0, 0},
        {true,  true,  true, false, true,  true,   0,  0,  0, 0},
        {false, true,  true, false, true,  true,   0, 42,  1, 0},
        {false, true,  true, false, true,  true,   0,  0,  1, 0},
        {true,  true,  false,false, true,  false,  0,  0,  1, 0},
        {false, true,  false,false, true,  false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false,  0,  0,  1, 0},
        {false, true,  true, true,  true,  false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false,  0,  0,  1, 0},
        {false, true,  true, false, false, false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false,  0,  0,  1, 0},
        {true,  false, true, false, true,  false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false,  0,  0,  1, 0},
        {false, true,  true, false, true,  false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false,  0,  0,  1, 0},
        {true,  true,  true, false, true,  false, -1,  0,  1, 0},
        {true,  true,  true, false, true,  false, -1,  0, 13, 1},
        {false, true,  true, false, true,  false,  0, 54, 13, 1},
    };
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i) {
        grid_button = steps[i].button;
        grid_grip = steps[i].grip ? 1 : 0;
        grid_accept = steps[i].accepted;
        grid_miss = steps[i].miss;
        grid_axis = steps[i].axis;
        trigger = steps[i].fire ? 1 : 0;
        scope_time = i * 20;
        weapons.slots[0][0] = steps[i].owns ? first : 0;
        if (!draw_stereo(refdef)) return 3;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        move(.01f, &command, 1);
        if (command.weapon != steps[i].selected || command.buttons & (1u | 1u << 2) ||
            grid_hover != steps[i].hover || grid_page != steps[i].page || backpack_wrong_commands) {
            fprintf(stderr, "Grid step %u: selected %u, buttons %#x, hover %u, page %u, grid frames %u.\n",
                i, command.weapon, command.buttons, grid_hover, grid_page, grid_frames);
            return 4;
        }
    }
    if (backpack_draws != 2 || grid_frames != 8) return 5;
    puts("Weapon grid selected two visible tiles and canceled hidden, missed, dropped, and released-grip choices.");
    return 0;
}

static float actions_view[3];
static char actions_command[64];
static unsigned actions_commands;
static TestMove actions_move;
static void (*actions_refdef)(void *);
static void (*actions_create_move)(float, void *, int);
static void get_actions_view(float *angles) { memcpy(angles, actions_view, sizeof(actions_view)); }
static void set_actions_view(float *angles) { memcpy(actions_view, angles, sizeof(actions_view)); }
static void actions_stock_refdef(void *camera) { memcpy((char *)camera + 0x80, actions_view, sizeof(actions_view)); }
static void actions_stock_move(float time, void *cmd, int active)
{
    (void)time; (void)active;
    memcpy(((TestMove *)cmd)->angles, actions_view, sizeof(actions_view));
}
static int actions_client_command(const char *command)
{
    if (*command == '-') return 1;
    snprintf(actions_command, sizeof(actions_command), "%s", command);
    ++actions_commands;
    return 1;
}
static void stock_transfer(void *a, const void *b, void *c, const void *d, void *e, const void *f)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
}

static bool actions_gripless;

static bool actions_frame(Uint32 elapsed)
{
    if (actions_gripless) pico_g3_hand.trigger = trigger;
    scope_time += elapsed;
    if (!draw_stereo(actions_refdef)) return false;
    vr_desktop_swap((SDL_Window *)&first_window, swap);
    actions_move = (TestMove){0};
    actions_create_move(.01f, &actions_move, 1);
    return true;
}

/* Open the panel, page down, and point at a tile. */
static bool open_actions(unsigned page, unsigned column, unsigned row)
{
    grid_button = false;
    grid_grip = actions_squeeze = 1;
    if (!actions_solo) actions_squeeze = 0;
    grid_axis = 0;
    grid_x = ((float)column - 1) / 3;
    grid_y = .5f - (32 + 76*((float)row + .5f)) / VrGridHeight;
    if (actions_gripless) {
        pico_g3_hand.menu = pico_g3_hand.stick_active = true;
        pico_g3_hand.stick = (XrVector2f){0};
        if (!actions_frame(20)) return false;
        pico_g3_hand.stick = (XrVector2f){.7f, -.7f};
        if (!actions_frame(20)) return false;
        pico_g3_hand.stick = (XrVector2f){0};
    }
    if (!actions_frame(20)) return false;
    grid_button = true;
    if (!actions_frame(20) || !actions_frame(450)) return false;
    for (unsigned i = 0; i < page; ++i) {
        grid_axis = -1;
        if (!actions_frame(20)) return false;
        grid_axis = 0;
        if (!actions_frame(20)) return false;
    }
    return actions_frame(20) && grid_page == page && grid_hover == page*VrGridPageSize + row*3 + column + 1;
}

static bool choose_action(void)
{
    if (actions_solo) trigger = 1;
    else grid_button = false;
    if (!actions_frame(20)) return false;
    grid_button = false;
    trigger = grid_grip = actions_squeeze = 0;
    pico_g3_hand.menu = false;
    return actions_frame(20);
}

static bool yaw_is(float yaw, float expected) { return fabsf(remainderf(yaw - expected, 360)) < .1f; }

static int test_sven_actions(bool solo, bool gripless)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) || setenv("SVENVR_TURN", "snap", 1) ||
        setenv("SVENVR_TURN_ANGLE", "30", 1) || setenv("SVENVR_VULKAN_WORLD", "0", 1) ||
        setenv("SVENVR_CONTROLS", solo ? "one-hand" : "default", 1) || setenv("SVENVR_WEAPON_GRID", "1", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1)) return 1;
    const void *symbols[134] = {[19] = (void *)actions_client_command, [20] = (void *)actions_client_command,
        [34] = (void *)get_actions_view, [35] = (void *)set_actions_view};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    actions_refdef = vr_desktop_client_export("V_CalcRefdef", (void *)actions_stock_refdef);
    actions_create_move = vr_desktop_client_export("CL_CreateMove", (void *)actions_stock_move);
    if (!initialize || !actions_refdef || !actions_create_move || !initialize(symbols, 7)) return 2;
    stereo_dropout = grid_fixture = actions_fixture = true;
    actions_solo = solo;
    actions_gripless = pico_g3_fixture = gripless;
    pico_g3_hand = (VrHand){.aim_valid = true, .aim.orientation.w = 1, .stick_active = true,
        .buttons_ready = 1u << VR_MENU | 1u << VR_STICK_CLICK};
    vr_desktop_swap((SDL_Window *)&first_window, swap);

    /* A dead player holds no weapon and can still call a medic. */
    if (!actions_frame(20) || !actions_frame(20) || !open_actions(0, 0, 0)) return 3;
    if (actions_commands || !choose_action() || actions_commands != 1 || strcmp(actions_command, "medic")) return 4;
    if (actions_move.buttons & 1u) return 5;

    /* An open text menu comes first and only offers the choices the server allows. */
    menu_fixture = 1u << 1;
    if (!open_actions(0, 1, 0) || !choose_action() || strcmp(actions_command, "slot2") || menu_fixture) return 6;

    /* An order that needs a target waits for the trigger and does not fire the weapon. */
    actions_alive = true;
    unsigned before = actions_commands;
    if (!open_actions(0, 0, 3) || !choose_action() || actions_commands != before) return 7;
    trigger = 1;
    if (!actions_frame(20) || strcmp(actions_command, "npc_moveto") || actions_move.buttons & 1u ||
        !actions_frame(20) || actions_move.buttons & 1u || actions_commands != before + 1) return 8;
    trigger = 0;
    if (!actions_frame(20)) return 9;
    if (!open_actions(0, 2, 0) || !choose_action()) return 10;
    trigger = 1;
    if (!actions_frame(20) || (actions_move.buttons & (1u | 1u << 14)) != 1u << 14 || !actions_frame(150) ||
        actions_move.buttons & (1u | 1u << 14)) return 11;
    trigger = 0;
    if (!actions_frame(20)) return 12;
    /* Votes and team messages use the text of Sven's command menu. */
    if (!open_actions(1, 1, 2) || !choose_action() || strcmp(actions_command, "voteclassicmode") ||
        !open_actions(1, 2, 2) || !choose_action() || strcmp(actions_command, "votesurvivalmode") ||
        !open_actions(2, 0, 0) || !choose_action() || strcmp(actions_command, "say Need backup!")) return 24;
    /* Suicide waits for a trigger pull, and a forgotten order expires. */
    before = actions_commands;
    if (!open_actions(1, 0, 3) || !choose_action() || !actions_frame(10000)) return 25;
    trigger = 1;
    if (!actions_frame(20) || actions_commands != before) return 26;
    trigger = 0;
    if (!actions_frame(20) || !open_actions(1, 0, 3) || !choose_action() || actions_commands != before) return 27;
    trigger = 1;
    if (!actions_frame(20) || strcmp(actions_command, "kill")) return 28;
    trigger = 0;
    if (!actions_frame(20)) return 29;
    if (solo) {
        puts("One-controller play reached Sven's commands, a numbered menu, an NPC order and tertiary fire.");
        return 0;
    }

    actions_squeeze = 1;
    if (!actions_frame(20) || !actions_frame(250)) return 13;
    actions_secondary = true;
    if (!actions_frame(20) || (actions_move.buttons & (1u << 11 | 1u << 14)) != 1u << 14) return 14;
    actions_squeeze = 0;
    if (!actions_frame(20) || (actions_move.buttons & (1u << 11 | 1u << 14)) != 1u << 11) return 15;
    actions_secondary = false;

    /* A stick turn lives in the engine yaw, so a teleport replaces it. */
    actions_turn = 1;
    if (!actions_frame(20) || !yaw_is(actions_view[1], -30)) return 16;
    actions_turn = 0;
    if (!actions_frame(20) || !yaw_is(first_eye_yaw, -30)) return 17;
    actions_turned = true;
    if (!actions_frame(20) || !actions_frame(20) || !yaw_is(first_eye_yaw, 60)) return 18;
    actions_view[1] = 120;
    if (!actions_frame(20) || !actions_frame(20) || !yaw_is(first_eye_yaw, 120)) {
        fprintf(stderr, "After a teleport to yaw 120 the headset faced %.1f.\n", first_eye_yaw);
        return 19;
    }
    actions_view[1] = 123;
    if (!actions_frame(20) || !actions_frame(20) || !yaw_is(first_eye_yaw, 123)) return 20;

    if (sizeof(void *) == 4) {
        void (*transfer)(void *, const void *, void *, const void *, void *, const void *) =
            vr_desktop_client_export("HUD_TxferPredictionData", (void *)stock_transfer);
        unsigned char client[0x200] = {0};
        int mode = 3;
        memcpy(client + 0x18c, &mode, sizeof(mode));
        transfer(NULL, NULL, NULL, client, NULL, NULL);
        actions_view[1] = 0;
        if (!actions_frame(20) || !yaw_is(first_eye_yaw, 123) || !yaw_is(actions_move.angles[1], 123)) return 21;
        actions_turned = false;
        if (!actions_frame(20) || !actions_frame(20) || !yaw_is(actions_move.angles[1], 33)) {
            fprintf(stderr, "A roaming observer flew toward yaw %.1f with the view at %.1f.\n",
                actions_move.angles[1], first_eye_yaw);
            return 22;
        }
        mode = 1;
        actions_turned = true;
        memcpy(client + 0x18c, &mode, sizeof(mode));
        transfer(NULL, NULL, NULL, client, NULL, NULL);
        if (!actions_frame(20) || !yaw_is(actions_move.angles[1], 123) || actions_move.angles[0]) return 23;
    }
    puts("Sven's commands, numbered menus, NPC orders, tertiary fire, teleports and spectating followed the player.");
    return 0;
}

static int backpack_client_command(const char *command)
{
    if (!strcmp(command, "lastinv")) ++backpack_returns;
    else ++backpack_wrong_commands;
    return 1;
}

static int test_backpack_inventory(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_BACKPACK_WEAPON", backpack_classname, 1))
        return 1;
    const void *symbols[134] = {[19] = (void *)backpack_server_command, [20] = (void *)backpack_client_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(symbols, 7)) return 2;
    static struct {
        unsigned char records[SvenWeaponRecords][SvenWeaponRecordSize];
        uint32_t slots[SvenWeaponSlots][SvenWeaponPositions];
    } weapons;
    enum { CustomId = 42, PistolId = 2 };
    memcpy(weapons.records[CustomId], backpack_classname, sizeof(backpack_classname));
    memcpy(weapons.records[CustomId] + 0x9c, &(uint32_t){CustomId}, 4);
    uint32_t custom_record = (uint32_t)(uintptr_t)weapons.records[CustomId];
    vr_desktop_set_weapon_slots(weapons.slots);
    stereo_dropout = backpack_fixture = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    vr_desktop_swap(window, swap);
    static const struct {
        bool holding, owns;
        int active;
        unsigned draws, returns;
    } steps[] = {
        {false, false, PistolId, 0, 0}, {true, false, PistolId, 0, 0},
        {true, true, PistolId, 0, 0}, {false, true, PistolId, 0, 0},
        {true, true, PistolId, 1, 0}, {true, true, CustomId, 1, 0},
        {false, true, CustomId, 1, 1}, {false, true, PistolId, 1, 1},
        {true, true, PistolId, 2, 1}, {true, true, CustomId, 2, 1},
        {false, false, PistolId, 2, 1}, {true, false, PistolId, 2, 1},
    };
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i) {
        backpack_active_weapon = steps[i].active;
        backpack_squeeze = steps[i].holding ? 1 : 0;
        weapons.slots[8][22] = steps[i].owns ? custom_record : 0;
        scope_time = 20 * i;
        if (!draw_stereo(refdef)) return 3;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        unsigned draws_before = backpack_draws;
        move(.01f, &command, 1);
        if (backpack_draws != steps[i].draws || backpack_returns != steps[i].returns || backpack_wrong_commands ||
            command.weapon != (draws_before < steps[i].draws ? CustomId : 0)) {
            fprintf(stderr, "Backpack step %u drew %u weapons and returned %u (unexpected commands %u).\n",
                i, backpack_draws, backpack_returns, backpack_wrong_commands);
            return 4;
        }
    }
    puts("An owned custom weapon used Sven's ordinary selection command and returned on grip release.");
    return 0;
}

static void *fixture_viewmodel(void)
{
    static char model;
    return &model;
}

static int test_scope_mount(bool stock)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_SCOPE_MOUNT", stock ? "stock" : "4 2 3 4", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_TRACKED_VIEWMODEL", "1", 1)) return 1;
    scope_fixture = stereo_dropout = true;
    stock_lens_sample = stock;
    SDL_Window *window = (SDL_Window *)&first_window;
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    int (*update)(void *, float) = vr_desktop_client_export("HUD_UpdateClientData", (void *)stock_client_data);
    void *symbols[160] = {[52] = fixture_viewmodel};
    if (!initialize || !refdef || !update || !initialize(symbols, 7)) return 2;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    if (desktop_view_saves || desktop_view_restores) return 10;

    float client_data[8] = {[7] = 40};
    if (!update(client_data, .01f) || client_data[7] != 90 || !draw_stereo(refdef)) return 4;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || !scope_captured || fabsf(submitted_lens.width - .1f) > .0001f ||
        fabsf(submitted_lens.pose.position.x - .05f) > .0001f ||
        fabsf(submitted_lens.pose.position.y - .075f) > .0001f ||
        fabsf(submitted_lens.pose.position.z + .5f) > .0001f) return 5;
    if (desktop_view_saves != 1 || desktop_view_restores != 1 || !restored_after_scope) return 11;
    if (stock && !stock_lens_enabled) return 9;

    lost_poses = true;
    if (!draw_stereo(refdef)) return 6;
    vr_desktop_swap(window, swap);
    scope_captured = false;
    if (!draw_stereo(refdef)) return 7;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || !scope_captured || submitted_lens.width || stock_lens_enabled) return 8;

    scope_layer_unavailable = true;
    if (!draw_stereo(refdef)) return 12;
    vr_desktop_swap(window, swap);
    scope_captured = false;
    client_data[7] = 40;
    if (!update(client_data, .01f) || client_data[7] != 40 || !draw_stereo(refdef)) return 13;
    vr_desktop_swap(window, swap);
    if (!submitted_stereo || scope_captured || submitted_lens.width) return 14;
    puts("The scope followed its eyepiece, centered after tracking loss, and left stereo and stock FOV available when the inset was disabled.");
    return 0;
}

static unsigned scores_shown, scores_hidden;

static int scoreboard_command(const char *command)
{
    if (!strcmp(command, "+showscores -2")) ++scores_shown;
    else if (!strcmp(command, "-showscores -2")) ++scores_hidden;
    return 1;
}

static int test_scope_scoreboard(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "default", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_SCOPE_FOLLOW_AIM", "1", 1)) return 1;
    scope_fixture = stereo_dropout = true;
    SDL_Window *window = (SDL_Window *)&first_window;
    const void *symbols[134] = {[20] = (void *)scoreboard_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    int (*update)(void *, float) = vr_desktop_client_export("HUD_UpdateClientData", (void *)stock_client_data);
    if (!initialize || !refdef || !update || !initialize(symbols, 7)) return 2;

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    vr_desktop_swap(window, swap);
    float client_data[8] = {[7] = 40};
    if (!update(client_data, .01f) || client_data[7] != 90) return 4;

    /* Begin a stabilization click, then lose only the weapon aim. */
    const struct {
        Uint32 time;
        bool lost, held;
        float fov;
        unsigned shows, hides;
    } steps[] = {
        { 20, false, true,  40, 0, 0},
        { 40, true,  true,  40, 0, 0},
        {220, true,  true,  40, 0, 0},
        {230, false, true,  40, 0, 0},
        {235, false, true,  40, 0, 0},
        {240, false, true,  90, 0, 0},
        {410, false, true,  90, 0, 0},
        {420, false, false, 90, 0, 0},
        {430, false, true,  90, 0, 0},
        {590, false, true,  90, 1, 0},
    };
    for (size_t i = 0; i < sizeof(steps)/sizeof(steps[0]); ++i) {
        scope_time = steps[i].time;
        scope_aim_lost = steps[i].lost;
        scope_offhand_click = steps[i].held;
        client_data[7] = steps[i].fov;
        scope_captured = false;
        if (!update(client_data, .01f) || !draw_stereo(refdef)) return 5;
        vr_desktop_swap(window, swap);
        if (scores_shown != steps[i].shows || scores_hidden != steps[i].hides) {
            fprintf(stderr, "Scope/scoreboard at %u ms: %u shows, %u hides\n",
                scope_time, scores_shown, scores_hidden);
            return 6;
        }
        if (scope_time == 220 && (!submitted_stereo || !scope_captured || submitted_lens.width > 0)) return 7;
        if (scope_time == 235 && (!scope_captured || !(submitted_lens.width > 0))) return 8;
    }

    scope_offhand_click = false;
    scope_time = 600;
    TestRefdef camera = {.max_clients = 4, .view_entity = 1};
    refdef(&camera);
    vr_desktop_swap(window, swap);
    return scores_shown == 1 && scores_hidden == 1 ? 0 : 9;
}

static int chat_command(const char *command)
{
    if (strcmp(command, "messagemode")) return 0;
    ++chat_commands;
    return 1;
}

static int pico_g3_command(const char *command)
{
    if (!strcmp(command, "invprev") || !strcmp(command, "invnext")) ++pico_g3_inventory;
    return 1;
}

static int test_pico_g3(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "one-hand", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1) || setenv("SVENVR_KEYBOARD", "steamvr", 1) ||
        setenv("SVENVR_FLASHLIGHT_REQUIRES_HEAD", "0", 1)) return 1;
    pico_g3_fixture = stereo_dropout = text_retry_fixture = true;
    pico_g3_hand = (VrHand){.aim_valid = true, .aim.orientation.w = 1, .stick_active = true,
        .buttons_ready = (1u << VR_MENU) | (1u << VR_STICK_CLICK)};
    SDL_Window *window = (SDL_Window *)&first_window;
    const void *symbols[134] = {[20] = (void *)pico_g3_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(symbols, 7)) return 2;

    enum { Attack = 1, Use = 1 << 5, Attack2 = 1 << 11, Reload = 1 << 13 };
    const struct {
        Uint32 time;
        bool menu, click;
        float trigger;
        XrVector2f stick;
        unsigned buttons, impulse, inventory;
    } steps[] = {
        {10, false, false, 0, {0, 0}, 0, 0, 0},
        {20, false, false, 1, {0, 0}, Attack, 0, 0},
        {30, true, false, 1, {0, 0}, 0, 0, 0},
        {40, true, false, 0, {0, 0}, 0, 0, 0},
        {50, true, false, 1, {0, 0}, Attack2, 0, 0},
        {60, false, false, 1, {0, 0}, 0, 0, 0},
        {70, false, false, 0, {0, 0}, 0, 0, 0},
        {80, true, false, 0, {0, 0}, 0, 0, 0},
        {90, true, false, 0, {-1, 0}, Reload, 0, 0},
        {100, true, false, 0, {0, 0}, 0, 0, 0},
        {110, true, false, 0, {1, 0}, 0, 100, 0},
        {120, true, false, 0, {0, 0}, 0, 0, 0},
        {130, true, false, 0, {0, 1}, 0, 0, 1},
        {140, true, true, 0, {0, 0}, Use, 0, 1},
        {150, false, false, 0, {0, 0}, 0, 0, 1},
        {160, true, false, 0, {0, 0}, 0, 0, 1},
        {709, true, false, 0, {0, 0}, 0, 0, 1},
        {710, true, false, 0, {0, 0}, 0, 0, 1},
    };
    vr_desktop_swap(window, swap);
    for (size_t i = 0; i < sizeof(steps)/sizeof(steps[0]); ++i) {
        scope_time = steps[i].time;
        pico_g3_hand.menu = steps[i].menu;
        pico_g3_hand.stick_click = steps[i].click;
        pico_g3_hand.trigger = steps[i].trigger;
        pico_g3_hand.stick = steps[i].stick;
        if (!draw_stereo(refdef)) return 3;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        move(.01f, &command, 1);
        if ((command.buttons & (Attack | Attack2 | Use | Reload)) != steps[i].buttons ||
            command.impulse != steps[i].impulse || pico_g3_inventory != steps[i].inventory ||
            chat_escapes || opens != (unsigned)(scope_time == 710)) {
            fprintf(stderr, "PICO G3 at %u ms: buttons=%u impulse=%u inventory=%u escape=%u keyboard=%u\n",
                scope_time, (unsigned)command.buttons, (unsigned)command.impulse, pico_g3_inventory,
                chat_escapes, opens);
            return 4;
        }
    }
    return open ? 0 : 5;
}

static unsigned voice_starts, voice_stops;
static bool reject_voice_stop;

static int voice_command(const char *command)
{
    if (!strcmp(command, "+voicerecord")) ++voice_starts;
    else if (!strcmp(command, "-voicerecord")) {
        if (reject_voice_stop) {
            reject_voice_stop = false;
            return 0;
        }
        ++voice_stops;
    }
    return 1;
}

static int pico_g3_support_command(const char *command)
{
    pico_g3_command(command);
    voice_command(command);
    return scoreboard_command(command);
}

static int test_pico_g3_support(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "one-hand", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1)) return 1;
    pico_g3_fixture = stereo_dropout = text_retry_fixture = true;
    pico_g3_hand = (VrHand){.aim_valid = true, .aim.orientation.w = 1, .stick_active = true,
        .buttons_ready = (1u << VR_MENU) | (1u << VR_STICK_CLICK)};
    SDL_Window *window = (SDL_Window *)&first_window;
    const void *symbols[134] = {[20] = (void *)pico_g3_support_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(symbols, 7)) return 2;
    const struct {
        Uint32 time;
        bool menu, stick_active, run_move;
        XrVector2f stick;
        unsigned starts, stops, shows, hides;
    } steps[] = {
        {  10, false, true,  true,  {0, 0},       0, 0, 0, 0},
        {  20, true,  true,  true,  {-.8f, .8f},  0, 0, 0, 0},
        {  30, true,  true,  true,  {0, 0},       0, 0, 0, 0},
        {  40, true,  true,  true,  {-.8f, .8f},  1, 0, 0, 0},
        {  50, true,  true,  false, {-1, 0},      1, 1, 0, 0},
        {  60, true,  true,  true,  {-1, 0},      1, 1, 0, 0},
        {  70, true,  true,  true,  {-.8f, .8f},  1, 1, 0, 0},
        {  80, true,  true,  true,  {0, 0},       1, 1, 0, 0},
        {  90, true,  true,  true,  {-.8f, .8f},  2, 1, 0, 0},
        { 100, true,  false, false, {-.8f, .8f},  2, 2, 0, 0},
        { 110, true,  true,  true,  {-.8f, .8f},  2, 2, 0, 0},
        { 120, true,  true,  true,  {0, 0},       2, 2, 0, 0},
        { 130, true,  true,  true,  {.8f, .8f},   2, 2, 0, 0},
        { 289, true,  true,  true,  {.8f, .8f},   2, 2, 0, 0},
        { 290, true,  true,  true,  {.8f, .8f},   2, 2, 1, 0},
        { 600, true,  true,  true,  {.8f, .8f},   2, 2, 1, 0},
        { 610, false, true,  true,  {.8f, .8f},   2, 2, 1, 1},
        { 620, true,  true,  true,  {0, 0},       2, 2, 1, 1},
        { 630, true,  true,  false, {-.8f, .8f},  3, 2, 1, 1},
        { 640, false, true,  false, {-.8f, .8f},  3, 3, 1, 1},
    };
    vr_desktop_swap(window, swap);
    for (size_t i = 0; i < sizeof(steps)/sizeof(steps[0]); ++i) {
        scope_time = steps[i].time;
        pico_g3_hand.menu = steps[i].menu;
        pico_g3_hand.stick_active = steps[i].stick_active;
        pico_g3_hand.stick = steps[i].stick;
        if (scores_shown > scores_hidden) {
            TestRefdef camera = {.max_clients = 4, .view_entity = 1};
            refdef(&camera);
        } else if (!draw_stereo(refdef)) return 3;
        vr_desktop_swap(window, swap);
        TestMove command = {0};
        if (steps[i].run_move) move(.01f, &command, 1);
        if (voice_starts != steps[i].starts || voice_stops != steps[i].stops ||
            scores_shown != steps[i].shows || scores_hidden != steps[i].hides ||
            command.buttons || command.impulse || pico_g3_inventory || chat_escapes || opens) {
            fprintf(stderr, "PICO G3 at %u ms: voice=%u/%u scores=%u/%u buttons=%u impulse=%u inventory=%u escape=%u keyboard=%u\n",
                scope_time, voice_starts, voice_stops, scores_shown, scores_hidden, (unsigned)command.buttons,
                (unsigned)command.impulse, pico_g3_inventory, chat_escapes, opens);
            return 4;
        }
    }
    return 0;
}

static int test_voice_tracking(bool solo)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_HANDEDNESS", "right", 1) ||
        setenv("SVENVR_CONTROLS", solo ? "one-hand" : "default", 1) ||
        setenv("SVENVR_RELOAD_TIMEOUT_MS", "200", 1)) return 1;
    voice_fixture = stereo_dropout = true;
    voice_hand = solo ? 1 : 0;
    voice_sample = (VrHand){.grip_valid = true, .aim_valid = true, .aim.orientation.w = 1};
    const void *symbols[134] = {[20] = (void *)voice_command};
    SDL_Window *window = (SDL_Window *)&first_window;
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!initialize || !refdef || !move || !initialize(symbols, 7)) return 2;

    struct VoiceStep {
        Uint32 time;
        float squeeze, stick_x;
        bool active, face, command;
        unsigned starts, stops;
    };
    const struct VoiceStep two_hands[] = {
        { 20, 0, 0, true,  false, true,  0, 0},
        { 40, 1, 0, true,  true,  true,  1, 0},
        { 50, 1, 0, false, false, false, 1, 1},
        { 60, 1, 0, true,  true,  true,  1, 1},
        { 70, 1, 0, true,  false, true,  1, 1},
        { 80, 1, 0, true,  true,  true,  2, 1},
        { 90, 1, 0, true,  false, false, 2, 2},
    };
    const struct VoiceStep one_controller[] = {
        { 20, 0,  0,   true, false, true,  0, 0},
        { 40, 1,  0,   true, false, true,  0, 0},
        {240, 1,  0,   true, false, true,  0, 0},
        {260, 1, -.8f, true, false, true,  1, 0},
        {270, 1, -.8f, true, false, false, 1, 0},
        {280, 1, -.8f, false,false, false, 1, 1},
        {300, 1, -.8f, true, false, true,  1, 1},
        {320, 1,  0,   true, false, true,  1, 1},
        {340, 1, -.8f, true, false, true,  2, 1},
        {360, 0, -.8f, true, false, false, 2, 2},
    };
    const struct VoiceStep *steps = solo ? one_controller : two_hands;
    size_t count = solo ? sizeof(one_controller)/sizeof(*one_controller) : sizeof(two_hands)/sizeof(*two_hands);
    vr_desktop_swap(window, swap);
    for (size_t i = 0; i < count; ++i) {
        if (!draw_stereo(refdef)) return 3;
        scope_time = steps[i].time;
        voice_sample.squeeze = steps[i].squeeze;
        voice_sample.stick.x = steps[i].stick_x;
        voice_sample.stick_active = solo && steps[i].active;
        voice_sample.buttons_ready = !solo && steps[i].active ? 1u << VR_SECONDARY : 0;
        voice_sample.secondary = steps[i].face;
        reject_voice_stop = i == count - 1;
        vr_desktop_swap(window, swap);
        if (steps[i].command) {
            TestMove command = {0};
            move(.01f, &command, 1);
        }
        if (i == count - 1) {
            if (reject_voice_stop || voice_stops != 1) return 5;
            vr_desktop_swap(window, swap);
            vr_desktop_swap(window, swap);
        }
        if (voice_starts != steps[i].starts || voice_stops != steps[i].stops) {
            fprintf(stderr, "%s voice at %u ms: %u starts, %u stops (expected %u, %u)\n",
                solo ? "One-controller" : "Off-hand", scope_time, voice_starts, voice_stops,
                steps[i].starts, steps[i].stops);
            return 4;
        }
    }
    return 0;
}

static int test_controller_menu_retry(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_STEREO", "1", 1) ||
        setenv("SVENVR_VULKAN_WORLD", "0", 1) || setenv("SVENVR_CONTROLS", "one-hand", 1) ||
        setenv("SVENVR_HANDEDNESS", "right", 1)) return 1;
    pico_g3_fixture = stereo_dropout = text_retry_fixture = true;
    pico_g3_hand = (VrHand){.aim_valid = true, .aim.orientation.w = 1, .buttons_ready = 1u << VR_MENU};
    SDL_Window *window = (SDL_Window *)&first_window;
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    void (*move)(float, void *, int) = vr_desktop_client_export("CL_CreateMove", (void *)stock_move);
    if (!refdef || !move) return 2;

    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 3;
    pico_g3_hand.menu = true;
    scope_time = 20;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 4;
    pico_g3_hand.menu = false;
    scope_time = 80;
    vr_desktop_swap(window, swap);
    if (!draw_stereo(refdef)) return 5;
    chat_escape_blocked = true;
    pico_g3_hand.trigger = 1;
    vr_desktop_swap(window, swap);
    if (chat_escape_refusals != 1 || chat_escapes) return 6;
    TestMove command = {0};
    move(.01f, &command, 1);
    if (command.buttons & 1u) return 7;

    chat_escape_blocked = false;
    pico_g3_hand.trigger = 0;
    if (!draw_stereo(refdef)) return 8;
    vr_desktop_swap(window, swap);
    if (chat_escapes != 1) {
        fputs("A one-frame controller menu tap was lost when the SDL queue recovered.\n", stderr);
        return 9;
    }
    vr_desktop_swap(window, swap);
    if (chat_escapes != 1) return 10;

    /* A pending menu tap belongs to the original SDL window. */
    pico_g3_hand.menu = true;
    scope_time = 120;
    vr_desktop_swap(window, swap);
    pico_g3_hand.menu = false;
    scope_time = 180;
    vr_desktop_swap(window, swap);
    chat_escape_blocked = true;
    vr_desktop_swap(window, swap);
    if (chat_escape_refusals != 2 || chat_escapes != 1) return 11;
    chat_escape_blocked = false;
    vr_desktop_swap((SDL_Window *)&second_window, swap);
    vr_desktop_swap(window, swap);
    if (chat_escapes != 1) return 12;
    return 0;
}

static int test_external_text_retry(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_KEYBOARD", "steamvr", 1) ||
        setenv("SVENVR_STEREO", "1", 1) || setenv("SVENVR_VULKAN_WORLD", "0", 1)) return 1;
    SDL_Window *first = (SDL_Window *)&first_window;
    SDL_Window *second = (SDL_Window *)&second_window;
    const char prefix[] = "123456789012345678901234567890";
    keyboard_answer = "123456789012345678901234567890" "\xc3\xa9" " remaining text";
    text_retry_fixture = text_queue_blocked = true;
    show_keyboard(first);
    if (!open) return 2;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(first, swap);
    if (completions != 1 || text_events != 1 || text_refusals != 1 || strcmp(queued_text, prefix)) return 3;
    focused = false;
    text_queue_blocked = false;
    vr_desktop_swap(first, swap);
    if (text_events != 1) return 4;
    focused = true;
    vr_desktop_swap(first, swap);
    vr_desktop_swap(first, swap);
    if (completions != 1 || text_events != 2 || text_window != 1 || strcmp(queued_text, keyboard_answer)) return 5;

    text_events = 0;
    queued_text[0] = '\0';
    text_queue_blocked = true;
    show_keyboard(first);
    if (!open) return 6;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(first, swap);
    if (completions != 2 || text_events != 1 || text_refusals != 2) return 7;
    text_queue_blocked = false;
    vr_desktop_swap(second, swap);
    vr_desktop_swap(first, swap);
    if (text_events != 1 || strcmp(queued_text, prefix)) return 8;
    puts("External text resumed at the unsent UTF-8 character, and a new window discarded queued text.");

    const void *symbols[134] = {[20] = (void *)chat_command};
    int (*initialize)(const void *, int) = vr_desktop_client_export("Initialize", (void *)chat_initialize);
    void (*refdef)(void *) = vr_desktop_client_export("V_CalcRefdef", (void *)stock_refdef);
    if (!initialize || !refdef || !initialize(symbols, 7)) return 9;
    stereo_dropout = true;
    vr_desktop_swap(first, swap);
    if (!draw_stereo(refdef)) return 10;
    shortcut = true;
    vr_desktop_swap(first, swap);
    shortcut = false;
    if (!open || chat_commands != 1) return 11;
    text_events = 0;
    queued_text[0] = '\0';
    keyboard_answer = "foo";
    chat_enter_blocked = true;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(first, swap);
    if (text_events != 1 || chat_enters || chat_enter_refusals != 1) return 12;
    chat_enter_blocked = false;
    vr_desktop_swap(first, swap);
    vr_desktop_swap(first, swap);
    if (text_events != 1 || chat_enters != 1 || strcmp(queued_text, "foo")) return 13;
    puts("Chat retried Enter without resending the accepted text.");

    if (!draw_stereo(refdef)) return 14;
    shortcut = true;
    vr_desktop_swap(first, swap);
    shortcut = false;
    if (!open || chat_commands != 2) return 15;
    chat_escape_blocked = true;
    provider_result = VR_EXTERNAL_CANCELED;
    vr_desktop_swap(first, swap);
    if (open || chat_escape_refusals != 1 || chat_escapes) return 16;
    focused = false;
    chat_escape_blocked = false;
    vr_desktop_swap(first, swap);
    if (chat_escapes) return 17;
    focused = true;
    vr_desktop_swap(first, swap);
    vr_desktop_swap(first, swap);
    if (chat_escapes != 1 || text_events != 1 || chat_enters != 1) {
        fputs("Chat cancel failed to retry exactly one Escape.\n", stderr);
        return 18;
    }

    if (!draw_stereo(refdef)) return 19;
    shortcut = true;
    vr_desktop_swap(first, swap);
    shortcut = false;
    if (!open || chat_commands != 3) return 20;
    chat_escape_blocked = true;
    provider_result = VR_EXTERNAL_CANCELED;
    vr_desktop_swap(first, swap);
    if (chat_escape_refusals != 2 || chat_escapes != 1) return 21;
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    if (!disconnect) return 22;
    disconnect();
    chat_escape_blocked = false;
    vr_desktop_swap(first, swap);
    if (chat_escapes != 1 || stock_disconnects != 1) return 23;

    if (!draw_stereo(refdef)) return 24;
    shortcut = true;
    vr_desktop_swap(first, swap);
    shortcut = false;
    if (!open || chat_commands != 4) return 25;
    chat_escape_blocked = true;
    provider_result = VR_EXTERNAL_CANCELED;
    vr_desktop_swap(first, swap);
    if (chat_escape_refusals != 3) return 26;
    chat_escape_blocked = false;
    vr_desktop_swap(second, swap);
    vr_desktop_swap(first, swap);
    if (chat_escapes != 1) return 27;
    puts("Chat cancel retried after focus returned and discarded pending Escape on disconnect or window change.");
    return 0;
}

static SDL_Window *mirror;
static int interval, changes;
static bool reject_interval;
SDL_Window *SDLCALL SDL_GL_GetCurrentWindow(void) { return mirror; }
SDL_GLContext SDLCALL SDL_GL_GetCurrentContext(void) { return mirror; }
int SDLCALL SDL_GL_GetSwapInterval(void) { return interval; }
int SDLCALL SDL_GL_SetSwapInterval(int value)
{
    ++changes;
    if (reject_interval) return -1;
    interval = value;
    return 0;
}

static int test_mirror(void)
{
    mirror = (SDL_Window *)&first_window;
    interval = -1;
    stereo_dropout = true;
    vr_desktop_swap(mirror, swap);
    if (changes) return 1;
    vr_desktop_swap(mirror, swap);
    vr_desktop_swap(mirror, swap);
    if (interval || changes != 1) return 2;
    mirror = (SDL_Window *)&second_window;
    interval = 1;
    vr_desktop_swap(mirror, swap);
    if (interval || changes != 2) return 6;
    frame_unavailable = true;
    vr_desktop_swap(mirror, swap);
    if (interval != 1 || changes != 3) return 7;
    mirror = (SDL_Window *)&first_window;
    interval = 0;
    vr_desktop_swap(mirror, swap);
    if (interval != -1 || changes != 4) return 3;
    frame_unavailable = false;
    reject_interval = true;
    vr_desktop_swap(mirror, swap);
    vr_desktop_swap(mirror, swap);
    vr_desktop_swap(mirror, swap);
    return interval != -1 || changes != 5;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--mirror")) return test_mirror();
    if (argc == 2 && !strcmp(argv[1], "--ladder-head")) return test_ladder_command(false);
    if (argc == 2 && !strcmp(argv[1], "--ladder-hand")) return test_ladder_command(true);
    if (argc == 2 && !strcmp(argv[1], "--lean-resume")) return test_lean_resume(true);
    if (argc == 2 && !strcmp(argv[1], "--lean-keep-center")) return test_lean_resume(false);
    if (argc == 2 && !strcmp(argv[1], "--offhand-voice")) return test_voice_tracking(false);
    if (argc == 2 && !strcmp(argv[1], "--one-hand-voice")) return test_voice_tracking(true);
    if (argc == 2 && !strcmp(argv[1], "--controller-menu-retry")) return test_controller_menu_retry();
    if (argc == 2 && !strcmp(argv[1], "--pico-g3")) return test_pico_g3();
    if (argc == 2 && !strcmp(argv[1], "--pico-g3-support")) return test_pico_g3_support();
    if (argc == 2 && !strcmp(argv[1], "--sven-actions")) return test_sven_actions(false, false);
    if (argc == 2 && !strcmp(argv[1], "--sven-actions-one-hand")) return test_sven_actions(true, false);
    if (argc == 2 && !strcmp(argv[1], "--weapon-grid")) return test_weapon_grid(false, false);
    if (argc == 2 && !strcmp(argv[1], "--weapon-grid-left")) return test_weapon_grid(true, false);
    if (argc == 2 && !strcmp(argv[1], "--weapon-grid-alt")) return test_weapon_grid(false, true);
    if (argc == 2 && !strcmp(argv[1], "--backpack-inventory")) return test_backpack_inventory();
    if (argc == 2 && !strcmp(argv[1], "--scope-scoreboard")) return test_scope_scoreboard();
    if (argc == 2 && !strcmp(argv[1], "--scope-mount")) return test_scope_mount(false);
    if (argc == 2 && !strcmp(argv[1], "--scope-stock-mount")) return test_scope_mount(true);
    if (argc == 2 && !strcmp(argv[1], "--walk-heading")) return test_walk_heading(false);
    if (argc == 2 && !strcmp(argv[1], "--alt2-walk-heading")) return test_walk_heading(true);
    if (argc == 2 && !strcmp(argv[1], "--swim-commands")) return print_swim_commands();
    if (argc == 2 && !strcmp(argv[1], "--menu-drag")) return test_menu_drag();
    if (argc == 2 && !strcmp(argv[1], "--stock-modal")) return test_stock_modal();
    if (argc == 2 && !strcmp(argv[1], "--gl-hands")) return test_gl_hands();
    if (argc == 2 && !strcmp(argv[1], "--gl-wrist-hud")) return test_gl_wrist_hud();
    if (argc == 2 && !strcmp(argv[1], "--stock-flashlight")) return test_stock_flashlight(false, false);
    if (argc == 2 && !strcmp(argv[1], "--stock-head-flashlight")) return test_stock_flashlight(true, false);
    if (argc == 2 && !strcmp(argv[1], "--stock-reverse-flashlight")) return test_stock_flashlight(false, true);
    if (argc == 2 && !strcmp(argv[1], "--stereo-dropout")) return test_stereo_dropout();
    if (argc == 2 && !strcmp(argv[1], "--crouch-height-ratio")) return test_crouch_height_ratio();
    if (argc == 2 && !strcmp(argv[1], "--first-tracked-crouch")) return test_first_tracked_crouch();
    if (argc == 2 && !strcmp(argv[1], "--melee-motion-gap")) return test_weapon_motion_gap(false);
    if (argc == 2 && !strcmp(argv[1], "--crowbar-throw")) return test_crowbar_throw(true);
    if (argc == 2 && !strcmp(argv[1], "--crowbar-throw-off")) return test_crowbar_throw(false);
    if (argc == 2 && !strcmp(argv[1], "--sven-actions-pico-g3")) return test_sven_actions(true, true);
    if (argc == 2 && !strcmp(argv[1], "--throw-motion-gap")) return test_weapon_motion_gap(true);
    if (argc == 2 && !strcmp(argv[1], "--reach-tracking-gap")) return test_reach_tracking_gap(false);
    if (argc == 2 && !strcmp(argv[1], "--one-hand-aim")) return test_reach_tracking_gap(true);
    if (argc == 2 && !strcmp(argv[1], "--room-scale-tracking-gap")) return test_room_scale_tracking_gap();
    if (argc == 2 && !strcmp(argv[1], "--pose-head-tracking-gap")) return test_pose_head_tracking_gap();
    if (argc == 2 && !strcmp(argv[1], "--digital-movement-tracking")) return test_digital_movement_tracking();
    if (argc == 2 && !strcmp(argv[1], "--scope-release")) return test_scope_release();
    if (argc == 2 && !strcmp(argv[1], "--external-text-retry")) return test_external_text_retry();
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_KEYBOARD", "steamvr", 1)) return 1;
    SDL_Window *first = (SDL_Window *)&first_window;
    SDL_Window *second = (SDL_Window *)&second_window;
    show_keyboard(first);
    if (!open || opens != 1) return 2;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(first, swap);
    if (open || completions != 1 || text_events) return 3;
    focused = true;
    vr_desktop_swap(first, swap);
    if (open || text_events != 1 || text_window != 1) return 4;
    vr_desktop_swap(first, swap);
    if (text_events != 1) return 5;

    show_keyboard(first);
    if (!open || opens != 2) return 6;
    vr_desktop_swap(second, swap);
    if (open || text_events != 1 || closes != 1) return 7;

    show_keyboard(second);
    if (!open || opens != 3) return 8;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(second, swap);
    if (open || completions != 2 || text_events != 1) return 9;
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    if (!disconnect) return 10;
    disconnect();
    focused = true;
    vr_desktop_swap(second, swap);
    if (open || text_events != 1 || unexpected_events || closes != 1 || stock_disconnects != 1) return 11;

    show_keyboard(second);
    if (!open || opens != 4) return 12;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(second, swap);
    if (open || completions != 3 || text_events != 1) return 13;
    focused = true;
    vr_desktop_swap(first, swap);
    if (text_events != 1 || unexpected_events) return 14;

    if (setenv("SVENVR_KEYBOARD", "wayvr", 1)) return 15;
    show_keyboard(first);
    if (!open || opens != 5) return 16;
    focused = false;
    provider_result = VR_EXTERNAL_DISMISSED;
    vr_desktop_swap(first, swap);
    if (open || completions != 4 || text_events != 1 || unexpected_events) return 17;
    focused = true;
    show_keyboard(first);
    if (!open || opens != 6 || text_events != 1 || unexpected_events) return 18;
    puts("External keyboard providers kept polling during focus loss. Queued text was delivered only to the original game window and connection.");
    return 0;
}
