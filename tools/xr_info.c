#include "controls.h"
#include "foveation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FrameNeedsLayers = 2 };

static bool has_extension(const XrExtensionProperties *extensions, uint32_t count, const char *name)
{
    for (uint32_t i = 0; i < count; ++i)
        if (!strcmp(extensions[i].extensionName, name)) return true;
    return false;
}

static XrResult inspect_system(XrInstance instance, bool check_tracking, uint32_t *layers)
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
    *layers = properties.graphicsProperties.maxLayerCount;
    printf("Headset: %s\nComposition layers: %u\nEye-tracked foveation available on system: %s\n",
        properties.systemName, properties.graphicsProperties.maxLayerCount,
        tracking.supportsFoveationEyeTracked ? "yes" : "no");
    return XR_SUCCESS;
}

int main(int argc, char **argv)
{
    bool require_frame = argc == 2 && !strcmp(argv[1], "--require-frame");
    if (argc != 1 && !require_frame) {
        fprintf(stderr, "Usage: %s [--require-frame]\n", argv[0]);
        return 2;
    }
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
    const char *requested[8] = {0};
    unsigned count_requested = 0;
    if (vulkan_available) requested[count_requested++] = vulkan;
    if (require_frame && frame) requested[count_requested++] = SVENVR_FRAME_EXTENSION;
    unsigned foveation_count = vr_foveation_request(foveation, vulkan_available, requested+count_requested);
    count_requested += foveation_count;
    printf("Vulkan OpenXR: %s\nNative Steam Frame controller profile: %s\n"
        "Vulkan foveation extension set: %s\n",
        vulkan_available ? "advertised" : "unavailable", frame ? "advertised" : "unavailable",
        foveation_count ? "advertised" : "incomplete");
    XrInstanceCreateInfo create = {.type = XR_TYPE_INSTANCE_CREATE_INFO,
        .applicationInfo = {.applicationName = "SvenVR capability check", .apiVersion = XR_MAKE_VERSION(1, 0, 0)},
        .enabledExtensionCount = count_requested,
        .enabledExtensionNames = requested};
    stage = "xrCreateInstance";
    XrInstance instance = XR_NULL_HANDLE;
    result = xrCreateInstance(&create, &instance);
    if (XR_FAILED(result)) goto failure;
    XrInstanceProperties runtime = {.type = XR_TYPE_INSTANCE_PROPERTIES};
    result = xrGetInstanceProperties(instance, &runtime);
    uint32_t layers = 0;
    if (XR_SUCCEEDED(result)) {
        printf("Runtime: %s %u.%u.%u\n", runtime.runtimeName,
            (unsigned)XR_VERSION_MAJOR(runtime.runtimeVersion), (unsigned)XR_VERSION_MINOR(runtime.runtimeVersion),
            (unsigned)XR_VERSION_PATCH(runtime.runtimeVersion));
        stage = "OpenXR headset query";
        result = inspect_system(instance, foveation_count && foveation.eye_tracked, &layers);
    } else stage = "xrGetInstanceProperties";
    xrDestroyInstance(instance);
    if (XR_FAILED(result)) goto failure;
    if (require_frame) {
        bool ready = true;
#ifndef __i386__
        fputs("Run this check with the Linux i386 build, in Sven’s compatibility environment.\n", stderr);
        ready = false;
#endif
        if (!frame || !foveation_count) {
            fputs("This runtime lacks the native Steam Frame profile or Vulkan foveation extension set.\n", stderr);
            ready = false;
        }
        if (layers < FrameNeedsLayers) {
            fputs("This runtime cannot compose stereo and the scope together.\n", stderr);
            ready = false;
        }
        if (!ready) return 1;
        puts("The 32-bit runtime passed the Steam Frame extension and layer checks.");
    }
    return 0;

failure:
    fprintf(stderr, "%s failed (OpenXR %d)\n", stage, (int)result);
    return 1;
}
