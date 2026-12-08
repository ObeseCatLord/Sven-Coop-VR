#include "controls.h"
#include "foveation.h"
#include "xr_refresh.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FrameNeedsLayers = 2 };
#ifdef SVENVR_HAVE_VULKAN
bool check_vulkan(XrInstance instance, XrSystemId system, bool require_frame, bool submit_frame, bool require_eye_tracking,
    VrFoveationExtensions foveation, XrFoveationLevelFB strength, VrControls *controls, bool refresh_rate);
#endif

static const char *process_architecture(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
    return "ARM64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86-64";
#else
    return "unknown";
#endif
}

static bool has_extension(const XrExtensionProperties *extensions, uint32_t count, const char *name)
{
    for (uint32_t i = 0; i < count; ++i)
        if (!strcmp(extensions[i].extensionName, name)) return true;
    return false;
}

static XrResult inspect_system(XrInstance instance, bool check_tracking, XrSystemId *system, uint32_t *layers)
{
    const XrSystemGetInfo hmd = {.type = XR_TYPE_SYSTEM_GET_INFO,
        .formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    XrResult result = xrGetSystem(instance, &hmd, system);
    if (XR_FAILED(result)) return result;
    XrSystemFoveationEyeTrackedPropertiesMETA tracking = {
        .type = XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
    XrSystemProperties properties = {.type = XR_TYPE_SYSTEM_PROPERTIES,
        .next = check_tracking ? &tracking : NULL};
    result = xrGetSystemProperties(instance, *system, &properties);
    if (XR_FAILED(result)) return result;
    *layers = properties.graphicsProperties.maxLayerCount;
    printf("Headset: %s\nComposition layers: %u\nEye-tracked foveation available on system: %s\n",
        properties.systemName, properties.graphicsProperties.maxLayerCount,
        tracking.supportsFoveationEyeTracked ? "yes" : "no");
    return XR_SUCCESS;
}

int main(int argc, char **argv)
{
    enum { Info, CheckVulkan, SubmitFrame, RequireFrame } mode = Info;
    bool check_controllers = false, require_eye_tracking = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--check-controllers") && !check_controllers) check_controllers = true;
        else if (!strcmp(argv[i], "--check-eye-tracking") && !require_eye_tracking) require_eye_tracking = true;
        else if (mode == Info && !strcmp(argv[i], "--check-vulkan")) mode = CheckVulkan;
        else if (mode == Info && !strcmp(argv[i], "--submit-vulkan-frame")) mode = SubmitFrame;
        else if (mode == Info && !strcmp(argv[i], "--require-frame")) mode = RequireFrame;
        else goto usage;
    }
    if (check_controllers && mode == CheckVulkan) goto usage;
    bool require_frame = mode == RequireFrame;
    if (require_eye_tracking && !require_frame) goto usage;
    bool submit_frame = mode >= SubmitFrame || check_controllers;
    bool require_vulkan = mode != Info || check_controllers;
    const char *vulkan = "XR_KHR_vulkan_enable2";
    printf("SvenVR OpenXR capability check (%u-bit process)\n", (unsigned)(8*sizeof(void *)));
    printf("Process architecture: %s\n", process_architecture());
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
    bool refresh_rate = has_extension(extensions, count, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
    unsigned controller_profiles = vr_controller_extensions(extensions, count);
    bool frame = (controller_profiles & VR_PROFILE_FRAME) != 0;
    VrFoveationExtensions foveation = vr_foveation_extensions(extensions, count);
    XrFoveationLevelFB strength = vr_foveation_level(getenv("SVENVR_FOVEATION_LEVEL"));
    bool use_foveation = strength != XR_FOVEATION_LEVEL_NONE_FB;
    free(extensions);
    const char *requested[2 + VR_PROFILE_EXTENSION_COUNT + 6] = {0};
    unsigned count_requested = 0;
    if (vulkan_available) requested[count_requested++] = vulkan;
    if (refresh_rate && require_vulkan) requested[count_requested++] = XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME;
    unsigned requested_profiles = check_controllers ? controller_profiles :
        require_frame ? controller_profiles & VR_PROFILE_FRAME : 0;
    count_requested += vr_controller_request(requested_profiles, requested + count_requested);
    unsigned foveation_count = vr_foveation_request(foveation, vulkan_available && use_foveation,
        requested+count_requested);
    count_requested += foveation_count;
    printf("Vulkan OpenXR: %s\nNative Steam Frame controller profile: %s\n"
        "Vulkan foveation extension set: %s\nConfigured foveation level: %d\n",
        vulkan_available ? "advertised" : "unavailable", frame ? "advertised" : "unavailable",
        !use_foveation ? "disabled by configuration" : foveation_count ? "advertised" : "incomplete",
        (int)strength);
    printf("OpenXR display refresh rate extension: %s\n", refresh_rate ? "advertised" : "unavailable");
    XrInstanceCreateInfo create = {.type = XR_TYPE_INSTANCE_CREATE_INFO,
        .applicationInfo = {.applicationName = "SvenVR capability check", .apiVersion = XR_MAKE_VERSION(1, 1, 0)},
        .enabledExtensionCount = count_requested,
        .enabledExtensionNames = requested};
    stage = "xrCreateInstance";
    XrInstance instance = XR_NULL_HANDLE;
    result = xrCreateInstance(&create, &instance);
    if (result == XR_ERROR_API_VERSION_UNSUPPORTED) {
        create.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
        instance = XR_NULL_HANDLE;
        result = xrCreateInstance(&create, &instance);
    }
    if (XR_FAILED(result)) goto failure;
    XrInstanceProperties runtime = {.type = XR_TYPE_INSTANCE_PROPERTIES};
    result = xrGetInstanceProperties(instance, &runtime);
    XrSystemId system = XR_NULL_SYSTEM_ID;
    uint32_t layers = 0;
    if (XR_SUCCEEDED(result)) {
        printf("Runtime: %s %u.%u.%u\n", runtime.runtimeName,
            (unsigned)XR_VERSION_MAJOR(runtime.runtimeVersion), (unsigned)XR_VERSION_MINOR(runtime.runtimeVersion),
            (unsigned)XR_VERSION_PATCH(runtime.runtimeVersion));
        stage = "OpenXR headset query";
        result = inspect_system(instance, foveation_count && foveation.eye_tracked, &system, &layers);
    } else stage = "xrGetInstanceProperties";
    if (XR_FAILED(result)) {
        xrDestroyInstance(instance);
        goto failure;
    }
    bool ready = true;
    if (require_frame) {
#if defined(__aarch64__) && defined(__linux__)
        puts("Native Steam Frame runtime check. Run the i386 probe separately to check Sven’s compatibility environment.");
#elif !defined(__i386__) && !defined(_M_IX86)
        fputs("Use the ARM64 Linux or i386 probe for the Steam Frame check.\n", stderr);
        ready = false;
#endif
        if (!use_foveation) {
            fputs("Foveation is disabled. Set SVENVR_FOVEATION_LEVEL to 1, 2, or 3 for this check.\n", stderr);
            ready = false;
        } else if (!frame || !foveation_count) {
            fputs("This runtime lacks the native Steam Frame profile or Vulkan foveation extension set.\n", stderr);
            ready = false;
        }
    }
    if (submit_frame && layers < FrameNeedsLayers) {
        fputs("This runtime cannot compose stereo and the scope together.\n", stderr);
        ready = false;
    }
    if (require_eye_tracking && !foveation.eye_tracked) {
        fputs("This runtime does not advertise eye-tracked foveation.\n", stderr);
        ready = false;
    }
    if (require_vulkan && !vulkan_available) {
        fputs("This runtime does not advertise XR_KHR_vulkan_enable2.\n", stderr);
        ready = false;
    }
    if (ready && require_vulkan) {
#ifdef SVENVR_HAVE_VULKAN
        VrControls controls = {0};
        if (check_controllers) {
            result = vr_controls_create(&controls, instance, requested_profiles,
                create.applicationInfo.apiVersion >= XR_MAKE_VERSION(1, 1, 0));
            ready = XR_SUCCEEDED(result);
            if (!ready) fprintf(stderr, "Controller action creation failed (OpenXR %d)\n", (int)result);
        }
        if (ready) ready = check_vulkan(instance, system, require_frame, submit_frame, require_eye_tracking, foveation, strength,
            check_controllers ? &controls : NULL, refresh_rate);
        if (controls.set) xrDestroyActionSet(controls.set);
#else
        fputs("Rebuild svenvr_xr_info with Vulkan development libraries for the graphics check.\n", stderr);
        ready = false;
#endif
    }
    xrDestroyInstance(instance);
    return ready ? 0 : 1;

usage:
    fprintf(stderr, "Usage: %s [--require-frame [--check-eye-tracking] | --check-vulkan | --submit-vulkan-frame] "
        "[--check-controllers]\n", argv[0]);
    return 2;

failure:
    fprintf(stderr, "%s failed (OpenXR %d)\n", stage, (int)result);
    return 1;
}
