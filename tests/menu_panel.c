#include "menu_keyboard.h"
#include <math.h>
#include <stddef.h>

static bool anchored_panel(void)
{
    VrPanelAnchor anchor = {0};
    const VrPanelLayout layout = {2, 1.5f, 2, -.2f};
    const float head[3] = {1, 1.6f, 3}, moved[3] = {2, 1.6f, 4};
    const float quarter = 1.57079632679f;
    vr_panel_anchor_update(&anchor, true, NULL, -quarter, 0);
    if (anchor.active) return false;
    vr_panel_anchor_update(&anchor, true, head, -quarter, 0);
    vr_panel_anchor_update(&anchor, true, NULL, 0, 0);
    vr_panel_anchor_update(&anchor, true, moved, 0, 0);
    float center[3];
    vr_panel_anchor_center(layout, &anchor, center);
    if (!anchor.active || fabsf(center[0]-3) > .001f ||
        fabsf(center[1]-1.4f) > .001f || fabsf(center[2]-3) > .001f)
        return false;
    const float at_center[3] = {1, -.2f, -1}, behind[3] = {-1, 0, 0};
    VrPanelHit hit = vr_panel_anchor_hit(layout, &anchor, moved, at_center);
    if (!hit.inside || fabsf(hit.u-.5f) > .001f || fabsf(hit.v-.5f) > .001f ||
        vr_panel_anchor_hit(layout, &anchor, moved, behind).valid)
        return false;
    vr_panel_anchor_update(&anchor, false, NULL, 0, 0);
    if (anchor.active) return false;
    vr_panel_anchor_update(&anchor, true, moved, .3f, 0);
    vr_panel_anchor_center(layout, &anchor, center);
    return anchor.active && center[0] == 2 && center[2] == 2 && anchor.yaw == 0;
}

static bool panel_pointer_handoff(void)
{
    const VrPanelHit inside = {.valid = true, .inside = true}, edge = {.valid = true};
    VrPanelHit hits[2] = {inside, inside};
    float triggers[2] = {0, 0};
    if (vr_panel_pointer_hand(-1, 1, hits, triggers) != 1 ||
        vr_panel_pointer_hand(-1, 0, hits, triggers) != 0) return false;
    hits[1] = edge;
    if (vr_panel_pointer_hand(1, 1, hits, triggers) != 0) return false;
    triggers[0] = 1;
    hits[1] = inside;
    hits[0] = edge;
    if (vr_panel_pointer_hand(0, 1, hits, triggers) != 0) return false;
    hits[0] = (VrPanelHit){0};
    triggers[1] = 1;
    if (vr_panel_pointer_hand(0, 1, hits, triggers) != 1) return false;
    VrPanelInput input = {0};
    if (vr_panel_input(&input, true, hits[1], triggers[1], 0, 0).button) return false;
    vr_panel_input(&input, true, hits[1], 0, 0, 10);
    if (vr_panel_input(&input, true, hits[1], 1, 0, 20).button != 1) return false;
    triggers[1] = NAN;
    return vr_panel_pointer_hand(1, 1, hits, triggers) == -1;
}

static bool scoreboard_hold(void)
{
    VrScoreboard state = {0};
    if (vr_scoreboard_input(&state, true, true, 0) || vr_scoreboard_input(&state, true, true, 500))
        return false;
    vr_scoreboard_input(&state, true, false, 520);
    vr_scoreboard_input(&state, true, true, 540);
    /* The other stick completes the menu chord before the hold settles. */
    if (vr_scoreboard_input(&state, false, true, 620) ||
        vr_scoreboard_input(&state, true, true, 800) || state.visible) return false;

    vr_scoreboard_input(&state, true, false, UINT32_MAX - 90);
    if (vr_scoreboard_input(&state, true, true, UINT32_MAX - 80) ||
        vr_scoreboard_input(&state, true, true, 78) ||
        vr_scoreboard_input(&state, true, true, 79) != VR_SCOREBOARD_SHOW || !state.visible ||
        vr_scoreboard_input(&state, true, true, 90)) return false;
    if (vr_scoreboard_input(&state, false, true, 100) != VR_SCOREBOARD_HIDE || state.visible ||
        vr_scoreboard_input(&state, true, true, 290)) return false;

    vr_scoreboard_input(&state, true, false, 300);
    vr_scoreboard_input(&state, true, true, 320);
    return vr_scoreboard_input(&state, true, true, 480) == VR_SCOREBOARD_SHOW &&
        vr_scoreboard_input(&state, true, false, 500) == VR_SCOREBOARD_HIDE && !state.visible;
}

static bool sight_double_click(void)
{
    const struct { uint32_t time; bool available, pressed, cycle; } frames[] = {
        /* A held stick when entering play cannot start the gesture. */
        {0, true, true, false}, {40, true, false, false},
        {50, true, true, false}, {100, true, false, false},
        {200, true, true, false}, {230, true, false, true}, {240, true, false, false},
        /* A long second click goes to the scoreboard. */
        {300, true, true, false}, {330, true, false, false},
        {395, true, true, false}, {555, true, false, false},
        /* An interrupted pair cannot complete after the panel closes. */
        {640, true, true, false}, {680, true, false, false},
        {730, true, true, false}, {740, false, true, false},
        {760, true, true, false}, {800, true, false, false},
        /* Two widely separated taps cannot start a cycle. */
        {880, true, true, false}, {940, true, false, false},
        {1240, true, true, false}, {1290, true, false, false},
        /* Ticks can wrap while the player double-clicks. */
        {UINT32_MAX - 20, true, true, false}, {20, true, false, false},
        {120, true, true, false}, {180, true, false, true},
    };
    VrSightShortcut state = {0};
    for (unsigned i = 0; i < sizeof(frames) / sizeof(*frames); ++i)
        if (vr_sight_shortcut(&state, frames[i].available, frames[i].pressed, frames[i].time) != frames[i].cycle)
            return false;
    return true;
}

static bool keyboard(void)
{
    VrKeyboard state = {0};
    if (vr_keyboard_toggle(&state, true, true) ||
        vr_keyboard_toggle(&state, true, false) ||
        !vr_keyboard_toggle(&state, true, true) || !state.visible) return false;
    const VrPanelHit letter = {.u = .055f, .v = .55f, .inside = true};
    int key = vr_keyboard_hit(letter);
    if (key != 10 || vr_keyboard_press(&state, key, 1, 0) ||
        vr_keyboard_press(&state, key, 0, 1) ||
        vr_keyboard_press(&state, key, 1, 2) != 'q' ||
        vr_keyboard_press(&state, key, 1, 1000)) return false;
    const VrPanelHit shift = {.u = .15f, .v = .88f, .inside = true};
    vr_keyboard_press(&state, vr_keyboard_hit(shift), 0, 1010);
    if (vr_keyboard_press(&state, vr_keyboard_hit(shift), 1, 1020) != VR_KEY_SHIFT || !state.shifted)
        return false;
    vr_keyboard_press(&state, key, 0, 1030);
    if (vr_keyboard_press(&state, key, 1, 1040) != 'Q' || state.shifted ||
        vr_keyboard_hit((VrPanelHit){.u = .2f, .v = .2f, .inside = true}) != -1) return false;
    uint8_t pixels[VrKeyboardWidth * VrKeyboardHeight * 4];
    vr_keyboard_pixels(pixels, false, 10);
    const uint8_t *hover = pixels + (25 * VrKeyboardWidth + 2) * 4;
    if (hover[0] != 40 || hover[1] != 101 || hover[2] != 152 || hover[3] != 255)
        return false;
    if (vr_keyboard_toggle(&state, false, true) ||
        vr_keyboard_toggle(&state, true, true) || !state.visible)
        return false;
    vr_keyboard_toggle(&state, true, false);
    return vr_keyboard_toggle(&state, true, true) && !state.visible;
}

static bool keyboard_editing(void)
{
    VrKeyboard state = {.visible = true, .repeat_index = -1};
    const int left = vr_keyboard_hit((VrPanelHit){.u = .25f, .v = .98f, .inside = true});
    const int del = vr_keyboard_hit((VrPanelHit){.u = .75f, .v = .98f, .inside = true});
    const int tab = vr_keyboard_hit((VrPanelHit){.u = .95f, .v = .98f, .inside = true});
    if (left < 0 || del < 0 || tab < 0 ||
        vr_keyboard_press(&state, left, 0, UINT32_MAX-100) ||
        vr_keyboard_press(&state, left, 1, UINT32_MAX-99) != VR_KEY_LEFT ||
        vr_keyboard_press(&state, left, 1, 249) ||
        vr_keyboard_press(&state, left, 1, 250) != VR_KEY_LEFT ||
        vr_keyboard_press(&state, left, 1, 324) ||
        vr_keyboard_press(&state, left, 1, 325) != VR_KEY_LEFT ||
        vr_keyboard_press(&state, del, 1, 400) ||
        vr_keyboard_press(&state, left, 1, 500))
        return false;
    if (vr_keyboard_press(&state, del, 0, 510) ||
        vr_keyboard_press(&state, del, 1, 520) != VR_KEY_DELETE ||
        vr_keyboard_press(&state, del, NAN, 900) ||
        vr_keyboard_press(&state, del, 1, 910))
        return false;
    vr_keyboard_press(&state, tab, 0, 920);
    return vr_keyboard_press(&state, tab, 1, 930) == VR_KEY_TAB &&
        !vr_keyboard_press(&state, tab, 1, 2000);
}

/* Optimized i386 code can keep extra x87 precision. */
static bool near(float a, float b)
{
    return fabsf(a - b) < .00001f;
}

static bool cinema_fade(void)
{
    VrCinema state = {0};
    vr_cinema_update(&state, true, true, UINT32_MAX - 49, .2f);
    if (!state.camera || state.panel_light || state.world_dark != 1) return false;
    vr_cinema_update(&state, true, true, 50, .2f);
    if (!near(state.panel_light, .5f) || state.world_dark != 1) return false;
    vr_cinema_update(&state, true, true, 150, .2f);
    if (state.panel_light != 1 || state.world_dark != 1) return false;
    vr_cinema_update(&state, true, false, 250, .2f);
    if (state.camera || !near(state.panel_light, .5f) || state.world_dark != 1) return false;
    vr_cinema_update(&state, true, false, 350, .2f);
    if (state.panel_light || state.world_dark != 1) return false;
    vr_cinema_update(&state, true, false, 450, .2f);
    if (!near(state.world_dark, .5f)) return false;
    vr_cinema_update(&state, false, true, 550, .2f);
    return !state.camera && !state.panel_light && !state.world_dark;
}

int main(void)
{
    if (!anchored_panel()) return 19;
    if (!keyboard_editing()) return 20;
    VrPanelLayout panel = {2, 1.5f, 3, -.3f};
    const float origin[3] = {0, -.3f, 0}, straight[3] = {0, 0, -1};
    VrPanelHit center = vr_panel_hit(panel, origin, straight);
    if (!center.inside || center.u != .5f || center.v != .5f)
        return 1;
    const float left[3] = {-1, 0, -1}, away[3] = {0, 0, 1};
    VrPanelHit outside = vr_panel_hit(panel, origin, left);
    if (!outside.valid || outside.inside || outside.u != 0 ||
        vr_panel_hit(panel, origin, away).valid)
        return 2;

    VrPanelInput input = {0};
    if (vr_panel_input(&input, true, center, 1, 0, 0).button ||
        vr_panel_input(&input, true, center, 0, 0, 0).button ||
        vr_panel_input(&input, true, outside, 1, 0, 0).button ||
        vr_panel_input(&input, true, center, 1, 0, 0).button)
        return 3;
    vr_panel_input(&input, true, center, 0, 0, 0);
    if (vr_panel_input(&input, true, center, 1, 0, 0).button != 1)
        return 4;
    VrPanelEvents drag = vr_panel_input(&input, true, outside, .50f, 0, 0);
    if (!drag.move || drag.button)
        return 5;
    if (vr_panel_input(&input, false, outside, 1, 0, 0).button != -1 ||
        vr_panel_input(&input, true, center, 1, 0, 0).button)
        return 6;
    vr_panel_input(&input, true, center, 0, 0, 0);
    if (vr_panel_input(&input, true, center, 1, 0, 0).button != 1 ||
        vr_panel_input(&input, true, (VrPanelHit){0}, 1, 0, 0).button != -1 ||
        vr_panel_input(&input, true, center, 1, 0, 0).button)
        return 7;
    if (vr_panel_input(&input, true, center, 0, 1, UINT32_MAX - 20).scroll != 1 ||
        vr_panel_input(&input, true, center, 0, 1, 10).scroll ||
        vr_panel_input(&input, true, center, 0, 1, 300).scroll != 1 ||
        vr_panel_input(&input, true, center, 0, -1, 301).scroll != -1 ||
        vr_panel_input(&input, true, outside, 0, -1, 700).scroll)
        return 8;
    if (!scoreboard_hold()) return 9;
    if (!keyboard()) return 10;
    if (vr_scripted_camera(0, 2, false) || vr_scripted_camera(4, 0, false) ||
        vr_scripted_camera(4, 4, false) || vr_scripted_camera(4, 5, true) ||
        !vr_scripted_camera(4, 5, false) || !vr_scripted_camera(1, 2, false)) return 11;
    if (!cinema_fade()) return 12;
    if (!sight_double_click()) return 13;
    if (!panel_pointer_handoff()) return 14;
    return 0;
}
