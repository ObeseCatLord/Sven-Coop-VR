#include "vulkan_scene.h"
#include "bsp_world.h"
#include "vulkan_world.h"
#include "vulkan_depth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct VrVulkanScene {
    char path[256];
    VkBuffer vertices;
    VkDeviceMemory memory;
    uint32_t count;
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
        vr_bsp_world_decode(mesh, bytes, (size_t)length);
    free(bytes);
    fclose(file);
    return ok;
}

static bool make_vertices(const VrVulkanDevice *vulkan, const VrBspWorld *mesh,
    VkBuffer *vertices, VkDeviceMemory *memory)
{
    VkDevice device = vulkan->binding.device;
    size_t size = (size_t)mesh->count * sizeof(*mesh->vertices);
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
    void *mapped;
    if (vkMapMemory(device, *memory, 0, size, 0, &mapped) != VK_SUCCESS) return false;
    memcpy(mapped, mesh->vertices, size);
    vkUnmapMemory(device, *memory);
    return true;
}

static bool draw_eye(VrImage *image, const VrVulkanEyeTargets *targets, const VrVulkanWorld *renderer,
    VkBuffer vertices, uint32_t count, const float matrix[16])
{
    VrVulkanUpload *upload = &image->vk_upload;
    if (vr_vulkan_upload_begin(upload) != VK_SUCCESS) return false;
    XrSwapchainImageAcquireInfo acquire = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = XR_INFINITE_DURATION};
    XrSwapchainImageReleaseInfo release = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    uint32_t index;
    if (XR_FAILED(xrAcquireSwapchainImage(image->swapchain, &acquire, &index)) ||
        XR_FAILED(xrWaitSwapchainImage(image->swapchain, &wait))) return false;
    VkCommandBuffer cmd = upload->commands;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    bool ok = vkResetCommandBuffer(cmd, 0) == VK_SUCCESS &&
        vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS &&
        vr_vulkan_eye_begin(targets, index, cmd, (VkClearColorValue){.float32 = {0,0,0,1}});
    if (ok) {
        vr_vulkan_world_draw(renderer, cmd, targets->extent, vertices, count, matrix);
        vkCmdEndRenderPass(cmd);
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1, .pCommandBuffers = &cmd};
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS &&
            vkResetFences(upload->device, 1, &upload->fence) == VK_SUCCESS &&
            vkQueueSubmit(upload->queue, 1, &submit, upload->fence) == VK_SUCCESS;
        upload->pending = ok;
    }
    return XR_SUCCEEDED(xrReleaseSwapchainImage(image->swapchain, &release)) && ok;
}

static void free_resources(VkDevice device, struct VrVulkanScene *scene)
{
    for (unsigned i = 0; i < 2; ++i) {
        vr_vulkan_world_destroy(&scene->renderer[i]);
        vr_vulkan_eye_targets_destroy(&scene->targets[i]);
        vr_vulkan_depth_destroy(&scene->depth[i]);
    }
    if (scene->vertices) vkDestroyBuffer(device, scene->vertices, NULL);
    if (scene->memory) vkFreeMemory(device, scene->memory, NULL);
    scene->count = 0;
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

bool vr_vulkan_scene_prepare(VrSession *vr, const char *path)
{
    VkDevice device = vr->vulkan.binding.device;
    if (!device || !path || !*path || strlen(path) >= sizeof(vr->native_scene->path)) return false;
    if (vr->native_scene && !strcmp(vr->native_scene->path, path)) return vr->native_scene->count != 0;
    vr_vulkan_scene_destroy(vr);
    struct VrVulkanScene *scene = calloc(1, sizeof(*scene));
    if (!scene) return false;
    strcpy(scene->path, path);
    vr->native_scene = scene;
    VrBspWorld mesh = {0};
    if (!load_map(&mesh, path) || !make_vertices(&vr->vulkan, &mesh, &scene->vertices, &scene->memory))
        goto fail;
    for (unsigned i = 0; i < 2; ++i) {
        VrImage *image = &vr->eyes[i];
        VkExtent2D extent = {(uint32_t)image->width, (uint32_t)image->height};
        if (vr_vulkan_depth_create(&scene->depth[i], &vr->vulkan, extent, image->count, false) != VK_SUCCESS)
            goto fail;
        VrVulkanEyeImage *images = calloc(image->count, sizeof(*images));
        if (!images) goto fail;
        for (uint32_t j = 0; j < image->count; ++j) images[j].color = image->vk_images[j].image;
        const VrVulkanEye eye = {.images = images, .count = image->count, .extent = extent,
            .color_format = image->vk_format};
        const VrVulkanEyeTargetInfo info = {.depth_format = scene->depth[i].format,
            .depth_views = scene->depth[i].views};
        VkResult result = vr_vulkan_eye_targets_create(&scene->targets[i], device, &eye, &info);
        free(images);
        if (result != VK_SUCCESS || vr_vulkan_world_create(&scene->renderer[i], &scene->targets[i]) != VK_SUCCESS)
            goto fail;
    }
    scene->count = mesh.count;
    vr_bsp_world_destroy(&mesh);
    return true;
fail:
    free_resources(device, scene);
    scene->vertices = VK_NULL_HANDLE;
    scene->memory = VK_NULL_HANDLE;
    vr_bsp_world_destroy(&mesh);
    return false;
}

bool vr_vulkan_scene_draw(VrSession *vr, const float matrices[2][16])
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!scene || !scene->count || !vr->begun || !vr->render) return false;
    for (unsigned i = 0; i < 2; ++i)
        if (!draw_eye(&vr->eyes[i], &scene->targets[i], &scene->renderer[i],
                scene->vertices, scene->count, matrices[i])) {
            vr->stopping = true;
            return false;
        }
    return true;
}
