#ifndef SVENVR_SCOPE_VIEW_H
#define SVENVR_SCOPE_VIEW_H

/* The square inset and its distance determine its apparent field of view. */
#include "aim_beam.h"
#include "locomotion.h"
#include "menu_panel.h"
#include <openxr/openxr.h>
#include <stdbool.h>
#include <stdint.h>

#define VR_SCOPE_WIDTH_M .38f
#define VR_SCOPE_DISTANCE_M 1.5f
#define VR_SCOPE_RING_INNER .94f

typedef struct {
    XrPosef pose;
    float width; /* Zero selects the centered, head-relative layout. */
} VrScopePlacement;

/* Place the inset along the filtered shot direction, at the tracked grip's distance. */
VrScopePlacement vr_scope_follow(XrVector3f head, XrVector3f grip, const float shot_angles[3],
    float body_yaw);
/* Mount is forward, right, up, and lens diameter in GoldSrc units. */
VrScopePlacement vr_scope_mount(XrVector3f head, const float viewer[3], const float gun_origin[3],
    const float gun_angles[3], float body_yaw, const float mount[4], bool left_handed);
VrScopePlacement vr_scope_mount_world(XrVector3f head, const float viewer[3], const float center[3],
    const float shot_angles[3], float body_yaw, float diameter);
double vr_scope_mount_tangent(VrScopePlacement placement, XrVector3f head, double tangent);

float vr_scope_default_fov(float default_fov);
/* Returns zero for an unzoomed or unavailable Sven HUD FOV. */
double vr_scope_tangent(float hud_fov, float default_fov);

typedef struct {
    float fov;
    int weapon;
    bool stale;
} VrScopeZoom;

void vr_scope_observe_zoom(VrScopeZoom *zoom, int weapon, float fov, float default_fov);
double vr_scope_weapon_tangent(const VrScopeZoom *zoom, int weapon, float default_fov);

typedef struct {
    int weapon, step;
    bool zoom_ready, walk_blocked;
} VrScopeStick;

/* Returns whether the movement stick can feed the stock command this frame. */
bool vr_scope_stick(VrScopeStick *state, int weapon, bool scoped, bool adjust, VrMoveAxes axes);
double vr_scope_lens_tangent(const VrScopeStick *state, int weapon, double stock_tangent);

/* The stock shot uses the simulation origin and view height, without VR lean. */
bool vr_scope_origin(float origin[3], const float player[3], const float view_height[3]);

/* Trace the unspread shot ray, then project a surface hit for each eye. */
VrAimBeam vr_aim_beam(const float shot_origin[3], const float shot_angles[3], VrViewTrace trace);
bool vr_aim_impact(float point[3], const float shot_origin[3], const float shot_angles[3], VrViewTrace trace);
/* FOV bounds are the left, right, down and up tangents, in that order. */
VrPanelHit vr_aim_project(const float point[3], const float origin[3], const float angles[3],
    const float fov[4], VrViewTrace trace);

typedef struct {
    float pitch, yaw;
    int64_t sample_time;
    bool scoped, stable, switch_armed, valid;
} VrScopeAim;

void vr_scope_select(VrScopeAim *state, bool scoped, bool aiming, bool switch_available,
    bool pressed, bool default_stable);
/* Filter tracking-relative aim once per OpenXR sample. Apply body turning afterward. */
void vr_scope_filter(VrScopeAim *state, bool scoped, float angles[3], int64_t sample_time);

typedef enum {
    VrProximityIdle, VrProximityApproach, VrProximityEntering, VrProximityScoped, VrProximityExiting
} VrProximityStage;

typedef struct {
    int weapon;
    VrProximityStage stage;
    uint32_t toggled_at;
    bool close_to_head;
} VrScopeProximity;

typedef struct {
    int weapon;
    float distance, fov, default_fov;
    bool braced, released, can_toggle, manual;
} VrScopeProximityInput;

/* Request one stock zoom button press. Distance is in metres, or NAN when tracking is unavailable. */
bool vr_scope_proximity(VrScopeProximity *state, VrScopeProximityInput input, uint32_t now);

#endif
