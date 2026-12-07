#ifndef SVENVR_WORLD_BRUSH_H
#define SVENVR_WORLD_BRUSH_H

#include <stdbool.h>
#include <stdint.h>

enum { VrWorldMaxModels = 4096, VrWorldMaxBrushInstances = 1024 };

typedef struct {
    uint32_t entity, model;
    float origin[3], angles[3];
} VrBrushInstance;

typedef struct {
    VrBrushInstance instances[VrWorldMaxBrushInstances];
    unsigned count;
} VrBrushFrame;

/* Capture an opaque inline model from Sven 5.26's i386 HUD_AddEntity. */
bool vr_brush_capture(VrBrushFrame *frame, int type, const void *entity, const char *name);
/* Compose a GoldSrc brush model pose with a column-major eye projection. */
void vr_brush_projection(float out[16], const float view_projection[16], const VrBrushInstance *instance);

#endif
