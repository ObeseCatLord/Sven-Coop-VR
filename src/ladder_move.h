#ifndef SVENVR_LADDER_MOVE_H
#define SVENVR_LADDER_MOVE_H

#include "ladder_command.h"
#include <string.h>

/* Verified against both Sven 5.26 client binaries and the stock Linux server. */
enum {
    LadderOrigin = 0x38, LadderAngles = 0x44, LadderMoveType = 0xdc,
    LadderEntityCount = 0x38250, LadderEntities = 0x38254, LadderEntitySize = 0xe0,
    LadderEntitySkin = 0x64, LadderMaxEntities = 64,
    LadderCmdButtons = 0x73a76, LadderCmdMarker = 0x73a7c, LadderCmdData = 0x73a80,
    LadderModelTrace = 0x84c3c, LadderTraceFraction = 0x10,
    LadderMovementFly = 5, LadderBrushContents = -16
};

typedef float (*VrLadderTrace)(void *, float *, float *, void *);
typedef struct VrLadderMove {
    unsigned char *movement;
    struct VrLadderMove *previous;
    VrLadderTrace original;
    float angles[3], weapon_angles[3];
    unsigned count;
    bool applied;
} VrLadderMove;

static VrLadderMove *vr_ladder_active_move;

static inline bool vr_ladder_sample(const void *data, float angles[3])
{
    const unsigned char *movement = (const unsigned char *)data;
    uint16_t buttons;
    int32_t marker;
    float packed[3];
    memcpy(&buttons, movement + LadderCmdButtons, sizeof(buttons));
    memcpy(&marker, movement + LadderCmdMarker, sizeof(marker));
    if (marker != SVENVR_LADDER_MARKER || !(buttons & SVENVR_LADDER_DIRECTION_BUTTONS) ||
        (buttons & (1u << 1))) return false;
    memcpy(packed, movement + LadderCmdData, sizeof(packed));
    return vr_ladder_unpack(packed, angles);
}

static float vr_ladder_trace(void *entity, float *start, float *end, void *trace)
{
    VrLadderMove *scope = vr_ladder_active_move;
    float result = scope->original(entity, start, end, trace);
    unsigned char *move = scope->movement;
    uintptr_t offset = (uintptr_t)entity - (uintptr_t)(move + LadderEntities);
    if (scope->applied || (void *)start != move + LadderOrigin ||
        offset >= scope->count*LadderEntitySize || offset % LadderEntitySize) return result;
    int32_t type, skin;
    float fraction;
    memcpy(&type, move + LadderMoveType, sizeof(type));
    memcpy(&skin, (const unsigned char *)entity + LadderEntitySkin, sizeof(skin));
    memcpy(&fraction, (const unsigned char *)trace + LadderTraceFraction, sizeof(fraction));
    if (type != LadderMovementFly || skin != LadderBrushContents || !(fraction >= 0.f && fraction < 1.f))
        return result;
    memcpy(scope->weapon_angles, move + LadderAngles, sizeof(scope->weapon_angles));
    memcpy(move + LadderAngles, scope->angles, sizeof(scope->angles));
    scope->applied = true;
    return result;
}

static inline bool vr_ladder_begin(VrLadderMove *scope, void *data)
{
    unsigned char *move = (unsigned char *)data;
    if (!move || !vr_ladder_sample(move, scope->angles)) return false;
    memcpy(&scope->count, move + LadderEntityCount, sizeof(scope->count));
    if (!scope->count || scope->count > LadderMaxEntities) return false;
    memcpy(&scope->original, move + LadderModelTrace, sizeof(scope->original));
    if (!scope->original || scope->original == vr_ladder_trace) return false;
    scope->movement = move;
    scope->previous = vr_ladder_active_move;
    scope->applied = false;
    vr_ladder_active_move = scope;
    VrLadderTrace hook = vr_ladder_trace;
    memcpy(move + LadderModelTrace, &hook, sizeof(hook));
    return true;
}

static inline void vr_ladder_end(VrLadderMove *scope)
{
    if (scope->applied)
        memcpy(scope->movement + LadderAngles, scope->weapon_angles, sizeof(scope->weapon_angles));
    memcpy(scope->movement + LadderModelTrace, &scope->original, sizeof(scope->original));
    vr_ladder_active_move = scope->previous;
    scope->movement = NULL;
}
#endif
