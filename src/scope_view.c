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
    return tan(hud_fov * .008726646259971648);
}
