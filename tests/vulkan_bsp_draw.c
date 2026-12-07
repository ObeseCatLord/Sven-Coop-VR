#include "controls.h"
#include "vulkan_scene.h"
#include "world_camera.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static void world_axis(float out[3], XrVector3f vector, float yaw)
{
    float sine = sinf(yaw), cosine = cosf(yaw);
    out[0] = -vector.z*cosine + vector.x*sine;
    out[1] = -vector.z*sine - vector.x*cosine;
    out[2] = vector.y;
}

bool probe_bsp_draw(VrSession *vr, const char *path)
{
    const char *camera = getenv("SVENVR_PROBE_CAMERA");
    float position[3], degrees;
    if (!camera || sscanf(camera, "%f %f %f %f", &position[0], &position[1], &position[2], &degrees) != 4) {
        fputs("Provide SVENVR_PROBE_CAMERA with X Y Z and yaw in game coordinates.\n", stderr);
        return false;
    }
    if (!vr_vulkan_scene_prepare(vr, path)) return false;
    float matrices[2][16], origins[2][3];
    float yaw = degrees * .01745329252f;
    for (unsigned i = 0; i < 2; ++i) {
        const XrView *view = &vr->views[i];
        XrQuaternionf q = view->pose.orientation;
        float right[3], up[3], forward[3];
        world_axis(right, vr_tracking_rotate(q, (XrVector3f){1,0,0}), yaw);
        world_axis(up, vr_tracking_rotate(q, (XrVector3f){0,1,0}), yaw);
        world_axis(forward, vr_tracking_rotate(q, (XrVector3f){0,0,-1}), yaw);
        for (unsigned axis = 0; axis < 3; ++axis)
            origins[i][axis] = position[axis] + (i ? 1.25f : -1.25f) * right[axis];
        if (!vr_world_view_projection(matrices[i], origins[i], right, up, forward,
            tanf(view->fov.angleLeft), tanf(view->fov.angleRight), tanf(view->fov.angleDown),
            tanf(view->fov.angleUp), 2, 8192))
            return false;
    }
    VrBrushFrame brushes = {0};
    const char *brush = getenv("SVENVR_PROBE_BRUSH");
    if (brush) {
        VrBrushInstance *instance = &brushes.instances[0];
        unsigned model;
        if (sscanf(brush, "%u %f %f %f %f %f %f", &model,
                &instance->origin[0], &instance->origin[1], &instance->origin[2],
                &instance->angles[0], &instance->angles[1], &instance->angles[2]) != 7 ||
            !model || model >= VrWorldMaxModels) {
            fputs("Provide SVENVR_PROBE_BRUSH with MODEL X Y Z PITCH YAW ROLL.\n", stderr);
            return false;
        }
        for (unsigned axis = 0; axis < 3; ++axis)
            if (!isfinite(instance->origin[axis]) || !isfinite(instance->angles[axis])) return false;
        instance->model = model;
        brushes.count = 1;
    }
    bool drawn = vr_vulkan_scene_draw(vr, matrices, origins, &brushes);
    bool complete = vr_end_frame(vr, drawn, false);
    if (drawn && complete) puts("Submitted a depth-tested native Vulkan BSP scene with both eye projections");
    return drawn && complete;
}
