#include "diagnostics.h"
#define XR_USE_GRAPHICS_API_OPENGL
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#else
#define XR_USE_PLATFORM_XLIB
#define GL_GLEXT_PROTOTYPES
#include <GL/glx.h>
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#include "session.h"
#include <openxr/openxr_platform.h>
#include "eye_mask.h"
#include "scope_view.h"
#include "xr_view_size.h"
#ifdef SVENVR_HAVE_WORLD
#include "vulkan_scene.h"
#endif
#include "foveation.h"
#include "xr_proc.h"
#include "xr_refresh.h"
#include "xr_swapchain.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
static PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers;
static PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer;
static PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus;
static PFNGLBLITFRAMEBUFFERPROC glBlitFramebuffer;
static PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC glGetFramebufferAttachmentParameteriv;
static PFNGLBINDBUFFERPROC glBindBuffer;
static PFNGLGENBUFFERSPROC glGenBuffers;
static PFNGLDELETEBUFFERSPROC glDeleteBuffers;
static PFNGLBUFFERDATAPROC glBufferData;
static PFNGLGETBUFFERPARAMETERIVPROC glGetBufferParameteriv;
static PFNGLMAPBUFFERPROC glMapBuffer;
static PFNGLUNMAPBUFFERPROC glUnmapBuffer;
static PFNGLACTIVETEXTUREPROC glActiveTexture;
static PFNGLUSEPROGRAMPROC glUseProgram;
static PFNGLBLENDEQUATIONPROC glBlendEquation;

static void (APIENTRY *wgl_proc(const char *name))(void)
{
    PROC proc = wglGetProcAddress(name);
    uintptr_t value = (uintptr_t)proc;
    return value > 3 && value != UINTPTR_MAX ? (void (APIENTRY *)(void))proc : NULL;
}

static bool load_gl(void)
{
    glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)wgl_proc("glGenFramebuffers");
    glDeleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)wgl_proc("glDeleteFramebuffers");
    glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)wgl_proc("glBindFramebuffer");
    glFramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)wgl_proc("glFramebufferTexture2D");
    glCheckFramebufferStatus = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)wgl_proc("glCheckFramebufferStatus");
    glBlitFramebuffer = (PFNGLBLITFRAMEBUFFERPROC)wgl_proc("glBlitFramebuffer");
    glGetFramebufferAttachmentParameteriv = (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)
        wgl_proc("glGetFramebufferAttachmentParameteriv");
    glBindBuffer = (PFNGLBINDBUFFERPROC)wgl_proc("glBindBuffer");
    glGenBuffers = (PFNGLGENBUFFERSPROC)wgl_proc("glGenBuffers");
    glDeleteBuffers = (PFNGLDELETEBUFFERSPROC)wgl_proc("glDeleteBuffers");
    glBufferData = (PFNGLBUFFERDATAPROC)wgl_proc("glBufferData");
    glGetBufferParameteriv = (PFNGLGETBUFFERPARAMETERIVPROC)wgl_proc("glGetBufferParameteriv");
    glMapBuffer = (PFNGLMAPBUFFERPROC)wgl_proc("glMapBuffer");
    glUnmapBuffer = (PFNGLUNMAPBUFFERPROC)wgl_proc("glUnmapBuffer");
    glActiveTexture = (PFNGLACTIVETEXTUREPROC)wgl_proc("glActiveTexture");
    glUseProgram = (PFNGLUSEPROGRAMPROC)wgl_proc("glUseProgram");
    glBlendEquation = (PFNGLBLENDEQUATIONPROC)wgl_proc("glBlendEquation");
    return glGenFramebuffers && glDeleteFramebuffers && glBindFramebuffer &&
        glFramebufferTexture2D && glCheckFramebufferStatus && glBlitFramebuffer &&
        glGetFramebufferAttachmentParameteriv && glBindBuffer;
}

static bool make_d3d_device(VrSession *vr, const XrGraphicsRequirementsD3D11KHR *requirements)
{
    IDXGIFactory1 *factory;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory))) return false;
    IDXGIAdapter1 *adapter;
    bool created = false;
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(factory, i, &adapter) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter, &desc)) &&
            desc.AdapterLuid.HighPart == requirements->adapterLuid.HighPart &&
            desc.AdapterLuid.LowPart == requirements->adapterLuid.LowPart) {
            const D3D_FEATURE_LEVEL supported[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
            D3D_FEATURE_LEVEL level;
            created = SUCCEEDED(D3D11CreateDevice((IDXGIAdapter *)adapter, D3D_DRIVER_TYPE_UNKNOWN,
                NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, supported,
                sizeof(supported) / sizeof(*supported), D3D11_SDK_VERSION,
                &vr->d3d_device, &level, &vr->d3d_context)) && level >= requirements->minFeatureLevel;
            IDXGIAdapter1_Release(adapter);
            break;
        }
        IDXGIAdapter1_Release(adapter);
    }
    IDXGIFactory1_Release(factory);
    return created;
}
#endif

static bool ok(VrSession *vr, XrResult result, const char *operation)
{
    if (vr_xr_session_lost(result)) {
        vr->stopping = true;
    } else if (XR_SUCCEEDED(result)) {
        return true;
    }
    vr_log("SvenVR: %s failed (%d)\n", operation, (int)result);
    return false;
}

static bool extension(const XrExtensionProperties *properties, uint32_t count, const char *name)
{
    for (uint32_t i = 0; i < count; ++i)
        if (strcmp(properties[i].extensionName, name) == 0) return true;
    return false;
}

#if defined(_WIN32) || defined(SVENVR_HAVE_VULKAN)
static bool make_staging_texture(VrImage *image, bool srgb, bool bgra)
{
    GLint previous_texture, previous_unpack;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previous_unpack);
    glGenTextures(1, &image->staging_texture);
    if (!image->staging_texture) return false;
    glBindTexture(GL_TEXTURE_2D, image->staging_texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    image->staging_read_format = bgra ? GL_BGRA : GL_RGBA;
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8,
        image->width, image->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, previous_unpack);
    glBindTexture(GL_TEXTURE_2D, previous_texture);
    return true;
}
#endif

static bool make_image(VrSession *vr, VrImage *image, int width, int height, int64_t format)
{
    if (vr->stopping || width <= 0 || height <= 0) return false;
    XrSwapchainCreateInfo info = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO,
        .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT,
        .format = format, .sampleCount = 1, .width = (uint32_t)width,
        .height = (uint32_t)height, .faceCount = 1, .arraySize = 1, .mipCount = 1};
    image->width = width;
    image->height = height;
    if (image == &vr->hud && vr->gl_hud_pixels)
        info.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
#ifdef _WIN32
    if (vr->d3d_device) info.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (vr->vulkan.binding.device) info.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
#endif
    if (!ok(vr, xrCreateSwapchain(vr->session, &info, &image->swapchain), "xrCreateSwapchain") ||
        !ok(vr, xrEnumerateSwapchainImages(image->swapchain, 0, &image->count, NULL), "count swapchain images") ||
        !image->count) return false;
#ifdef _WIN32
    if (vr->d3d_device) {
        if ((size_t)width > SIZE_MAX / 4 / (size_t)height) return false;
        image->d3d_images = calloc(image->count, sizeof(*image->d3d_images));
        image->staging_pixels = malloc((size_t)width * height * 4);
        if (!image->d3d_images || !image->staging_pixels) return false;
        for (unsigned i = 0; i < image->count; ++i)
            image->d3d_images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;
        if (!ok(vr, xrEnumerateSwapchainImages(image->swapchain, image->count, &image->count,
            (XrSwapchainImageBaseHeader *)image->d3d_images), "enumerate D3D11 images")) return false;
        bool srgb = format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        return make_staging_texture(image, srgb, bgra);
    }
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (vr->vulkan.binding.device) {
        image->vk_format = (VkFormat)format;
        image->vk_images = calloc(image->count, sizeof(*image->vk_images));
        if (!image->vk_images) return false;
        for (uint32_t i = 0; i < image->count; ++i)
            image->vk_images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR;
        if (!ok(vr, xrEnumerateSwapchainImages(image->swapchain, image->count, &image->count,
            (XrSwapchainImageBaseHeader *)image->vk_images), "enumerate Vulkan images"))
            return false;
        if (image->vk_upload.device) return true;
        VkResult result = vr_vulkan_upload_create(&image->vk_upload, &vr->vulkan, width, height);
        if (result != VK_SUCCESS) {
            if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            vr_log("SvenVR: Vulkan swapchain command setup failed (%d)\n", (int)result);
            return false;
        }
        return true;
    }
#endif
    XrSwapchainImageOpenGLKHR *typed = calloc(image->count, sizeof(*typed));
    image->textures = calloc(image->count, sizeof(*image->textures));
    if (!typed || !image->textures) { free(typed); return false; }
    for (unsigned i = 0; i < image->count; ++i) typed[i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
    XrResult result = xrEnumerateSwapchainImages(image->swapchain, image->count, &image->count,
                                                (XrSwapchainImageBaseHeader *)typed);
    if (result == XR_SUCCESS)
        for (unsigned i = 0; i < image->count; ++i) image->textures[i] = typed[i].image;
    free(typed);
    return ok(vr, result, "xrEnumerateSwapchainImages");
}

static void destroy_image(VrImage *image)
{
    if (image->swapchain) xrDestroySwapchain(image->swapchain);
    free(image->textures);
#ifdef _WIN32
    free(image->d3d_images);
    free(image->staging_pixels);
#endif
#ifdef SVENVR_HAVE_VULKAN
    vr_vulkan_upload_destroy(&image->vk_upload);
    free(image->vk_images);
#endif
    if (image->pack_buffer) glDeleteBuffers(1, &image->pack_buffer);
    if (image->staging_texture) glDeleteTextures(1, &image->staging_texture);
    *image = (VrImage){0};
}

bool vr_session_prepare_ordinary_eyes(VrSession *vr)
{
    if (vr->eyes[0].swapchain && vr->eyes[1].swapchain) return true;
    if (!vr->session || !vr->eye_format || vr->eyes[0].swapchain || vr->eyes[1].swapchain) return false;

    VrImage pending[2] = {0};
    for (unsigned i = 0; i < 2; ++i) {
#ifdef SVENVR_HAVE_VULKAN
        /* Reuse the command slot already in use by the foveated eye. */
        pending[i].vk_upload = vr->eyes[i].vk_upload;
#endif
        if (!make_image(vr, &pending[i], vr->eyes[i].width, vr->eyes[i].height, vr->eye_format)) {
            for (unsigned j = 0; j <= i; ++j) {
#ifdef SVENVR_HAVE_VULKAN
                if (vr->eyes[j].vk_upload.device) pending[j].vk_upload = (VrVulkanUpload){0};
#endif
                destroy_image(&pending[j]);
            }
            return false;
        }
    }
    for (unsigned i = 0; i < 2; ++i) vr->eyes[i] = pending[i];
    return true;
}

static bool make_session(VrSession *vr, XrSystemId system, const char *graphics,
    bool density_maps, bool subsampled)
{
#ifndef SVENVR_HAVE_VULKAN
    (void)density_maps;
    (void)subsampled;
#endif
    XrSessionCreateInfo session = {.type = XR_TYPE_SESSION_CREATE_INFO, .systemId = system};
#ifdef _WIN32
    if (!load_gl()) return false;
    if (strcmp(graphics, XR_KHR_D3D11_ENABLE_EXTENSION_NAME) == 0) {
        if (!glBindBuffer) return false;
        PFN_xrGetD3D11GraphicsRequirementsKHR get_requirements = NULL;
        if (!ok(vr, vr_xr_get_proc(vr->instance, "xrGetD3D11GraphicsRequirementsKHR",
            (PFN_xrVoidFunction *)&get_requirements), "load D3D11 requirements")) return false;
        XrGraphicsRequirementsD3D11KHR requirements = {.type = XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
        if (!ok(vr, get_requirements(vr->instance, system, &requirements), "D3D11 requirements"))
            return false;
        if (!make_d3d_device(vr, &requirements)) {
            vr_log("SvenVR: could not create the D3D11 device selected by OpenXR\n");
            return false;
        }
        XrGraphicsBindingD3D11KHR binding = {.type = XR_TYPE_GRAPHICS_BINDING_D3D11_KHR,
            .device = vr->d3d_device};
        session.next = &binding;
        if (!ok(vr, xrCreateSession(vr->instance, &session, &vr->session), "xrCreateSession D3D11"))
            return false;
        vr_log("SvenVR: using D3D11 OpenXR with OpenGL readback\n");
        return true;
    }
#else
    (void)graphics;
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (!strcmp(graphics, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME)) {
#ifdef _WIN32
        if (!glBindBuffer) return false;
#endif
        VkResult vk_result;
        XrResult result = vr_vulkan_device_create(&vr->vulkan, vr->instance, system, density_maps, subsampled, &vk_result);
        if (vk_result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        if (!ok(vr, result, "Vulkan device creation")) {
            if (vk_result != VK_SUCCESS) vr_log("SvenVR: Vulkan status %d\n", (int)vk_result);
            return false;
        }
        session.next = &vr->vulkan.binding;
        result = xrCreateSession(vr->instance, &session, &vr->session);
        if (!ok(vr, result, "xrCreateSession Vulkan")) return false;
        vr_log("SvenVR: using Vulkan OpenXR with OpenGL readback\n");
        return true;
    }
#endif
    PFN_xrGetOpenGLGraphicsRequirementsKHR requirements_proc = NULL;
    if (!ok(vr, vr_xr_get_proc(vr->instance, "xrGetOpenGLGraphicsRequirementsKHR",
        (PFN_xrVoidFunction *)&requirements_proc), "load OpenGL requirements")) return false;
    XrGraphicsRequirementsOpenGLKHR requirements = {.type = XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    if (!ok(vr, requirements_proc(vr->instance, system, &requirements), "OpenGL requirements"))
        return false;
    const char *gl_version = (const char *)glGetString(GL_VERSION);
    unsigned major = 0, minor = 0;
    if (!gl_version || sscanf(gl_version, "%u.%u", &major, &minor) != 2 ||
        XR_MAKE_VERSION(major, minor, 0) < requirements.minApiVersionSupported) {
        vr_log("SvenVR: current OpenGL context does not meet runtime requirements\n");
        return false;
    }
#ifdef _WIN32
    XrGraphicsBindingOpenGLWin32KHR binding = {.type = XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR,
        .hDC = wglGetCurrentDC(), .hGLRC = wglGetCurrentContext()};
    if (!binding.hDC || !binding.hGLRC) return false;
    session.next = &binding;
    if (!ok(vr, xrCreateSession(vr->instance, &session, &vr->session), "xrCreateSession WGL"))
        return false;
    return true;
#else
    Display *display = glXGetCurrentDisplay();
    GLXContext context = glXGetCurrentContext();
    GLXDrawable drawable = glXGetCurrentDrawable();
    int config_id = 0, count = 0, screen = 0;
    if (!display || !context || !drawable ||
        glXQueryContext(display, context, GLX_FBCONFIG_ID, &config_id) != Success) return false;
    if (glXQueryContext(display, context, GLX_SCREEN, &screen) != Success)
        screen = DefaultScreen(display);
    int attributes[] = {GLX_FBCONFIG_ID, config_id, None};
    GLXFBConfig *configs = glXChooseFBConfig(display, screen, attributes, &count);
    if (!configs || count < 1) { if (configs) XFree(configs); return false; }
    XVisualInfo *visual = glXGetVisualFromFBConfig(display, configs[0]);
    if (!visual) { XFree(configs); return false; }
    XrGraphicsBindingOpenGLXlibKHR binding = {.type = XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR,
        .xDisplay = display, .glxContext = context, .glxDrawable = drawable,
        .glxFBConfig = configs[0], .visualid = (uint32_t)visual->visualid};
    session.next = &binding;
    XrResult result = xrCreateSession(vr->instance, &session, &vr->session);
    XFree(visual);
    XFree(configs);
    return ok(vr, result, "xrCreateSession GLX");
#endif
}

#ifdef SVENVR_HAVE_WORLD
void vr_session_release_foveation(VrSession *vr)
{
    vr->stereo_shown = false;
    for (unsigned i = 0; i < 2; ++i) vr_vulkan_eye_destroy(&vr->foveated_eyes[i]);
    vr_foveation_destroy(&vr->foveation);
}

static void make_foveated_views(VrSession *vr, XrSystemId system, int64_t format,
    bool eye_tracked)
{
    const VkExtent2D extents[2] = {
        {vr->eyes[0].width, vr->eyes[0].height},
        {vr->eyes[1].width, vr->eyes[1].height},
    };
    XrFoveationLevelFB strength = vr_foveation_level(getenv("SVENVR_FOVEATION_LEVEL"));
    XrResult status = vr_vulkan_foveated_pair_open(vr->foveated_eyes, &vr->foveation,
        vr->instance, system, vr->session, format, extents, &vr->vulkan, eye_tracked, strength);
    if (status != XR_SUCCESS) {
        ok(vr, status, "foveated swapchain setup");
        vr_log("SvenVR: foveated swapchains unavailable (%d)%s\n", (int)status,
            vr->stopping ? "" : ", retaining ordinary stereo");
        vr_session_release_foveation(vr);
        return;
    }
    for (unsigned i = 0; i < 2; ++i) {
        VkResult result = vr_vulkan_upload_create(&vr->eyes[i].vk_upload, &vr->vulkan,
            extents[i].width, extents[i].height);
        if (result != VK_SUCCESS) {
            if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
            vr_log("SvenVR: foveated eye command setup failed (%d)%s\n", (int)result,
                vr->stopping ? "" : ", retaining ordinary stereo");
            vr_session_release_foveation(vr);
            return;
        }
    }
    vr_log("SvenVR: Vulkan foveation swapchains ready (%s images, fixed level %d%s)\n",
        vr->foveated_eyes[0].subsampled ? "subsampled" : "non-subsampled",
        (int)strength, vr->foveation.eye_tracked ? ", eye tracking available in-frame" : "");
}
#endif

static bool initialize_session(VrSession *vr, const char *graphics, unsigned controller_profiles,
    VrFoveationExtensions foveation, bool refresh_rate, bool depth_layer)
{
    uint32_t count = 0;
    bool stopping;
    const char *extensions[3 + VR_PROFILE_EXTENSION_COUNT + 6] = {graphics};
    unsigned base_count = 1 + vr_controller_request(controller_profiles, extensions + 1);
    if (refresh_rate) extensions[base_count++] = XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME;
    if (depth_layer) extensions[base_count++] = XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME;
    unsigned extra = vr_foveation_request(foveation, true, extensions + base_count);
    XrInstanceCreateInfo instance = {.type = XR_TYPE_INSTANCE_CREATE_INFO,
        .enabledExtensionCount = base_count + extra, .enabledExtensionNames = extensions};
    strcpy(instance.applicationInfo.applicationName, "Sven Co-op VR");
    bool core_11 = true;
    instance.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 1, 0);
    XrInstance handle = XR_NULL_HANDLE;
    XrResult result = xrCreateInstance(&instance, &handle);
    if (result == XR_ERROR_API_VERSION_UNSUPPORTED) {
        core_11 = false;
        instance.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
        handle = XR_NULL_HANDLE;
        result = xrCreateInstance(&instance, &handle);
    }
    if (!ok(vr, result, "xrCreateInstance")) return false;
    vr->instance = handle;
    XrSystemGetInfo request = {.type = XR_TYPE_SYSTEM_GET_INFO,
        .formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    XrSystemId system;
    if (!ok(vr, xrGetSystem(vr->instance, &request, &system), "xrGetSystem") ||
        !ok(vr, vr_controls_create(&vr->controls, vr->instance, controller_profiles, core_11), "controller actions") ||
        !make_session(vr, system, graphics, extra != 0, foveation.vulkan_create_info) ||
        !ok(vr, vr_controls_attach(&vr->controls, vr->session), "attach controller actions"))
        goto fail;

    XrReferenceSpaceCreateInfo space = {.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO,
        .referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL};
    space.poseInReferenceSpace.orientation.w = 1.0f;
    if (!ok(vr, xrCreateReferenceSpace(vr->session, &space, &vr->local), "create local space")) goto fail;
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    if (!ok(vr, xrCreateReferenceSpace(vr->session, &space, &vr->head), "create head space")) goto fail;
    XrViewConfigurationView config[2] = {{.type = XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                        {.type = XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    if (!ok(vr, xrEnumerateViewConfigurationViews(vr->instance, system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &count, config), "enumerate stereo views") || count != 2) goto fail;
    if (!ok(vr, xrEnumerateSwapchainFormats(vr->session, 0, &count, NULL), "count swapchain formats") || !count)
        goto fail;
    int64_t *formats = calloc(count, sizeof(*formats));
    if (!formats) goto fail;
    result = xrEnumerateSwapchainFormats(vr->session, count, &count, formats);
    int64_t srgb = GL_SRGB8_ALPHA8, rgba = GL_RGBA8;
    int64_t srgb_bgra = 0, bgra = 0;
#ifdef _WIN32
    if (vr->d3d_device) {
        srgb = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
        srgb_bgra = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        bgra = DXGI_FORMAT_B8G8R8A8_UNORM;
    }
#endif
    int64_t format = 0;
    if (ok(vr, result, "enumerate swapchain formats")) {
#ifdef SVENVR_HAVE_VULKAN
        if (vr->vulkan.binding.device) {
            format = vr_vulkan_color_format(formats, count);
        } else
#endif
        {
            for (uint32_t i = 0; i < count; ++i) {
                if (formats[i] == srgb) { format = formats[i]; break; }
                if (formats[i] == rgba) format = formats[i];
            }
            if (!format && srgb_bgra) {
                for (uint32_t i = 0; i < count; ++i) {
                    if (formats[i] == srgb_bgra) { format = formats[i]; break; }
                    if (formats[i] == bgra) format = formats[i];
                }
            }
        }
    }
    free(formats);
    if (vr->stopping) goto fail;
    if (!format) {
        vr_log("SvenVR: OpenXR runtime offered no compatible RGBA8 swapchain format\n");
        goto fail;
    }
    vr->eye_format = format;
    XrSystemProperties limits = {.type = XR_TYPE_SYSTEM_PROPERTIES};
    if (!ok(vr, xrGetSystemProperties(vr->instance, system, &limits), "xrGetSystemProperties")) goto fail;
    XrExtent2Di extents[2];
    if (!vr_xr_eye_sizes(config, &limits.graphicsProperties, getenv(VR_EYE_SCALE_ENV), extents)) {
        vr_log("SvenVR: OpenXR runtime reported invalid eye dimensions\n");
        goto fail;
    }
    for (unsigned eye = 0; eye < 2; ++eye) {
        vr->eyes[eye].width = extents[eye].width;
        vr->eyes[eye].height = extents[eye].height;
    }
#ifdef SVENVR_HAVE_WORLD
    const char *world = getenv("SVENVR_VULKAN_WORLD");
    bool native_world = vr->vulkan.binding.device && world && !strcmp(world, "1");
    vr->depth_composition = depth_layer && native_world;
#else
    const bool native_world = false;
#endif
    const char *hud_mode = getenv("SVENVR_HUD");
    bool wrist = hud_mode && !strcmp(hud_mode, "wrist");
    bool gl_wrist = wrist && !strcmp(graphics, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
    vr->hud_wrist = gl_wrist || (native_world && wrist);
    if (!native_world && !vr_session_prepare_ordinary_eyes(vr)) goto fail;
    if (!make_image(vr, &vr->panel, 1280, 720, format)) goto fail;
    vr->max_layers = 1;
    const char *stereo = getenv("SVENVR_STEREO");
    if (stereo && !strcmp(stereo, "1")) {
        vr->max_layers = limits.graphicsProperties.maxLayerCount;
        if (vr->max_layers >= 2) {
            if (!make_image(vr, &vr->scope, 512, 512, format)) destroy_image(&vr->scope);
            if (vr->stopping) goto fail;
            enum { HudWidth = 960, HudHeight = 540 };
            if (gl_wrist) {
                vr->gl_hud_pixels = malloc(HudWidth * HudHeight * 4);
                vr->hud_wrist = vr->gl_hud_pixels != NULL;
            }
            vr->captured_hud = !native_world;
            if (!make_image(vr, &vr->hud, HudWidth, HudHeight, format)) {
                destroy_image(&vr->hud);
                free(vr->gl_hud_pixels);
                vr->gl_hud_pixels = NULL;
                vr->captured_hud = false;
            }
        }
    }
    if (vr->stopping) goto fail;
#ifdef SVENVR_HAVE_WORLD
    if (extra && vr->vulkan.density.fragmentDensityMap)
        make_foveated_views(vr, system, format, foveation.eye_tracked);
    if (vr->stopping) goto fail;
#endif
    glGenFramebuffers(1, &vr->blit_fbo);
    if (!vr->blit_fbo) goto fail;
    if (refresh_rate) {
        char report[VrRefreshReportSize];
        result = vr_xr_refresh_rate(vr->instance, vr->session, getenv(SVENVR_REFRESH_ENV), report);
        vr_log("SvenVR: %s\n", report);
        if (vr_xr_session_lost(result)) {
            vr->stopping = true;
            goto fail;
        }
    }
    vr_log("SvenVR: OpenXR session initialized (left %dx%d, right %dx%d)\n",
        vr->eyes[0].width, vr->eyes[0].height, vr->eyes[1].width, vr->eyes[1].height);
    return true;
fail:
    stopping = vr->stopping;
    vr_session_destroy(vr);
    vr->stopping = stopping;
    return false;
}

#ifdef SVENVR_HAVE_VULKAN
static bool initialize_vulkan_session(VrSession *vr, unsigned controller_profiles,
    VrFoveationExtensions advertised, bool refresh_rate, bool depth_layer)
{
#ifdef SVENVR_HAVE_WORLD
    const char *native = getenv("SVENVR_VULKAN_WORLD");
    const char *stereo = getenv("SVENVR_STEREO");
    const char *extensions[6];
    if (native && !strcmp(native, "1") && stereo && !strcmp(stereo, "1") &&
        vr_foveation_level(getenv("SVENVR_FOVEATION_LEVEL")) != XR_FOVEATION_LEVEL_NONE_FB &&
        vr_foveation_request(advertised, true, extensions)) {
        if (initialize_session(vr, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME, controller_profiles,
                advertised, refresh_rate, depth_layer))
            return true;
        if (vr->stopping) return false;
    }
#else
    (void)advertised;
#endif
    return initialize_session(vr, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME, controller_profiles,
        (VrFoveationExtensions){0}, refresh_rate, depth_layer);
}
#endif

bool vr_session_create(VrSession *vr)
{
    uint32_t count = 0;
    XrResult result = xrEnumerateInstanceExtensionProperties(NULL, 0, &count, NULL);
    if (!ok(vr, result, "OpenXR runtime extension query") || !count) return false;
    XrExtensionProperties *properties = calloc(count, sizeof(*properties));
    if (!properties) return false;
    for (uint32_t i = 0; i < count; ++i) properties[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    result = xrEnumerateInstanceExtensionProperties(NULL, count, &count, properties);
    unsigned controller_profiles = XR_SUCCEEDED(result) ? vr_controller_extensions(properties, count) : 0;
    bool gl = XR_SUCCEEDED(result) && extension(properties, count, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
    bool refresh_rate = XR_SUCCEEDED(result) && extension(properties, count, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
#ifdef SVENVR_HAVE_VULKAN
    bool vulkan = XR_SUCCEEDED(result) && extension(properties, count, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME);
    bool depth_layer = false;
#ifdef SVENVR_HAVE_WORLD
    const char *depth = getenv("SVENVR_DEPTH_COMPOSITION");
    depth_layer = vulkan && depth && !strcmp(depth, "1") &&
        extension(properties, count, XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME);
    if (depth && !strcmp(depth, "1") && !depth_layer)
        vr_log("SvenVR: OpenXR Vulkan composition depth unavailable\n");
#endif
#endif
#ifdef _WIN32
    bool d3d = XR_SUCCEEDED(result) && extension(properties, count, XR_KHR_D3D11_ENABLE_EXTENSION_NAME);
#endif
    VrFoveationExtensions advertised = {0};
    if (XR_SUCCEEDED(result)) advertised = vr_foveation_extensions(properties, count);
    vr_log("SvenVR: Frame profile %s, native Vulkan foveation extension %s\n",
        controller_profiles & VR_PROFILE_FRAME ? "available" : "unavailable",
        advertised.vulkan_images ? "advertised" : "unavailable");
    free(properties);
    const char *refresh_setting = getenv(SVENVR_REFRESH_ENV);
    if (!refresh_rate && refresh_setting && *refresh_setting && strcmp(refresh_setting, "0"))
        vr_log("SvenVR: OpenXR runtime does not advertise display refresh rate control\n");
    const char *graphics = getenv("SVENVR_GRAPHICS");
    const VrFoveationExtensions ordinary = {0};
    bool require_vulkan = graphics && !strcmp(graphics, "vulkan");
    bool prefer_vulkan = require_vulkan || (graphics && !strcmp(graphics, "prefer-vulkan"));
    if (prefer_vulkan) {
#ifdef SVENVR_HAVE_VULKAN
        if (vulkan && initialize_vulkan_session(vr, controller_profiles, advertised, refresh_rate, depth_layer)) return true;
#endif
        if (vr->stopping) return false;
        vr_log("SvenVR: Vulkan OpenXR transport unavailable%s\n",
            require_vulkan ? "" : ", trying the platform's other OpenXR bindings");
        if (require_vulkan) return false;
    }
    if (gl && initialize_session(vr, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME, controller_profiles, ordinary, refresh_rate, false))
        return true;
    if (vr->stopping) return false;
#ifdef _WIN32
    if (d3d && initialize_session(vr, XR_KHR_D3D11_ENABLE_EXTENSION_NAME, controller_profiles, ordinary, refresh_rate, false))
        return true;
    if (vr->stopping) return false;
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (!prefer_vulkan && vulkan)
        return initialize_vulkan_session(vr, controller_profiles, advertised, refresh_rate, depth_layer);
#endif
    return false;
}

bool vr_session_restart(VrSession *vr)
{
    vr_session_destroy(vr);
    return vr_session_create(vr);
}

void vr_session_destroy(VrSession *vr)
{
    /* A frame begun before session or device loss still needs an empty end. */
    if (vr->begun) vr_end_frame(vr, false, false);
#ifdef SVENVR_HAVE_WORLD
    vr_vulkan_scene_destroy(vr);
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (vr->vulkan.binding.device) vkDeviceWaitIdle(vr->vulkan.binding.device);
#endif
    if (vr->blit_fbo) glDeleteFramebuffers(1, &vr->blit_fbo);
    if (vr->resolve_fbo) glDeleteFramebuffers(1, &vr->resolve_fbo);
    if (vr->resolve_texture) glDeleteTextures(1, &vr->resolve_texture);
    if (vr->cinema_fbo) glDeleteFramebuffers(1, &vr->cinema_fbo);
    if (vr->cinema_texture) glDeleteTextures(1, &vr->cinema_texture);
    if (vr->mirror_fbo) glDeleteFramebuffers(1, &vr->mirror_fbo);
    if (vr->mirror_texture) glDeleteTextures(1, &vr->mirror_texture);
    if (vr->keyboard_fbo) glDeleteFramebuffers(1, &vr->keyboard_fbo);
    if (vr->keyboard_texture) glDeleteTextures(1, &vr->keyboard_texture);
    if (vr->weapon_grid_fbo) glDeleteFramebuffers(1, &vr->weapon_grid_fbo);
    if (vr->weapon_grid_texture) glDeleteTextures(1, &vr->weapon_grid_texture);
    for (unsigned eye = 0; eye < 2; ++eye) destroy_image(&vr->eyes[eye]);
    destroy_image(&vr->panel);
    destroy_image(&vr->scope);
    destroy_image(&vr->weapon_grid);
    if (vr->hud_fbo) glDeleteFramebuffers(1, &vr->hud_fbo);
    if (vr->hud_texture) glDeleteTextures(1, &vr->hud_texture);
    destroy_image(&vr->hud);
    free(vr->gl_hud_pixels);
    for (unsigned hand = 0; hand < 2; ++hand) {
        if (vr->controls.aim[hand]) xrDestroySpace(vr->controls.aim[hand]);
        if (vr->controls.grip[hand]) xrDestroySpace(vr->controls.grip[hand]);
    }
#ifdef SVENVR_HAVE_WORLD
    vr_session_release_foveation(vr);
#endif
    if (vr->local) xrDestroySpace(vr->local);
    if (vr->head) xrDestroySpace(vr->head);
    if (vr->session) xrDestroySession(vr->session);
    if (vr->controls.set) xrDestroyActionSet(vr->controls.set);
#ifdef SVENVR_HAVE_VULKAN
    vr_vulkan_device_destroy(&vr->vulkan);
#endif
    if (vr->instance) xrDestroyInstance(vr->instance);
#ifdef _WIN32
    if (vr->d3d_context) ID3D11DeviceContext_Release(vr->d3d_context);
    if (vr->d3d_device) ID3D11Device_Release(vr->d3d_device);
#endif
    free(vr->local_origin_changes);
    memset(vr, 0, sizeof(*vr));
}

static bool queue_local_origin_change(VrSession *vr, XrTime time)
{
    size_t count = vr->local_origin_count, index = 0;
    while (index < count && vr->local_origin_changes[index] < time) ++index;
    if (index < count && vr->local_origin_changes[index] == time) return true;
    if (count >= SIZE_MAX / sizeof(XrTime)) return false;
    XrTime *changes = realloc(vr->local_origin_changes, (count + 1) * sizeof(*changes));
    if (!changes) return false;
    memmove(changes + index + 1, changes + index, (count - index) * sizeof(*changes));
    changes[index] = time;
    vr->local_origin_changes = changes;
    vr->local_origin_count = count + 1;
    return true;
}

static bool apply_local_origin_changes(VrSession *vr)
{
    size_t due = 0;
    while (due < vr->local_origin_count && vr->local_origin_changes[due] <= vr->time) ++due;
    if (!due) return false;
    vr->local_origin_count -= due;
    if (vr->local_origin_count) {
        memmove(vr->local_origin_changes, vr->local_origin_changes + due,
            vr->local_origin_count * sizeof(*vr->local_origin_changes));
    } else {
        free(vr->local_origin_changes);
        vr->local_origin_changes = NULL;
    }
    vr->panel_anchor.active = false;
    return true;
}

bool vr_begin_frame(VrSession *vr)
{
    vr->mirror_saved = false;
    vr->local_origin_changed = false;
    vr->render = false;
    vr->position_tracked = false;
    vr->head_orientation_lost = false;
    memset(vr->hands, 0, sizeof(vr->hands));
    for (unsigned hand = 0; hand < 2; ++hand)
        vr->hands[hand].trigger = vr->hands[hand].squeeze = NAN;
    if (!vr->session || vr->stopping) goto no_frame;
    XrEventDataBuffer event = {.type = XR_TYPE_EVENT_DATA_BUFFER};
    XrResult result;
    bool input_interrupted = false;
    while ((result = xrPollEvent(vr->instance, &event)) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) vr->stopping = true;
        if (event.type == XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB) {
            const XrEventDataDisplayRefreshRateChangedFB *change = (const void *)&event;
            vr_log("SvenVR: OpenXR display refresh changed to %.2f Hz\n", change->toDisplayRefreshRate);
        }
        if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const XrEventDataReferenceSpaceChangePending *change = (const void *)&event;
            if (change->session == vr->session && change->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL &&
                !queue_local_origin_change(vr, change->changeTime)) {
                vr_log("SvenVR: could not record a pending OpenXR origin change\n");
                vr->stopping = true;
                break;
            }
        }
        if (event.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED) {
            const XrEventDataInteractionProfileChanged *change = (const void *)&event;
            if (change->session == vr->session) {
                unsigned changed;
                XrResult profiles = vr_controls_update_profiles(&vr->controls, vr->session, &changed);
                if (!ok(vr, profiles, "get controller profiles")) {
                    vr->focused = false;
                    break;
                }
                if (changed && getenv("SVENVR_TRACE")) {
                    for (unsigned hand = 0; hand < 2; ++hand) {
                        XrPath path = vr->controls.profiles[hand];
                        if (!(changed & (1u << hand)) || !path) continue;
                        uint32_t count = 0;
                        char name[XR_MAX_PATH_LENGTH];
                        if (xrPathToString(vr->instance, path, sizeof(name), &count, name) == XR_SUCCESS)
                            vr_log("SvenVR: %s controller %s\n", hand ? "right" : "left", name);
                    }
                }
            }
        }
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            XrEventDataSessionStateChanged *state = (void *)&event;
            if (state->session == vr->session) {
                bool focused = state->state == XR_SESSION_STATE_FOCUSED;
                input_interrupted |= vr->focused && !focused;
                vr->focused = focused;
                if (!focused) vr_controls_clear_input(&vr->controls);
                if (state->state == XR_SESSION_STATE_READY && !vr->running) {
                    XrSessionBeginInfo begin = {.type = XR_TYPE_SESSION_BEGIN_INFO,
                        .primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                    vr->running = ok(vr, xrBeginSession(vr->session, &begin), "xrBeginSession");
                }
                if (state->state == XR_SESSION_STATE_STOPPING && vr->running) {
                    ok(vr, xrEndSession(vr->session), "xrEndSession");
                    vr->running = false;
                }
                if (state->state == XR_SESSION_STATE_LOSS_PENDING || state->state == XR_SESSION_STATE_EXITING)
                    vr->stopping = true;
            }
        }
        event = (XrEventDataBuffer){.type = XR_TYPE_EVENT_DATA_BUFFER};
    }
    if (result != XR_EVENT_UNAVAILABLE) ok(vr, result, "xrPollEvent");
    if (!vr->running || vr->stopping) goto no_frame;
    XrFrameWaitInfo wait = {.type = XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState state = {.type = XR_TYPE_FRAME_STATE};
    XrFrameBeginInfo begin = {.type = XR_TYPE_FRAME_BEGIN_INFO};
    if (!ok(vr, xrWaitFrame(vr->session, &wait, &state), "xrWaitFrame")) goto no_frame;
    result = xrBeginFrame(vr->session, &begin);
    /* Pending session loss is a successful begin and still needs an empty end. */
    if (!ok(vr, result, "xrBeginFrame") && result != XR_SESSION_LOSS_PENDING) goto no_frame;
    vr->begun = true;
    vr->time = state.predictedDisplayTime;
    vr->local_origin_changed = apply_local_origin_changes(vr);
    if (vr->local_origin_changed) vr->stereo_shown = false;
    input_interrupted |= vr->local_origin_changed;
    /* XR_FRAME_DISCARDED drops the previous frame. This one began normally. */
    if (!state.shouldRender || vr->stopping) {
        vr_controls_clear_input(&vr->controls);
        return true;
    }
    XrViewLocateInfo locate = {.type = XR_TYPE_VIEW_LOCATE_INFO, .displayTime = vr->time,
        .space = vr->local, .viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
    XrViewState view_state = {.type = XR_TYPE_VIEW_STATE};
    uint32_t count = 0;
    const XrViewStateFlags valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    for (unsigned eye = 0; eye < 2; ++eye) vr->views[eye].type = XR_TYPE_VIEW;
    bool located = ok(vr, xrLocateViews(vr->session, &locate, &view_state, 2, &count, vr->views),
                      "xrLocateViews") && count == 2;
    const XrViewStateFlags orientation = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    vr->head_orientation_lost = !located || (view_state.viewStateFlags & orientation) != orientation;
    vr->render = located && (view_state.viewStateFlags & valid) == valid;
    vr->position_tracked = vr->render && (view_state.viewStateFlags & XR_VIEW_STATE_POSITION_TRACKED_BIT);
    /* A focus interruption or local-origin change invalidates old gestures. */
    if (vr->focused && vr->render && !input_interrupted) {
        result = vr_controls_read(&vr->controls, vr->session, vr->local, vr->time, vr->hands);
        if (vr_xr_session_lost(result)) {
            ok(vr, result, "read controller actions");
            vr->render = vr->position_tracked = vr->focused = false;
        }
    } else vr_controls_clear_input(&vr->controls);
    return true;

no_frame:
    vr_controls_clear_input(&vr->controls);
    return false;
}

/* A null pixel pointer reads into the bound image's pixel buffer. */
static void read_capture_pixels(VrSession *vr, const VrImage *image, GLenum format, void *pixels)
{
    const GLenum parameters[] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS,
        GL_PACK_SKIP_PIXELS, GL_PIXEL_PACK_BUFFER_BINDING};
    GLint before[sizeof(parameters) / sizeof(*parameters)];
    for (unsigned i = 0; i < sizeof(parameters) / sizeof(*parameters); ++i)
        glGetIntegerv(parameters[i], &before[i]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->blit_fbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pixels ? 0 : image->pack_buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    for (unsigned i = 1; i < 4; ++i) glPixelStorei(parameters[i], 0);
    glReadPixels(0, 0, image->width, image->height, format, GL_UNSIGNED_BYTE, pixels);
    for (unsigned i = 0; i < 4; ++i) glPixelStorei(parameters[i], before[i]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, before[4]);
}

static bool normalize_hud_alpha(unsigned char *pixels, size_t count)
{
    bool visible = false;
    for (size_t i = 0; i < count; ++i, pixels += 4) {
        /* Sven also uses additive sprites, which can write RGB with little or no alpha. */
        for (unsigned channel = 0; channel < 3; ++channel)
            if (pixels[channel] > pixels[3]) pixels[3] = pixels[channel];
        visible = visible || pixels[3];
    }
    return visible;
}

/* Prepare a pixel buffer for this image. The direct read remains the fallback. */
static bool prepare_pack_buffer(VrImage *image)
{
    if (image->pack_buffer) return true;
    if (image->readback_unavailable) return false;
    image->readback_unavailable = true;
#ifdef _WIN32
    if (!glGenBuffers || !glDeleteBuffers || !glBufferData || !glGetBufferParameteriv || !glMapBuffer || !glUnmapBuffer)
        return false;
#endif
    const GLsizeiptr size = (GLsizeiptr)image->width * image->height * 4;
    GLint previous, allocated = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous);
    glGenBuffers(1, &image->pack_buffer);
    if (!image->pack_buffer) return false;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, image->pack_buffer);
    glBufferData(GL_PIXEL_PACK_BUFFER, size, NULL, GL_STREAM_READ);
    glGetBufferParameteriv(GL_PIXEL_PACK_BUFFER, GL_BUFFER_SIZE, &allocated);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, previous);
    if (allocated != size) {
        glDeleteBuffers(1, &image->pack_buffer);
        image->pack_buffer = 0;
        return false;
    }
    image->readback_unavailable = false;
    return true;
}

static bool copy_pack_buffer(VrImage *image, void *pixels)
{
    GLint previous;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, image->pack_buffer);
    const void *mapped = glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
    if (mapped) memcpy(pixels, mapped, (size_t)image->width * image->height * 4);
    bool copied = mapped && glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, previous);
    return copied;
}

#ifdef _WIN32
static void upload_d3d_image(VrSession *vr, const VrImage *image, uint32_t index)
{
    if (image == &vr->hud) normalize_hud_alpha(image->staging_pixels, (size_t)image->width * image->height);
    ID3D11DeviceContext_UpdateSubresource(vr->d3d_context,
        (ID3D11Resource *)image->d3d_images[index].texture,
        0, NULL, image->staging_pixels, (UINT)image->width * 4, 0);
}
#endif

static bool upload_panel_pixels(unsigned *target, int width, int height, const uint8_t *pixels)
{
    GLint texture, buffer, row_length, skip_rows, skip_pixels, alignment, actual_width = 0, actual_height = 0;
    GLuint candidate = 0;
    glGenTextures(1, &candidate);
    if (!candidate) return false;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row_length);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skip_rows);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skip_pixels);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glBindTexture(GL_TEXTURE_2D, candidate);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actual_width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actual_height);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, row_length);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, skip_rows);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, skip_pixels);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    if (actual_width != width || actual_height != height) {
        glDeleteTextures(1, &candidate);
        return false;
    }
    if (*target) glDeleteTextures(1, target);
    *target = candidate;
    return true;
}

static bool update_keyboard_texture(VrSession *vr, int hover)
{
    if (vr->keyboard_texture && vr->keyboard_hover == hover && vr->keyboard_shifted == vr->keyboard.shifted)
        return true;
    uint8_t *pixels = malloc(VrKeyboardWidth * VrKeyboardHeight * 4);
    if (!pixels) return false;
    vr_keyboard_pixels(pixels, vr->keyboard.shifted, hover);
    bool uploaded = upload_panel_pixels(&vr->keyboard_texture, VrKeyboardWidth, VrKeyboardHeight, pixels);
    free(pixels);
    if (uploaded) {
        vr->keyboard_hover = hover;
        vr->keyboard_shifted = vr->keyboard.shifted;
    }
    return uploaded;
}

static void draw_keyboard(VrSession *vr, const VrImage *image, bool flipped)
{
    if (!update_keyboard_texture(vr, vr_keyboard_hit(vr->panel_pointer))) return;
    if (!vr->keyboard_fbo) glGenFramebuffers(1, &vr->keyboard_fbo);
    if (!vr->keyboard_fbo) return;

    GLint read;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->keyboard_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, vr->keyboard_texture, 0);
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        int y = (int)(image->height * VR_KEYBOARD_TOP);
        glBlitFramebuffer(0, 0, VrKeyboardWidth, VrKeyboardHeight, 0, flipped ? y : image->height-y,
            image->width, flipped ? image->height : 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
}

typedef enum { PanelPointer, ScopeReticle, AimDot } MarkerStyle;

static void draw_marker(const VrImage *image, VrPanelHit hit, bool flipped, MarkerStyle style)
{
    GLint previous_box[4];
    GLfloat previous_color[4];
    GLboolean previous_mask[4];
    glGetIntegerv(GL_SCISSOR_BOX, previous_box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, previous_color);
    glGetBooleanv(GL_COLOR_WRITEMASK, previous_mask);
    int x = (int)(hit.u * image->width);
    int y = (int)((flipped ? hit.v : 1 - hit.v) * image->height);
    if (y >= image->height) y = image->height - 1;
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(.04f, .04f, .04f, 1);
    if (style == ScopeReticle) {
        glScissor(x - 15, y - 2, 31, 5);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(x - 2, y - 15, 5, 31);
        glClear(GL_COLOR_BUFFER_BIT);
    } else {
        glScissor(x - 5, y - 5, 11, 11);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    if (style == AimDot) glClearColor(1, .08f, .08f, 1);
    else glClearColor(.96f, .96f, .96f, 1);
    if (style == ScopeReticle) {
        glScissor(x - 13, y, 27, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(x, y - 13, 1, 27);
        glClear(GL_COLOR_BUFFER_BIT);
    } else {
        glScissor(x - 2, y - 2, 5, 5);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glScissor(previous_box[0], previous_box[1], previous_box[2], previous_box[3]);
    glClearColor(previous_color[0], previous_color[1], previous_color[2], previous_color[3]);
    glColorMask(previous_mask[0], previous_mask[1], previous_mask[2], previous_mask[3]);
    glDisable(GL_SCISSOR_TEST);
}

static void scope_ring(float inside, float outside, float brightness, float opacity)
{
    enum { Segments = 64 };
    const float step = 6.28318530718f/Segments;
    glColor4f(brightness, brightness, brightness, opacity);
    glBegin(GL_TRIANGLE_STRIP);
    for (unsigned i = 0; i <= Segments; ++i) {
        float x = cosf((i % Segments)*step), y = sinf((i % Segments)*step);
        glVertex2f(inside*x, inside*y);
        glVertex2f(outside*x, outside*y);
    }
    glEnd();
}

/* Raise alpha to the brightest channel, as normalize_hud_alpha() does on the CPU. */
static void raise_hud_alpha(unsigned texture)
{
    const GLint channels[] = {GL_RED, GL_GREEN, GL_BLUE};
    glActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glLoadIdentity();
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    const GLenum generated[] = {GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R, GL_TEXTURE_GEN_Q};
    for (unsigned i = 0; i < 4; ++i) glDisable(generated[i]);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    for (unsigned i = 0; i < 3; ++i) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, channels[i]);
        glBegin(GL_TRIANGLE_STRIP);
        glTexCoord2f(0, 0); glVertex2f(-1, -1);
        glTexCoord2f(1, 0); glVertex2f(1, -1);
        glTexCoord2f(0, 1); glVertex2f(-1, 1);
        glTexCoord2f(1, 1); glVertex2f(1, 1);
        glEnd();
    }
    glPopMatrix();
}

typedef enum { OverlayDarkness, OverlayLens, OverlayHudAlpha } CaptureOverlay;

static void draw_capture_overlay(const VrImage *image, CaptureOverlay overlay, float darkness, unsigned hud_texture)
{
    glPushAttrib(GL_ENABLE_BIT | GL_TEXTURE_BIT | GL_TRANSFORM_BIT | GL_VIEWPORT_BIT |
        GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_POLYGON_BIT);
    GLint program = 0;
#ifdef _WIN32
    if (glUseProgram)
#endif
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        if (program) glUseProgram(0);
    }
    const GLenum disabled[] = {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_ALPHA_TEST, GL_BLEND, GL_CULL_FACE,
        GL_COLOR_LOGIC_OP, GL_SCISSOR_TEST, GL_FOG, GL_LIGHTING, GL_POLYGON_STIPPLE, GL_POLYGON_SMOOTH};
    for (unsigned i = 0; i < sizeof(disabled)/sizeof(disabled[0]); ++i) glDisable(disabled[i]);
    for (unsigned plane = 0; plane < 6; ++plane) glDisable(GL_CLIP_PLANE0 + plane);
    glDisable(GL_TEXTURE_2D);
#ifdef _WIN32
    if (glActiveTexture)
#endif
    {
        GLint units = 0;
        glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
        for (GLint unit = 0; unit < units; ++unit) {
            glActiveTexture(GL_TEXTURE0 + unit);
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_TEXTURE_1D);
            glDisable(GL_TEXTURE_3D);
            glDisable(GL_TEXTURE_CUBE_MAP);
        }
    }

    glViewport(0, 0, image->width, image->height);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    if (overlay == OverlayHudAlpha) {
#ifdef _WIN32
        if (glActiveTexture && glBlendEquation)
#endif
            raise_hud_alpha(hud_texture);
        glMatrixMode(GL_MODELVIEW);
    } else if (overlay == OverlayLens) {
        /* The stock renderer can leave arbitrary alpha, including inside the lens. */
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        scope_ring(VR_SCOPE_RING_INNER, 1, 0, 1);
        scope_ring(1, 2, 0, 0);
    } else {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glEnable(GL_BLEND);
#ifdef _WIN32
        if (glBlendEquation)
#endif
            glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4f(0, 0, 0, darkness);
        glBegin(GL_TRIANGLE_STRIP);
        glVertex2f(-1, -1);
        glVertex2f(1, -1);
        glVertex2f(-1, 1);
        glVertex2f(1, 1);
        glEnd();
    }

    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    if (program) glUseProgram(program);
    glPopAttrib();
}

static bool prepare_gl_hud(VrSession *vr, GLuint texture)
{
    VrImage *hud = &vr->hud;
    unsigned char *pixels = vr->gl_hud_pixels;
    if (!pixels) return false;
    read_capture_pixels(vr, hud, GL_RGBA, pixels);
    if (!normalize_hud_alpha(pixels, (size_t)hud->width * hud->height)) return false;
    vr_hud_split_rects(vr->hud_regions, pixels, hud->width, hud->height, true);

    GLint binding, unpack;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, hud->width, hud->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glPopClientAttrib();
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glBindTexture(GL_TEXTURE_2D, binding);
    return true;
}

#ifdef SVENVR_HAVE_VULKAN
static bool stage_vulkan_capture(VrSession *vr, VrImage *image)
{
    if (image->staging_texture) return true;
    VkResult result = vr_vulkan_upload_stage(&image->vk_upload, vr->vulkan.binding.physicalDevice);
    if (result != VK_SUCCESS) {
        vr_log("SvenVR: Vulkan pixel storage allocation failed (%d)\n", (int)result);
        if (result == VK_ERROR_DEVICE_LOST) vr->stopping = true;
        return false;
    }
    VkFormat format = image->vk_format;
    bool srgb = format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_B8G8R8A8_SRGB;
    bool bgra = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
    return make_staging_texture(image, srgb, bgra);
}
#endif

/* The caller owns the draw FBO binding. Preserve the game's texture and unpack state. */
static bool allocate_color_attachment(unsigned texture, GLenum format, int width, int height)
{
    GLint limit;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
    if (width > limit || height > limit) return false;
    GLint previous_texture, unpack, actual_width, actual_height, actual_format;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &actual_width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &actual_height);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &actual_format);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glBindTexture(GL_TEXTURE_2D, previous_texture);
    if (actual_width != width || actual_height != height || (GLenum)actual_format != format) return false;
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    return glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static bool prepare_mirror(VrSession *vr, int width, int height)
{
    if (!vr->mirror_fbo) glGenFramebuffers(1, &vr->mirror_fbo);
    if (!vr->mirror_texture) glGenTextures(1, &vr->mirror_texture);
    if (!vr->mirror_fbo || !vr->mirror_texture) return false;
    GLint encoding = GL_LINEAR;
    glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_BACK_LEFT,
        GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
    GLenum format = encoding == GL_SRGB ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->mirror_fbo);
    if (width == vr->mirror_width && height == vr->mirror_height && format == vr->mirror_format)
        return true;
    vr->mirror_width = vr->mirror_height = 0;
    if (!allocate_color_attachment(vr->mirror_texture, format, width, height)) return false;
    vr->mirror_width = width;
    vr->mirror_height = height;
    vr->mirror_format = format;
    return true;
}

static bool copy_desktop_view(VrSession *vr, int width, int height, bool saving)
{
    if (width <= 0 || height <= 0) return false;
    GLint read, draw, buffer;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    GLboolean double_buffered = GL_FALSE;
    glGetBooleanv(GL_DOUBLEBUFFER, &double_buffered);
    if (!double_buffered) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        return false;
    }
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);

    bool ready;
    if (saving) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glGetIntegerv(GL_READ_BUFFER, &buffer);
        glReadBuffer(GL_BACK);
        ready = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
            prepare_mirror(vr, width, height);
    } else {
        glGetIntegerv(GL_DRAW_BUFFER, &buffer);
        glDrawBuffer(GL_BACK);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->mirror_fbo);
        ready = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
            glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    if (ready)
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (saving) glReadBuffer(buffer);
    else glDrawBuffer(buffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    if (srgb) glEnable(GL_FRAMEBUFFER_SRGB);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    return ready;
}

void vr_save_desktop_view(VrSession *vr, int width, int height)
{
    vr->mirror_saved = copy_desktop_view(vr, width, height, true);
}

void vr_restore_desktop_view(VrSession *vr, int width, int height)
{
    bool current = vr->mirror_saved && width == vr->mirror_width && height == vr->mirror_height;
    vr->mirror_saved = false;
    if (current) copy_desktop_view(vr, width, height, false);
}

static bool resolve_capture_source(VrSession *vr, unsigned source, int width, int height, GLint attachment)
{
    /* Sample buffer queries use the draw binding, even though the source is read below. */
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, source);
    GLint multisampled = 0;
    glGetIntegerv(GL_SAMPLE_BUFFERS, &multisampled);
    if (!multisampled) return true;

    GLint encoding = GL_LINEAR;
    if (!source && attachment == GL_BACK) attachment = GL_BACK_LEFT;
    if (!source && (attachment == GL_FRONT || attachment == GL_LEFT)) attachment = GL_FRONT_LEFT;
    if (!source && attachment == GL_RIGHT) attachment = GL_FRONT_RIGHT;
    glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, attachment,
        GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
    GLenum format = encoding == GL_SRGB ? GL_SRGB8_ALPHA8 : GL_RGBA8;

    if (!vr->resolve_fbo) glGenFramebuffers(1, &vr->resolve_fbo);
    if (!vr->resolve_texture) glGenTextures(1, &vr->resolve_texture);
    if (!vr->resolve_fbo || !vr->resolve_texture) return false;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->resolve_fbo);
    if (width != vr->resolve_width || height != vr->resolve_height || format != vr->resolve_format) {
        vr->resolve_width = vr->resolve_height = 0;
        if (!allocate_color_attachment(vr->resolve_texture, format, width, height)) return false;
        vr->resolve_width = width;
        vr->resolve_height = height;
        vr->resolve_format = format;
    }
    /* Resolve at the source size. The second blit can scale and flip the single-sample image. */
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->resolve_fbo);
    return true;
}

static void cache_cinema_pixels(VrSession *vr, const VrImage *image, bool flip)
{
    if (!vr->cinema_fbo) glGenFramebuffers(1, &vr->cinema_fbo);
    if (!vr->cinema_fbo) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->blit_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->cinema_fbo);
    if (!vr->cinema_texture) {
        glGenTextures(1, &vr->cinema_texture);
        GLint encoding = GL_LINEAR;
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
        GLenum format = encoding == GL_SRGB ? GL_SRGB8_ALPHA8 : GL_RGBA8;
        if (vr->cinema_texture && !allocate_color_attachment(vr->cinema_texture, format, image->width, image->height)) {
            glDeleteTextures(1, &vr->cinema_texture);
            vr->cinema_texture = 0;
        }
    }
    vr->cinema_cached = vr->cinema_texture != 0;
    if (vr->cinema_cached)
        glBlitFramebuffer(0, flip ? image->height : 0, image->width, flip ? 0 : image->height,
            0, 0, image->width, image->height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->blit_fbo);
}

#ifdef SVENVR_HAVE_VULKAN
static void capture_upload_failed(VrSession *vr, const VrImage *image, VkResult result)
{
    if (image == &vr->scope && (result == VK_ERROR_OUT_OF_HOST_MEMORY || result == VK_ERROR_OUT_OF_DEVICE_MEMORY)) {
        vr_log("SvenVR: Vulkan scope upload ran out of memory (%d), skipping the lens\n", (int)result);
        return;
    }
    vr_log("SvenVR: Vulkan frame upload failed (%d)\n", (int)result);
    if (image == &vr->weapon_grid && result != VK_ERROR_DEVICE_LOST) {
        vr->weapon_grid_unavailable = true;
        return;
    }
    if (image == &vr->hud && result != VK_ERROR_DEVICE_LOST) return;
    vr->stopping = true;
}
#endif

/* The compositor still has the previous image while a new one is late. */
static bool keep_shown_image(VrSession *vr, const VrImage *image)
{
    if (image == &vr->eyes[0] || image == &vr->eyes[1]) vr->stereo_wait_deferred = true;
    if (image == &vr->scope) vr->scope_late = true;
    if (image == &vr->hud) vr->hud_late = true;
    return image == &vr->panel && vr->panel_shown;
}

/* The CPU copy that a non-OpenGL runtime uploads, or NULL when OpenXR shares OpenGL textures. */
static void *external_pixels(VrSession *vr, VrImage *image)
{
    (void)vr;
    (void)image;
#ifdef _WIN32
    if (vr->d3d_device) return image->staging_pixels;
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (vr->vulkan.binding.device) return image->vk_upload.pixels;
#endif
    return NULL;
}

static bool upload_external_pixels(VrSession *vr, VrImage *image, uint32_t index)
{
    (void)vr;
    (void)image;
    (void)index;
#ifdef _WIN32
    if (vr->d3d_device) {
        if (!image->d3d_images[index].texture) return false;
        upload_d3d_image(vr, image, index);
        return true;
    }
#endif
#ifdef SVENVR_HAVE_VULKAN
    if (image == &vr->hud) {
        if (!normalize_hud_alpha(image->vk_upload.pixels, (size_t)image->width*image->height)) return false;
        if (vr->hud_wrist)
            vr_hud_split_rects(vr->hud_regions, image->vk_upload.pixels, image->width, image->height, false);
    }
    VkResult result = vr_vulkan_upload_submit(&image->vk_upload, image->vk_images[index].image);
    if (result == VK_SUCCESS) return true;
    capture_upload_failed(vr, image, result);
#endif
    return false;
}

static bool release_capture(VrSession *vr, VrImage *image, bool complete)
{
    bool grid = image == &vr->weapon_grid, eye = image == &vr->eyes[0] || image == &vr->eyes[1];
    XrResult released = vr_xr_release_image(image->swapchain);
    if (released != XR_SUCCESS) {
        vr_log("SvenVR: capture swapchain release failed (OpenXR %d)\n", (int)released);
        if (grid && !vr_xr_session_lost(released)) vr->weapon_grid_unavailable = true;
        else vr->stopping = true;
        return false;
    }
    if (eye) vr_session_eye_released(vr, image == &vr->eyes[1], image->swapchain, complete);
    return complete;
}

static bool finish_readback(VrSession *vr, VrImage *image)
{
    if (!image->readback_pending) return true;
    image->readback_pending = false;
    bool complete = copy_pack_buffer(image, external_pixels(vr, image));
    if (!complete) {
        vr_log("SvenVR: could not map a capture pixel buffer, reading pictures directly\n");
        glDeleteBuffers(1, &image->pack_buffer);
        image->pack_buffer = 0;
        image->readback_unavailable = true;
    }
    if (complete) complete = upload_external_pixels(vr, image, image->readback_index);
    return release_capture(vr, image, complete);
}

static bool capture_framebuffer(VrSession *vr, VrImage *image, unsigned source, int width, int height,
    float darkness, bool save_camera)
{
    if (!vr->begun || !vr->render || vr->stopping || !image->swapchain || width <= 0 || height <= 0) return false;
    if (image->readback_pending) finish_readback(vr, image);
    bool grid = image == &vr->weapon_grid;
    bool hud = image == &vr->hud;
    bool eye = image == &vr->eyes[0] || image == &vr->eyes[1];
#ifdef SVENVR_HAVE_VULKAN
    if (vr->vulkan.binding.device) {
        /* A busy upload still owns its staging buffer. Retry next frame without
           acquiring another image or turning a late frame into session loss. */
        VkResult result = vr_vulkan_upload_begin(&image->vk_upload, 0);
        if (result == VK_TIMEOUT) return keep_shown_image(vr, image);
        if (result != VK_SUCCESS) {
            capture_upload_failed(vr, image, result);
            return false;
        }
        if (!stage_vulkan_capture(vr, image)) return false;
    }
#endif
    uint32_t index;
    XrResult ready = vr_xr_wait_pending_image(image->swapchain, &image->image_wait,
        grid || (hud && vr->captured_hud) ? 0 : VrSwapchainFrameWaitNs, &index);
    if (ready == XR_TIMEOUT_EXPIRED && image->image_wait.pending) return keep_shown_image(vr, image);
    if (ready != XR_SUCCESS) {
        vr_log("SvenVR: capture swapchain acquire or wait failed (OpenXR %d)\n", (int)ready);
        if (grid && !vr_xr_session_lost(ready)) vr->weapon_grid_unavailable = true;
        else if (hud && !vr_xr_session_lost(ready)) destroy_image(image);
        else vr->stopping = true;
        return false;
    }
    GLint previous_read = 0, previous_draw = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    GLint attachment = GL_NONE;
    glGetIntegerv(GL_READ_BUFFER, &attachment);
    bool source_ready = attachment != GL_NONE &&
        glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (source && source_ready) {
        GLint object_type = GL_NONE;
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, attachment,
            GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &object_type);
        source_ready = object_type != GL_NONE;
    }
    if (source_ready && (width != image->width || height != image->height))
        source_ready = resolve_capture_source(vr, source, width, height, attachment);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->blit_fbo);
    GLuint texture = 0;
    bool flip = image->staging_texture != 0;
    if (index < image->count) {
        texture = flip ? image->staging_texture : image->textures[index];
    }
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           texture, 0);
    bool complete = source_ready && texture &&
        glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete) {
        glBlitFramebuffer(0, 0, width, height, 0, flip ? image->height : 0,
                          image->width, flip ? 0 : image->height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (save_camera) cache_cinema_pixels(vr, image, flip);
        if (image == &vr->panel) {
            if (vr->keyboard.visible && !vr->keyboard.external) draw_keyboard(vr, image, flip);
            if (vr->panel_pointer.inside) draw_marker(image, vr->panel_pointer, flip, PanelPointer);
        }
        if (image == &vr->scope) {
            draw_capture_overlay(image, OverlayLens, 0, 0);
            draw_marker(image, (VrPanelHit){.u = .5f, .v = .5f}, flip, ScopeReticle);
        }
        if (eye) {
            VrPanelHit dot = vr->aim_dot[image == &vr->eyes[1]];
            if (dot.inside) draw_marker(image, dot, flip, AimDot);
            vr_draw_eye_mask(image->width, image->height, vr->comfort_level);
        }
        if (darkness > 0) draw_capture_overlay(image, OverlayDarkness, darkness, 0);
        if (hud && vr->gl_hud_pixels) complete = prepare_gl_hud(vr, texture);
        else if (hud && !flip) draw_capture_overlay(image, OverlayHudAlpha, 0, vr->hud_texture);
        void *pixels = external_pixels(vr, image);
        if (pixels) {
            /* The menu panel and the weapon grid are the only capture in their frame. */
            bool shared_frame = eye || hud || image == &vr->scope;
            if (shared_frame && prepare_pack_buffer(image)) {
                read_capture_pixels(vr, image, image->staging_read_format, NULL);
                image->readback_index = index;
                image->readback_pending = true;
            } else {
                read_capture_pixels(vr, image, image->staging_read_format, pixels);
                complete = upload_external_pixels(vr, image, index);
            }
        }
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, previous_read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous_draw);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    return image->readback_pending || release_capture(vr, image, complete);
}

bool vr_finish_readbacks(VrSession *vr)
{
    bool left = finish_readback(vr, &vr->eyes[0]), right = finish_readback(vr, &vr->eyes[1]);
    if (!finish_readback(vr, &vr->scope)) vr->scope_ready = false;
    if (!finish_readback(vr, &vr->hud)) vr->hud_ready = false;
    return left && right;
}

bool vr_capture_weapon_grid(VrSession *vr, const VrWeaponGrid *grid, XrPosef pose)
{
    if (!vr->begun || !vr->render || vr->stopping || vr->max_layers < 2 || vr->weapon_grid_unavailable)
        return false;
    VrImage *image = &vr->weapon_grid;
    if (!image->swapchain && !make_image(vr, image, VrGridWidth, VrGridHeight, vr->eye_format)) {
        destroy_image(image);
        vr->weapon_grid_unavailable = true;
        return false;
    }
    if (!vr->weapon_grid_cached || grid->revision != vr->weapon_grid_revision) {
        if (!vr->weapon_grid_texture || grid->revision != vr->weapon_grid_texture_revision) {
            uint8_t *pixels = malloc(VrGridWidth * VrGridHeight * 4);
            if (!pixels) return false;
            vr_weapon_grid_pixels(pixels, grid);
            bool uploaded = upload_panel_pixels(&vr->weapon_grid_texture, VrGridWidth, VrGridHeight, pixels);
            free(pixels);
            if (!uploaded) return false;
            vr->weapon_grid_texture_revision = grid->revision;
        }
        if (!vr->weapon_grid_fbo) glGenFramebuffers(1, &vr->weapon_grid_fbo);
        if (!vr->weapon_grid_fbo) return false;
        GLint previous;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->weapon_grid_fbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, vr->weapon_grid_texture, 0);
        bool complete = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, previous);
        if (!complete || !capture_framebuffer(vr, image, vr->weapon_grid_fbo, VrGridWidth, VrGridHeight, 0, false))
            return false;
        vr->weapon_grid_revision = grid->revision;
        vr->weapon_grid_cached = true;
    }
    vr->weapon_grid_pose = pose;
    vr->weapon_grid_ready = true;
    return true;
}

bool vr_capture(VrSession *vr, VrImage *image, unsigned source, int width, int height)
{
    if (vr->begun && vr->render && !vr->stopping && width > 0 && height > 0 && !image->swapchain &&
        (image == &vr->eyes[0] || image == &vr->eyes[1]) && !vr_session_prepare_ordinary_eyes(vr))
        return false;
    bool eye = image == &vr->eyes[0] || image == &vr->eyes[1];
    return capture_framebuffer(vr, image, source, width, height, eye ? vr->world_dark : 0, false);
}

bool vr_capture_cinema(VrSession *vr, bool camera, int width, int height, float light)
{
    if (camera) {
        vr->cinema_cached = false;
        return capture_framebuffer(vr, &vr->panel, 0, width, height, 1-light, true);
    }
    return vr->cinema_cached && capture_framebuffer(vr, &vr->panel, vr->cinema_fbo,
        vr->panel.width, vr->panel.height, 1-light, false);
}

static bool bind_hud_framebuffer(VrSession *vr, int width, int height)
{
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;
    if (!vr->hud_fbo) glGenFramebuffers(1, &vr->hud_fbo);
    if (!vr->hud_texture) glGenTextures(1, &vr->hud_texture);
    if (!vr->hud_fbo || !vr->hud_texture) return false;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, vr->hud_fbo);
    if (width == vr->hud_width && height == vr->hud_height) return true;
    vr->hud_width = vr->hud_height = 0;
    if (!allocate_color_attachment(vr->hud_texture, GL_RGBA8, width, height)) return false;
    vr->hud_width = width;
    vr->hud_height = height;
    return true;
}

int vr_capture_hud(VrSession *vr, int width, int height, int (*redraw)(float, int),
    float time, int intermission)
{
    if (vr->hud_layer_unavailable || !vr->hud.swapchain || !vr->begun || !vr->render || vr->stopping || intermission ||
        (vr->max_layers < 3 && vr->scope_ready))
        return redraw(time, intermission);
    GLint draw, read;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    if (!bind_hud_framebuffer(vr, width, height)) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        return redraw(time, intermission);
    }
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), mask[4];
    GLfloat color[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, color);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(color[0], color[1], color[2], color[3]);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    int result = redraw(time, intermission);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    vr->hud_ready = result && vr_capture(vr, &vr->hud, vr->hud_fbo, width, height);
    return result;
}

bool vr_end_frame(VrSession *vr, bool stereo, bool panel)
{
    if (!vr->begun) return false;
    if (!vr_finish_readbacks(vr)) stereo = false;
    /* A late eye leaves the previous pair with the compositor. Submit it again with
     * the poses it was drawn for, along with its overlays. */
    bool repeat = !stereo && !panel && vr->stereo_wait_deferred && vr->stereo_shown &&
        vr->render && !vr->stopping;
#ifdef SVENVR_HAVE_WORLD
    bool show_depth = stereo && !vr->stopping && vr->depth_composition &&
        vr->depth_frame[0].subImage.swapchain && vr->depth_frame[1].subImage.swapchain;
#endif
    XrCompositionLayerProjectionView eyes[2];
    memset(eyes, 0, sizeof(eyes));
    for (unsigned eye = 0; eye < 2; ++eye) {
        eyes[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        eyes[eye].pose = vr->views[eye].pose;
        eyes[eye].fov = vr->views[eye].fov;
        eyes[eye].subImage.swapchain = vr->eyes[eye].swapchain;
        eyes[eye].subImage.imageRect.extent = (XrExtent2Di){vr->eyes[eye].width, vr->eyes[eye].height};
#ifdef SVENVR_HAVE_WORLD
        if (show_depth) eyes[eye].next = &vr->depth_frame[eye];
        if (vr->foveated_frame) {
            const VrVulkanEye *target = &vr->foveated_eyes[eye];
            eyes[eye].subImage.swapchain = target->handle;
            eyes[eye].subImage.imageRect.extent = (XrExtent2Di){(int32_t)target->extent.width,
                (int32_t)target->extent.height};
        }
#endif
    }
    if (repeat) {
        memcpy(eyes, vr->shown_eyes, sizeof(eyes));
        stereo = true;
        if (vr->scope_shown) {
            vr->scope_ready = true;
            vr->scope_placement = vr->shown_scope_placement;
        }
        vr->hud_ready |= vr->hud_shown;
    }
    vr->scope_ready |= vr->scope_late && vr->scope_shown;
    vr->hud_ready |= vr->hud_late && vr->hud_shown;
    XrCompositionLayerProjection view = {.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION,
        .space = vr->local, .viewCount = 2, .views = eyes};
    XrCompositionLayerQuad screen = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = vr->head,
        .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .pose = {.orientation.w = 1,
            .position = {0, vr->panel_layout.center_y, -vr->panel_layout.distance}},
        .size = {vr->panel_layout.width, vr->panel_layout.height}};
    if (vr->panel_anchor.active) {
        float center[3];
        vr_panel_anchor_center(vr->panel_layout, &vr->panel_anchor, center);
        float half_yaw = vr->panel_anchor.yaw*.5f;
        screen.space = vr->local;
        screen.pose = (XrPosef){.orientation = {.y = sinf(half_yaw), .w = cosf(half_yaw)},
            .position = {center[0], center[1], center[2]}};
    }
    screen.subImage.swapchain = vr->panel.swapchain;
    screen.subImage.imageRect.extent = (XrExtent2Di){vr->panel.width, vr->panel.height};
    XrCompositionLayerQuad scope = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = vr->head,
        .layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
        .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .pose = {.orientation.w = 1,
            .position = {0, 0, -VR_SCOPE_DISTANCE_M}}, .size = {VR_SCOPE_WIDTH_M, VR_SCOPE_WIDTH_M}};
    if (vr->scope_placement.width > 0) {
        scope.space = vr->local;
        scope.pose = vr->scope_placement.pose;
        scope.size = (XrExtent2Df){vr->scope_placement.width, vr->scope_placement.width};
    }
    scope.subImage.swapchain = vr->scope.swapchain;
    scope.subImage.imageRect.extent = (XrExtent2Di){vr->scope.width, vr->scope.height};
    enum { MaxFrameLayers = 3 + VrHudRegions };
    const XrCompositionLayerBaseHeader *layers[MaxFrameLayers] = {stereo ? (const void *)&view : (const void *)&screen};
    bool show_scope = stereo && !vr->world_dark && vr->scope_ready && vr_session_has_scope(vr);
    bool extra_overlays = !(show_scope && vr->scope_layer_exclusive);
    bool show_grid = stereo && !vr->world_dark && extra_overlays && vr->weapon_grid_ready &&
        vr->weapon_grid.swapchain && vr->local && vr->max_layers >= 2u + show_scope;
    XrCompositionLayerQuad grid = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = vr->local,
        .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .pose = vr->weapon_grid_pose,
        .subImage = {.swapchain = vr->weapon_grid.swapchain, .imageRect.extent = {VrGridWidth, VrGridHeight}},
        .size = {VR_GRID_WIDTH_METRES, VR_GRID_HEIGHT_METRES}};
    grid.pose.position.y -= vr->eye_height_adjust;
    unsigned layer_count = 1;
    unsigned overlays = (unsigned)show_scope + (unsigned)show_grid;
    XrCompositionLayerQuad wrist[VrHudRegions];
    XrCompositionLayerQuad hud = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = vr->head,
        .layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
        .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .pose = {.orientation.w = 1,
            .position = {0, -.20f, -1.65f}}, .size = {1.25f,0}};
    if (stereo && !vr->world_dark && extra_overlays && !vr->hud_layer_unavailable &&
        vr->hud_ready && vr->hud.swapchain && vr->hud_width > 0 && vr->hud_height > 0 && vr->max_layers >= 2u + overlays) {
        hud.size.height = hud.size.width * (float)vr->hud_height / (float)vr->hud_width;
        hud.subImage.swapchain = vr->hud.swapchain;
        hud.subImage.imageRect.extent = (XrExtent2Di){vr->hud.width, vr->hud.height};
        unsigned count = 0;
        if (vr->hud_wrist && vr->focused && vr->position_tracked)
            count = vr_hud_wrist_quads(wrist, &hud, vr->hud_regions, vr->local, vr->hands,
                vr->hud_weapon_hand, vr->hud_docked, vr->max_layers - 1u - overlays);
        for (unsigned i = 0; i < count; ++i) {
            if (wrist[i].space == vr->local)
                wrist[i].pose.position.y -= vr->eye_height_adjust;
            if (vr->gl_hud_pixels) {
                XrRect2Di *rect = &wrist[i].subImage.imageRect;
                rect->offset.y = vr->hud.height - rect->offset.y - rect->extent.height;
            }
            layers[layer_count++] = (const void *)&wrist[i];
        }
        if (!count) layers[layer_count++] = (const void *)&hud;
        else if (!vr->reported_wrist_hud) {
            vr->reported_wrist_hud = true;
            vr_log("SvenVR: displaying wrist-mounted gameplay HUD\n");
        }
    }
    bool show_hud = stereo && layer_count > 1;
    bool wrist_layers = show_hud && layers[1] != (const void *)&hud;
    if (show_scope) layers[layer_count++] = (const void *)&scope;
    if (show_grid) layers[layer_count++] = (const void *)&grid;
    XrFrameEndInfo end = {.type = XR_TYPE_FRAME_END_INFO, .displayTime = vr->time,
        .environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
        .layerCount = (stereo || panel) && !vr->stopping ? layer_count : 0u};
    end.layers = end.layerCount ? layers : NULL;
    XrResult result = xrEndFrame(vr->session, &end);
    ok(vr, result, "xrEndFrame");
    bool submitted = result == XR_SUCCESS && end.layerCount != 0;
    vr->weapon_grid_submitted = show_grid && submitted;
    vr->stereo_shown = stereo && submitted;
    vr->scope_shown = show_scope && submitted;
    vr->hud_shown = show_hud && submitted;
    vr->panel_shown = !stereo && submitted;
    if (vr->stereo_shown && !repeat) {
        memcpy(vr->shown_eyes, eyes, sizeof(eyes));
        vr->shown_eyes[0].next = vr->shown_eyes[1].next = NULL;
    }
    if (vr->scope_shown) vr->shown_scope_placement = vr->scope_placement;
    vr->weapon_grid_ready = false;
    bool rejected = result == XR_ERROR_LAYER_INVALID || result == XR_ERROR_LAYER_LIMIT_EXCEEDED;
#ifdef SVENVR_HAVE_WORLD
    /* Retry without depth before dropping any overlay. */
    if (show_depth && result == XR_ERROR_LAYER_INVALID) rejected = false;
#endif
    if (rejected && show_scope) {
        if (layer_count > 2) {
            vr->scope_layer_exclusive = true;
            vr_log("SvenVR: retrying the scope as the only overlay on the next frame\n");
        } else {
            vr->scope_layer_unavailable = true;
            vr_log("SvenVR: OpenXR rejected the scope overlay, continuing with stereo\n");
        }
    } else if (rejected && show_grid) {
        vr->weapon_grid_unavailable = true;
        vr_log("SvenVR: OpenXR rejected the weapon grid layer\n");
    } else if (rejected && wrist_layers) {
        vr->hud_wrist = false;
        vr_log("SvenVR: OpenXR rejected wrist layers, retrying with one HUD panel\n");
    } else if (rejected && show_hud) {
        vr->hud_layer_unavailable = true;
        vr_log("SvenVR: OpenXR rejected the HUD panel, continuing with stereo\n");
    }
    vr->begun = false;
    vr->render = false;
    vr->scope_ready = vr->stereo_wait_deferred = false;
    vr->scope_late = vr->hud_late = false;
    vr->scope_placement = (VrScopePlacement){0};
    vr->eye_height_adjust = 0;
#ifdef SVENVR_HAVE_WORLD
    if (show_depth && submitted && !vr->reported_depth) {
        vr_log("SvenVR: OpenXR accepted native stereo with composition depth in both eyes\n");
        vr->reported_depth = true;
    }
    if (show_depth && result == XR_ERROR_LAYER_INVALID) {
        vr_log("SvenVR: OpenXR rejected the layer with depth, using color-only submissions\n");
        vr->depth_composition = false;
    }
    memset(vr->depth_frame, 0, sizeof(vr->depth_frame));
    /* A single invalid frame may be transient. Rebuild only on the next
       draw, after both eye fences have retired and no overlays remain suspect. */
    if (stereo && vr->foveated_frame != VrFoveatedNone && end.layerCount == 1 &&
        !show_depth && result == XR_ERROR_LAYER_INVALID && vr->foveated_rejections < 2)
        ++vr->foveated_rejections;
    if (submitted && stereo && vr->foveated_frame != VrFoveatedNone) {
        vr->foveated_rejections = 0;
        bool tracked = vr->foveated_frame == VrFoveatedEyeTracked;
        /* Report the first accepted frame for each mode and overlay combination. */
        unsigned combination = 1u << (4u * tracked + 2u * show_scope + show_hud);
        if (!(vr->reported_foveated_layers & combination)) {
            vr_log("SvenVR: OpenXR accepted %s foveated gameplay stereo (%s images, HUD %s, scope %s)\n",
                tracked ? "eye-tracked" : "fixed", vr->foveated_eyes[0].subsampled ? "subsampled" : "non-subsampled",
                show_hud ? "included" : "off", show_scope ? "included" : "off");
            vr->reported_foveated_layers |= combination;
        }
    }
    vr->foveated_frame = VrFoveatedNone;
#endif
    vr->hud_ready = false;
    return submitted && !repeat;
}
