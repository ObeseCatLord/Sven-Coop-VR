#ifndef SVENVR_STUDIO_MESH_H
#define SVENVR_STUDIO_MESH_H

#include "avatar_ik.h"
#include "bsp_world.h"
#include "world_brush.h"

enum { VrStudioMaxFrameVertices = 98304 };
/* The atlas starts square and can double in height. Every Vulkan device supports 4096 rows. */
enum { VrStudioAtlasSize = 2048, VrStudioAtlasMaxRows = 4096 };
typedef struct VrStudioMaterials VrStudioMaterials;
typedef struct VrStudioSkin VrStudioSkin;
typedef struct {
    float tile[4];
    unsigned shrink; /* Times the pixels were halved to fit the atlas. */
    bool additive, chrome, remappable;
} VrStudioTexture;

/* Studio vertices use these light_uv channels instead of BSP lightmaps. */
/* The signed group ID identifies one captured submodel. Negative IDs are viewmodels. */
enum { VrStudioDrawGroup, VrStudioOpacity };
/* Signed opacity selects alpha or additive blending. Zero means opaque. */
enum { VrStudioMaterialGlow = -2 };
/* The two low bytes of a Studio vertex's animation field carry the hue values. */
enum { VrStudioRemapColors = 1u << 16, VrStudioRemapTexture = 1u << 17 };

typedef struct {
    VrWorldVertex *vertices;
    uint32_t count, capacity;
    VrStudioMaterials *materials;
    unsigned atlas_generation;
} VrStudioFrame;

const VrStudioSkin *vr_studio_skin_load(VrStudioFrame *frame, const char *path);
const VrStudioSkin *vr_studio_skin_decode(VrStudioFrame *frame, const void *data, size_t size);
const VrStudioTexture *vr_studio_skin_texture(const VrStudioSkin *skin, unsigned family, unsigned reference);
const unsigned char *vr_studio_atlas(const VrStudioFrame *frame, unsigned *revision, unsigned *rows);
/* Allocated height in rows. */
unsigned vr_studio_atlas_height(const VrStudioFrame *frame);
/* Call between frames. A full atlas drops the skins that have left the scene, then shrinks large textures. */
void vr_studio_trim_materials(VrStudioFrame *frame);
void vr_studio_clear_materials(VrStudioFrame *frame);

/* Resolve a GoldSrc body value to the requested body part's selected submodel. */
const void *vr_studio_body_model(const void *data, size_t size, unsigned part, unsigned body);
/* Append the given body model with its current client-evaluated world-space bones. */
bool vr_studio_append(VrStudioFrame *frame, const void *data, size_t size,
    const void *submodel, const VrBoneMatrix *bones, unsigned bone_count,
    const VrStudioSkin *skin, unsigned family, uint32_t colors);
/* Draw Sven's installed single-bone flashlight as a first-person prop. */
bool vr_studio_append_flashlight(VrStudioFrame *frame, const float grip[3],
    const float forward[3], const float up[3], float lens[3]);
/* Derive a wrist-local mesh using only the hand and its descendants. */
bool vr_studio_hand_mesh(VrStudioFrame *mesh, const void *data, size_t size,
    const VrStudioSkin *skin, bool left);
bool vr_studio_place_hand(VrStudioFrame *frame, const VrStudioFrame *mesh, const VrBoneMatrix *pose);
bool vr_studio_append_hand(VrStudioFrame *frame, bool left, const VrBoneMatrix *pose);
void vr_studio_mark_entity(VrStudioFrame *frame, uint32_t first, unsigned mode, int amount, bool viewmodel);
VrBrushBlend vr_studio_vertex_blend(const VrWorldVertex *vertex, bool textured, float *opacity);
/* Mirror an unmirrored pose about the entity's local XZ plane. */
bool vr_studio_mirror_pose(VrBoneMatrix *out, const VrBoneMatrix *bones, unsigned count,
    const VrBoneMatrix *entity);
void vr_studio_frame_destroy(VrStudioFrame *frame);

#endif
