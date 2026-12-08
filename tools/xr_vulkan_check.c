#include "vulkan_device.h"
#include "vulkan_foveation.h"
#ifdef SVENVR_HAVE_WORLD
#include "vulkan_depth.h"
#endif
#include <stdio.h>
#include <stdlib.h>

static VkFormat check_formats(XrSession session)
{
    uint32_t count = 0;
    if (XR_FAILED(xrEnumerateSwapchainFormats(session, 0, &count, NULL)) || !count)
        return VK_FORMAT_UNDEFINED;
    int64_t *formats = calloc(count, sizeof(*formats));
    if (!formats) return VK_FORMAT_UNDEFINED;
    VkFormat format = VK_FORMAT_UNDEFINED;
    if (XR_SUCCEEDED(xrEnumerateSwapchainFormats(session, count, &count, formats)))
        format = vr_vulkan_color_format(formats, count);
    free(formats);
    return format;
}

static XrResult check_swapchain(XrSession session, VkFormat format, VkExtent2D extent, XrSwapchain *swapchain)
{
    const XrSwapchainCreateInfo info = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO,
        .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
            XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT,
        .format = format, .sampleCount = 1, .width = extent.width, .height = extent.height,
        .faceCount = 1, .arraySize = 1, .mipCount = 1};
    XrResult result = xrCreateSwapchain(session, &info, swapchain);
    if (XR_FAILED(result)) return result;
    uint32_t count = 0;
    result = xrEnumerateSwapchainImages(*swapchain, 0, &count, NULL);
    return XR_SUCCEEDED(result) && !count ? XR_ERROR_RUNTIME_FAILURE : result;
}

#ifdef SVENVR_HAVE_WORLD
static bool check_foveated_targets(XrInstance instance, XrSystemId system, XrSession session,
    VrVulkanDevice *device, VkFormat format, const VkExtent2D extents[2], bool eye_tracking)
{
    VrFoveation profile = {0};
    VrVulkanEye eyes[2] = {0};
    XrResult status = vr_vulkan_foveated_pair_open(eyes, &profile, instance, system, session,
        format, extents, device->subsampled, eye_tracking);
    VkResult vk = VK_SUCCESS;
    if (status == XR_SUCCESS) {
        for (unsigned i = 0; i < 2 && vk == VK_SUCCESS; ++i) {
            VrVulkanDepth depth = {0};
            VrVulkanEyeTargets targets = {0};
            vk = vr_vulkan_depth_create(&depth, device, eyes[i].extent, eyes[i].count, device->subsampled);
            if (vk == VK_SUCCESS) {
                const VrVulkanEyeTargetInfo info = {
                    .density_features = device->density, .density_format = VK_FORMAT_R8G8_UNORM,
                    .density_layout = VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT,
                    .depth_format = depth.format, .depth_views = depth.views,
                };
                vk = vr_vulkan_eye_targets_create(&targets, device->binding.device, &eyes[i], &info);
            }
            vr_vulkan_eye_targets_destroy(&targets);
            vr_vulkan_depth_destroy(&depth);
        }
    }
    bool ready = status == XR_SUCCESS && vk == VK_SUCCESS;
    if (ready)
        printf("Foveated eye framebuffers: %s profile, density maps and depth ready\n",
            profile.eye_tracked ? "eye-tracked" : "fixed");
    else
        fprintf(stderr, "Foveated eye framebuffer setup failed (OpenXR %d, Vulkan %d)\n", (int)status, (int)vk);
    for (unsigned i = 0; i < 2; ++i) vr_vulkan_eye_destroy(&eyes[i]);
    vr_foveation_destroy(&profile);
    return ready;
}
#endif

bool check_vulkan(XrInstance instance, XrSystemId system, bool require_frame, VrFoveationExtensions foveation)
{
#ifndef SVENVR_HAVE_WORLD
    if (require_frame) {
        fputs("Rebuild with glslangValidator to enable SvenVR's native world renderer.\n", stderr);
        return false;
    }
#endif
    VrVulkanDevice device = {0};
    VkResult vk = VK_SUCCESS;
    XrSession session = XR_NULL_HANDLE;
    XrSwapchain swapchains[5] = {0};
    const char *stage = "OpenXR Vulkan device creation";
    bool ready = false;
    XrResult result = vr_vulkan_device_create(&device, instance, system, require_frame, foveation.vulkan_create_info, &vk);
    if (XR_FAILED(result)) goto done;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(device.binding.physicalDevice, &properties);
    printf("Vulkan device: %s\nFragment density maps enabled: %s\n", properties.deviceName,
        device.density.fragmentDensityMap ? "yes" : "no");
    if (require_frame && !device.density.fragmentDensityMap) {
        stage = "Vulkan fragment density map support";
        result = XR_ERROR_FEATURE_UNSUPPORTED;
        goto done;
    }

    const XrSessionCreateInfo create = {.type = XR_TYPE_SESSION_CREATE_INFO, .systemId = system, .next = &device.binding};
    stage = "xrCreateSession with Vulkan";
    result = xrCreateSession(instance, &create, &session);
    if (XR_FAILED(result)) goto done;
    VkFormat format = check_formats(session);
    if (format == VK_FORMAT_UNDEFINED) {
        stage = "OpenXR RGBA8/BGRA8 swapchain selection";
        result = XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
        goto done;
    }

    XrViewConfigurationView views[2] = {{.type = XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                        {.type = XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    uint32_t count = 0;
    stage = "OpenXR stereo view sizing";
    result = xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        2, &count, views);
    if (XR_FAILED(result)) goto done;
    if (count != 2) {
        result = XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
        goto done;
    }

    VkExtent2D extents[2];
    for (unsigned i = 0; i < 2; ++i) {
        extents[i] = (VkExtent2D){views[i].recommendedImageRectWidth, views[i].recommendedImageRectHeight};
        stage = i ? "right Vulkan eye swapchain" : "left Vulkan eye swapchain";
        result = check_swapchain(session, format, extents[i], &swapchains[i]);
        if (XR_FAILED(result)) goto done;
    }
    stage = "Vulkan menu swapchain";
    result = check_swapchain(session, format, (VkExtent2D){1280, 720}, &swapchains[2]);
    if (XR_FAILED(result)) goto done;
    stage = "Vulkan scope swapchain";
    result = check_swapchain(session, format, (VkExtent2D){512, 512}, &swapchains[3]);
    if (XR_FAILED(result)) goto done;
    puts("Vulkan eye, menu and scope swapchains: ready");

    ready = true;
#ifdef SVENVR_HAVE_WORLD
    if (require_frame) {
        stage = "Vulkan HUD swapchain";
        result = check_swapchain(session, format, (VkExtent2D){960, 540}, &swapchains[4]);
        ready = XR_SUCCEEDED(result) &&
            check_foveated_targets(instance, system, session, &device, format, extents, foveation.eye_tracked);
    }
#endif
done:
    if (XR_FAILED(result)) fprintf(stderr, "%s failed (OpenXR %d, Vulkan %d)\n", stage, (int)result, (int)vk);
    for (unsigned i = 0; i < sizeof(swapchains)/sizeof(*swapchains); ++i)
        if (swapchains[i]) xrDestroySwapchain(swapchains[i]);
    if (session) xrDestroySession(session);
    vr_vulkan_device_destroy(&device);
    return ready;
}
