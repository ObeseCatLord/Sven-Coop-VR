#include "scope_view.h"
#include <math.h>

int main(void)
{
    double inset = VR_SCOPE_WIDTH_M / (2.0 * VR_SCOPE_DISTANCE_M);
    double twenty = vr_scope_tangent(20, 90), forty = vr_scope_tangent(40, 90);
    if (fabs(inset / twenty - 5.6712818) > .000001 ||
        fabs(inset / forty - 2.7474774) > .000001 ||
        fabs(vr_scope_tangent(20, NAN) - twenty) > .000001 ||
        vr_scope_tangent(40, 70) <= forty ||
        vr_scope_tangent(89, 90) >= inset)
        return 1;
    if (vr_scope_tangent(90, 90) || vr_scope_tangent(89.75f, 90) ||
        vr_scope_tangent(110, 90) || vr_scope_tangent(0, 90) ||
        vr_scope_tangent(NAN, 90) || vr_scope_tangent(INFINITY, 90))
        return 2;
    const float player[3] = {123, -321, 15};
    const float standing[3] = {0, 0, 28}, crouched[3] = {0, 0, 12};
    const float bad_height[3] = {0, 0, NAN};
    float origin[3];
    if (!vr_scope_origin(origin, player, standing) ||
        origin[0] != 123 || origin[1] != -321 || origin[2] != 43)
        return 3;
    if (!vr_scope_origin(origin, player, crouched) || origin[2] != 27 ||
        vr_scope_origin(origin, player, bad_height))
        return 4;
    return 0;
}
