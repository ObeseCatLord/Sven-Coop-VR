#ifndef SVENVR_VULKAN_UPLOAD_H
#define SVENVR_VULKAN_UPLOAD_H

#include "vulkan_device.h"

typedef struct {
    VkDevice device;
    VkQueue queue;
    VkExtent2D extent;
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkCommandPool pool;
    VkCommandBuffer commands;
    VkFence fence;
    void *pixels;
    bool coherent, pending;
} VrVulkanUpload;

VkResult vr_vulkan_upload_create(VrVulkanUpload *upload, const VrVulkanDevice *device,
    uint32_t width, uint32_t height);
/* Allocate mapped pixel storage only when this command slot needs a transfer. */
VkResult vr_vulkan_upload_stage(VrVulkanUpload *upload, VkPhysicalDevice physical);
/* Wait before reusing the command slot or writing mapped pixels. */
enum { VrVulkanUploadWaitNs = 250000000 };
VkResult vr_vulkan_upload_begin(VrVulkanUpload *upload, uint64_t timeout);
/* Submit after xrWaitSwapchainImage, then release the image on this thread. */
VkResult vr_vulkan_upload_submit(VrVulkanUpload *upload, VkImage image);
/* Upload an uninitialized image for fragment sampling on the same queue. */
VkResult vr_vulkan_upload_texture(VrVulkanUpload *upload, VkImage image);
VkResult vr_vulkan_refresh_texture(VrVulkanUpload *upload, VkImage image, uint32_t rows);
/* The caller must retire GPU work before destroying upload buffers or swapchains. */
void vr_vulkan_upload_destroy(VrVulkanUpload *upload);

#endif
