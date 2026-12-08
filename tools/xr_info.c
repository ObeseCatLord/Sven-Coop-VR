#include "controls.h"
#include "foveation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool has_extension(const XrExtensionProperties *extensions, uint32_t count, const char *name)
{
    for (uint32_t i = 0; i < count; ++i)
        if (!strcmp(extensions[i].extensionName, name)) return true;
    return false;
}

static XrResult inspect_system(XrInstance instance, bool check_tracking)
{
    const XrSystemGetInfo hmd = {.type = XR_TYPE_SYSTEM_GET_INFO,
        .formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    XrSystemId system;
    XrResult result = xrGetSystem(instance, &hmd, &system);
    if (XR_FAILED(result)) return result;
    XrSystemFoveationEyeTrackedPropertiesMETA tracking = {
        .type = XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
    XrSystemProperties properties = {.type = XR_TYPE_SYSTEM_PROPERTIES,
        .next = check_tracking ? &tracking : NULL};
    result = xrGetSystemProperties(instance, system, &properties);
    if (XR_FAILED(result)) return result;
    printf("Headset: %s\nComposition layers: %u\nEye-tracked foveation available on system: %s\n",
        properties.systemName, properties.graphicsProperties.maxLayerCount,
        tracking.supportsFoveationEyeTracked ? "yes" : "no");
    return XR_SUCCESS;
}

int main(void)
{
    const char *vulkan = "XR_KHR_vulkan_enable2";
    printf("SvenVR OpenXR capability check (%zu-bit process)\n", 8*sizeof(void *));
    uint32_t count = 0;
    const char *stage = "xrEnumerateInstanceExtensionProperties";
    XrResult result = xrEnumerateInstanceExtensionProperties(NULL, 0, &count, NULL);
    if (XR_FAILED(result)) goto failure;
    XrExtensionProperties *extensions = count ? calloc(count, sizeof(*extensions)) : NULL;
    if (count && !extensions) {
        result = XR_ERROR_OUT_OF_MEMORY;
        goto failure;
    }
    for (uint32_t i = 0; i < count; ++i) extensions[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    result = xrEnumerateInstanceExtensionProperties(NULL, count, &count, extensions);
    if (XR_FAILED(result)) { free(extensions); goto failure; }
    bool vulkan_available = has_extension(extensions, count, vulkan);
    bool frame = has_extension(extensions, count, SVENVR_FRAME_EXTENSION);
    VrFoveationExtensions foveation = vr_foveation_extensions(extensions, count);
    free(extensions);
    const char *requested[7] = {vulkan};
    unsigned foveation_count = vr_foveation_request(foveation, vulkan_available, requested+1);
    printf("Vulkan OpenXR: %s\nNative Steam Frame controller profile: %s\n"
        "Vulkan foveation extension set: %s\n",
        vulkan_available ? "advertised" : "unavailable", frame ? "advertised" : "unavailable",
        foveation_count ? "advertised" : "incomplete");
    XrInstanceCreateInfo create = {.type = XR_TYPE_INSTANCE_CREATE_INFO,
        .applicationInfo = {.applicationName = "SvenVR capability check", .apiVersion = XR_MAKE_VERSION(1, 0, 0)},
        .enabledExtensionCount = vulkan_available ? 1u + foveation_count : 0,
        .enabledExtensionNames = requested};
    stage = "xrCreateInstance";
    XrInstance instance = XR_NULL_HANDLE;
    result = xrCreateInstance(&create, &instance);
    if (XR_FAILED(result)) goto failure;
    XrInstanceProperties runtime = {.type = XR_TYPE_INSTANCE_PROPERTIES};
    result = xrGetInstanceProperties(instance, &runtime);
    if (XR_SUCCEEDED(result)) {
        printf("Runtime: %s %u.%u.%u\n", runtime.runtimeName,
            (unsigned)XR_VERSION_MAJOR(runtime.runtimeVersion), (unsigned)XR_VERSION_MINOR(runtime.runtimeVersion),
            (unsigned)XR_VERSION_PATCH(runtime.runtimeVersion));
        stage = "OpenXR headset query";
        result = inspect_system(instance, foveation_count && foveation.eye_tracked);
    } else stage = "xrGetInstanceProperties";
    xrDestroyInstance(instance);
    if (XR_FAILED(result)) goto failure;
    return 0;

failure:
    fprintf(stderr, "%s failed (OpenXR %d)\n", stage, (int)result);
    return 1;
}
