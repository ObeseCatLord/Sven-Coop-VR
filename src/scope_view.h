#ifndef SVENVR_SCOPE_VIEW_H
#define SVENVR_SCOPE_VIEW_H

float vr_scope_default_fov(float default_fov);
/* Returns zero for an unzoomed or unavailable Sven HUD FOV. */
double vr_scope_tangent(float hud_fov, float default_fov);

#endif
