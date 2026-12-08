#ifndef SVENVR_WORLD_BRUSH_H
#define SVENVR_WORLD_BRUSH_H

#include <stdbool.h>
#include <stdint.h>

enum { VrWorldMaxModels = 4096, VrWorldMaxBrushInstances = 1024 };

typedef enum {
    VrBrushOpaque, VrBrushAlpha, VrBrushAdditive, VrBrushBlendCount
} VrBrushBlend;

typedef struct {
    uint32_t entity, model;
    float origin[3], angles[3];
    float opacity, wave_height;
    VrBrushBlend blend;
    int16_t contents;
    uint8_t color[3];
    bool solid_color, alternate_texture;
} VrBrushInstance;

typedef struct {
    VrBrushInstance instances[VrWorldMaxBrushInstances];
    unsigned count;
} VrBrushFrame;

/* Capture the pose and texture opacity of an inline model from Sven 5.26's HUD_AddEntity. */
bool vr_brush_capture(VrBrushFrame *frame, int type, const void *entity, const char *name);
/* Compose a GoldSrc brush model pose with a column-major eye projection. */
void vr_brush_projection(float out[16], const float view_projection[16], const VrBrushInstance *instance);
void vr_brush_world_rows(float out[3][4], const VrBrushInstance *instance);
void vr_brush_local_vector(float out[3], const float vector[3], const VrBrushInstance *instance);
void vr_brush_local_point(float out[3], const float point[3], const VrBrushInstance *instance);
float vr_brush_view_depth(const VrBrushInstance *brush, const float matrix[16], const float center[3]);

typedef enum { VrTranslucentBrush, VrTranslucentStudio, VrTranslucentSprite } VrTranslucentType;
typedef struct {
    VrTranslucentType type;
    uint32_t first, count;
    float depth, opacity;
    VrBrushBlend blend;
} VrTranslucentDraw;
void vr_sort_translucent(VrTranslucentDraw draws[], unsigned count);

#endif
