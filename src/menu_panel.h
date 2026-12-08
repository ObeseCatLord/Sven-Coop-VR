#ifndef SVENVR_MENU_PANEL_H
#define SVENVR_MENU_PANEL_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { float width, height, distance, center_y; } VrPanelLayout;
typedef struct { float origin[3], yaw; bool active; } VrPanelAnchor;
typedef struct { float u, v; bool valid, inside; } VrPanelHit;

typedef struct {
    bool armed, pressed;
    int scroll_direction;
    uint32_t last_scroll, scroll_delay;
} VrPanelInput;

typedef struct {
    bool move;
    int button, scroll;
} VrPanelEvents;

VrPanelHit vr_panel_hit(VrPanelLayout panel, const float origin[3], const float ray[3]);
/* A missing tracked head position preserves an existing anchor. */
void vr_panel_anchor_update(VrPanelAnchor *anchor, bool available, const float head[3],
    float head_yaw, float room_yaw);
void vr_panel_anchor_center(VrPanelLayout panel, const VrPanelAnchor *anchor, float center[3]);
VrPanelHit vr_panel_anchor_hit(VrPanelLayout panel, const VrPanelAnchor *anchor,
    const float origin[3], const float ray[3]);
int vr_panel_pointer_hand(int current, unsigned preferred, const VrPanelHit hits[2],
    const float triggers[2]);
VrPanelEvents vr_panel_input(VrPanelInput *input, bool active, VrPanelHit hit,
    float trigger, float scroll_axis, uint32_t now);
bool vr_scripted_camera(int max_clients, int view_entity, bool spectator);

typedef struct {
    float panel_light, world_dark;
    uint32_t updated;
    bool camera;
} VrCinema;

void vr_cinema_update(VrCinema *state, bool available, bool camera, uint32_t now, float seconds);

typedef struct {
    uint32_t pressed_at;
    bool armed, pressed, visible;
} VrScoreboard;
typedef enum { VR_SCOREBOARD_NONE, VR_SCOREBOARD_SHOW, VR_SCOREBOARD_HIDE } VrScoreboardEvent;
VrScoreboardEvent vr_scoreboard_input(VrScoreboard *state, bool available, bool pressed, uint32_t now);

typedef struct {
    uint32_t pressed_at, first_at;
    bool armed, pressed, pending;
} VrSightShortcut;
bool vr_sight_shortcut(VrSightShortcut *state, bool available, bool pressed, uint32_t now);

#endif
