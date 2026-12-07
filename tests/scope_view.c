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
    return 0;
}
