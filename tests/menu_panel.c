#include "menu_panel.h"
#include <math.h>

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

int main(void)
{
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
    return 0;
}
