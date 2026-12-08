#define Meta_Attach AttachThrowPlugin
#include "../server/grenade.cpp"
#undef Meta_Attach

namespace {
playermove_10152_t *trial;
float original_angles[3];
VrLadderTrace original_trace;

const char *ladder_argument(int arg) { return arg == 0 ? ".svenvrladder" : "1"; }
int ladder_argument_count() { return 2; }

void check_before_movement(playermove_t *base, qboolean server)
{
    auto *candidate = reinterpret_cast<playermove_10152_t *>(base);
    if (server && base->origin[0] == 2328.f && base->origin[1] == -2304.f &&
        base->origin[2] == -190.f && candidate->cmd.buttons == IN_FORWARD &&
        candidate->cmd.viewangles[0] == 0 && candidate->cmd.viewangles[1] == 0) {
        edict_t *player = engine.pfnPEntityOfEntIndex(base->player_index + 1);
        auto argv = engine.pfnCmd_Argv;
        auto argc = engine.pfnCmd_Argc;
        engine.pfnCmd_Argv = ladder_argument;
        engine.pfnCmd_Argc = ladder_argument_count;
        client_command(player);
        engine.pfnCmd_Argv = argv;
        engine.pfnCmd_Argc = argc;
        /* RunPlayerMove provides no impact fields. Inject them into its movement command. */
        if (vr_ladder_pack(0, 180, candidate->cmd.impact_position))
            candidate->cmd.impact_index = SVENVR_LADDER_MARKER;
        trial = candidate;
        memcpy(original_angles, candidate->cmd.viewangles, sizeof(original_angles));
        memcpy(&original_trace, &candidate->PM_TraceModel, sizeof(original_trace));
    }
    before_ladder_move(base, server);
}

void check_after_movement(playermove_t *base, qboolean server)
{
    after_ladder_move(base, server);
    if (!trial || trial != reinterpret_cast<playermove_10152_t *>(base)) return;
    VrLadderTrace restored_trace;
    memcpy(&restored_trace, &trial->PM_TraceModel, sizeof(restored_trace));
    const bool original = !memcmp(original_angles, trial->cmd.viewangles, sizeof(original_angles)) &&
        !memcmp(original_angles, trial->angles, sizeof(original_angles)) && original_trace == restored_trace;
    trial->cmd.impact_index = 0;
    memset(trial->cmd.impact_position, 0, sizeof(trial->cmd.impact_position));
    engine.pfnAlertMessage(at_logged, "SvenVR ladder hook %s: %.2f units, command yaw %.1f, restored yaw %.1f\n",
        original && trial->origin[2] > -189.f ? "PASS" : "FAIL",
        trial->origin[2] + 190.f, trial->cmd.viewangles[1], trial->angles[1]);
    trial = nullptr;
}

int ladder_pre_api(DLL_FUNCTIONS *api, int *version)
{
    if (!pre_api(api, version)) return 0;
    api->pfnPM_Move = check_before_movement;
    return 1;
}

int ladder_post_api(DLL_FUNCTIONS *api, int *version)
{
    if (!post_api(api, version)) return 0;
    api->pfnPM_Move = check_after_movement;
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
