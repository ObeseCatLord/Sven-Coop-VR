#include <array>
#include <cstddef>
#include <cstring>
#include "extdll.h"
#include "meta_api.h"
#include "h_export.h"
#include "usercmd.h"
#include "pm_defs.h"
#include "grenade_command.h"
#include "ladder_move.h"

static_assert(offsetof(usercmd_t, impact_index) == 36 &&
    offsetof(usercmd_t, impact_position) == 40, "Sven 5.26 usercmd impact ABI");
static_assert(offsetof(playermove_10152_t, origin) == LadderOrigin &&
    offsetof(playermove_10152_t, angles) == LadderAngles &&
    offsetof(playermove_10152_t, movetype) == LadderMoveType &&
    offsetof(playermove_10152_t, nummoveent) == LadderEntityCount &&
    offsetof(playermove_10152_t, moveents) == LadderEntities &&
    offsetof(playermove_10152_t, cmd) + offsetof(usercmd_t, buttons) == LadderCmdButtons &&
    offsetof(playermove_10152_t, cmd) + offsetof(usercmd_t, impact_index) == LadderCmdMarker &&
    offsetof(playermove_10152_t, cmd) + offsetof(usercmd_t, impact_position) == LadderCmdData &&
    offsetof(playermove_10152_t, PM_TraceModel) == LadderModelTrace &&
    sizeof(physent_t) == LadderEntitySize && offsetof(physent_t, skin) == LadderEntitySkin &&
    offsetof(trace_t, fraction) == LadderTraceFraction, "Sven 5.26 ladder ABI");

namespace {
struct EntityIdentity {
    edict_t *entity;
    int serial;
};

struct Throw {
    int user_id;
    float confirmed_at;
    int ladder_user_id;
    float ladder_confirmed_at;
    bool pending, released;
    float offset[3], velocity[3];
    unsigned prior_count;
    std::array<EntityIdentity, 32> prior;
};

enginefuncs_t engine;
globalvars_t *globals;
meta_globals_t *meta;
mutil_funcs_t *metamod;
std::array<Throw, 65> throws;
VrLadderMove ladder_movement{};
constexpr float confirmation_lifetime = 4.f;

Throw *state(const edict_t *player)
{
    int slot = engine.pfnIndexOfEdict(player);
    return slot > 0 && static_cast<size_t>(slot) < throws.size() ? &throws[slot] : nullptr;
}

void client_command(edict_t *player)
{
    meta->mres = MRES_IGNORED;
    bool ladder = !std::strcmp(engine.pfnCmd_Argv(0), ".svenvrladder");
    if (!ladder && std::strcmp(engine.pfnCmd_Argv(0), ".svenvrthrow")) return;
    meta->mres = MRES_SUPERCEDE;
    Throw *sample = state(player);
    if (!sample || engine.pfnCmd_Argc() != 2 || std::strcmp(engine.pfnCmd_Argv(1), "1")) return;
    int id = engine.pfnGetPlayerUserId(player);
    int &confirmed_id = ladder ? sample->ladder_user_id : sample->user_id;
    float &confirmed_at = ladder ? sample->ladder_confirmed_at : sample->confirmed_at;
    if (id <= 0 || (id == confirmed_id && globals->time - confirmed_at < .75f)) return;
    int message = metamod->pfnGetUserMsgID(PLID, "TextMsg", nullptr);
    if (message <= 0) return;
    confirmed_id = id;
    confirmed_at = globals->time;
    engine.pfnMessageBegin(MSG_ONE, message, nullptr, player);
    engine.pfnWriteByte(2);
    engine.pfnWriteString(ladder ? SVENVR_LADDER_REPLY + 1 : SVENVR_GRENADE_REPLY + 1);
    engine.pfnMessageEnd();
}

void before_ladder_move(playermove_t *movement, qboolean server)
{
    meta->mres = MRES_IGNORED;
    if (!server || !movement || ladder_movement.movement || movement->player_index < 0 ||
        movement->player_index >= globals->maxClients ||
        static_cast<unsigned>(movement->player_index) >= throws.size() - 1) return;
    const Throw &sample = throws[static_cast<unsigned>(movement->player_index) + 1];
    if (!sample.ladder_user_id || globals->time - sample.ladder_confirmed_at >= confirmation_lifetime) return;
    edict_t *player = engine.pfnPEntityOfEntIndex(movement->player_index + 1);
    if (!player || player->free || sample.ladder_user_id != engine.pfnGetPlayerUserId(player)) return;
    vr_ladder_begin(&ladder_movement, movement);
}

void after_ladder_move(playermove_t *movement, qboolean)
{
    meta->mres = MRES_IGNORED;
    if (movement && reinterpret_cast<unsigned char *>(movement) == ladder_movement.movement)
        vr_ladder_end(&ladder_movement);
}

void command_start(const edict_t *player, const usercmd_t *command, unsigned)
{
    meta->mres = MRES_IGNORED;
    Throw *sample = state(player);
    if (!sample) return;
    sample->pending = sample->released = false;
    if (command->impact_index != SVENVR_GRENADE_MARKER || (command->buttons & (IN_ATTACK | IN_ATTACK2)) ||
        !sample->user_id || globals->time - sample->confirmed_at >= confirmation_lifetime ||
        sample->user_id != engine.pfnGetPlayerUserId(const_cast<edict_t *>(player)))
        return;
    sample->pending = vr_grenade_unpack(command->impact_position, sample->offset, sample->velocity);
}

void command_end(const edict_t *player)
{
    meta->mres = MRES_IGNORED;
    if (Throw *sample = state(player)) sample->pending = sample->released = false;
}

edict_t *next_grenade(edict_t *prior)
{
    edict_t *entity = engine.pfnFindEntityByString(prior, "classname", "grenade");
    return entity && engine.pfnIndexOfEdict(entity) > 0 ? entity : nullptr;
}

void before_move(edict_t *player)
{
    meta->mres = MRES_IGNORED;
    Throw *sample = state(player);
    if (!sample || !sample->pending) return;
    sample->pending = false;
    const char *viewmodel = engine.pfnSzFromIndex(player->v.viewmodel);
    if (!(player->v.oldbuttons & IN_ATTACK) || (player->v.button & (IN_ATTACK | IN_ATTACK2)) ||
        player->v.deadflag != DEAD_NO || !viewmodel || std::strcmp(viewmodel, "models/v_grenade.mdl"))
        return;
    sample->prior_count = 0;
    for (edict_t *entity = next_grenade(nullptr); entity; entity = next_grenade(entity)) {
        if (entity->v.owner != player) continue;
        if (sample->prior_count == sample->prior.size()) return;
        sample->prior[sample->prior_count++] = {entity, entity->serialnumber};
    }
    sample->released = true;
}

void after_move(edict_t *player)
{
    meta->mres = MRES_IGNORED;
    Throw *sample = state(player);
    if (!sample || !sample->released) return;
    sample->released = false;
    if (player->v.deadflag != DEAD_NO) return;
    float eye[3], hand[3];
    for (unsigned i = 0; i < 3; ++i) {
        eye[i] = player->v.origin[i] + player->v.view_ofs[i];
        hand[i] = eye[i] + sample->offset[i];
    }
    edict_t *candidate = nullptr;
    for (edict_t *entity = next_grenade(nullptr); entity; entity = next_grenade(entity)) {
        if (entity->v.owner != player || entity->v.movetype != MOVETYPE_BOUNCE) continue;
        float distance_squared = 0.f;
        for (unsigned i = 0; i < 3; ++i) {
            float distance = entity->v.origin[i] - eye[i];
            distance_squared += distance*distance;
        }
        if (distance_squared > 32.f*32.f) continue;
        bool existed = false;
        for (unsigned i = 0; i < sample->prior_count; ++i) {
            const EntityIdentity &prior = sample->prior[i];
            if (prior.entity == entity && prior.serial == entity->serialnumber) {
                existed = true;
                break;
            }
        }
        if (existed) continue;
        if (candidate) return;
        candidate = entity;
    }
    if (!candidate) return;
    TraceResult trace{};
    engine.pfnTraceLine(eye, hand, 0, player, &trace);
    if (trace.fStartSolid || trace.fAllSolid || trace.flFraction < 1.f) return;
    engine.pfnSetOrigin(candidate, hand);
    for (unsigned i = 0; i < 3; ++i) candidate->v.velocity[i] = sample->velocity[i] + player->v.velocity[i];
}

void client_disconnect(edict_t *player)
{
    meta->mres = MRES_IGNORED;
    if (Throw *sample = state(player)) *sample = {};
}

void server_deactivate()
{
    meta->mres = MRES_IGNORED;
    throws = {};
}

int pre_api(DLL_FUNCTIONS *api, int *version)
{
    if (*version != INTERFACE_VERSION) { *version = INTERFACE_VERSION; return 0; }
    *api = {};
    api->pfnServerDeactivate = server_deactivate;
    api->pfnClientDisconnect = client_disconnect;
    api->pfnClientCommand = client_command;
    api->pfnCmdStart = command_start;
    api->pfnCmdEnd = command_end;
    api->pfnPlayerPreThink = before_move;
    api->pfnPM_Move = before_ladder_move;
    return 1;
}

int post_api(DLL_FUNCTIONS *api, int *version)
{
    if (*version != INTERFACE_VERSION) { *version = INTERFACE_VERSION; return 0; }
    *api = {};
    api->pfnPlayerPostThink = after_move;
    api->pfnPM_Move = after_ladder_move;
    return 1;
}
}

plugin_info_t Plugin_info{META_INTERFACE_VERSION, "SvenVR movement and throws", "2", __DATE__,
    "Sven Co-op VR", "https://github.com/ObeseCatLord/Sven-Coop-VR", "SVENVR", PT_STARTUP, PT_ANYTIME};

void WINAPI GiveFnptrsToDll(enginefuncs_t *source, globalvars_t *engine_globals)
{
    engine = *source;
    globals = engine_globals;
}

int Meta_Query(const char *version, plugin_info_t **info, mutil_funcs_t *functions)
{
    *info = &Plugin_info;
    metamod = functions;
    return std::strcmp(version, META_INTERFACE_VERSION) == 0;
}

int Meta_Attach(PLUG_LOADTIME, META_FUNCTIONS *callbacks, meta_globals_t *state, gamedll_funcs_t *)
{
    meta = state;
    *callbacks = {};
    callbacks->pfnGetEntityAPI2 = pre_api;
    callbacks->pfnGetEntityAPI2_Post = post_api;
    return 1;
}

int Meta_Detach(PLUG_LOADTIME, PL_UNLOAD_REASON) { return 1; }
