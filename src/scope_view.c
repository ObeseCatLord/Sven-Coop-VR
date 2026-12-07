#include "scope_view.h"
#include <math.h>

float vr_scope_default_fov(float default_fov)
{
    return default_fov >= 45 && default_fov <= 140 ? default_fov : 90;
}

double vr_scope_tangent(float hud_fov, float default_fov)
{
    default_fov = vr_scope_default_fov(default_fov);
    if (!(hud_fov >= 1 && hud_fov < default_fov - .5f)) return 0;
    const double half_degrees_to_radians = .008726646259971648;
    const double display_tangent = VR_SCOPE_WIDTH_M / (2.0 * VR_SCOPE_DISTANCE_M);
    const double relative_fov = tan(hud_fov * half_degrees_to_radians) /
        tan(default_fov * half_degrees_to_radians);
    return display_tangent * relative_fov;
}
