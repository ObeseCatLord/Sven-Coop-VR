#include "menu_panel.h"
#include <math.h>

VrPanelHit vr_panel_hit(VrPanelLayout panel, const float origin[3], const float ray[3])
{
    VrPanelHit hit = {0};
    if (!(panel.width > 0 && panel.height > 0 && panel.distance >= 0 && ray[2] < -.001f))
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

void vr_panel_anchor_update(VrPanelAnchor *anchor, bool available, const float head[3],
    float head_yaw, float room_yaw)
{
    if (!available) {
        anchor->active = false;
        return;
    }
    if (anchor->active || !head || !isfinite(head_yaw) ||
        !isfinite(head[0]) || !isfinite(head[1]) || !isfinite(head[2])) return;
    /* Lambda1VR-PC uses the recentered heading when it is still in view. */
    const float turn = 6.28318530718f, limit = .6108652382f; /* 35 degrees */
    float yaw = isfinite(room_yaw) && fabsf(remainderf(head_yaw-room_yaw, turn)) <= limit
        ? room_yaw : head_yaw;
    *anchor = (VrPanelAnchor){.origin = {head[0], head[1], head[2]}, .yaw = yaw, .active = true};
}

void vr_panel_anchor_center(VrPanelLayout panel, const VrPanelAnchor *anchor, float center[3])
{
    center[0] = anchor->origin[0] - sinf(anchor->yaw)*panel.distance;
    center[1] = anchor->origin[1] + panel.center_y;
    center[2] = anchor->origin[2] - cosf(anchor->yaw)*panel.distance;
}

VrPanelHit vr_panel_anchor_hit(VrPanelLayout panel, const VrPanelAnchor *anchor,
    const float origin[3], const float ray[3])
{
    float x = origin[0]-anchor->origin[0], z = origin[2]-anchor->origin[2];
    float cosine = cosf(anchor->yaw), sine = sinf(anchor->yaw);
    const float from[3] = {cosine*x - sine*z, origin[1]-anchor->origin[1], sine*x + cosine*z};
    const float direction[3] = {cosine*ray[0] - sine*ray[2], ray[1], sine*ray[0] + cosine*ray[2]};
    return vr_panel_hit(panel, from, direction);
}

int vr_panel_pointer_hand(int current, unsigned preferred, const VrPanelHit hits[2],
    const float triggers[2])
{
    const bool available[2] = {hits[0].valid && isfinite(triggers[0]), hits[1].valid && isfinite(triggers[1])};
    if (current >= 0 && available[current] && triggers[current] > .45f) return current;
    unsigned alternate = 1 - preferred;
    if (available[preferred] && hits[preferred].inside) return (int)preferred;
    if (available[alternate] && hits[alternate].inside) return (int)alternate;
    if (available[preferred]) return (int)preferred;
    return available[alternate] ? (int)alternate : -1;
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
        /* Rounding can leave a trace of light that would hold back the next fade. */
        float light = state->panel_light - step;
        state->panel_light = light > .0001f ? light : 0;
    } else if (!state->camera) {
        state->world_dark = fmaxf(0, state->world_dark - step);
    }
    state->camera = camera;
    state->updated = now;
}

enum { ScoreboardHoldMs = 160, SightDoubleClickMs = 350 };

VrScoreboardEvent vr_scoreboard_input(VrScoreboard *state, bool available, bool pressed, uint32_t now)
{
    /* Leave time for the two-stick menu chord to resolve. */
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
    if (now - state->pressed_at < ScoreboardHoldMs) return VR_SCOREBOARD_NONE;
    state->visible = true;
    return VR_SCOREBOARD_SHOW;
}

bool vr_sight_shortcut(VrSightShortcut *state, bool available, bool pressed, uint32_t now)
{
    if (!available) {
        *state = (VrSightShortcut){0};
        return false;
    }
    if (state->pending && now - state->first_at > SightDoubleClickMs) state->pending = false;
    if (pressed) {
        if (state->armed && !state->pressed) {
            state->pressed = true;
            state->pressed_at = now;
        }
        return false;
    }
    state->armed = true;
    if (!state->pressed) return false;
    state->pressed = false;
    if (now - state->pressed_at >= ScoreboardHoldMs) {
        state->pending = false;
        return false;
    }
    bool cycle = state->pending;
    state->pending = !cycle;
    state->first_at = state->pressed_at;
    return cycle;
}
