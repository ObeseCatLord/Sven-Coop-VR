#ifndef SVEN_VR_VULKAN_FOVEATION_H
#define SVEN_VR_VULKAN_FOVEATION_H

#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#include "foveation.h"
#include <openxr/openxr_platform.h>
#include "vulkan_device.h"
#include "xr_swapchain.h"

typedef struct {
    VkImage color, density;
    VkExtent2D density_extent;
} VrVulkanEyeImage;

typedef struct {
    XrSwapchain handle;
    VrXrImageWait image_wait;
    VrVulkanEyeImage *images;
    uint32_t count;
    VkFormat color_format;
    VkExtent2D extent;
    bool subsampled;
} VrVulkanEye;

typedef struct {
    VkImageView color, density;
    VkFramebuffer framebuffer;
} VrVulkanEyeFramebuffer;

typedef struct {
    VkDevice device;
    VkRenderPass pass;
    VrVulkanEyeFramebuffer *images;
    VkFramebuffer *depth_framebuffers;
    VkExtent2D extent;
    uint32_t count, depth_count;
    bool depth;
    VkSampleCountFlagBits samples;
} VrVulkanEyeTargets;

typedef struct {
    /* The actual features enabled at device creation. */
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT density_features;
    VkExtent2D max_density_texel;
    VkFormat density_format; /* VK_FORMAT_UNDEFINED for an ordinary color pass. */
    /* The runtime's acquired density image layout. The pass preserves it. */
    VkImageLayout density_layout;
    /* A multisampled color view resolves to the acquired swapchain image. A
     * single writer must retire each view's draws before reusing attachments. */
    VkSampleCountFlagBits samples;
    VkImageView multisampled_color;
    /* Depth has one view per swapchain image at 1x, or one shared MSAA view. */
    VkFormat depth_format;
    VkImageView depth_view;
    const VkImageView *depth_views; /* Independently acquired OpenXR depth images. */
    uint32_t depth_count;
} VrVulkanEyeTargetInfo;

static inline bool vr_vulkan_density_covers(VkExtent2D eye, VkExtent2D map, VkExtent2D max_texel)
{
    /* Include partial texels without overflowing at large extents. */
    return eye.width && eye.height && max_texel.width && max_texel.height &&
        map.width >= 1 + (eye.width - 1) / max_texel.width &&
        map.height >= 1 + (eye.height - 1) / max_texel.height;
}

/* The backend must enable fragment density maps on the Vulkan device and use
 * the returned density image as an attachment. Pass subsampled only when the
 * runtime supports subsampled swapchain images, the META swapchain extension
 * is enabled, and the renderer can use subsampled attachments. */
XrResult vr_vulkan_eye_create(VrVulkanEye *eye, const VrFoveation *profile,
    XrSession session, int64_t format, VkExtent2D extent, VkExtent2D max_texel, bool subsampled);
/* Provision or roll back both eyes as a unit, trying supported image layouts. */
XrResult vr_vulkan_eye_pair_create(VrVulkanEye eyes[2], const VrFoveation *profile,
    XrSession session, int64_t format, const VkExtent2D extents[2], VkExtent2D max_texel,
    bool non_subsampled, bool subsampled);
/* Open a profile and both eyes using the layouts enabled for this device. */
XrResult vr_vulkan_foveated_pair_open(VrVulkanEye eyes[2], VrFoveation *profile,
    XrInstance instance, XrSystemId system, XrSession session, int64_t format,
    const VkExtent2D extents[2], const VrVulkanDevice *device, bool eye_tracked, XrFoveationLevelFB strength);
/* Call after destroying both eyes' Vulkan targets and before acquiring any images.
 * A layout-related target error can warrant replacing both swapchains. */
XrResult vr_vulkan_retry_subsampled_pair(VrVulkanEye eyes[2], const VrFoveation *profile,
    XrSession session, const VrVulkanDevice *device, VkResult target_error);
void vr_vulkan_eye_destroy(VrVulkanEye *eye);

/* Destroy the targets after completing GPU work and before the XR swapchain. */
VkResult vr_vulkan_eye_targets_create(VrVulkanEyeTargets *targets, VkDevice device,
    const VrVulkanEye *eye, const VrVulkanEyeTargetInfo *info);
void vr_vulkan_eye_targets_destroy(VrVulkanEyeTargets *targets);
/* Call after acquiring and waiting for this image. Record world draws in the
 * active pass and end it before submitting work to the OpenXR session queue. */
bool vr_vulkan_eye_begin(const VrVulkanEyeTargets *targets, uint32_t image_index,
    VkCommandBuffer commands, VkClearColorValue color);
bool vr_vulkan_eye_begin_depth(const VrVulkanEyeTargets *targets, uint32_t image_index,
    uint32_t depth_index, VkCommandBuffer commands, VkClearColorValue color);

/* Apply the comfort border inside the active eye render pass, after scene draws. */
void vr_vulkan_eye_mask(VkCommandBuffer commands, VkExtent2D extent, float level);

#endif
