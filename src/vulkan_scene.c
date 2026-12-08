#include "vulkan_scene.h"
#include "bsp_world.h"
#include "diagnostics.h"
#include "vulkan_world.h"
#include "vulkan_atlas.h"
#include "vulkan_depth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct VrVulkanScene {
    char path[256];
    VkBuffer vertices;
    VkDeviceMemory memory;
    VkBuffer studio_vertices;
    VkDeviceMemory studio_memory;
    void *studio_mapped;
    uint32_t studio_count;
    bool studio_allocation_failed;
    unsigned studio_revision, studio_generation;
    bool studio_textured, warned_studio_atlas, reported_studio_refresh;
    uint32_t model_count;
    VrWorldMesh *models;
    VrBspVisibility *visibility;
    bool foveated, warned_update, reported_brushes, reported_visibility, reported_studio;
    VrVulkanAtlas atlas, studio_atlas;
    VrVulkanDepth depth[2];
    VrVulkanEyeTargets targets[2];
    VrVulkanWorld renderer[2];
};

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

static bool make_vertex_buffer(const VrVulkanDevice *vulkan, size_t size,
    VkBuffer *vertices, VkDeviceMemory *memory, void **mapped)
{
    VkDevice device = vulkan->binding.device;
    VkBufferCreateInfo buffer = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size, .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT};
    if (vkCreateBuffer(device, &buffer, NULL, vertices) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, *vertices, &requirements);
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(vulkan->binding.physicalDevice, &properties);
    const VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t index = 0;
    while (index < properties.memoryTypeCount && (!(requirements.memoryTypeBits & (1u << index)) ||
           (properties.memoryTypes[index].propertyFlags & flags) != flags)) ++index;
    if (index == properties.memoryTypeCount) return false;
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = index};
    if (vkAllocateMemory(device, &allocation, NULL, memory) != VK_SUCCESS ||
        vkBindBufferMemory(device, *vertices, *memory, 0) != VK_SUCCESS) return false;
    return vkMapMemory(device, *memory, 0, size, 0, mapped) == VK_SUCCESS;
}

static bool update_studio_atlas(VrSession *vr, struct VrVulkanScene *scene, const VrStudioFrame *studio)
{
    unsigned revision, rows;
    const unsigned char *rgba = vr_studio_atlas(studio, &revision, &rows);
    if (!rgba || !revision) return false;
    if (scene->studio_revision == revision && scene->studio_generation == studio->atlas_generation)
        return true;
    VrVulkanAtlas *atlas = &scene->studio_atlas;
    VkResult status = atlas->device ? vr_vulkan_atlas_refresh(atlas, rgba, rows) :
        vr_vulkan_atlas_create(atlas, &vr->vulkan, VrStudioAtlasSize, VrStudioAtlasSize, rgba);
    if (status != VK_SUCCESS) {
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

static void update_studio(VrSession *vr, struct VrVulkanScene *scene, const VrStudioFrame *studio)
{
    scene->studio_count = 0;
    if (!studio || !studio->vertices || !studio->count || studio->count > VrStudioMaxFrameVertices ||
        scene->studio_allocation_failed) return;
    if (!scene->studio_mapped && !make_vertex_buffer(&vr->vulkan,
            VrStudioMaxFrameVertices * sizeof(*studio->vertices), &scene->studio_vertices,
            &scene->studio_memory, &scene->studio_mapped)) {
        scene->studio_allocation_failed = true;
        vr_log("SvenVR: could not allocate dynamic Studio geometry\n");
        return;
    }
    for (unsigned eye = 0; eye < 2; ++eye)
        if (vr_vulkan_upload_begin(&vr->eyes[eye].vk_upload) != VK_SUCCESS) return;
    memcpy(scene->studio_mapped, studio->vertices, studio->count * sizeof(*studio->vertices));
    scene->studio_textured = update_studio_atlas(vr, scene, studio);
    if (!scene->studio_textured) {
        VrWorldVertex *vertices = scene->studio_mapped;
        for (uint32_t i = 0; i < studio->count; ++i) vertices[i].tile[2] = 0;
    }
    scene->studio_count = studio->count;
}

static unsigned draw_world(struct VrVulkanScene *scene, unsigned eye, VkCommandBuffer cmd,
    const float matrix[16], const VrBrushFrame *brushes, const VrWorldMesh *spans, uint32_t span_count)
{
    const VrVulkanWorld *renderer = &scene->renderer[eye];
    vr_vulkan_world_bind(renderer, cmd, scene->targets[eye].extent, scene->vertices, scene->atlas.descriptor);
    vr_vulkan_world_matrix(renderer, cmd, matrix);
    if (!spans) vkCmdDraw(cmd, scene->models[0].count, 1, 0, 0);
    else {
        for (uint32_t i = 0; i < span_count; ++i)
            vkCmdDraw(cmd, spans[i].count, 1, spans[i].first, 0);
    }
    unsigned drawn = 0;
    if (brushes) {
        for (unsigned i = 0; i < brushes->count; ++i) {
            const VrBrushInstance *instance = &brushes->instances[i];
            if (!instance->model || instance->model >= scene->model_count) continue;
            const VrWorldMesh *mesh = &scene->models[instance->model];
            if (!mesh->count) continue;
            float projection[16];
            vr_brush_projection(projection, matrix, instance);
            vr_vulkan_world_matrix(renderer, cmd, projection);
            vkCmdDraw(cmd, mesh->count, 1, mesh->first, 0);
            ++drawn;
        }
    }
    if (scene->studio_count) {
        VkDeviceSize offset = 0;
        vr_vulkan_world_matrix(renderer, cmd, matrix);
        if (scene->studio_textured)
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->layout,
                0, 1, &scene->studio_atlas.descriptor, 0, NULL);
        vkCmdBindVertexBuffers(cmd, 0, 1, &scene->studio_vertices, &offset);
        vkCmdDraw(cmd, scene->studio_count, 1, 0, 0);
    }
    return drawn;
}

static bool draw_eye(VrVulkanUpload *upload, XrSwapchain swapchain, struct VrVulkanScene *scene,
    unsigned eye, const float matrix[16], const VrBrushFrame *brushes,
    const VrWorldMesh *spans, uint32_t span_count, unsigned *drawn)
{
    if (vr_vulkan_upload_begin(upload) != VK_SUCCESS) return false;
    XrSwapchainImageAcquireInfo acquire = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = XR_INFINITE_DURATION};
    XrSwapchainImageReleaseInfo release = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    uint32_t index;
    if (XR_FAILED(xrAcquireSwapchainImage(swapchain, &acquire, &index)) ||
        XR_FAILED(xrWaitSwapchainImage(swapchain, &wait))) return false;
    VkCommandBuffer cmd = upload->commands;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    bool ok = vkResetCommandBuffer(cmd, 0) == VK_SUCCESS &&
        vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS &&
        vr_vulkan_eye_begin(&scene->targets[eye], index, cmd, (VkClearColorValue){.float32 = {0,0,0,1}});
    if (ok) {
        *drawn = draw_world(scene, eye, cmd, matrix, brushes, spans, span_count);
        vkCmdEndRenderPass(cmd);
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1, .pCommandBuffers = &cmd};
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS &&
            vkResetFences(upload->device, 1, &upload->fence) == VK_SUCCESS &&
            vkQueueSubmit(upload->queue, 1, &submit, upload->fence) == VK_SUCCESS;
        upload->pending = ok;
    }
    return XR_SUCCEEDED(xrReleaseSwapchainImage(swapchain, &release)) && ok;
}

static void free_targets(struct VrVulkanScene *scene)
{
    for (unsigned i = 0; i < 2; ++i) {
        vr_vulkan_world_destroy(&scene->renderer[i]);
        vr_vulkan_eye_targets_destroy(&scene->targets[i]);
        vr_vulkan_depth_destroy(&scene->depth[i]);
    }
}

static void free_resources(VkDevice device, struct VrVulkanScene *scene)
{
    free_targets(scene);
    vr_vulkan_atlas_destroy(&scene->atlas);
    vr_vulkan_atlas_destroy(&scene->studio_atlas);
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
    scene->models = NULL;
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

static VkResult prepare_eye(VrSession *vr, struct VrVulkanScene *scene, unsigned i, bool foveated)
{
    const VrImage *regular = &vr->eyes[i];
    VrVulkanEye eye = vr->foveated_eyes[i];
    if (!foveated) {
        eye = (VrVulkanEye){.count = regular->count, .color_format = regular->vk_format,
            .extent = {(uint32_t)regular->width, (uint32_t)regular->height}};
        eye.images = calloc(eye.count, sizeof(*eye.images));
        if (!eye.images) return VK_ERROR_OUT_OF_HOST_MEMORY;
        for (uint32_t j = 0; j < eye.count; ++j) eye.images[j].color = regular->vk_images[j].image;
    }
    VrVulkanDepth *depth = &scene->depth[i];
    VkResult result = vr_vulkan_depth_create(depth, &vr->vulkan, eye.extent, eye.count, eye.subsampled);
    if (result == VK_SUCCESS) {
        const VrVulkanEyeTargetInfo info = {
            .density_features = vr->vulkan.density,
            .density_format = foveated ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_UNDEFINED,
            .density_layout = VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT,
            .depth_format = depth->format, .depth_views = depth->views,
        };
        result = vr_vulkan_eye_targets_create(&scene->targets[i], vr->vulkan.binding.device, &eye, &info);
    }
    if (!foveated) free(eye.images);
    if (result != VK_SUCCESS) return result;
    return vr_vulkan_world_create(&scene->renderer[i], &scene->targets[i], scene->atlas.layout);
}

static VkResult prepare_targets(VrSession *vr, struct VrVulkanScene *scene, bool foveated)
{
    for (unsigned i = 0; i < 2; ++i) {
        VkResult result = prepare_eye(vr, scene, i, foveated);
        if (result != VK_SUCCESS) {
            free_targets(scene);
            return result;
        }
    }
    scene->foveated = foveated;
    return VK_SUCCESS;
}

bool vr_vulkan_scene_prepare(VrSession *vr, const char *path)
{
    VkDevice device = vr->vulkan.binding.device;
    if (!device || !path || !*path || strlen(path) >= sizeof(vr->native_scene->path)) return false;
    if (vr->native_scene && !strcmp(vr->native_scene->path, path)) return vr->native_scene->models != NULL;
    vr_vulkan_scene_destroy(vr);
    struct VrVulkanScene *scene = calloc(1, sizeof(*scene));
    if (!scene) return false;
    strcpy(scene->path, path);
    vr->native_scene = scene;
    VrBspWorld mesh = {0};
    if (!load_map(&mesh, path)) goto fail;
    size_t vertex_size = mesh.count * sizeof(*mesh.vertices);
    void *mapped;
    if (!make_vertex_buffer(&vr->vulkan, vertex_size, &scene->vertices, &scene->memory, &mapped))
        goto fail;
    memcpy(mapped, mesh.vertices, vertex_size);
    vkUnmapMemory(device, scene->memory);
    VkResult atlas = vr_vulkan_atlas_create(&scene->atlas, &vr->vulkan, mesh.atlas_width, mesh.atlas_height, mesh.atlas);
    if (atlas != VK_SUCCESS) {
        vr_log("SvenVR: world atlas upload failed (%d)\n", (int)atlas);
        goto fail;
    }
    VkResult targets = VK_ERROR_FEATURE_NOT_PRESENT;
    if (vr->foveated_eyes[0].handle && vr->foveated_eyes[1].handle) {
        targets = prepare_targets(vr, scene, true);
        if (targets != VK_SUCCESS)
            vr_log("SvenVR: foveated world targets failed (%d), trying ordinary Vulkan\n", (int)targets);
    }
    if (targets != VK_SUCCESS && prepare_targets(vr, scene, false) != VK_SUCCESS)
        goto fail;
    scene->models = mesh.models;
    scene->model_count = mesh.model_count;
    scene->visibility = mesh.visibility;
    mesh.visibility = NULL;
    mesh.models = NULL;
    vr_log("SvenVR: native map uses %u material tiles and %u baked lightmaps\n", mesh.materials, mesh.lightmaps);
    vr_bsp_world_destroy(&mesh);
    return true;
fail:
    if (scene->atlas.staging.pending) vkDeviceWaitIdle(device);
    free_resources(device, scene);
    vr_bsp_world_destroy(&mesh);
    return false;
}

bool vr_vulkan_scene_draw(VrSession *vr, const float matrices[2][16],
    const float origins[2][3], const VrBrushFrame *brushes, const VrStudioFrame *studio)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->models || !vr->begun || !vr->render) return false;
    vr_vulkan_atlas_retire_upload(&scene->atlas);
    update_studio(vr, scene, studio);
    if (scene->foveated && vr->foveation.eye_tracked) {
        for (unsigned i = 0; i < 2; ++i) {
            XrResult status = vr_foveation_apply(&vr->foveation, vr->foveated_eyes[i].handle);
            if (XR_FAILED(status) && !scene->warned_update) {
                vr_log("SvenVR: eye-tracked foveation update failed (%d)\n", (int)status);
                scene->warned_update = true;
            }
        }
    }
    uint32_t span_count;
    const VrWorldMesh *spans = vr_bsp_visibility_spans(scene->visibility, origins, &span_count);
    unsigned drawn = 0;
    for (unsigned i = 0; i < 2; ++i) {
        XrSwapchain swapchain = scene->foveated ? vr->foveated_eyes[i].handle : vr->eyes[i].swapchain;
        if (!draw_eye(&vr->eyes[i].vk_upload, swapchain, scene, i, matrices[i], brushes, spans, span_count, &drawn)) {
            vr->stopping = true;
            return false;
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
    vr->foveated_frame = scene->foveated;
    return true;
}
