#include "world_brush.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

bool vr_brush_capture(VrBrushFrame *frame, int type, const void *entity, const char *name)
{
    enum {
        NormalEntity = 0, ColorMode = 1, TextureMode = 2, MaskedMode = 4, AdditiveMode = 5, NoDraw = 128,
        SkinOffset = 0x2e8, EffectsOffset = 0x2ec, ScaleOffset = 0x2f0, RenderModeOffset = 0x2f8, RenderAmountOffset = 0x2fc,
        FrameOffset = 0x2e0, RenderColorOffset = 0x300, RenderPoseOffset = 0xb48,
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
    if (!brush.entity || (effects & NoDraw) ||
        (mode && mode != ColorMode && mode != TextureMode && mode != MaskedMode && mode != AdditiveMode)) return false;
    memcpy(&brush.contents, state + SkinOffset, sizeof(brush.contents));
    memcpy(&brush.wave_height, state + ScaleOffset, sizeof(brush.wave_height));
    if (!isfinite(brush.wave_height)) brush.wave_height = 0;
    float texture_frame;
    memcpy(&texture_frame, state + FrameOffset, sizeof(texture_frame));
    brush.alternate_texture = isfinite(texture_frame) && texture_frame != 0;
    if (mode && mode != MaskedMode) {
        int32_t amount;
        memcpy(&amount, state + RenderAmountOffset, sizeof(amount));
        brush.blend = mode == AdditiveMode ? VrBrushAdditive : VrBrushAlpha;
        brush.opacity = fminf(1, fmaxf(0, amount / 255.0f));
    }
    if (mode == ColorMode) {
        brush.solid_color = true;
        memcpy(brush.color, state + RenderColorOffset, sizeof(brush.color));
    }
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

typedef struct { unsigned index; float depth; unsigned rank; } BrushDepth;

static int compare_depth(const void *left, const void *right)
{
    const BrushDepth *a = left, *b = right;
    if (a->rank != b->rank) return a->rank < b->rank ? -1 : 1;
    if (a->depth > b->depth) return -1;
    if (a->depth < b->depth) return 1;
    return (a->index > b->index) - (a->index < b->index);
}

unsigned vr_brush_sort_translucent(unsigned order[VrWorldMaxBrushInstances], const VrBrushFrame *frame,
    const float matrix[16], const float (*centers)[3], unsigned models)
{
    if (!frame) return 0;
    BrushDepth entries[VrWorldMaxBrushInstances];
    unsigned count = 0;
    for (unsigned i = 0; i < frame->count; ++i) {
        const VrBrushInstance *brush = &frame->instances[i];
        if (brush->blend == VrBrushOpaque || !(brush->opacity > 0) ||
            !brush->model || brush->model >= models) continue;
        float projection[16];
        vr_brush_projection(projection, matrix, brush);
        const float *center = centers[brush->model];
        float depth = projection[15];
        for (unsigned axis = 0; axis < 3; ++axis) depth += projection[3+axis*4]*center[axis];
        if (!isfinite(depth)) depth = 0;
        /* GoldSrc draws solid-color translucency before textured blends. */
        entries[count++] = (BrushDepth){i, depth, brush->solid_color ? 0 : brush->blend};
    }
    qsort(entries, count, sizeof(*entries), compare_depth);
    for (unsigned i = 0; i < count; ++i) order[i] = entries[i].index;
    return count;
}

static void brush_axes(float axes[3][3], const VrBrushInstance *instance)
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
    memcpy(axes, columns, sizeof(columns));
}

void vr_brush_world_rows(float out[3][4], const VrBrushInstance *instance)
{
    float columns[3][3];
    brush_axes(columns, instance);
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned column = 0; column < 3; ++column)
            out[row][column] = columns[column][row];
        out[row][3] = instance->origin[row];
    }
}

void vr_brush_local_vector(float out[3], const float vector[3], const VrBrushInstance *instance)
{
    float axes[3][3];
    brush_axes(axes, instance);
    for (unsigned i = 0; i < 3; ++i)
        out[i] = axes[i][0]*vector[0] + axes[i][1]*vector[1] + axes[i][2]*vector[2];
}

void vr_brush_local_point(float out[3], const float point[3], const VrBrushInstance *instance)
{
    float offset[3];
    for (unsigned i = 0; i < 3; ++i) offset[i] = point[i] - instance->origin[i];
    vr_brush_local_vector(out, offset, instance);
}

void vr_brush_projection(float out[16], const float view_projection[16], const VrBrushInstance *instance)
{
    float columns[3][3];
    brush_axes(columns, instance);
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 3; ++column)
            out[column*4 + row] = view_projection[row] * columns[column][0] +
                view_projection[4 + row] * columns[column][1] + view_projection[8 + row] * columns[column][2];
        out[12 + row] = view_projection[row] * instance->origin[0] +
            view_projection[4 + row] * instance->origin[1] +
            view_projection[8 + row] * instance->origin[2] + view_projection[12 + row];
    }
}
