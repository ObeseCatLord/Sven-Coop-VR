#include "menu_panel.h"
#include <math.h>

VrPanelHit vr_panel_hit(VrPanelLayout panel, const float origin[3], const float ray[3])
{
    VrPanelHit hit = {0};
    if (!(panel.width > 0 && panel.height > 0 && panel.distance > 0 && ray[2] < -.001f))
        return hit;
    float distance = (-panel.distance - origin[2]) / ray[2];
    float u = (origin[0] + ray[0] * distance) / panel.width + .5f;
    float v = .5f - (origin[1] + ray[1] * distance - panel.center_y) / panel.height;
    if (!(distance > 0) || !isfinite(u) || !isfinite(v))
        return hit;
    hit.inside = u >= 0 && u < 1 && v >= 0 && v < 1;
    hit.valid = true;
    hit.u = fmaxf(0, fminf(.999999f, u));
    hit.v = fmaxf(0, fminf(.999999f, v));
    return hit;
}

VrPanelEvents vr_panel_input(VrPanelInput *input, bool active, VrPanelHit hit,
    float trigger, float scroll_axis, uint32_t now)
{
    VrPanelEvents events = {0};
    if (!active || !hit.valid || !isfinite(trigger)) {
        if (input->pressed) events.button = -1;
        *input = (VrPanelInput){0};
        return events;
    }
    events.move = hit.inside || input->pressed;
    if (trigger <= .45f) {
        input->armed = true;
        if (input->pressed) events.button = -1;
        input->pressed = false;
    } else if (input->armed && trigger > .55f) {
        input->armed = false;
        if (hit.inside) {
            input->pressed = true;
            events.button = 1;
        }
    }
    int direction = hit.inside && !input->pressed ?
        (scroll_axis > .65f ? 1 : (scroll_axis < -.65f ? -1 : 0)) : 0;
    if (direction && (input->scroll_direction != direction || now - input->last_scroll >= input->scroll_delay)) {
        events.scroll = direction;
        input->scroll_delay = input->scroll_direction == direction ? 100u : 290u;
        input->last_scroll = now;
    }
    input->scroll_direction = direction;
    return events;
}

bool vr_scripted_camera(int max_clients, int view_entity, bool spectator)
{
    return !spectator && max_clients > 0 && view_entity > max_clients;
}

void vr_cinema_update(VrCinema *state, bool available, bool camera, uint32_t now, float seconds)
{
    if (!available || !(seconds > 0)) {
        *state = (VrCinema){0};
        return;
    }
    float step = fminf(now - state->updated, 100.f) / (seconds * 1000.f);
    if (camera) {
        if (state->camera || state->panel_light > 0)
            state->panel_light = fminf(1, state->panel_light + step);
        state->world_dark = 1;
    } else if (state->panel_light > 0) {
        state->panel_light = fmaxf(0, state->panel_light - step);
    } else if (!state->camera) {
        state->world_dark = fmaxf(0, state->world_dark - step);
    }
    state->camera = camera;
    state->updated = now;
}

VrScoreboardEvent vr_scoreboard_input(VrScoreboard *state, bool available, bool pressed, uint32_t now)
{
    /* Leave time for the two-stick menu chord to resolve. */
    const uint32_t hold_ms = 160;
    if (!available || !pressed) {
        bool was_visible = state->visible;
        *state = (VrScoreboard){.armed = available};
        return was_visible ? VR_SCOREBOARD_HIDE : VR_SCOREBOARD_NONE;
    }
    if (!state->armed || state->visible) return VR_SCOREBOARD_NONE;
    if (!state->pressed) {
        state->pressed = true;
        state->pressed_at = now;
    }
    if (now - state->pressed_at < hold_ms) return VR_SCOREBOARD_NONE;
    state->visible = true;
    return VR_SCOREBOARD_SHOW;
}
