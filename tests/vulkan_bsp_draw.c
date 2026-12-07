#include "session.h"
#include "bsp_world.h"
#include "vulkan_world.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool load_map(VrBspWorld *mesh, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long length = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    void *bytes = length > 0 ? malloc((size_t)length) : NULL;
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
    XrSwapchainImageAcquireInfo acquire = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = XR_INFINITE_DURATION};
    XrSwapchainImageReleaseInfo release = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    uint32_t index;
    if (XR_FAILED(xrAcquireSwapchainImage(image->swapchain, &acquire, &index)) ||
        XR_FAILED(xrWaitSwapchainImage(image->swapchain, &wait))) return false;
    VkCommandBuffer cmd = image->vk_upload.commands;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    bool ok = vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS &&
        vr_vulkan_eye_begin(targets, index, cmd, (VkClearColorValue){.float32 = {0,0,0,1}});
    if (ok) {
        vr_vulkan_world_draw(renderer, cmd, targets->extent, vertices, count, matrix);
        vkCmdEndRenderPass(cmd);
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1, .pCommandBuffers = &cmd};
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS &&
            vkQueueSubmit(image->vk_upload.queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
    }
    return XR_SUCCEEDED(xrReleaseSwapchainImage(image->swapchain, &release)) && ok;
}

bool probe_bsp_draw(VrSession *vr, const char *path)
{
    VrBspWorld mesh = {0};
    VrVulkanEyeTargets targets[2] = {0};
    VrVulkanWorld renderer[2] = {0};
    VkDevice device = vr->vulkan.binding.device;
    VkBuffer vertices = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    bool complete = false;
    if (!load_map(&mesh, path) || !make_vertices(&vr->vulkan, &mesh, &vertices, &memory)) goto done;
    float min[2] = {mesh.vertices[0].position[0], mesh.vertices[0].position[1]};
    float max[2] = {min[0], min[1]};
    for (uint32_t i = 1; i < mesh.count; ++i)
        for (unsigned axis = 0; axis < 2; ++axis) {
            float value = mesh.vertices[i].position[axis];
            if (value < min[axis]) min[axis] = value;
            if (value > max[axis]) max[axis] = value;
        }
    if (!(max[0] > min[0] && max[1] > min[1])) goto done;
    float matrix[16] = {0};
    matrix[0] = 1.8f / (max[0]-min[0]);
    matrix[5] = 1.8f / (max[1]-min[1]);
    matrix[12] = -(min[0]+max[0]) * matrix[0] * .5f;
    matrix[13] = -(min[1]+max[1]) * matrix[5] * .5f;
    matrix[14] = .5f;
    matrix[15] = 1;
    for (unsigned i = 0; i < 2; ++i) {
        VrImage *image = &vr->eyes[i];
        VrVulkanEyeImage *images = calloc(image->count, sizeof(*images));
        if (!images) goto done;
        for (uint32_t j = 0; j < image->count; ++j) images[j].color = image->vk_images[j].image;
        const VrVulkanEye eye = {.images = images, .count = image->count,
            .extent = {(uint32_t)image->width, (uint32_t)image->height}, .color_format = image->vk_format};
        const VrVulkanEyeTargetInfo info = {0};
        VkResult result = vr_vulkan_eye_targets_create(&targets[i], device, &eye, &info);
        free(images);
        if (result != VK_SUCCESS || vr_vulkan_world_create(&renderer[i], &targets[i]) != VK_SUCCESS) goto done;
    }
    bool drawn = draw_eye(&vr->eyes[0], &targets[0], &renderer[0], vertices, mesh.count, matrix) &&
        draw_eye(&vr->eyes[1], &targets[1], &renderer[1], vertices, mesh.count, matrix);
    complete = vr_end_frame(vr, drawn, false);
    if (complete) printf("Submitted %u native Vulkan BSP triangles per eye\n", mesh.count/3);

done:
    if (vr->begun) vr_end_frame(vr, false, false);
    vkDeviceWaitIdle(device);
    for (unsigned i = 0; i < 2; ++i) {
        vr_vulkan_world_destroy(&renderer[i]);
        vr_vulkan_eye_targets_destroy(&targets[i]);
    }
    if (vertices) vkDestroyBuffer(device, vertices, NULL);
    if (memory) vkFreeMemory(device, memory, NULL);
    vr_bsp_world_destroy(&mesh);
    return complete;
}
