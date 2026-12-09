#ifndef SVENVR_WORLD_CAMERA_H
#define SVENVR_WORLD_CAMERA_H

#include "locomotion.h"
#include "view_axes.h"

/* Axes and origin in Sven world units. FOV bounds are tangents. */
bool vr_world_view_projection(float out[16], const float origin[3], const float right[3],
    const float up[3], const float forward[3], float left, float right_edge,
    float bottom, float top, float near_plane, float far_plane);
float vr_world_far_clip(float zmax);
bool vr_world_scope_projection(float out[16], const float origin[3], float pitch, float yaw,
    float tangent, float far_plane);

enum { VrEngineLightCount = 256, VrDynamicLightCount = 16 };
typedef struct {
    float origin[3], radius;
    uint8_t color[3], padding;
    float expires, decay, minimum;
    int32_t key, dark;
} VrEngineLight;

typedef struct {
    float origin_radius[VrDynamicLightCount][4];
    float color_minimum[VrDynamicLightCount][4];
    uint32_t count[4]; /* std430 uvec4 */
} VrDynamicLights;

void vr_world_dynamic_lights(VrDynamicLights *out, const VrEngineLight *engine,
    unsigned count, double time, const float camera[3], const VrEngineLight *replaced);

typedef struct {
    float origin[3], direction[3], range;
} VrFlashlight;

/* Clip the emitter to the world, then trace the beam's center line. */
bool vr_world_flashlight(VrFlashlight *light, const float eye[3], const float hand[3],
    const float forward[3], VrViewTrace trace);
/* Encode an octahedral unit direction and range for Vulkan's 128-byte push budget. */
uint32_t vr_world_flashlight_pack(const VrFlashlight *light);

#endif
