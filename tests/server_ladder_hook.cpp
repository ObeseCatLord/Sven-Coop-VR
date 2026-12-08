#define Meta_Attach AttachThrowPlugin
#include "../server/grenade.cpp"
#undef Meta_Attach
#include "pm_defs.h"
#include <cstdio>

static_assert(offsetof(playermove_10152_t, angles) == 0x44 &&
    offsetof(playermove_10152_t, movetype) == 0xdc &&
    offsetof(playermove_10152_t, nummoveent) == 0x38250 &&
    offsetof(playermove_10152_t, cmd) == 0x73a58 &&
    offsetof(playermove_10152_t, PM_TraceModel) == 0x84c3c, "Sven 5.26 movement ABI");
static_assert(sizeof(physent_t) == 0xe0 && offsetof(trace_t, fraction) == 0x10, "Sven 5.26 trace ABI");

namespace {
playermove_10152_t *movement;
decltype(playermove_10152_t::PM_TraceModel) trace_model;
float weapon_angles[3];
bool changed;

float trace_with_ladder_angles(physent_t *entity, float *start, float *end, trace_t *trace)
{
    float result = trace_model(entity, start, end, trace);
    if (!changed && movement->movetype == MOVETYPE_FLY && entity->skin == CONTENTS_LADDER &&
        trace->fraction >= 0.f && trace->fraction < 1.f) {
        for (int i = 0; i < 3; ++i) weapon_angles[i] = movement->angles[i];
        movement->angles[0] = 0;
        movement->angles[1] = 180;
        movement->angles[2] = 0;
        changed = true;
    }
    return result;
}

void before_player_move(playermove_t *base, qboolean server)
{
    meta->mres = MRES_IGNORED;
    if (!server || movement || base->origin[0] != 2328.f || base->origin[1] != -2304.f ||
        base->origin[2] != -190.f) return;
    auto *candidate = reinterpret_cast<playermove_10152_t *>(base);
    if (candidate->nummoveent < 1 || candidate->nummoveent > MAX_MOVEENTS ||
        candidate->cmd.viewangles[0] != 0 || candidate->cmd.viewangles[1] != 0 ||
        candidate->cmd.buttons != IN_FORWARD || !candidate->PM_TraceModel) return;
    changed = false;
    movement = candidate;
    trace_model = candidate->PM_TraceModel;
    candidate->PM_TraceModel = trace_with_ladder_angles;
}

void after_player_move(playermove_t *base, qboolean)
{
    meta->mres = MRES_IGNORED;
    if (reinterpret_cast<playermove_10152_t *>(base) != movement) return;
    movement->PM_TraceModel = trace_model;
    if (changed) {
        bool original = movement->cmd.viewangles[0] == 0 && movement->cmd.viewangles[1] == 0 &&
            weapon_angles[0] == 0 && weapon_angles[1] == 0;
        for (int i = 0; i < 3; ++i) movement->angles[i] = weapon_angles[i];
        std::printf("SvenVR ladder hook %s: %.2f units, command yaw %.1f, restored yaw %.1f\n",
            original && movement->origin[2] > -189.f ? "PASS" : "FAIL",
            movement->origin[2] + 190.f, movement->cmd.viewangles[1], movement->angles[1]);
    }
    movement = nullptr;
}

int ladder_pre_api(DLL_FUNCTIONS *api, int *version)
{
    if (!pre_api(api, version)) return 0;
    api->pfnPM_Move = before_player_move;
    return 1;
}

int ladder_post_api(DLL_FUNCTIONS *api, int *version)
{
    if (!post_api(api, version)) return 0;
    api->pfnPM_Move = after_player_move;
    return 1;
}
}

C_DLLEXPORT int Meta_Attach(PLUG_LOADTIME now, META_FUNCTIONS *callbacks, meta_globals_t *state, gamedll_funcs_t *game)
{
    if (!AttachThrowPlugin(now, callbacks, state, game)) return 0;
    callbacks->pfnGetEntityAPI2 = ladder_pre_api;
    callbacks->pfnGetEntityAPI2_Post = ladder_post_api;
    return 1;
}
