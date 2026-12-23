#ifndef SVEN_VR_CONTROLS_H
#define SVEN_VR_CONTROLS_H
#include "gameplay_haptics.h"
#include <openxr/openxr.h>
#include <stdbool.h>
#include <stdint.h>

#define SVENVR_FRAME_PROFILE "/interaction_profiles/valve/frame_controller_valve"
#define SVENVR_FRAME_EXTENSION "XR_VALVE_frame_controller_interaction"

typedef enum {
    VR_GRIP, VR_AIM, VR_TRIGGER, VR_SQUEEZE, VR_STICK, VR_STICK_CLICK,
    VR_PRIMARY, VR_SECONDARY, VR_MENU, VR_BUMPER, VR_HAPTIC, VR_SQUEEZE_CLICK,
    VR_TRIGGER_CLICK, VR_TRACKPAD_TOUCH, VR_PAD_POSITION, VR_PAD_CLICK,
    VR_KEYBOARD, VR_SCOREBOARD, VR_ACTION_COUNT
} VrAction;

enum {
    VR_PROFILE_FRAME = 1u << 0, VR_PROFILE_REVERB = 1u << 1,
    VR_PROFILE_COSMOS = 1u << 2, VR_PROFILE_TOUCH_PRO = 1u << 3,
    VR_PROFILE_TOUCH_PLUS = 1u << 4, VR_PROFILE_PICO = 1u << 5,
    VR_PROFILE_PICO_ULTRA = 1u << 6, VR_PROFILE_GENERIC = 1u << 7,
    VR_PROFILE_EXTENSION_COUNT = 8,
};

typedef enum { VR_PAD_NONE, VR_PAD_STICK, VR_PAD_PRIMARY, VR_PAD_SECONDARY, VR_PAD_LEFT, VR_PAD_RIGHT } VrPadButton;
typedef enum { VrHapticUi, VrHapticGameplay, VrHapticGaussCharge } VrHapticKind;

typedef struct {
    uint32_t started;
    unsigned duration;
    float amplitude;
    VrHapticKind kind;
} VrActiveHaptic;

typedef struct {
    XrActionSet set;
    XrAction actions[VR_ACTION_COUNT];
    XrPath hands[2];
    XrPath profiles[2];
    XrPath vive_profile;
    XrPath pico_g3_profile;
    unsigned profile_pending;
    XrSpace grip[2], aim[2];
    VrPadButton pad_button[2];
    bool pad_held[2], pad_gripped[2];
    uint32_t release_pending[2], analog_sources[2], sampled_analog[2];
    VrActiveHaptic haptics[2];
    uint32_t geiger_at;
    bool geiger_pulsed;
} VrControls;

typedef struct {
    XrPosef grip, aim;
    XrVector3f grip_velocity;
    bool grip_velocity_valid;
    bool grip_valid, aim_valid, stick_active, stick_is_trackpad;
    XrVector2f stick;
    float trigger, squeeze;
    uint32_t buttons_ready; /* Available buttons, including any aliases from the trackpad. */
    bool stick_click, primary, secondary, menu, bumper, pad_left, pad_right, pad_gripped;
    bool keyboard, scoreboard;
} VrHand;

static inline bool vr_hand_has_pose(const VrHand *hand)
{
    return hand->aim_valid || hand->grip_valid;
}

static inline bool vr_hand_button_ready(const VrHand *hand, VrAction action)
{
    return (hand->buttons_ready & (1u << action)) != 0;
}

typedef enum { VR_LAYOUT_DEFAULT, VR_LAYOUT_ALT, VR_LAYOUT_ALT2, VR_LAYOUT_ONE_HAND } VrControlLayout;
typedef struct {
    unsigned walk, turn, jump, duck, light;
    bool jump_second, duck_second, light_first;
} VrHandRoles;
VrControlLayout vr_controls_layout(const char *name);
VrHandRoles vr_controls_roles(VrControlLayout layout, unsigned dominant, bool swap_jump_duck);
typedef struct { bool jump, duck; } VrMovementButtons;
VrMovementButtons vr_controls_movement_buttons(VrHandRoles roles, const VrHand hands[2]);

typedef struct { bool armed, choosing, stick_ready; } VrWeaponChooser;
typedef struct { const char *inventory; bool confirm, blocks_turn; } VrChooserActions;
VrChooserActions vr_controls_chooser(VrWeaponChooser *state, bool available, bool held, float horizontal);

typedef struct { bool grip_down, engaged; } VrAimBrace;
XrVector3f vr_tracking_rotate(XrQuaternionf orientation, XrVector3f vector);
bool vr_controls_heading_angles(XrQuaternionf orientation, float angles[3]);
bool vr_controls_aim_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float angles[3]);
void vr_controls_camera_punch(float punch[3], bool enabled, const float predicted[3], const float event[3]);
bool vr_controls_eye_angles(XrQuaternionf orientation, float body_yaw, const float punch[3], float angles[3]);
bool vr_controls_weapon_angles(XrQuaternionf aim, const XrVector3f *brace, float pitch_adjust,
    float angles[3]);
/* Shift only the rendered model. Positive lateral offset is toward the dominant side. */
void vr_controls_mount_viewmodel(float origin[3], float model_angles[3], const float shot_angles[3],
    const float offset_cm[3], bool left_handed);
bool vr_controls_viewmodel_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float angles[3]);
bool vr_controls_brace_aim(VrAimBrace *brace, const VrHand *dominant,
    const VrHand *support, XrVector3f *aim);

typedef enum { VR_FIRE_NONE, VR_FIRE_PRIMARY, VR_FIRE_SECONDARY } VrFireMode;
typedef struct {
    uint32_t grip_pressed;
    VrFireMode fire;
    bool grip_down, grip_blocked, trigger_blocked;
} VrWeaponInput;
typedef struct { bool reload, shifted; VrFireMode fire; } VrWeaponActions;
enum { VR_RELOAD_WINDOW_MS = 200 };
VrWeaponActions vr_controls_weapon(VrWeaponInput *input, const VrHand *hand,
    bool trigger_consumed, uint32_t now, uint32_t reload_window_ms);

typedef struct {
    uint32_t held_since, last_step;
    int direction;
    bool ready, stepped;
} VrInventoryStick;
const char *vr_controls_inventory_step(VrInventoryStick *input, const VrHand *hand,
    uint32_t now, uint32_t hold_ms, bool up_next);

typedef struct {
    uint32_t last_step;
    bool pending, trigger_ready;
} VrInventorySelection;
bool vr_controls_inventory_confirm(VrInventorySelection *selection, float trigger, uint32_t now);

typedef struct {
    uint32_t stick_pressed;
    unsigned buttons, blocked;
    VrInventoryStick inventory;
    bool shifted, wait_center, extra_ready, stick_voice;
    bool duck_first, duck_toggled, duck_pending, running;
} VrOneHandInput;
typedef struct {
    const char *inventory;
    float speed;
    bool jump, duck, use, secondary, flashlight, voice, voice_available;
} VrOneHandActions;
VrOneHandActions vr_controls_one_hand(VrOneHandInput *input, const VrHand *hand,
    bool shifted, uint32_t now);

typedef struct { uint32_t started; bool held, pending; } VrWandShortcut;
typedef enum { VR_WAND_NO_SHORTCUT, VR_WAND_MENU, VR_WAND_KEYBOARD } VrWandAction;
VrWandAction vr_controls_wand_shortcut(VrWandShortcut *state, const VrHand *hand, uint32_t now);
typedef enum { VR_GRIPLESS_STICK_NONE, VR_GRIPLESS_STICK_VOICE,
    VR_GRIPLESS_STICK_SCOREBOARD, VR_GRIPLESS_STICK_GRID, VR_GRIPLESS_STICK_CONSUMED } VrGriplessStick;
typedef struct {
    uint32_t started;
    bool armed, held, used, stick_centered;
    VrGriplessStick stick;
} VrGriplessMenu;
typedef struct {
    VrWandAction shortcut;
    bool shifted, stick_consumed, voice, scoreboard, grid;
} VrGriplessActions;
VrGriplessActions vr_controls_gripless_menu(VrGriplessMenu *state, const VrHand *hand, uint32_t now);
VrHand vr_controls_one_hand_light(VrHand hand);
uint32_t vr_controls_one_hand_offhand(uint32_t *armed, const VrHand *hand);

typedef struct {
    uint32_t selected_at;
    bool armed, held, equipped, restore, hovered;
} VrBackpack;
typedef struct { const char *command; bool consume_grip, pulse; } VrBackpackAction;
bool vr_controls_backpack_zone(XrVector3f head, XrVector3f forward, XrVector3f hand, bool wide);
bool vr_controls_hand_at_head(XrVector3f head, XrQuaternionf orientation, XrVector3f hand);
VrBackpackAction vr_controls_backpack(VrBackpack *state, const VrHand *hand, bool in_zone,
    const char *owned_weapon, bool selected, bool has_active_weapon, uint32_t now);

typedef struct { bool armed, held; } VrUseReach;
bool vr_controls_reach_use(VrUseReach *state, bool available, XrVector3f head, XrVector3f grip,
    float boundary);

enum { SVENVR_WEAPON_CROWBAR = 1, SVENVR_WEAPON_PIPEWRENCH = 20 };

typedef struct {
    XrVector3f position;
    XrTime time;
    int weapon;
    bool ready;
} VrMeleeSwing;
bool vr_controls_melee(VrMeleeSwing *state, int weapon, XrVector3f head, XrVector3f grip, XrTime time);

typedef struct {
    XrVector3f position, velocity;
    XrTime pressed, sampled, swung;
} VrGrenadeThrow;
bool vr_controls_grenade_throw(VrGrenadeThrow *state, bool available, bool held,
    XrVector3f head, XrVector3f grip, const XrVector3f *tracked_velocity, XrTime time, XrVector3f *velocity);

typedef enum {
    VR_SUPPORT_WAIT_RELEASE, VR_SUPPORT_READY, VR_SUPPORT_FLASHLIGHT, VR_SUPPORT_RECORDING,
} VrSupportButton;
typedef enum {
    VR_SUPPORT_NONE, VR_SUPPORT_TOGGLE_LIGHT, VR_SUPPORT_VOICE_START, VR_SUPPORT_VOICE_STOP,
} VrSupportAction;
VrSupportAction vr_controls_support_button(VrSupportButton *state, bool available, bool pressed, float squeeze);

unsigned vr_controller_extensions(const XrExtensionProperties *properties, uint32_t count);
unsigned vr_controller_request(unsigned enabled, const char **names);
XrResult vr_controls_create(VrControls *controls, XrInstance instance, unsigned extensions, bool core_11);
void vr_controls_clear_input(VrControls *controls);
XrResult vr_controls_update_profiles(VrControls *controls, XrSession session, unsigned *changed);
XrResult vr_controls_attach(VrControls *controls, XrSession session);
bool vr_controls_locate_aim(XrSpace aim, XrSpace base, XrTime time, XrPosef *out);
XrResult vr_controls_read(VrControls *controls, XrSession session, XrSpace space,
                      XrTime time, VrHand hands[2]);

void vr_controls_update_haptics(VrControls *controls, XrSession session, const VrHand hands[2],
    bool focused, bool gameplay, uint32_t now);
void vr_controls_pulse(VrControls *controls, XrSession session, unsigned hand, uint32_t now);
void vr_controls_gameplay_haptics(VrControls *controls, XrSession session, const VrHand hands[2],
    unsigned dominant, bool braced, const VrGameplayFeedback *feedback, const float listener[3], float yaw, uint32_t now);

#endif
