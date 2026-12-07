#ifndef SVENVR_SCOPE_VIEW_H
#define SVENVR_SCOPE_VIEW_H

/* The square inset and its distance determine its apparent field of view. */
#define VR_SCOPE_WIDTH_M .38f
#define VR_SCOPE_DISTANCE_M 1.5f

float vr_scope_default_fov(float default_fov);
/* Returns zero for an unzoomed or unavailable Sven HUD FOV. */
double vr_scope_tangent(float hud_fov, float default_fov);

#endif
