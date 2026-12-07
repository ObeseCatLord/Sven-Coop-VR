#include "world_brush.h"
#include <math.h>
#include <string.h>

bool vr_brush_capture(VrBrushFrame *frame, int type, const void *entity, const char *name)
{
    enum {
        NormalEntity = 0, MaskedMode = 4, NoDraw = 128,
        EffectsOffset = 0x2ec, RenderModeOffset = 0x2f8, RenderPoseOffset = 0xb48,
    };
    if (type != NormalEntity || !entity || !name || *name++ != '*' || *name < '1' || *name > '9')
        return false;
    VrBrushInstance brush = {0};
    for (; *name >= '0' && *name <= '9'; ++name) {
        brush.model = 10*brush.model + (unsigned)(*name - '0');
        if (brush.model >= VrWorldMaxModels) return false;
    }
    if (*name) return false;

    const unsigned char *state = entity;
    uint32_t effects, mode;
    memcpy(&brush.entity, state, sizeof(brush.entity));
    memcpy(&effects, state + EffectsOffset, sizeof(effects));
    memcpy(&mode, state + RenderModeOffset, sizeof(mode));
    if (!brush.entity || (effects & NoDraw) || (mode && mode != MaskedMode)) return false;
    memcpy(brush.origin, state + RenderPoseOffset, sizeof(brush.origin));
    memcpy(brush.angles, state + RenderPoseOffset + sizeof(brush.origin), sizeof(brush.angles));
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(brush.origin[i]) || !isfinite(brush.angles[i])) return false;
    for (unsigned i = 0; i < frame->count; ++i) {
        if (frame->instances[i].entity != brush.entity) continue;
        frame->instances[i] = brush;
        return true;
    }
    if (frame->count == VrWorldMaxBrushInstances) return false;
    frame->instances[frame->count++] = brush;
    return true;
}

void vr_brush_projection(float out[16], const float view_projection[16], const VrBrushInstance *instance)
{
    const float radians = .01745329252f;
    float pitch = instance->angles[0] * radians;
    float yaw = instance->angles[1] * radians;
    float roll = instance->angles[2] * radians;
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw),
        cr = cosf(roll), sr = sinf(roll);
    /* Local X forward, Y left, Z up. Apply roll, pitch, then yaw. */
    const float columns[3][3] = {
        {cy*cp, sy*cp, -sp},
        {cy*sp*sr - sy*cr, sy*sp*sr + cy*cr, cp*sr},
        {cy*sp*cr + sy*sr, sy*sp*cr - cy*sr, cp*cr},
    };
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 3; ++column)
            out[column*4 + row] = view_projection[row] * columns[column][0] +
                view_projection[4 + row] * columns[column][1] + view_projection[8 + row] * columns[column][2];
        out[12 + row] = view_projection[row] * instance->origin[0] +
            view_projection[4 + row] * instance->origin[1] +
            view_projection[8 + row] * instance->origin[2] + view_projection[12 + row];
    }
}
