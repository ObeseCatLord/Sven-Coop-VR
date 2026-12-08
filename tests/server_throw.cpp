#define Meta_Attach AttachThrowPlugin
#include "../server/grenade.cpp"
#undef Meta_Attach
#include <cstdio>

static const char *test_argument(int arg)
{
    return arg == 0 ? ".svenvrthrow" : "1";
}
static int test_argument_count() { return 2; }

static void test_command_start(const edict_t *player, const usercmd_t *command, unsigned seed)
{
    usercmd_t tagged = *command;
    float yaw = command->viewangles[1];
    if (yaw == 90.f || yaw == 100.f || yaw == 110.f || yaw == 120.f || yaw == 130.f) {
        const float offset[] = {2, yaw == 130.f ? 54.f : 12.f, 0};
        const float speed[] = {60, 105, 30};
        auto argv = engine.pfnCmd_Argv;
        auto argc = engine.pfnCmd_Argc;
        engine.pfnCmd_Argv = test_argument;
        engine.pfnCmd_Argc = test_argument_count;
        if (yaw != 120.f) client_command(const_cast<edict_t *>(player));
        else state(player)->confirmed_at = globals->time - 5.f;
        engine.pfnCmd_Argv = argv;
        engine.pfnCmd_Argc = argc;
        if (vr_grenade_pack(offset, speed, tagged.impact_position)) tagged.impact_index = SVENVR_GRENADE_MARKER;
        if (yaw == 100.f) tagged.impact_position[0] += .01f;
        if (yaw == 110.f && !(command->buttons & IN_ATTACK)) tagged.impact_index = 0;
        std::printf("THROW FIXTURE: command yaw %.0f from user %d buttons %hu tag %d\n",
            yaw, engine.pfnGetPlayerUserId(const_cast<edict_t*>(player)), command->buttons, tagged.impact_index);
    }
    command_start(player, &tagged, seed);
}
static int pre_fixture(DLL_FUNCTIONS *api, int *version)
{
    if (!pre_api(api, version)) return 0;
    api->pfnCmdStart = test_command_start;
    return 1;
}
C_DLLEXPORT int Meta_Attach(PLUG_LOADTIME now, META_FUNCTIONS *callbacks, meta_globals_t *state, gamedll_funcs_t *game)
{
    if (!AttachThrowPlugin(now, callbacks, state, game)) return 0;
    callbacks->pfnGetEntityAPI2 = pre_fixture;
    return 1;
}
