#include "scope_view.h"
#include <math.h>

static bool stabilizes_scope(void)
{
    const int64_t start = INT64_C(1000000000), frame = INT64_C(13888889);
    VrScopeAim state = {0};
    vr_scope_select(&state, true, true, false, true);
    float aim[3] = {10, 179, 30};
    vr_scope_filter(&state, true, aim, start);
    if (aim[0] != 10 || aim[1] != 179) return false;

    aim[0] = 18;
    aim[1] = -173;
    vr_scope_filter(&state, true, aim, start + frame);
    if (fabsf(aim[0] - 11) > .001f || fabsf(aim[1] - 180) > .001f || aim[2] != 30) return false;
    aim[0] = 40;
    aim[1] = 90;
    /* The rendered scope and usercmd read the same filtered sample. */
    vr_scope_filter(&state, true, aim, start + frame);
    if (fabsf(aim[0] - 11) > .001f || fabsf(aim[1] - 180) > .001f) return false;

    vr_scope_select(&state, true, false, true, true);
    vr_scope_select(&state, true, true, true, true);
    if (!state.stable || state.valid) return false;
    vr_scope_select(&state, true, true, false, true);
    vr_scope_select(&state, true, true, true, true);
    vr_scope_select(&state, true, true, true, true);
    aim[1] = -80;
    vr_scope_filter(&state, true, aim, start + frame);
    if (state.stable || aim[1] != -80) return false;

    vr_scope_select(&state, false, true, false, true);
    vr_scope_select(&state, true, true, false, true);
    vr_scope_filter(&state, true, aim, start + 2*frame);
    if (!state.stable || aim[1] != -80) return false;

    aim[1] = 0;
    vr_scope_filter(&state, true, aim, start + 3*frame);
    if (fabsf(aim[1] + 70) > .001f) return false;
    aim[1] = 40;
    vr_scope_filter(&state, true, aim, start + 100*frame);
    return aim[1] == 40;
}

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
    if (!stabilizes_scope()) return 5;
    return 0;
}
