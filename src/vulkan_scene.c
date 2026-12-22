#include "game_files.h"
#include "vulkan_scene.h"
#include "bsp_world.h"
#include "diagnostics.h"
#include "vulkan_world.h"
#include "vulkan_atlas.h"
#include "vulkan_depth.h"
#include "xr_proc.h"
#include "xr_swapchain.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum { ScopeView = 2, SceneViewCount = 3, ReticleVertices = 24, AimDotVertices = 12, AimBeamVertices = 6, SpriteQuadVertices = 6 };
enum { TargetRetryMs = 1000, SmallAtlasRows = 4096 };
enum { MaxTranslucentDraws = VrWorldMaxBrushInstances + VrStudioMaxFrameVertices/3 + VrSpriteMaxInstances };

struct VrVulkanScene {
    char path[VrGamePathSize];
    struct stat failed_map;
    uint32_t failed_map_checked_at;
    bool map_read_failed;
    VkBuffer vertices;
    VkDeviceMemory memory;
    VkBuffer lighting;
    VkDeviceMemory light_memory;
    void *light_mapped;
    VrWorldLighting light_copy; /* Reading the mapping back can be uncached. */
    VkBuffer studio_vertices;
    VkDeviceMemory studio_memory;
    void *studio_mapped;
    uint32_t studio_count;
    bool studio_allocation_failed;
    unsigned studio_revision, studio_generation;
    bool studio_textured, warned_studio_atlas, reported_studio_refresh;
    bool reported_studio_blends[VrBrushBlendCount];
    uint32_t model_count;
    uint32_t reticle_first, sprite_first;
    VrSpriteCache *sprite_cache;
    VrVulkanAtlas sprite_atlas;
    unsigned sprite_revision, particle_count, tracer_count;
    unsigned char particle_palette[256][3];
    bool tried_particle_palette, has_particle_palette, reported_particles, reported_tracers;
    bool reported_sprites, reported_beams, reported_temp_sprites, reported_temp_beams;
    bool reported_circle_beams, reported_trails;
    VrWorldMesh *models;
    float (*model_centers)[3];
    VrBspLiquidVolume *liquid_volumes;
    bool reported_translucent, reported_additive, reported_solid_color;
    bool reported_fog, reported_flashlight;
    VrBspVisibility *visibility;
    bool foveated, eye_tracked_pattern;
    bool eye_retry_started;
    uint32_t last_eye_retry;
    bool reported_brushes, reported_visibility, reported_scope_visibility, reported_studio;
    VrVulkanAtlas atlas, studio_atlas, sky_atlas;
    char map_sky[VrSkyNameSize], attempted_sky[VrSkyNameSize], active_sky[VrSkyNameSize];
    uint32_t sky_width, sky_height;
    bool has_sky_portals, has_map_sky;
    bool tried_scope, scope_retry, scope_capture_only;
    uint32_t last_scope_attempt;
    VrVulkanAttachments attachments[SceneViewCount];
    VrVulkanDepthSwapchain depth[2];
    VrVulkanEyeTargets targets[SceneViewCount];
    VrVulkanWorld renderer[SceneViewCount];
    VrTranslucentDraw translucent[MaxTranslucentDraws];
};

static void overlay_rect(VrWorldVertex *out, float width, float height, float color)
{
    const float corners[6][2] = {{-width,-height},{width,-height},{width,height},
        {-width,-height},{width,height},{-width,height}};
    for (unsigned i = 0; i < 6; ++i)
        out[i] = (VrWorldVertex){.position = {corners[i][0], corners[i][1], 0},
            .color = {color,color,color}};
}

static void make_reticle(VrWorldVertex *out)
{
    overlay_rect(out, .061f, .010f, .004f);
    overlay_rect(out+6, .010f, .061f, .004f);
    overlay_rect(out+12, .053f, .002f, .92f);
    overlay_rect(out+18, .002f, .053f, .92f);
}

static void make_aim_dot(VrWorldVertex *out)
{
    overlay_rect(out, 1, 1, .004f);
    overlay_rect(out+6, .45f, .45f, 1);
    for (unsigned i = 6; i < AimDotVertices; ++i)
        out[i].color[1] = out[i].color[2] = .008f;
}

static void make_aim_beam(VrWorldVertex *out)
{
    const float corners[6][2] = {{0,-1},{0,1},{1,1},{0,-1},{1,1},{1,-1}};
    for (unsigned i = 0; i < AimBeamVertices; ++i)
        out[i] = (VrWorldVertex){.position = {corners[i][0], corners[i][1], 0},
            .color = {VR_AIM_BEAM_RGB}};
}

static void make_sprite_quad(VrWorldVertex *out)
{
    const float corners[6][2] = {{0,0},{0,1},{1,1},{0,0},{1,1},{1,0}};
    /* Z selects the fourth-corner correction for beam panels with tapered sides. */
    for (unsigned i = 0; i < SpriteQuadVertices; ++i)
        out[i] = (VrWorldVertex){.position = {corners[i][0], corners[i][1], corners[i][0]*corners[i][1]},
            .uv = {corners[i][0], corners[i][1]}};
}

static bool load_map(VrBspWorld *mesh, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long length = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    void *bytes = length > 0 && length <= 128*1024*1024L ? malloc((size_t)length) : NULL;
    bool ok = bytes && !fseek(file, 0, SEEK_SET) &&
        fread(bytes, 1, (size_t)length, file) == (size_t)length &&
        vr_bsp_world_decode_map(mesh, bytes, (size_t)length, path);
    free(bytes);
    fclose(file);
    return ok;
}

static uint32_t find_mapped_type(const VkPhysicalDeviceMemoryProperties *properties, uint32_t allowed,
    VkMemoryPropertyFlags flags)
{
    flags |= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0; i < properties->memoryTypeCount; ++i)
        if ((allowed & (1u << i)) && (properties->memoryTypes[i].propertyFlags & flags) == flags) return i;
    return UINT32_MAX;
}

/* Prefer the extra memory properties, but accept any coherent mapping. */
static VkResult make_mapped_buffer(const VrVulkanDevice *vulkan, size_t size, VkBufferUsageFlags usage,
    VkMemoryPropertyFlags preferred, VkBuffer *vertices, VkDeviceMemory *memory, void **mapped)
{
    VkDevice device = vulkan->binding.device;
    VkBufferCreateInfo buffer = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size, .usage = usage};
    VkResult status = vkCreateBuffer(device, &buffer, NULL, vertices);
    if (status != VK_SUCCESS) return status;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, *vertices, &requirements);
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(vulkan->binding.physicalDevice, &properties);
    uint32_t fallback = find_mapped_type(&properties, requirements.memoryTypeBits, 0);
    if (fallback == UINT32_MAX) return VK_ERROR_FEATURE_NOT_PRESENT;
    uint32_t index = find_mapped_type(&properties, requirements.memoryTypeBits, preferred);
    /* Without resizable BAR, mapped device memory is a small heap that the
     * driver and compositor also need. */
    if (index == UINT32_MAX || ((preferred & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) &&
        requirements.size > properties.memoryHeaps[properties.memoryTypes[index].heapIndex].size/4))
        index = fallback;
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = index};
    status = vkAllocateMemory(device, &allocation, NULL, memory);
    if (index != fallback && (status == VK_ERROR_OUT_OF_DEVICE_MEMORY || status == VK_ERROR_OUT_OF_HOST_MEMORY)) {
        allocation.memoryTypeIndex = fallback;
        status = vkAllocateMemory(device, &allocation, NULL, memory);
    }
    if (status != VK_SUCCESS) return status;
    status = vkBindBufferMemory(device, *vertices, *memory, 0);
    if (status != VK_SUCCESS) return status;
    return vkMapMemory(device, *memory, 0, size, 0, mapped);
}

static bool update_studio_atlas(VrSession *vr, struct VrVulkanScene *scene, const VrStudioFrame *studio)
{
    unsigned revision, rows;
    const unsigned char *rgba = vr_studio_atlas(studio, &revision, &rows);
    if (!rgba || !revision) return false;
    if (scene->studio_revision == revision && scene->studio_generation == studio->atlas_generation)
        return true;
    VrVulkanAtlas *atlas = &scene->studio_atlas;
    unsigned height = vr_studio_atlas_height(studio);
    VkResult status = VK_SUCCESS;
    if (atlas->device && rows > atlas->staging.extent.height) {
        /* The caller has retired every view that draws from the shorter image. */
        const uint64_t timeout = 100000000;
        if (atlas->staging.pending) status = vr_vulkan_upload_begin(&atlas->staging, timeout);
        if (status == VK_SUCCESS) vr_vulkan_atlas_destroy(atlas);
    }
    if (status == VK_SUCCESS)
        status = atlas->device ? vr_vulkan_atlas_refresh(atlas, rgba, rows) :
            vr_vulkan_atlas_create(atlas, &vr->vulkan, VrStudioAtlasSize, height, rgba, scene->lighting);
    if (status != VK_SUCCESS) {
        if (status == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        if (!scene->warned_studio_atlas)
            vr_log("SvenVR: Studio texture upload failed (%d)\n", (int)status);
        scene->warned_studio_atlas = true;
        return false;
    }
    if (scene->studio_revision && !scene->reported_studio_refresh) {
        vr_log("SvenVR: refreshed the Studio skin atlas between frames\n");
        scene->reported_studio_refresh = true;
    }
    scene->studio_revision = revision;
    scene->studio_generation = studio->atlas_generation;
    return true;
}

static VkResult wait_world_views(VrSession *vr, bool include_scope, uint64_t timeout)
{
    VrVulkanUpload *uploads[] = {&vr->eyes[0].vk_upload, &vr->eyes[1].vk_upload, &vr->scope.vk_upload};
    for (unsigned i = 0; i < (include_scope ? 3u : 2u); ++i) {
        if (!uploads[i]->pending) continue;
        VkResult status = vr_vulkan_upload_begin(uploads[i], timeout);
        if (status == VK_ERROR_DEVICE_LOST) {
            vr_log("SvenVR: Vulkan device lost waiting for a world render fence\n");
            vr->stopping = true;
        }
        if (status != VK_SUCCESS) return status;
    }
    return VK_SUCCESS;
}

static void update_studio(VrSession *vr, struct VrVulkanScene *scene, const VrStudioFrame *studio)
{
    scene->studio_count = 0;
    if (!studio || !studio->vertices || !studio->count || studio->count % 3 ||
        studio->count > VrStudioMaxFrameVertices ||
        scene->studio_allocation_failed) return;
    if (!scene->studio_mapped) {
        VkResult status = make_mapped_buffer(&vr->vulkan, VrStudioMaxFrameVertices * sizeof(*studio->vertices),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, &scene->studio_vertices, &scene->studio_memory, &scene->studio_mapped);
        if (status != VK_SUCCESS) {
            if (status == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            scene->studio_allocation_failed = true;
            vr_log("SvenVR: could not allocate dynamic Studio geometry (%d)\n", (int)status);
            return;
        }
    }
    memcpy(scene->studio_mapped, studio->vertices, studio->count * sizeof(*studio->vertices));
    scene->studio_textured = update_studio_atlas(vr, scene, studio);
    if (!scene->studio_textured) {
        VrWorldVertex *vertices = scene->studio_mapped;
        for (uint32_t i = 0; i < studio->count; ++i) vertices[i].tile[2] = 0;
    }
    scene->studio_count = studio->count;
}

static bool draw_brush(struct VrVulkanScene *scene, const VrVulkanWorld *renderer, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const VrBrushInstance *instance, const VrFlashlight *light,
    float time, int animation_tick, unsigned instance_index)
{
    if (!instance->model || instance->model >= scene->model_count) return false;
    const VrWorldMesh *mesh = &scene->models[instance->model];
    if (!mesh->count) return false;
    float projection[16];
    vr_brush_projection(projection, matrix, instance);
    vr_vulkan_world_matrix(renderer, cmd, projection);
    float local_eye[3];
    vr_brush_local_point(local_eye, origin, instance);
    vr_vulkan_world_eye_origin(renderer, cmd, local_eye, instance->alternate_texture ? -animation_tick-1 : animation_tick);
    vr_vulkan_world_material(renderer, cmd, time, instance, instance->wave_height);
    VrFlashlight local = {0};
    if (light && light->range > 0) {
        local.range = light->range;
        vr_brush_local_point(local.origin, light->origin, instance);
        vr_brush_local_vector(local.direction, light->direction, instance);
    }
    vr_vulkan_world_light(renderer, cmd, &local);
    vkCmdDraw(cmd, mesh->count, 1, mesh->first, instance_index+1);
    return true;
}

static void draw_studio(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const VrStudioFrame *studio, float phase)
{
    if (!scene->studio_count) return;
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    uint32_t first = 0;
    float opacity = 0;
    bool bound = false;
    for (uint32_t i = 0; i <= scene->studio_count; i += 3) {
        float next_opacity = 0;
        if (i < scene->studio_count) {
            const VrWorldVertex *vertex = &studio->vertices[i];
            bool visible = eye != ScopeView || vertex->light_uv[VrStudioDrawGroup] >= 0;
            float amount;
            if (visible && vr_studio_vertex_blend(vertex, scene->studio_textured, &amount) == VrBrushOpaque)
                next_opacity = amount;
        }
        if (next_opacity == opacity) continue;
        if (opacity > 0) {
            if (!bound) {
                VkDescriptorSet atlas = scene->studio_textured ? scene->studio_atlas.descriptor : scene->atlas.descriptor;
                vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->studio_vertices, atlas, VrBrushOpaque);
                vr_vulkan_world_matrix(renderer, cmd, matrix);
                vr_vulkan_world_eye_origin(renderer, cmd, origin, 0);
                vr_vulkan_world_material(renderer, cmd, phase, NULL, 0);
                bound = true;
            }
            vkCmdDraw(cmd, i-first, 1, first, 0);
        }
        first = i;
        opacity = next_opacity;
    }
}

static unsigned collect_studio(const struct VrVulkanScene *scene, const VrStudioFrame *studio,
    const float matrix[16], unsigned eye, VrTranslucentDraw *draws)
{
    unsigned count = 0;
    uint32_t first = 0;
    while (first < scene->studio_count) {
        const VrWorldVertex *vertex = &studio->vertices[first];
        float group = vertex->light_uv[VrStudioDrawGroup], opacity;
        VrBrushBlend blend = vr_studio_vertex_blend(vertex, scene->studio_textured, &opacity);
        uint32_t end = first + 3;
        while (end < scene->studio_count) {
            float next_opacity;
            const VrWorldVertex *next = &studio->vertices[end];
            if (next->light_uv[VrStudioDrawGroup] != group ||
                vr_studio_vertex_blend(next, scene->studio_textured, &next_opacity) != blend ||
                next_opacity != opacity) break;
            end += 3;
        }
        if (blend != VrBrushOpaque && (eye != ScopeView || group >= 0)) {
            float near = INFINITY, far = -INFINITY;
            for (uint32_t i = first; i < end; ++i) {
                const float *point = studio->vertices[i].position;
                float depth = matrix[15] + matrix[3]*point[0] + matrix[7]*point[1] + matrix[11]*point[2];
                near = fminf(near, depth);
                far = fmaxf(far, depth);
            }
            float depth = near*.5f + far*.5f;
            if (isfinite(depth))
                draws[count++] = (VrTranslucentDraw){VrTranslucentStudio, first, end-first, depth, opacity, blend};
        }
        first = end;
    }
    return count;
}

static void draw_aim_beam(const struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const VrAimBeam *beam, float phase, const float fog[4])
{
    float axes[3][3] = {{0}};
    if (!vr_aim_beam_axes(beam, origin, axes[0], axes[1])) return;
    float projection[16];
    vr_model_view_projection(projection, matrix, beam->start, axes);
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    const VrBrushInstance material = {.blend = VrBrushAdditive, .opacity = VR_AIM_BEAM_OPACITY};
    vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices, scene->atlas.descriptor, VrBrushAdditive);
    vr_vulkan_world_matrix(renderer, cmd, projection);
    vr_vulkan_world_material(renderer, cmd, phase, &material, 0);
    vr_vulkan_world_fog(renderer, cmd, fog);
    vkCmdDraw(cmd, AimBeamVertices, 1, scene->reticle_first + ReticleVertices + AimDotVertices, 0);
}

typedef struct {
    const VrSpriteFrame *frame;
    const VrSpriteAsset *assets[VrSpriteMaxInstances];
} SpriteBatch;

static void draw_sprite(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const SpriteBatch *batch, unsigned index,
    unsigned spans, const VrSpriteDraw *info, float phase)
{
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    const VrSpriteInstance *sprite = &batch->frame->instances[index];
    bool drew_sprite = false;
    for (unsigned j = 0; j < spans; ++j) {
        float projection[16];
        VrBeamSpan beam, *span = NULL;
        if (sprite->beam.active) {
            bool valid = sprite->beam.shape == VrBeamFollow ?
                vr_beam_trail_span(&beam, sprite, batch->frame->trail + sprite->beam.trail_first, origin, j) :
                vr_beam_span(&beam, sprite, origin, phase, j, spans);
            if (!valid) continue;
            span = &beam;
            vr_model_view_projection(projection, matrix, span->origin, span->axes);
        } else {
            vr_model_view_projection(projection, matrix, info->origin, info->axes);
        }
        vr_vulkan_world_matrix(renderer, cmd, projection);
        vr_vulkan_world_sprite(renderer, cmd, info->tile, sprite->opacity, sprite->tint, info->blend, span);
        vkCmdDraw(cmd, SpriteQuadVertices, 1, scene->sprite_first, 0);
        drew_sprite = true;
    }
    if (!drew_sprite) return;
    if (sprite->beam.shape == VrBeamFollow && !scene->reported_trails) {
        scene->reported_trails = true;
        vr_log("SvenVR: drew native beam-follow trails with depth testing\n");
    }
    if (sprite->beam.shape != VrBeamPoint && sprite->beam.shape != VrBeamFollow && !scene->reported_circle_beams) {
        scene->reported_circle_beams = true;
        vr_log("SvenVR: drew native circular beam effects with depth testing\n");
    }
    if (sprite->beam.transient && sprite->beam.shape == VrBeamPoint && !scene->reported_temp_beams) {
        scene->reported_temp_beams = true;
        vr_log("SvenVR: drew native temporary point beams with depth testing\n");
    }
    if (sprite->beam.active && !sprite->beam.transient && !scene->reported_beams) {
        scene->reported_beams = true;
        vr_log("SvenVR: drew native world beams with depth testing\n");
    }
    if (sprite->temporary && !scene->reported_temp_sprites) {
        scene->reported_temp_sprites = true;
        vr_log("SvenVR: drew native temporary sprites with depth testing\n");
    }
    if (!sprite->temporary && !sprite->beam.active && !scene->reported_sprites) {
        scene->reported_sprites = true;
        vr_log("SvenVR: drew native world sprites with depth testing\n");
    }
}

static unsigned prepare_sprite_draws(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const SpriteBatch *batch, float phase,
    VrSpriteDraw infos[VrSpriteMaxInstances], VrTranslucentDraw draws[VrSpriteMaxInstances])
{
    if (!batch->frame) return 0;
    unsigned count = 0;
    bool bound = false;
    for (unsigned i = 0; i < batch->frame->count; ++i) {
        const VrSpriteInstance *sprite = &batch->frame->instances[i];
        unsigned spans = sprite->beam.active ? vr_beam_span_count(sprite) : 1;
        VrSpriteDraw *info = &infos[i];
        if (!spans || !vr_sprite_draw_info(info, batch->assets[i], sprite, origin, matrix, phase))
            continue;
        if (info->blend == VrBrushOpaque) {
            if (!bound) {
                vr_vulkan_world_bind(&scene->renderer[eye], cmd, scene->targets[eye].extent,
                    scene->vertices, scene->sprite_atlas.descriptor, VrBrushOpaque);
                bound = true;
            }
            draw_sprite(scene, eye, cmd, matrix, origin, batch, i, spans, info, phase);
            continue;
        }
        float depth = matrix[15];
        for (unsigned axis = 0; axis < 3; ++axis) {
            float center = sprite->origin[axis];
            if (sprite->beam.shape == VrBeamFollow) {
                const VrBeamTrailPoint *points = batch->frame->trail + sprite->beam.trail_first;
                center = .5f*(points[0].position[axis] + points[spans].position[axis]);
            } else if (sprite->beam.active && (sprite->beam.shape == VrBeamPoint || sprite->beam.shape == VrBeamRing)) {
                center = .5f*(center + sprite->beam.target[axis]);
            }
            depth += matrix[4*axis+3]*center;
        }
        if (isfinite(depth))
            draws[count++] = (VrTranslucentDraw){VrTranslucentSprite, i, spans, depth, 0, info->blend};
    }
    return count;
}

static unsigned draw_translucent(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const VrBrushFrame *brushes,
    const VrStudioFrame *studio, const SpriteBatch *sprites, float phase, int animation_tick,
    const VrFlashlight *light)
{
    VrTranslucentDraw *order = scene->translucent;
    VrSpriteDraw infos[VrSpriteMaxInstances];
    unsigned count = prepare_sprite_draws(scene, eye, cmd, matrix, origin, sprites, phase, infos, order);
    count += collect_studio(scene, studio, matrix, eye, order + count);
    if (brushes) {
        for (unsigned i = 0; i < brushes->count; ++i) {
            const VrBrushInstance *brush = &brushes->instances[i];
            if (brush->blend == VrBrushOpaque || !(brush->opacity > 0) || !brush->model ||
                brush->model >= scene->model_count || !scene->models[brush->model].count) continue;
            float depth = vr_brush_view_depth(brush, matrix, scene->model_centers[brush->model]);
            if (isfinite(depth))
                order[count++] = (VrTranslucentDraw){VrTranslucentBrush, i, 0, depth, 0, brush->blend};
        }
    }
    vr_sort_translucent(order, count);
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    VrBrushBlend bound = VrBrushBlendCount;
    VrTranslucentType bound_type = VrTranslucentBrush;
    VkDescriptorSet studio_atlas = scene->studio_textured ? scene->studio_atlas.descriptor : scene->atlas.descriptor;
    unsigned drawn = 0;
    for (unsigned i = 0; i < count; ++i) {
        const VrTranslucentDraw *draw = &order[i];
        if (bound != draw->blend || bound_type != draw->type) {
            VkBuffer vertices = draw->type == VrTranslucentStudio ? scene->studio_vertices : scene->vertices;
            VkDescriptorSet atlas = draw->type == VrTranslucentBrush ? scene->atlas.descriptor :
                draw->type == VrTranslucentStudio ? studio_atlas : scene->sprite_atlas.descriptor;
            vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, vertices, atlas, draw->blend);
            bound = draw->blend;
            bound_type = draw->type;
            if (bound_type == VrTranslucentStudio) {
                vr_vulkan_world_matrix(renderer, cmd, matrix);
                vr_vulkan_world_eye_origin(renderer, cmd, origin, 0);
            }
        }
        switch (draw->type) {
        case VrTranslucentBrush: {
            const VrBrushInstance *brush = &brushes->instances[draw->first];
            if (!draw_brush(scene, renderer, cmd, matrix, origin, brush, light, phase, animation_tick, draw->first))
                break;
            ++drawn;
            bool additive = bound == VrBrushAdditive;
            bool *reported = additive ? &scene->reported_additive : brush->solid_color ?
                &scene->reported_solid_color : &scene->reported_translucent;
            if (!*reported) {
                const char *mode = additive ? "additive" : brush->solid_color ? "solid-color translucent" : "translucent";
                vr_log("SvenVR: drew depth-sorted %s brushes\n", mode);
                *reported = true;
            }
            break;
        }
        case VrTranslucentStudio: {
            const VrBrushInstance material = {.blend = bound, .opacity = draw->opacity};
            vr_vulkan_world_material(renderer, cmd, phase, &material, 0);
            vkCmdDraw(cmd, draw->count, 1, draw->first, 0);
            if (!scene->reported_studio_blends[bound]) {
                vr_log("SvenVR: drew %s Studio geometry with depth testing\n",
                    bound == VrBrushAdditive ? "additive" : "alpha-blended");
                scene->reported_studio_blends[bound] = true;
            }
            break;
        }
        case VrTranslucentSprite:
            draw_sprite(scene, eye, cmd, matrix, origin, sprites, draw->first, draw->count,
                &infos[draw->first], phase);
            break;
        }
    }
    return drawn;
}

static void draw_particles(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const float fog[4], bool tracers)
{
    unsigned count = tracers ? scene->tracer_count : scene->particle_count;
    if (!count) return;
    bool *reported = tracers ? &scene->reported_tracers : &scene->reported_particles;
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices, scene->atlas.descriptor,
        tracers ? VrBrushAdditive : VrBrushAlpha);
    vr_vulkan_world_matrix(renderer, cmd, matrix);
    vr_vulkan_world_eye_origin(renderer, cmd, origin, 0);
    vr_vulkan_world_particles(renderer, cmd, tracers);
    vr_vulkan_world_fog(renderer, cmd, fog);
    vkCmdDraw(cmd, SpriteQuadVertices, count, scene->sprite_first, 0);
    if (!*reported) {
        *reported = true;
        vr_log("SvenVR: drew native %s in one depth-tested batch\n", tracers ? "tracers" : "particles");
    }
}

static unsigned draw_world(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const float origin[3], const VrBrushFrame *brushes, const VrWorldMesh *spans,
    uint32_t span_count, const VrStudioFrame *studio, const SpriteBatch *sprites, float phase, int animation_tick,
    float wave_height, const float fog[4], const VrFlashlight *light, VrPanelHit dot, const VrAimBeam *beam)
{
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices, scene->atlas.descriptor, VrBrushOpaque);
    vr_vulkan_world_matrix(renderer, cmd, matrix);
    vr_vulkan_world_eye_origin(renderer, cmd, origin, animation_tick);
    vr_vulkan_world_material(renderer, cmd, phase, NULL, wave_height);
    vr_vulkan_world_fog(renderer, cmd, fog);
    vr_vulkan_world_light(renderer, cmd, light);
    if (!spans) vkCmdDraw(cmd, scene->models[0].count, 1, 0, 0);
    else {
        for (uint32_t i = 0; i < span_count; ++i)
            vkCmdDraw(cmd, spans[i].count, 1, spans[i].first, 0);
    }
    unsigned drawn = 0;
    if (brushes) {
        for (unsigned i = 0; i < brushes->count; ++i) {
            const VrBrushInstance *instance = &brushes->instances[i];
            if (instance->blend == VrBrushOpaque) drawn += draw_brush(scene, renderer, cmd, matrix, origin, instance, light, phase, animation_tick, i);
        }
    }
    draw_studio(scene, eye, cmd, matrix, origin, studio, phase);
    drawn += draw_translucent(scene, eye, cmd, matrix, origin, brushes, studio, sprites,
        phase, animation_tick, light);
    draw_particles(scene, eye, cmd, matrix, origin, fog, false);
    draw_particles(scene, eye, cmd, matrix, origin, fog, true);
    if (beam && beam->valid) draw_aim_beam(scene, eye, cmd, matrix, origin, beam, phase, fog);
    if (eye == ScopeView || dot.inside) {
        float overlay[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        if (eye != ScopeView) {
            overlay[0] = 11.f/scene->targets[eye].extent.width;
            overlay[5] = 11.f/scene->targets[eye].extent.height;
            overlay[12] = 2*dot.u - 1;
            overlay[13] = 2*dot.v - 1;
        }
        /* The eye dot is a screen overlay. Keep the world's depth for reprojection. */
        vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices,
            scene->atlas.descriptor, eye == ScopeView ? VrBrushOpaque : VrBrushAlpha);
        vr_vulkan_world_matrix(renderer, cmd, overlay);
        vr_vulkan_world_material(renderer, cmd, phase, NULL, 0);
        vr_vulkan_world_fog(renderer, cmd, (const float[4]){0});
        vr_vulkan_world_light(renderer, cmd, NULL);
        if (eye == ScopeView) {
            vkCmdDraw(cmd, ReticleVertices, 1, scene->reticle_first, 0);
            vr_vulkan_world_scope_mask(renderer, cmd);
            /* Reuse the aim dot's first quad, which covers clip space with the identity matrix. */
            vkCmdDraw(cmd, 6, 1, scene->reticle_first + ReticleVertices, 0);
        } else {
            vkCmdDraw(cmd, AimDotVertices, 1, scene->reticle_first + ReticleVertices, 0);
        }
    }
    return drawn;
}

typedef enum { DrawSuccess, DrawDeferred, DrawUseCapture, DrawFatal } DrawResult;

static DrawResult begin_view_commands(VrVulkanUpload *upload)
{
    VkResult result = vr_vulkan_upload_begin(upload, 0);
    if (result == VK_TIMEOUT) return DrawDeferred;
    if (result != VK_SUCCESS) {
        vr_log("SvenVR: native Vulkan view fence wait failed (%d)\n", (int)result);
        return DrawFatal;
    }
    VkCommandBuffer cmd = upload->commands;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    result = vkResetCommandBuffer(cmd, 0);
    if (result == VK_SUCCESS) result = vkBeginCommandBuffer(cmd, &begin);
    if (result != VK_SUCCESS) {
        vr_log("SvenVR: native Vulkan view command setup failed (%d)\n", (int)result);
        return result == VK_ERROR_DEVICE_LOST ? DrawFatal : DrawUseCapture;
    }
    return DrawSuccess;
}

static DrawResult draw_eye(VrVulkanUpload *upload, XrSwapchain swapchain, VrXrImageWait *image_wait,
    struct VrVulkanScene *scene,
    unsigned eye, const float matrix[16], const float origin[3], const VrBrushFrame *brushes,
    const VrWorldMesh *spans, uint32_t span_count, const VrStudioFrame *studio, const SpriteBatch *sprites, float phase, int animation_tick,
    float wave_height, const float fog[4], const VrFlashlight *light, VrPanelHit dot, const VrAimBeam *beam,
    float comfort_level, float darkness, unsigned *drawn)
{
    VkCommandBuffer cmd = upload->commands;
    VrVulkanDepthSwapchain *depth = eye < 2 ? &scene->depth[eye] : NULL;
    uint32_t depth_index = 0;
    XrSwapchain depth_swapchain = depth ? depth->handle : XR_NULL_HANDLE;
    if (depth_swapchain) {
        XrResult ready = vr_xr_wait_pending_image(depth_swapchain, &depth->image_wait,
            VrSwapchainFrameWaitNs, &depth_index);
        if (ready == XR_TIMEOUT_EXPIRED && depth->image_wait.pending) return DrawDeferred;
        if (ready != XR_SUCCESS) {
            vr_log("SvenVR: native Vulkan depth acquire or wait failed (OpenXR %d)\n", (int)ready);
            return DrawFatal;
        }
    }
    uint32_t index;
    XrResult status = vr_xr_wait_pending_image(swapchain, image_wait, VrSwapchainFrameWaitNs, &index);
    if (status != XR_SUCCESS) {
        if (depth_swapchain && vr_xr_release_image(depth_swapchain) != XR_SUCCESS) return DrawFatal;
        if (status == XR_TIMEOUT_EXPIRED && image_wait->pending) return DrawDeferred;
        vr_log("SvenVR: native Vulkan swapchain acquire or wait failed (OpenXR %d)\n", (int)status);
        return DrawFatal;
    }
    VkClearColorValue clear = {.float32 = {fog[0], fog[1], fog[2], 1}};
    VkResult rendered = VK_ERROR_INITIALIZATION_FAILED;
    if (vr_vulkan_eye_begin_depth(&scene->targets[eye], index, depth_index, cmd, clear)) {
        *drawn = draw_world(scene, eye, cmd, matrix, origin, brushes, spans, span_count, studio, sprites, phase, animation_tick, wave_height, fog, light, dot, beam);
        vr_vulkan_eye_mask(cmd, scene->targets[eye].extent, comfort_level);
        if (darkness > 0) {
            const VrVulkanWorld *renderer = &scene->renderer[eye];
            const float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
            const VrBrushInstance fade = {.blend = VrBrushAlpha, .solid_color = true, .opacity = darkness};
            vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices,
                scene->atlas.descriptor, VrBrushAlpha);
            vr_vulkan_world_matrix(renderer, cmd, identity);
            vr_vulkan_world_material(renderer, cmd, 0, &fade, 0);
            vr_vulkan_world_fog(renderer, cmd, (const float[4]){0});
            vkCmdDraw(cmd, 6, 1, scene->reticle_first + ReticleVertices, 0);
        }
        vkCmdEndRenderPass(cmd);
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1, .pCommandBuffers = &cmd};
        rendered = vkEndCommandBuffer(cmd);
        if (rendered == VK_SUCCESS) rendered = vkResetFences(upload->device, 1, &upload->fence);
        if (rendered == VK_SUCCESS) rendered = vkQueueSubmit(upload->queue, 1, &submit, upload->fence);
        upload->pending = rendered == VK_SUCCESS;
    }
    /* The runtime uses this same queue. Submit all image commands before release. */
    status = vr_xr_release_image(swapchain);
    XrResult depth_status = depth_swapchain ? vr_xr_release_image(depth_swapchain) : XR_SUCCESS;
    if (status != XR_SUCCESS) {
        vr_log("SvenVR: native Vulkan swapchain release failed (OpenXR %d)\n", (int)status);
        return DrawFatal;
    }
    if (depth_status != XR_SUCCESS) {
        vr_log("SvenVR: native Vulkan depth release failed (OpenXR %d)\n", (int)depth_status);
        return DrawFatal;
    }
    if (rendered == VK_SUCCESS) return DrawSuccess;
    vr_log("SvenVR: native Vulkan view submission failed (%d)\n", (int)rendered);
    /* A memory failure leaves the queue resources untouched. The image is
       back with OpenXR and was never submitted as part of this projection. */
    return rendered == VK_ERROR_OUT_OF_HOST_MEMORY || rendered == VK_ERROR_OUT_OF_DEVICE_MEMORY ?
        DrawDeferred : DrawFatal;
}

static void free_target(struct VrVulkanScene *scene, unsigned i)
{
    vr_vulkan_world_destroy(&scene->renderer[i]);
    vr_vulkan_render_targets_destroy(&scene->targets[i], &scene->attachments[i]);
    if (i < 2) vr_vulkan_depth_swapchain_destroy(&scene->depth[i]);
}

static void free_targets(struct VrVulkanScene *scene)
{
    for (unsigned i = 0; i < SceneViewCount; ++i) free_target(scene, i);
}

static void free_resources(VkDevice device, struct VrVulkanScene *scene)
{
    free_targets(scene);
    vr_vulkan_atlas_destroy(&scene->atlas);
    vr_vulkan_atlas_destroy(&scene->sky_atlas);
    vr_vulkan_atlas_destroy(&scene->studio_atlas);
    vr_vulkan_atlas_destroy(&scene->sprite_atlas);
    vr_sprite_cache_destroy(scene->sprite_cache);
    scene->sprite_cache = NULL;
    if (scene->light_mapped) vkUnmapMemory(device, scene->light_memory);
    if (scene->lighting) vkDestroyBuffer(device, scene->lighting, NULL);
    if (scene->light_memory) vkFreeMemory(device, scene->light_memory, NULL);
    scene->light_mapped = NULL;
    scene->lighting = VK_NULL_HANDLE;
    scene->light_memory = VK_NULL_HANDLE;
    if (scene->studio_mapped) vkUnmapMemory(device, scene->studio_memory);
    if (scene->studio_vertices) vkDestroyBuffer(device, scene->studio_vertices, NULL);
    if (scene->studio_memory) vkFreeMemory(device, scene->studio_memory, NULL);
    scene->studio_mapped = NULL;
    scene->studio_vertices = VK_NULL_HANDLE;
    scene->studio_memory = VK_NULL_HANDLE;
    if (scene->vertices) vkDestroyBuffer(device, scene->vertices, NULL);
    if (scene->memory) vkFreeMemory(device, scene->memory, NULL);
    scene->vertices = VK_NULL_HANDLE;
    scene->memory = VK_NULL_HANDLE;
    vr_bsp_visibility_destroy(scene->visibility);
    scene->visibility = NULL;
    free(scene->models);
    free(scene->model_centers);
    free(scene->liquid_volumes);
    scene->models = NULL;
    scene->model_centers = NULL;
    scene->liquid_volumes = NULL;
    scene->model_count = 0;
}

void vr_vulkan_scene_destroy(VrSession *vr)
{
    if (!vr->native_scene) return;
    VkDevice device = vr->vulkan.binding.device;
    vkDeviceWaitIdle(device);
    free_resources(device, vr->native_scene);
    free(vr->native_scene);
    vr->native_scene = NULL;
}

static VkResult prepare_eye(VrSession *vr, struct VrVulkanScene *scene, unsigned i, bool foveated,
    VkSampleCountFlagBits samples, bool with_depth)
{
    VrVulkanEye eye;
    if (foveated) eye = vr->foveated_eyes[i];
    else {
        const VrImage *regular = i == ScopeView ? &vr->scope : &vr->eyes[i];
        eye = (VrVulkanEye){.count = regular->count, .color_format = regular->vk_format,
            .extent = {(uint32_t)regular->width, (uint32_t)regular->height}};
        eye.images = calloc(eye.count, sizeof(*eye.images));
        if (!eye.images) return VK_ERROR_OUT_OF_HOST_MEMORY;
        for (uint32_t j = 0; j < eye.count; ++j) eye.images[j].color = regular->vk_images[j].image;
    }
    VkResult result;
    if (with_depth) {
        XrResult xr = vr_vulkan_depth_swapchain_create(&scene->depth[i], vr->session, &vr->vulkan, &eye, &result);
        if (xr == XR_SUCCESS)
            result = vr_vulkan_render_targets_with_depth(&scene->targets[i], &vr->vulkan, &eye, foveated, &scene->depth[i]);
        else {
            vr_log("SvenVR: native depth swapchain setup failed (OpenXR %d, Vulkan %d)\n", (int)xr, (int)result);
            if (vr_xr_session_lost(xr)) vr->stopping = true;
            if (result == VK_SUCCESS) result = VK_ERROR_FEATURE_NOT_PRESENT;
        }
    } else {
        result = vr_vulkan_render_targets_create(&scene->targets[i], &scene->attachments[i],
            &vr->vulkan, &eye, foveated, samples);
    }
    if (!foveated) free(eye.images);
    if (result != VK_SUCCESS) return result;
    return vr_vulkan_world_create(&scene->renderer[i], &scene->targets[i], scene->atlas.layout);
}

static bool eye_targets_ready(const struct VrVulkanScene *scene)
{
    return scene->renderer[0].pipelines[VrBrushOpaque] && scene->renderer[1].pipelines[VrBrushOpaque];
}

static bool target_allocation_failed(VkResult result)
{
    return result == VK_ERROR_OUT_OF_HOST_MEMORY || result == VK_ERROR_OUT_OF_DEVICE_MEMORY;
}

bool vr_vulkan_scope_prepare(VrSession *vr, uint32_t now)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->models || !eye_targets_ready(scene) || !vr->scope.swapchain || scene->scope_capture_only)
        return false;
    if (!scene->tried_scope || (scene->scope_retry && now - scene->last_scope_attempt >= TargetRetryMs)) {
        bool retrying = scene->scope_retry;
        scene->tried_scope = true;
        scene->last_scope_attempt = now;
        VkResult result = VK_ERROR_FORMAT_NOT_SUPPORTED;
        for (unsigned samples = scene->targets[0].samples; samples; samples >>= 1) {
            result = prepare_eye(vr, scene, ScopeView, false, samples, false);
            if (result == VK_SUCCESS || result == VK_ERROR_DEVICE_LOST) break;
            free_target(scene, ScopeView);
        }
        scene->scope_retry = target_allocation_failed(result);
        if (result != VK_SUCCESS) {
            free_target(scene, ScopeView);
            if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            if (!retrying || !scene->scope_retry)
                vr_log("SvenVR: native scope target unavailable (%d)%s\n", (int)result,
                    result == VK_ERROR_DEVICE_LOST ? "" : ", using OpenGL capture for the scope");
        } else if (retrying) {
            vr_log("SvenVR: recovered the native Vulkan scope on the current map\n");
        }
    }
    return scene->renderer[ScopeView].pipelines[VrBrushOpaque] != VK_NULL_HANDLE;
}

static VkResult prepare_targets(VrSession *vr, struct VrVulkanScene *scene, bool foveated)
{
    if (!foveated && !vr_session_prepare_ordinary_eyes(vr)) return VK_ERROR_INITIALIZATION_FAILED;
    unsigned requested = vr_vulkan_msaa_setting();
    VkResult result = VK_ERROR_FORMAT_NOT_SUPPORTED;
    for (unsigned samples = requested; samples; samples >>= 1) {
        bool depth = vr->depth_composition && samples == VK_SAMPLE_COUNT_1_BIT;
        result = prepare_eye(vr, scene, 0, foveated, samples, depth);
        if (result == VK_SUCCESS) result = prepare_eye(vr, scene, 1, foveated, samples, depth);
        if (depth && result != VK_SUCCESS && result != VK_ERROR_DEVICE_LOST && !vr->stopping) {
            free_target(scene, 0);
            free_target(scene, 1);
            vr_log("SvenVR: using local depth buffers for Vulkan stereo\n");
            result = prepare_eye(vr, scene, 0, foveated, samples, false);
            if (result == VK_SUCCESS) result = prepare_eye(vr, scene, 1, foveated, samples, false);
        }
        if (result == VK_SUCCESS) {
            scene->foveated = foveated;
            if (requested > 1)
                vr_log("SvenVR: native Vulkan stereo uses %ux MSAA (requested %ux)\n", samples, requested);
            return VK_SUCCESS;
        }
        free_target(scene, 0);
        free_target(scene, 1);
        if (result == VK_ERROR_DEVICE_LOST || vr->stopping) break;
    }
    return result;
}

bool vr_vulkan_scene_rebuild_ordinary_eyes(VrSession *vr)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->models || vr->stopping || wait_world_views(vr, false, 0) != VK_SUCCESS) return false;
    free_target(scene, 0);
    free_target(scene, 1);
    vr_session_release_foveation(vr);
    scene->foveated = false;
    scene->eye_retry_started = false;
    VkResult result = prepare_targets(vr, scene, false);
    if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
    if (result != VK_SUCCESS)
        vr_log("SvenVR: ordinary Vulkan stereo targets unavailable (%d)\n", (int)result);
    return result == VK_SUCCESS;
}

static uint32_t max_image_size(const VrSession *vr)
{
    PFN_vkGetPhysicalDeviceProperties get_properties = (PFN_vkGetPhysicalDeviceProperties)
        vkGetInstanceProcAddr(vr->vulkan.binding.instance, "vkGetPhysicalDeviceProperties");
    VkPhysicalDeviceProperties properties = {0};
    if (get_properties) get_properties(vr->vulkan.binding.physicalDevice, &properties);
    return properties.limits.maxImageDimension2D;
}

bool vr_vulkan_scene_prepare(VrSession *vr, const char *path, uint32_t now)
{
    VkDevice device = vr->vulkan.binding.device;
    if (vr->stopping || !device || !path || !*path || strlen(path) >= sizeof(vr->native_scene->path))
        return false;
    struct VrVulkanScene *scene = vr->native_scene;
    struct stat file = {0};
    if (scene && !strcmp(scene->path, path)) {
        if (scene->models) {
            if (eye_targets_ready(scene)) return true;
            if (scene->eye_retry_started && now - scene->last_eye_retry < TargetRetryMs) return false;
            scene->eye_retry_started = true;
            scene->last_eye_retry = now;
            VkResult result = prepare_targets(vr, scene, false);
            if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            if (result != VK_SUCCESS) return false;
            vr_log("SvenVR: recovered native Vulkan eye targets on the current map\n");
            return true;
        }
        if (!scene->map_read_failed || now - scene->failed_map_checked_at < 1000) return false;
        scene->failed_map_checked_at = now;
        /* A failed load can be a partial or replaced download. Avoid decoding it again
         * until the file changes, and avoid filesystem checks once the scene is ready. */
        if (stat(path, &file) != 0 ||
            (file.st_size == scene->failed_map.st_size && file.st_ino == scene->failed_map.st_ino &&
             file.st_mtime == scene->failed_map.st_mtime && file.st_ctime == scene->failed_map.st_ctime))
            return false;
    } else {
        stat(path, &file);
    }
    vr_vulkan_scene_destroy(vr);
    scene = calloc(1, sizeof(*scene));
    if (!scene) return false;
    strcpy(scene->path, path);
    vr->native_scene = scene;
    uint32_t atlas_limit = max_image_size(vr);
    VrBspWorld mesh;
load:
    mesh = (VrBspWorld){.atlas_limit = atlas_limit};
    if (!load_map(&mesh, path)) {
        scene->map_read_failed = true;
        scene->failed_map = file;
        scene->failed_map_checked_at = now;
        vr_log("SvenVR: could not read native map %s, using OpenGL capture\n", path);
        goto fail;
    }
    size_t vertex_size = mesh.count * sizeof(*mesh.vertices);
    void *mapped;
    VkResult geometry = make_mapped_buffer(&vr->vulkan,
        vertex_size + (ReticleVertices + AimDotVertices + AimBeamVertices + SpriteQuadVertices)*sizeof(*mesh.vertices),
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &scene->vertices, &scene->memory, &mapped);
    if (geometry != VK_SUCCESS) {
        if (geometry == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        vr_log("SvenVR: could not allocate world geometry (%d)\n", (int)geometry);
        goto fail;
    }
    memcpy(mapped, mesh.vertices, vertex_size);
    scene->reticle_first = mesh.count;
    make_reticle((VrWorldVertex *)mapped + mesh.count);
    make_aim_dot((VrWorldVertex *)mapped + mesh.count + ReticleVertices);
    make_aim_beam((VrWorldVertex *)mapped + mesh.count + ReticleVertices + AimDotVertices);
    scene->sprite_first = mesh.count + ReticleVertices + AimDotVertices + AimBeamVertices;
    make_sprite_quad((VrWorldVertex *)mapped + scene->sprite_first);
    vkUnmapMemory(device, scene->memory);
    VkResult lighting = make_mapped_buffer(&vr->vulkan, sizeof(VrWorldLighting), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 0,
        &scene->lighting, &scene->light_memory, &scene->light_mapped);
    if (lighting != VK_SUCCESS) {
        if (lighting == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        vr_log("SvenVR: could not allocate world lighting (%d)\n", (int)lighting);
        goto fail;
    }
    for (unsigned i = 0; i < VrLightStyleCount; ++i) scene->light_copy.styles[i] = 1;
    memcpy(scene->light_mapped, &scene->light_copy, sizeof(scene->light_copy));
    VkResult atlas = vr_vulkan_atlas_create(&scene->atlas, &vr->vulkan, mesh.atlas_width, mesh.atlas_height,
        mesh.atlas, scene->lighting);
    if (atlas != VK_SUCCESS) {
        vr_log("SvenVR: world atlas upload failed (%d)\n", (int)atlas);
        if (atlas == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        else if (mesh.atlas_height > SmallAtlasRows) {
            /* Missing a few textures is better than losing native rendering. */
            vr_log("SvenVR: retrying the map with a smaller texture atlas\n");
            free_resources(device, scene);
            vr_bsp_world_destroy(&mesh);
            atlas_limit = SmallAtlasRows;
            goto load;
        }
        goto fail;
    }
    VkResult targets = VK_ERROR_FEATURE_NOT_PRESENT;
    if (vr->foveated_eyes[0].handle && vr->foveated_eyes[1].handle) {
        targets = prepare_targets(vr, scene, true);
        if (vr->stopping) goto fail;
        if (targets != VK_SUCCESS && targets != VK_ERROR_DEVICE_LOST) {
            XrResult retry = vr_vulkan_retry_subsampled_pair(vr->foveated_eyes, &vr->foveation,
                vr->session, &vr->vulkan, targets);
            if (vr_xr_session_lost(retry)) {
                vr->stopping = true;
                goto fail;
            }
            if (retry == XR_SUCCESS) {
                vr_log("SvenVR: retrying foveated world targets with subsampled images\n");
                targets = prepare_targets(vr, scene, true);
                if (vr->stopping) goto fail;
            }
        }
        if (targets == VK_ERROR_DEVICE_LOST) {
            vr->stopping = true;
            goto fail;
        }
        if (targets != VK_SUCCESS) {
            vr_log("SvenVR: foveated world targets failed (%d), trying ordinary Vulkan\n", (int)targets);
            vr_session_release_foveation(vr);
        }
    }
    if (targets != VK_SUCCESS) {
        targets = prepare_targets(vr, scene, false);
        if (targets == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        if (vr->stopping) goto fail;
        if (targets != VK_SUCCESS && !target_allocation_failed(targets)) goto fail;
        if (targets != VK_SUCCESS) {
            scene->eye_retry_started = true;
            scene->last_eye_retry = now;
            vr_log("SvenVR: native eye allocation failed (%d), using OpenGL capture until retry\n",
                (int)targets);
        }
    }
    scene->models = mesh.models;
    scene->model_centers = mesh.model_centers;
    scene->liquid_volumes = mesh.liquid_volumes;
    scene->model_count = mesh.model_count;
    scene->visibility = mesh.visibility;
    scene->has_sky_portals = mesh.has_sky_portals;
    scene->has_map_sky = mesh.sky_faces != 0;
    memcpy(scene->map_sky, mesh.sky_name, sizeof(scene->map_sky));
    if (scene->has_map_sky) strcpy(scene->active_sky, scene->map_sky);
    mesh.visibility = NULL;
    mesh.models = NULL;
    mesh.model_centers = NULL;
    mesh.liquid_volumes = NULL;
    vr_log("SvenVR: native map uses %u material tiles and %u baked lightmaps\n", mesh.materials, mesh.lightmaps);
    if (mesh.lost_tiles)
        vr_log("SvenVR: %u textures or lightmaps did not fit the world atlas\n", mesh.lost_tiles);
    if (mesh.sky_faces) vr_log("SvenVR: loaded skybox for %u BSP sky portals\n", mesh.sky_faces);
    if (mesh.animations) vr_log("SvenVR: loaded %u BSP texture animations\n", mesh.animations);
    if (mesh.liquid_faces)
        vr_log("SvenVR: loaded %u animated BSP liquid surfaces (%u triangles)\n",
            mesh.liquid_faces, mesh.liquid_triangles);
    vr_bsp_world_destroy(&mesh);
    return targets == VK_SUCCESS;
fail:
    if (scene->atlas.staging.pending) vkDeviceWaitIdle(device);
    free_resources(device, scene);
    vr_bsp_world_destroy(&mesh);
    return false;
}

static bool load_sky_atlas(VrSession *vr, struct VrVulkanScene *scene, const char *name,
    VrVulkanAtlas *atlas, uint32_t size[2])
{
    VrSkyImage faces[VrSkyFaceCount] = {0};
    if (!vr_sky_read_named(faces, scene->path, name)) return false;
    size[0] = faces[0].width;
    size[1] = faces[0].height;
    unsigned width = 3*(size[0]+2), height = 2*(size[1]+2);
    unsigned limit = max_image_size(vr);
    unsigned char *rgba = width <= limit && height <= limit ? malloc((size_t)width*height*4) : NULL;
    VkResult result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (rgba) {
        vr_sky_pack(faces, rgba, width);
        result = vr_vulkan_atlas_create(atlas, &vr->vulkan, width, height, rgba, scene->lighting);
    }
    free(rgba);
    vr_sky_free(faces);
    if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
    return result == VK_SUCCESS;
}

bool vr_vulkan_scene_set_sky(VrSession *vr, const char *name)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->has_sky_portals || !name || !*name || strlen(name) >= sizeof(scene->attempted_sky))
        return false;
    if (!strcmp(scene->active_sky, name)) {
        strcpy(scene->attempted_sky, name);
        return true;
    }
    if (!strcmp(scene->attempted_sky, name)) return false;
    /* Only the world views sample this binding. Finish their reads and any
     * old sky upload before modifying the descriptor or freeing the image. */
    if (wait_world_views(vr, true, 0) != VK_SUCCESS) return false;
    if (scene->sky_atlas.staging.pending) {
        VkResult status = vr_vulkan_upload_begin(&scene->sky_atlas.staging, 0);
        if (status != VK_SUCCESS) {
            if (status == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            return false;
        }
    }
    strcpy(scene->attempted_sky, name);
    bool use_map = scene->has_map_sky && !strcmp(scene->map_sky, name);
    VrVulkanAtlas next = {0};
    uint32_t size[2] = {0};
    if (!use_map && !load_sky_atlas(vr, scene, name, &next, size)) return false;

    vr_vulkan_atlas_set_sky(&scene->atlas, use_map ? NULL : &next);
    vr_vulkan_atlas_destroy(&scene->sky_atlas);
    scene->sky_atlas = next;
    scene->sky_width = size[0];
    scene->sky_height = size[1];
    strcpy(scene->active_sky, name);
    vr_log("SvenVR: switched native sky to %s\n", name);
    return true;
}

static VrBspFog scene_fog(const struct VrVulkanScene *scene, const VrBrushFrame *brushes, const float center[3])
{
    if (brushes) {
        for (unsigned i = 0; i < brushes->count; ++i) {
            const VrBrushInstance *brush = &brushes->instances[i];
            if (!brush->model || brush->model >= scene->model_count || !vr_bsp_liquid_contents(brush->contents))
                continue;
            float local[3];
            vr_brush_local_point(local, center, brush);
            VrBspFog fog = vr_bsp_brush_fog(scene->visibility, &scene->liquid_volumes[brush->model],
                local, brush->contents);
            if (fog.available) return fog;
        }
    }
    return vr_bsp_world_fog(scene->visibility, center);
}

static bool pack_fog(float fog[4], VrBspFog liquid)
{
    if (!liquid.available || !liquid.density) return false;
    for (unsigned axis = 0; axis < 3; ++axis) fog[axis] = powf(liquid.rgb[axis]/255.0f, 2.2f);
    fog[3] = liquid.density * .000025f;
    return true;
}

static void prepare_particles(struct VrVulkanScene *scene, VrWorldLighting *lighting, const VrSpriteFrame *effects)
{
    scene->particle_count = 0;
    if (!effects || !effects->particle_count || effects->particle_count > VrParticleMaxCount) return;
    if (!scene->tried_particle_palette) {
        scene->tried_particle_palette = true;
        const char *paths[] = {"svencoop_addon/gfx/palette.lmp", "svencoop/gfx/palette.lmp"};
        for (unsigned i = 0; i < sizeof(paths)/sizeof(*paths) && !scene->has_particle_palette; ++i) {
            FILE *file = fopen(paths[i], "rb");
            if (!file) continue;
            size_t read = fread(scene->particle_palette, 1, sizeof(scene->particle_palette), file);
            scene->has_particle_palette = read == sizeof(scene->particle_palette) && fgetc(file) == EOF && !ferror(file);
            fclose(file);
        }
    }
    if (!scene->has_particle_palette) return;
    for (unsigned i = 0; i < effects->particle_count; ++i) {
        const VrParticleSample *sample = &effects->particles[i];
        VrVulkanParticle *particle = &lighting->particles[i];
        const unsigned char *color = scene->particle_palette[sample->color];
        memcpy(particle->position, sample->position, sizeof(particle->position));
        particle->rgba = (uint32_t)color[0] | (uint32_t)color[1] << 8 |
            (uint32_t)color[2] << 16 | (uint32_t)sample->alpha << 24;
    }
    scene->particle_count = effects->particle_count;
}

static void update_lighting(struct VrVulkanScene *scene, const int32_t *styles,
    const VrDynamicLights *dynamic, const VrBrushFrame *brushes, const VrSpriteFrame *effects)
{
    VrWorldLighting lighting = {0};
    prepare_particles(scene, &lighting, effects);
    scene->tracer_count = effects && effects->tracer_count <= VrTracerMaxCount ? effects->tracer_count : 0;
    if (scene->tracer_count)
        memcpy(lighting.tracers, effects->tracers, scene->tracer_count * sizeof(*lighting.tracers));
    for (unsigned i = 0; i < VrLightStyleCount; ++i)
        lighting.styles[i] = styles ? fminf(fmaxf(styles[i], 0), 550)/256 : 1;
    if (dynamic) lighting.dynamic = *dynamic;
    lighting.sky_size[0] = scene->sky_width;
    lighting.sky_size[1] = scene->sky_height;
    if (lighting.dynamic.count[0] && brushes)
        for (unsigned i = 0; i < brushes->count; ++i)
            vr_brush_world_rows(lighting.brush_rows[i], &brushes->instances[i]);
    if (memcmp(&scene->light_copy, &lighting, sizeof(lighting))) {
        scene->light_copy = lighting;
        memcpy(scene->light_mapped, &lighting, sizeof(lighting));
    }
}

static void prepare_sprites(VrSession *vr, struct VrVulkanScene *scene, SpriteBatch *batch,
    const VrSpriteFrame *frame)
{
    if (!frame || !frame->count || frame->count > VrSpriteMaxInstances) return;
    for (unsigned i = 0; i < frame->count; ++i)
        batch->assets[i] = vr_sprite_load(&scene->sprite_cache, frame->instances[i].path);
    unsigned revision, rows;
    const unsigned char *rgba = vr_sprite_atlas(scene->sprite_cache, &revision, &rows);
    if (!rgba) return;
    VrVulkanAtlas *atlas = &scene->sprite_atlas;
    if (scene->sprite_revision != revision) {
        if (atlas->device && wait_world_views(vr, true, 0) != VK_SUCCESS) return;
        VkResult status = atlas->device ? vr_vulkan_atlas_refresh(atlas, rgba, rows) :
            vr_vulkan_atlas_create(atlas, &vr->vulkan, VrSpriteAtlasSize, VrSpriteAtlasSize, rgba, scene->lighting);
        if (status != VK_SUCCESS) {
            if (status == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            return;
        }
        scene->sprite_revision = revision;
    }
    batch->frame = frame;
}

bool vr_vulkan_scene_draw(VrSession *vr, const float matrices[2][16],
    const float origins[2][3], const VrBrushFrame *brushes, const VrSpriteFrame *sprites, const VrStudioFrame *studio,
    const float scope_matrix[16], const float scope_origin[3], float game_time, float wave_height,
    const int32_t *light_styles, const VrFlashlight *light, const VrDynamicLights *dynamic)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->models || !eye_targets_ready(scene) || !vr->begun || !vr->render || vr->stopping)
        return false;
    /* Native drawing replaces any eye that OpenGL captured earlier in this frame. */
    vr_finish_readbacks(vr);
    /* Defer the stereo pair before acquiring either eye or changing its density
       map while the previous frame is still using it. */
    VkResult fence = wait_world_views(vr, false, 0);
    if (fence != VK_SUCCESS) {
        if (fence == VK_TIMEOUT) vr->stereo_wait_deferred = true;
        return false;
    }
    if (scene->foveated && vr->foveated_rejections >= 2) {
        vr_log("SvenVR: repeated foveated projection rejection, switching to ordinary stereo\n");
        if (!vr_vulkan_scene_rebuild_ordinary_eyes(vr)) return false;
    }
    vr_vulkan_atlas_retire_upload(&scene->atlas);
    if (scene->sky_atlas.device) vr_vulkan_atlas_retire_upload(&scene->sky_atlas);
    /* A native scope can still read the previous frame's lighting and model
       buffers after both eyes finish. Keep their counts and geometry together
       and reproject that snapshot with the latest head pose until it retires. */
    VrStudioFrame previous = {0};
    if (!scene->scope_capture_only && scene->renderer[ScopeView].pipelines[VrBrushOpaque] &&
        vr->scope.vk_upload.pending)
        fence = wait_world_views(vr, true, 0);
    if (fence == VK_TIMEOUT) {
        previous.vertices = scene->studio_mapped;
        previous.count = scene->studio_count;
        studio = &previous;
    } else {
        if (fence != VK_SUCCESS) return false;
        update_lighting(scene, light_styles, dynamic, brushes, sprites);
        update_studio(vr, scene, studio);
    }
    if (vr->stopping) return false;
    SpriteBatch sprite_batch = {0};
    prepare_sprites(vr, scene, &sprite_batch, sprites);
    if (vr->stopping) return false;
    /* Prepare both buffers before acquiring an eye or updating its density map. */
    for (unsigned i = 0; i < 2; ++i) {
        DrawResult result = begin_view_commands(&vr->eyes[i].vk_upload);
        if (result != DrawSuccess) {
            if (result == DrawFatal) vr->stopping = true;
            if (result == DrawDeferred) vr->stereo_wait_deferred = true;
            return false;
        }
    }
    /* Finish using any acquired density map before asking the runtime to change it. */
    if (scene->foveated && vr->foveation.eye_tracked &&
        !vr->foveated_eyes[0].image_wait.pending && !vr->foveated_eyes[1].image_wait.pending) {
        const XrSwapchain eyes[] = {vr->foveated_eyes[0].handle, vr->foveated_eyes[1].handle};
        XrResult status = vr_foveation_prepare_frame(&vr->foveation, vr->session, eyes,
            &scene->eye_tracked_pattern);
        if (status == XR_SESSION_LOSS_PENDING || status == XR_ERROR_SESSION_LOST ||
            status == XR_ERROR_INSTANCE_LOST) {
            vr->stopping = true;
            return false;
        }
        if (XR_FAILED(status)) {
            vr_log("SvenVR: foveation update failed (%d), switching to ordinary Vulkan stereo\n", (int)status);
            if (!vr_vulkan_scene_rebuild_ordinary_eyes(vr)) return false;
        }
    }
    uint32_t span_count;
    const VrWorldMesh *spans = vr_bsp_visibility_spans(scene->visibility, origins, &span_count);
    float phase = isfinite(game_time) ? game_time : 0;
    if (!isfinite(wave_height)) wave_height = 0;
    /* 2520 ticks is a common multiple of every supported loop length (1–10). */
    int animation_tick = isfinite(game_time) && game_time > 0 ?
        (int)floor(fmod((double)game_time * 10, 2520)) : 0;
    float center[3], fog[4] = {0};
    for (unsigned axis = 0; axis < 3; ++axis) center[axis] = (origins[0][axis] + origins[1][axis]) * .5f;
    VrBspFog liquid = scene_fog(scene, brushes, center);
    if (pack_fog(fog, liquid) && !scene->reported_fog) {
        vr_log("SvenVR: using underwater fog (%u %u %u, density %u)\n",
            liquid.rgb[0], liquid.rgb[1], liquid.rgb[2], liquid.density);
        scene->reported_fog = true;
    }
    if (light && light->range > 0 && !scene->reported_flashlight) {
        vr_log("SvenVR: drawing a tracked flashlight beam from %.1f %.1f %.1f (range %.1f)\n",
            light->origin[0], light->origin[1], light->origin[2], light->range);
        scene->reported_flashlight = true;
    }
    unsigned drawn = 0;
    for (unsigned i = 0; i < 2; ++i) {
        XrSwapchain swapchain = scene->foveated ? vr->foveated_eyes[i].handle : vr->eyes[i].swapchain;
        VrXrImageWait *image_wait = scene->foveated ? &vr->foveated_eyes[i].image_wait : &vr->eyes[i].image_wait;
        DrawResult result = draw_eye(&vr->eyes[i].vk_upload, swapchain, image_wait, scene, i, matrices[i], origins[i], brushes, spans,
            span_count, studio, &sprite_batch, phase, animation_tick, wave_height, fog, light,
            vr->aim_dot[i], &vr->aim_beam, vr->comfort_level, vr->world_dark, &drawn);
        if (result == DrawSuccess) vr_session_eye_released(vr, i, swapchain, true);
        else {
            if (result == DrawFatal) vr->stopping = true;
            if (image_wait->pending || scene->depth[i].image_wait.pending) vr->stereo_wait_deferred = true;
            return false;
        }
    }
    if (scope_matrix && !scene->scope_capture_only && scene->renderer[ScopeView].pipelines[VrBrushOpaque]) {
        uint32_t scope_count;
        const VrWorldMesh *scope_spans = vr_bsp_scope_spans(scene->visibility, scope_origin, &scope_count);
        float scope_fog[4] = {0};
        pack_fog(scope_fog, scene_fog(scene, brushes, scope_origin));
        unsigned scope_brushes;
        DrawResult result = begin_view_commands(&vr->scope.vk_upload);
        if (result == DrawSuccess)
            result = draw_eye(&vr->scope.vk_upload, vr->scope.swapchain, &vr->scope.image_wait, scene, ScopeView,
                scope_matrix, scope_origin, brushes, scope_spans, scope_count, studio, &sprite_batch, phase, animation_tick, wave_height,
                scope_fog, light, (VrPanelHit){0}, NULL, 0, 0, &scope_brushes);
        vr->scope_ready = result == DrawSuccess;
        vr->scope_late = result == DrawDeferred &&
            (vr->scope.vk_upload.pending || vr->scope.image_wait.pending);
        if (vr->scope_ready && !scene->reported_scope_visibility) {
            uint32_t vertices = scope_spans ? 0 : scene->models[0].count;
            for (uint32_t i = 0; i < scope_count; ++i) vertices += scope_spans[i].count;
            vr_log("SvenVR: scope BSP visibility submitted %u of %u world triangles (fog %.4f)\n",
                vertices/3, scene->models[0].count/3, scope_fog[3]);
            scene->reported_scope_visibility = true;
        }
        if (result == DrawFatal) {
            vr->stopping = true;
            return false;
        }
        if (result == DrawUseCapture) {
            scene->scope_capture_only = true;
            vr_log("SvenVR: using OpenGL capture for the scope after native draw setup failed\n");
        }
    }
    if (spans && !scene->reported_visibility) {
        uint32_t vertices = 0;
        for (uint32_t i = 0; i < span_count; ++i) vertices += spans[i].count;
        vr_log("SvenVR: BSP visibility submitted %u of %u world triangles per eye in %u draws\n",
            vertices/3, scene->models[0].count/3, span_count);
        scene->reported_visibility = true;
    }
    if (scene->studio_count && !scene->reported_studio) {
        vr_log("SvenVR: submitted %u animated Studio triangles per eye%s\n", scene->studio_count/3,
            scene->studio_textured ? " with a skin atlas" : "");
        scene->reported_studio = true;
    }
    if (drawn && !scene->reported_brushes) {
        vr_log("SvenVR: submitted %u inline brush instances per eye\n", drawn);
        scene->reported_brushes = true;
    }
    vr->foveated_frame = !scene->foveated ? VrFoveatedNone :
        scene->eye_tracked_pattern ? VrFoveatedEyeTracked : VrFoveatedFixed;
    if (vr->depth_composition && scene->depth[0].handle && scene->depth[1].handle &&
        vr->depth_near > 0 && vr->depth_far > vr->depth_near && isfinite(vr->depth_far)) {
        for (unsigned i = 0; i < 2; ++i)
            vr->depth_frame[i] = (XrCompositionLayerDepthInfoKHR){.type = XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR,
                .subImage = {.swapchain = scene->depth[i].handle, .imageRect.extent = {
                    (int32_t)scene->targets[i].extent.width, (int32_t)scene->targets[i].extent.height}},
                .minDepth = 0, .maxDepth = 1, .nearZ = vr->depth_near, .farZ = vr->depth_far};
    }
    return true;
}
