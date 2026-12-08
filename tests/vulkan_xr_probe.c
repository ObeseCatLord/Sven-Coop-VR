#include "vulkan_device.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(void)
{
    const char *drivers = getenv("VK_DRIVER_FILES");
    if (!getenv("SVENVR_TEST_OUTPUT") || !drivers || access(drivers, R_OK) != 0 ||
        access("/dev/dri", F_OK) == 0 || access("/dev/nvidiactl", F_OK) == 0 ||
        access("/dev/kfd", F_OK) == 0) {
        fputs("Use the isolated runner with a software Vulkan ICD.\n", stderr);
        return 1;
    }

    const char *extension = XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME;
    XrInstanceCreateInfo create = {
        .type = XR_TYPE_INSTANCE_CREATE_INFO,
        .applicationInfo = {.applicationName = "SvenVR Vulkan probe", .apiVersion = XR_MAKE_VERSION(1, 0, 0)},
        .enabledExtensionCount = 1,
        .enabledExtensionNames = &extension,
    };
    XrInstance instance = XR_NULL_HANDLE;
    XrSession session = XR_NULL_HANDLE;
    VrVulkanDevice device = {0};
    VkResult vk_result = VK_SUCCESS;
    const char *stage = "xrCreateInstance";
    XrResult result = xrCreateInstance(&create, &instance);
    if (XR_FAILED(result)) goto done;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    const XrSystemGetInfo query = {.type = XR_TYPE_SYSTEM_GET_INFO,
        .formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    stage = "xrGetSystem";
    result = xrGetSystem(instance, &query, &system);
    if (XR_FAILED(result)) goto done;
    stage = "Vulkan device creation";
    result = vr_vulkan_device_create(&device, instance, system, true, true, &vk_result);
    if (result != XR_SUCCESS) goto done;

    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(device.binding.physicalDevice, &properties);
    if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) {
        stage = "software Vulkan device selection";
        result = XR_ERROR_GRAPHICS_DEVICE_INVALID;
        goto done;
    }
    stage = "xrCreateSession";
    const XrSessionCreateInfo create_session = {.type = XR_TYPE_SESSION_CREATE_INFO,
        .next = &device.binding, .systemId = system};
    result = xrCreateSession(instance, &create_session, &session);
    if (XR_FAILED(result)) goto done;
    stage = "xrEnumerateSwapchainFormats";
    uint32_t count = 0;
    result = xrEnumerateSwapchainFormats(session, 0, &count, NULL);
    if (XR_FAILED(result)) goto done;
    if (!count) {
        result = XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
        goto done;
    }
    printf("OpenXR Vulkan session on %s (%u formats, fragment density map: %s)\n",
        properties.deviceName, count, device.density.fragmentDensityMap ? "enabled" : "unavailable");

done:
    if (result != XR_SUCCESS) fprintf(stderr, "%s failed (OpenXR %d, Vulkan %d)\n", stage, result, vk_result);
    if (session) xrDestroySession(session);
    vr_vulkan_device_destroy(&device);
    if (instance) xrDestroyInstance(instance);
    return result != XR_SUCCESS ? 1 : 0;
}
