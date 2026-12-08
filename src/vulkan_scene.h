#ifndef SVENVR_VULKAN_SCENE_H
#define SVENVR_VULKAN_SCENE_H

#include "session.h"
#include "world_brush.h"
#include "world_sprite.h"
#include "world_camera.h"
#include "studio_mesh.h"

/* The caller supplies either a local test path or a validated game map path. */
bool vr_vulkan_scene_prepare(VrSession *vr, const char *path, uint32_t now);
/* Replace the current eye targets after retiring their render fences. */
bool vr_vulkan_scene_rebuild_ordinary_eyes(VrSession *vr);
bool vr_vulkan_scope_prepare(VrSession *vr, uint32_t now);
bool vr_vulkan_scene_set_sky(VrSession *vr, const char *name);
bool vr_vulkan_scene_draw(VrSession *vr, const float matrices[2][16],
    const float origins[2][3], const VrBrushFrame *brushes, const VrSpriteFrame *sprites, const VrStudioFrame *studio,
    const float scope_matrix[16], const float scope_origin[3], float game_time, float wave_height,
    const int32_t *light_styles, const VrFlashlight *light, const VrDynamicLights *dynamic);
void vr_vulkan_scene_destroy(VrSession *vr);

#endif
