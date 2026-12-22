#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "session.h"
#ifdef SVENVR_HAVE_WORLD
#include "pose_tracking.h"
#include "locomotion.h"
#include "vulkan_scope_pixels.h"
#include "pose_net.h"
#include "pose_net_fixture.h"
#include "studio_gl.h"
#endif

static XrResult reject_vulkan;
static bool inject_sync_loss, sync_loss_seen;
static unsigned loss_ends, loss_acquires;
static XrSwapchain grid_image, grid_probe_scope;
static XrSpace grid_space;
static bool check_grid_layers, expect_grid, expect_grid_scope;
static bool reject_grid_and_scope;
static float grid_expected_y;

XrResult XRAPI_CALL __real_xrSuggestInteractionProfileBindings(XrInstance, const XrInteractionProfileSuggestedBinding *);
XrResult XRAPI_CALL __wrap_xrSuggestInteractionProfileBindings(XrInstance instance,
    const XrInteractionProfileSuggestedBinding *info)
{
    if (getenv("SVENVR_PROBE_PARTIAL_BINDINGS")) {
        XrPath index, rejected;
        if (xrStringToPath(instance, "/interaction_profiles/valve/index_controller", &index) != XR_SUCCESS ||
            xrStringToPath(instance, "/user/hand/right/input/trigger/click", &rejected) != XR_SUCCESS)
            return XR_ERROR_VALIDATION_FAILURE;
        if (info->interactionProfile == index)
            for (uint32_t i = 0; i < info->countSuggestedBindings; ++i)
                if (info->suggestedBindings[i].binding == rejected)
                    return XR_ERROR_PATH_UNSUPPORTED;
    }
    return __real_xrSuggestInteractionProfileBindings(instance, info);
}

#ifdef SVENVR_HAVE_WORLD
static VkFence defer_hud_fence;
static XrSwapchain monitored_hud, expected_scope;
static unsigned hud_waits, hud_acquires;
static uint64_t hud_timeout;
static bool check_hud_layers, expect_hud;
static const VrSession *gl_hud_session;
static bool gl_hud_pixels_ok, gl_hud_verify_layout, gl_hud_wait_busy;
static unsigned gl_hud_acquires;
enum { GlHudWrist, GlHudBusy, GlHudHead, GlHudScope, GlHudOff };
static unsigned gl_hud_frame;
static XrResult reject_hud;
unsigned probe_depth_submissions;
static unsigned probe_depth_creates;

static bool check_gl_hud_layers(const XrFrameEndInfo *info)
{
    const VrSession *vr = gl_hud_session;
    unsigned count = gl_hud_frame == GlHudWrist ? 4 : gl_hud_frame == GlHudOff ? 1 : 2;
    if (info->layerCount != count ||
        info->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) return false;
    if (gl_hud_frame == GlHudOff) return true;
    unsigned seen = 0;
    for (unsigned i = 1; i < info->layerCount; ++i) {
        const XrCompositionLayerQuad *quad = (const void *)info->layers[i];
        if (quad->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return false;
        if (gl_hud_frame == GlHudScope) return quad->subImage.swapchain == vr->scope.swapchain;
        if (quad->subImage.swapchain != vr->hud.swapchain ||
            !(quad->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT)) return false;
        XrRect2Di rect = quad->subImage.imageRect;
        /* A busy HUD keeps its previous image. */
        if (gl_hud_frame == GlHudHead || gl_hud_frame == GlHudBusy)
            return quad->space == vr->head && rect.offset.x == 0 && rect.offset.y == 0 &&
                rect.extent.width == vr->hud.width && rect.extent.height == vr->hud.height;
        for (unsigned region = 0; region < VrHudRegions; ++region) {
            XrRect2Di expected = vr->hud_regions[region];
            if (rect.offset.x != expected.offset.x || rect.extent.width != expected.extent.width ||
                rect.extent.height != expected.extent.height ||
                rect.offset.y != vr->hud.height - expected.offset.y - expected.extent.height) continue;
            if (region == VrHudStatus || region == VrHudAmmo) {
                if (quad->space != vr->local || rect.offset.y >= vr->hud.height/4 ||
                    (quad->pose.position.x < 0) != (region == VrHudStatus)) return false;
            } else if (quad->space != vr->head) return false;
            seen |= 1u << region;
        }
    }
    return seen == ((1u << VrHudUpper) | (1u << VrHudStatus) | (1u << VrHudAmmo));
}
#endif

XrResult XRAPI_CALL __real_xrSyncActions(XrSession, const XrActionsSyncInfo *);
XrResult XRAPI_CALL __wrap_xrSyncActions(XrSession session, const XrActionsSyncInfo *info)
{
    if (!inject_sync_loss) return __real_xrSyncActions(session, info);
    sync_loss_seen = true;
    return XR_SESSION_LOSS_PENDING;
}

XrResult XRAPI_CALL __real_xrEndFrame(XrSession, const XrFrameEndInfo *);
/* The last projection sent to the compositor, to check what a deferred frame shows. */
XrCompositionLayerProjectionView probe_projection[2];
unsigned probe_frame_layers;
bool probe_frame_stereo;

XrResult XRAPI_CALL __wrap_xrEndFrame(XrSession session, const XrFrameEndInfo *info)
{
    probe_frame_layers = info->layerCount;
    probe_frame_stereo = info->layerCount && info->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION;
    if (probe_frame_stereo)
        memcpy(probe_projection, ((const XrCompositionLayerProjection *)(const void *)info->layers[0])->views,
            sizeof(probe_projection));
    if (sync_loss_seen) {
        if (info->layerCount || info->layers) return XR_ERROR_VALIDATION_FAILURE;
        ++loss_ends;
    }
    if (check_grid_layers) {
        bool grid = false, scope = false;
        if (info->layerCount != 1u + expect_grid + expect_grid_scope ||
            info->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) return XR_ERROR_VALIDATION_FAILURE;
        for (unsigned i = 1; i < info->layerCount; ++i) {
            if (info->layers[i]->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return XR_ERROR_VALIDATION_FAILURE;
            const XrCompositionLayerQuad *quad = (const void *)info->layers[i];
            if (quad->subImage.swapchain == grid_image) {
                if (quad->space != grid_space || fabsf(quad->pose.position.y - grid_expected_y) > .001f ||
                    quad->size.width != VR_GRID_WIDTH_METRES || quad->size.height != VR_GRID_HEIGHT_METRES ||
                    quad->subImage.imageRect.extent.width != VrGridWidth ||
                    quad->subImage.imageRect.extent.height != VrGridHeight) return XR_ERROR_VALIDATION_FAILURE;
                grid = true;
            }
            scope |= quad->subImage.swapchain == grid_probe_scope;
        }
        if (grid != expect_grid || scope != expect_grid_scope) return XR_ERROR_VALIDATION_FAILURE;
        if (reject_grid_and_scope && grid && scope) {
            reject_grid_and_scope = false;
            XrFrameEndInfo empty = *info;
            empty.layerCount = 0;
            empty.layers = NULL;
            XrResult result = __real_xrEndFrame(session, &empty);
            return result == XR_SUCCESS ? XR_ERROR_LAYER_LIMIT_EXCEEDED : result;
        }
    }
#ifdef SVENVR_HAVE_WORLD
    if (gl_hud_verify_layout && !check_gl_hud_layers(info)) {
        fprintf(stderr, "Unexpected OpenGL HUD layout in frame %u\n", gl_hud_frame);
        return XR_ERROR_VALIDATION_FAILURE;
    }
    if (gl_hud_verify_layout && reject_hud) {
        XrFrameEndInfo empty = *info;
        empty.layerCount = 0;
        empty.layers = NULL;
        XrResult status = __real_xrEndFrame(session, &empty);
        return status == XR_SUCCESS ? reject_hud : status;
    }
    if (check_hud_layers) {
        bool hud = false, scope = false;
        if (!info->layerCount || info->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION)
            return XR_ERROR_VALIDATION_FAILURE;
        for (unsigned i = 1; i < info->layerCount; ++i) {
            if (info->layers[i]->type != XR_TYPE_COMPOSITION_LAYER_QUAD)
                return XR_ERROR_VALIDATION_FAILURE;
            const XrCompositionLayerQuad *quad = (const void *)info->layers[i];
            hud |= quad->subImage.swapchain == monitored_hud;
            scope |= quad->subImage.swapchain == expected_scope;
        }
        if (!scope || hud != expect_hud) return XR_ERROR_VALIDATION_FAILURE;
    }
    if (info->layerCount && info->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
        const XrCompositionLayerProjection *layer = (const void *)info->layers[0];
        if (layer->viewCount == 2 && (layer->views[0].next || layer->views[1].next)) {
            for (unsigned i = 0; i < 2; ++i) {
                const XrCompositionLayerDepthInfoKHR *depth = layer->views[i].next;
                const XrSwapchainSubImage *color = &layer->views[i].subImage;
                if (!depth || depth->type != XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR ||
                    !depth->subImage.swapchain || depth->subImage.swapchain == color->swapchain ||
                    depth->subImage.imageRect.extent.width != color->imageRect.extent.width ||
                    depth->subImage.imageRect.extent.height != color->imageRect.extent.height ||
                    depth->minDepth != 0 || depth->maxDepth != 1 || depth->nearZ != .05f ||
                    !(isfinite(depth->farZ) && depth->farZ > depth->nearZ))
                    return XR_ERROR_VALIDATION_FAILURE;
            }
            XrResult result = __real_xrEndFrame(session, info);
            if (result == XR_SUCCESS) ++probe_depth_submissions;
            return result;
        }
    }
#endif
    return __real_xrEndFrame(session, info);
}

static bool fail_profile_query, profile_query_failed;

XrResult XRAPI_CALL __real_xrGetCurrentInteractionProfile(XrSession, XrPath, XrInteractionProfileState *);

XrResult XRAPI_CALL __wrap_xrGetCurrentInteractionProfile(XrSession session, XrPath hand,
    XrInteractionProfileState *state)
{
    XrResult result = __real_xrGetCurrentInteractionProfile(session, hand, state);
    if (fail_profile_query && !profile_query_failed && result == XR_SUCCESS && state->interactionProfile) {
        profile_query_failed = true;
        return XR_ERROR_RUNTIME_FAILURE;
    }
    return result;
}

static unsigned vulkan_attempts, other_attempts;
VkFence defer_scope_fence;
unsigned blocking_deferrals;
static XrSwapchain monitored_scope;
static unsigned scope_deferrals, scope_acquires;
XrSwapchain probe_late_eye;
unsigned probe_late_eye_acquires, probe_late_eye_waits, probe_late_eye_releases;
bool probe_reject_framebuffer;
unsigned probe_rejected_framebuffers;
VkCommandBuffer probe_fail_view_submit;
unsigned probe_view_submit_failures;
XrSwapchain probe_submit_images[2];
unsigned probe_submit_releases;
#ifdef SVENVR_HAVE_WORLD
VkFence probe_defer_eye_fence;
XrSwapchain probe_monitored_eyes[2];
unsigned probe_eye_deferrals, probe_eye_acquires;
#endif
VkResult VKAPI_CALL __real_vkCreateFramebuffer(VkDevice, const VkFramebufferCreateInfo *,
    const VkAllocationCallbacks *, VkFramebuffer *);

VkResult VKAPI_CALL __wrap_vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkFramebuffer *framebuffer)
{
    if (probe_reject_framebuffer) {
        ++probe_rejected_framebuffers;
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }
    return __real_vkCreateFramebuffer(device, info, allocator, framebuffer);
}

VkResult VKAPI_CALL __real_vkQueueSubmit(VkQueue, uint32_t, const VkSubmitInfo *, VkFence);

VkResult VKAPI_CALL __wrap_vkQueueSubmit(VkQueue queue, uint32_t count, const VkSubmitInfo *submissions, VkFence fence)
{
    if (probe_fail_view_submit && count == 1 && submissions[0].commandBufferCount == 1 &&
        submissions[0].pCommandBuffers[0] == probe_fail_view_submit) {
        ++probe_view_submit_failures;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return __real_vkQueueSubmit(queue, count, submissions, fence);
}

XrResult XRAPI_CALL __real_xrCreateSwapchain(XrSession, const XrSwapchainCreateInfo *, XrSwapchain *);
XrResult XRAPI_CALL __wrap_xrCreateSwapchain(XrSession session, const XrSwapchainCreateInfo *info, XrSwapchain *swapchain)
{
#ifdef SVENVR_HAVE_WORLD
    if ((info->usageFlags & XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) &&
        ++probe_depth_creates == 2 && getenv("SVENVR_PROBE_REJECT_DEPTH"))
        return XR_ERROR_FEATURE_UNSUPPORTED;
    if (probe_scope_readback_requested()) {
        XrSwapchainCreateInfo copy = *info;
        copy.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
        return __real_xrCreateSwapchain(session, &copy, swapchain);
    }
#endif
    return __real_xrCreateSwapchain(session, info, swapchain);
}

XrResult XRAPI_CALL __real_xrReleaseSwapchainImage(XrSwapchain, const XrSwapchainImageReleaseInfo *);

XrResult XRAPI_CALL __wrap_xrReleaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo *info)
{
#ifdef SVENVR_HAVE_WORLD
    probe_scope_release(swapchain);
    if (gl_hud_session && swapchain == gl_hud_session->hud.swapchain) {
        const VrSession *vr = gl_hud_session;
        GLint read;
        unsigned char status[4], top[4];
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, vr->blit_fbo);
        glReadPixels(vr->hud.width/8, vr->hud.height/10, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, status);
        glReadPixels(vr->hud.width/8, vr->hud.height*9/10, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, top);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
        gl_hud_pixels_ok = status[0] == 255 && status[3] == 255 && top[0] == 0 && top[3] == 0;
    }
#endif
    if (swapchain == probe_late_eye) ++probe_late_eye_releases;
    XrResult result = __real_xrReleaseSwapchainImage(swapchain, info);
    if (result == XR_SUCCESS && (swapchain == probe_submit_images[0] || swapchain == probe_submit_images[1]))
        ++probe_submit_releases;
    return result;
}

XrResult XRAPI_CALL __real_xrCreateSession(XrInstance, const XrSessionCreateInfo *, XrSession *);

XrResult XRAPI_CALL __wrap_xrCreateSession(XrInstance instance,
    const XrSessionCreateInfo *info, XrSession *session)
{
    const XrBaseInStructure *binding = info->next;
    if (binding && binding->type == XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR) {
        ++vulkan_attempts;
        if (reject_vulkan != XR_SUCCESS) return reject_vulkan;
    } else {
        ++other_attempts;
    }
    return __real_xrCreateSession(instance, info, session);
}

VkResult VKAPI_CALL __real_vkWaitForFences(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);

VkResult VKAPI_CALL __wrap_vkWaitForFences(VkDevice device, uint32_t count,
    const VkFence *fences, VkBool32 all, uint64_t timeout)
{
#ifdef SVENVR_HAVE_WORLD
    if (defer_hud_fence && count == 1 && *fences == defer_hud_fence) {
        ++hud_waits;
        hud_timeout = timeout;
        return VK_TIMEOUT;
    }
    if (probe_defer_eye_fence && count == 1 && *fences == probe_defer_eye_fence) {
        ++probe_eye_deferrals;
        return VK_TIMEOUT;
    }
#endif
    if (defer_scope_fence && count == 1 && *fences == defer_scope_fence) {
        if (timeout) ++blocking_deferrals;
        ++scope_deferrals;
        return VK_TIMEOUT;
    }
    return __real_vkWaitForFences(device, count, fences, all, timeout);
}

XrResult XRAPI_CALL __real_xrAcquireSwapchainImage(XrSwapchain, const XrSwapchainImageAcquireInfo *, uint32_t *);

XrResult XRAPI_CALL __wrap_xrAcquireSwapchainImage(XrSwapchain swapchain,
    const XrSwapchainImageAcquireInfo *info, uint32_t *index)
{
    if (sync_loss_seen) {
        ++loss_acquires;
        return XR_ERROR_SESSION_LOST;
    }
#ifdef SVENVR_HAVE_WORLD
    if (swapchain == monitored_hud) ++hud_acquires;
    if (gl_hud_session && swapchain == gl_hud_session->hud.swapchain) ++gl_hud_acquires;
    if (swapchain == probe_monitored_eyes[0] || swapchain == probe_monitored_eyes[1])
        ++probe_eye_acquires;
#endif
    if (swapchain == monitored_scope) ++scope_acquires;
    if (swapchain == probe_late_eye) ++probe_late_eye_acquires;
    XrResult result = __real_xrAcquireSwapchainImage(swapchain, info, index);
#ifdef SVENVR_HAVE_WORLD
    if (result == XR_SUCCESS) probe_scope_acquire(swapchain, *index);
#endif
    return result;
}

XrResult XRAPI_CALL __real_xrWaitSwapchainImage(XrSwapchain, const XrSwapchainImageWaitInfo *);

XrResult XRAPI_CALL __wrap_xrWaitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo *info)
{
#ifdef SVENVR_HAVE_WORLD
    if (gl_hud_wait_busy && swapchain == gl_hud_session->hud.swapchain) {
        gl_hud_wait_busy = false;
        return info->timeout == 0 ? XR_TIMEOUT_EXPIRED : XR_ERROR_VALIDATION_FAILURE;
    }
#endif
    if (swapchain == probe_late_eye && ++probe_late_eye_waits == 1) return XR_TIMEOUT_EXPIRED;
    return __real_xrWaitSwapchainImage(swapchain, info);
}

VkCommandBuffer probe_fail_view_begin;
unsigned probe_view_begin_failures;
VkResult VKAPI_CALL __real_vkBeginCommandBuffer(VkCommandBuffer, const VkCommandBufferBeginInfo *);

VkResult VKAPI_CALL __wrap_vkBeginCommandBuffer(VkCommandBuffer command, const VkCommandBufferBeginInfo *info)
{
    if (command && command == probe_fail_view_begin) {
        ++probe_view_begin_failures;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return __real_vkBeginCommandBuffer(command, info);
}

static void paint(int width, int height)
{
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, width, height/2);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

static bool top_down_pixels(const VrImage *image)
{
    const unsigned char *top = image->vk_upload.pixels;
    const unsigned char *bottom = top + (size_t)(image->height - 1) * image->width * 4;
    bool bgra = image->staging_read_format == GL_BGRA;
    return top[bgra ? 2 : 0] == 255 && top[bgra ? 0 : 2] == 0 &&
        bottom[bgra ? 2 : 0] == 0 && bottom[bgra ? 0 : 2] == 255 &&
        top[3] == 255 && bottom[3] == 255;
}

static bool aim_dot_pixel(const VrImage *image, bool visible)
{
    const unsigned char *pixels = image->vk_upload.pixels;
    const unsigned char *dot = pixels + ((size_t)(image->height * .75f) * image->width +
        (size_t)(image->width * .40f))*4;
    bool bgra = image->staging_read_format == GL_BGRA;
    unsigned red = dot[bgra ? 2 : 0], blue = dot[bgra ? 0 : 2];
    return visible ? red == 255 && blue > 10 && blue < 100 : red == 0 && blue == 255;
}

static bool keyboard_panel_pixels(const VrImage *image)
{
    const unsigned char *top = image->vk_upload.pixels;
    const unsigned char *keyboard = top + (size_t)(image->height * .51f) * image->width * 4;
    const unsigned char *editing = top + ((size_t)(image->height * .94f)*image->width +
        (size_t)(image->width * .21f))*4;
    bool bgra = image->staging_read_format == GL_BGRA;
    return top[bgra ? 2 : 0] == 255 && top[1] == 0 &&
        keyboard[bgra ? 2 : 0] == 12 && keyboard[1] == 18 &&
        keyboard[bgra ? 0 : 2] == 28 && keyboard[3] == 255 &&
        editing[bgra ? 2 : 0] == 40 && editing[1] == 101 &&
        editing[bgra ? 0 : 2] == 152 && editing[3] == 255;
}

#ifdef SVENVR_HAVE_WORLD
bool probe_bsp_draw(VrSession *vr, const char *path, int width, int height);

static int hud_width, hud_height;
static bool wrist_fixture;
static unsigned redraw_calls;

static int redraw_sample(float time, int intermission)
{
    if (time != 3 || intermission) return 0;
    ++redraw_calls;
    glEnable(GL_SCISSOR_TEST);
    glScissor(hud_width/4, hud_height/4, hud_width/2, hud_height/2);
    glClearColor(1, .5f, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (wrist_fixture) {
        glScissor(hud_width/10, hud_height/12, hud_width/12, hud_height/24);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(hud_width*8/10, hud_height/12, hud_width/12, hud_height/24);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
    return 1;
}

static bool capture_hud_sample(VrSession *vr, int width, int height)
{
    hud_width = width;
    hud_height = height;
    unsigned before = redraw_calls;
    GLint prior_draw, prior_read, next_draw, next_read;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prior_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prior_read);
    int result = vr_capture_hud(vr, width, height, redraw_sample, 3, 0);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &next_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &next_read);
    vr_finish_readbacks(vr);
    if (!result || redraw_calls != before+1 || !vr->hud_ready ||
        prior_draw != next_draw || prior_read != next_read) return false;
    const unsigned char *pixels = vr->gl_hud_pixels ? vr->gl_hud_pixels : vr->hud.vk_upload.pixels;
    if (!pixels) return true; /* The release hook reads the OpenGL image. */
    const unsigned char *center = pixels + ((size_t)(vr->hud.height/2)*vr->hud.width + vr->hud.width/2)*4;
    return pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0 && pixels[3] == 0 &&
        center[vr->hud.staging_read_format == GL_BGRA ? 2 : 0] == 255 && center[3] == 255;
}
static bool check_deferred_ordinary_eyes(VrSession *vr)
{
    if (vr->eyes[0].swapchain || vr->eyes[1].swapchain) return false;
    /* Model command slots already owned by foveation, then fail eye two. */
    for (unsigned eye = 0; eye < 2; ++eye)
        if (vr_vulkan_upload_create(&vr->eyes[eye].vk_upload, &vr->vulkan,
            vr->eyes[eye].width, vr->eyes[eye].height) != VK_SUCCESS) return false;
    VkCommandBuffer left = vr->eyes[0].vk_upload.commands, right = vr->eyes[1].vk_upload.commands;
    int height = vr->eyes[1].height;
    vr->eyes[1].height = 0;
    bool rolled_back = !vr_session_prepare_ordinary_eyes(vr) &&
        !vr->eyes[0].swapchain && !vr->eyes[1].swapchain &&
        vr->eyes[0].vk_upload.commands == left && vr->eyes[1].vk_upload.commands == right;
    vr->eyes[1].height = height;
    if (rolled_back) puts("Deferred eye allocation rolled back and kept both command slots");
    return rolled_back;
}

static bool check_native_capture_fallback(VrSession *vr, int width, int height)
{
    for (unsigned eye = 0; eye < 2; ++eye)
        if (vr->eyes[eye].vk_upload.pixels || vr->eyes[eye].staging_texture) return false;
    if (vr->scope.vk_upload.pixels || vr->scope.staging_texture) return false;
    if (!vr_begin_frame(vr)) return false;
    paint(width, height);
    bool copied = vr_capture(vr, &vr->eyes[0], 0, width, height) &&
        vr_capture(vr, &vr->eyes[1], 0, width, height);
    vr->scope_ready = copied && vr_capture(vr, &vr->scope, 0, width, height);
    bool scoped = vr->scope_ready && vr->scope.vk_upload.pixels && vr->scope.staging_texture;
    if (!vr_end_frame(vr, copied, false) || !scoped ||
        !top_down_pixels(&vr->eyes[0]) || !top_down_pixels(&vr->eyes[1]))
        return false;
    puts("Native eyes and scope used no pixel staging until the OpenGL fallback frame");
    return true;
}

#endif

enum { RemoteAwaitNeutral, RemoteAwaitCrouch, RemoteAwaitRise, RemoteAwaitStand,
    RemoteAwaitSoloPress, RemoteAwaitSoloRelease, RemoteAwaitPress,
    RemoteAwaitReachLimit, RemoteAwaitDropout, RemoteAwaitRecovery, RemoteAwaitRelease,
    RemoteAwaitStickReuse, RemoteInputComplete };

static unsigned check_remote_input(const VrSession *vr, VrWeaponInput *weapon, VrOneHandInput *solo,
    unsigned stage, float *neutral_height, unsigned wave_hand)
{
    const VrHand *left = &vr->hands[0], *right = &vr->hands[1];
    if (!vr->focused || !left->aim_valid || !left->grip_valid || !left->stick_active)
        return stage;
    uint32_t now = SDL_GetTicks();

    if (stage == RemoteAwaitDropout) {
        if (right->aim_valid || right->grip_valid || right->grip_velocity_valid || right->stick_active ||
            !isnan(right->trigger) || !isnan(right->squeeze))
            return stage;
        VrWeaponActions action = vr_controls_weapon(weapon, right, false, now, VR_RELOAD_WINDOW_MS);
        if (action.fire || action.reload || !weapon->trigger_blocked || !weapon->grip_blocked)
            return stage;
        puts("OpenXR remote input: detected inactive right hand without an attack or reload");
        fflush(stdout);
        return RemoteAwaitRecovery;
    }
    if (!right->aim_valid || !right->grip_valid) return stage;
    if (stage == RemoteAwaitReachLimit) {
        if (right->grip.position.x < 1.2f || right->grip.position.z > -1.7f) return stage;
        puts("OpenXR remote input: located the tracked right hand just beyond the relay reach limit");
        fflush(stdout);
        return RemoteAwaitDropout;
    }
    float head_height = (vr->views[0].pose.position.y + vr->views[1].pose.position.y) * .5f;
    /* The first sync can queue a profile-change event for the next frame. Wait
       for the adapter to process both profiles before sending a held input. */
    if (stage == RemoteAwaitNeutral && vr->controls.profiles[0] && vr->controls.profiles[1] &&
        right->trigger == 0 && right->squeeze == 0 && right->stick_active && !right->stick.x) {
        *neutral_height = head_height;
        if (fail_profile_query) {
            if (!profile_query_failed) return stage;
            puts("OpenXR remote input: recovered both profiles after a failed query");
        }
        puts("OpenXR remote input: initial controls released");
        fflush(stdout);
#ifdef SVENVR_HAVE_WORLD
        const char *check_crouch = getenv("SVENVR_PROBE_CROUCH_TEST");
        if (check_crouch && *check_crouch) return RemoteAwaitCrouch;
#endif
        return getenv("SVENVR_PROBE_ONE_HAND_TEST") ? RemoteAwaitSoloPress : RemoteAwaitPress;
    }
#ifdef SVENVR_HAVE_WORLD
    float drop = head_height - *neutral_height;
    if (stage == RemoteAwaitCrouch && vr->position_tracked && drop < -.22f && drop > -.30f &&
        vr_head_crouch(false, true, drop, .20f) && !vr_head_crouch(false, true, drop, .32f) &&
        vr_head_crouch_ratio(false, true, drop, .86f) && !vr_head_crouch_ratio(false, true, drop, .85f)) {
        puts("OpenXR remote input: seated height change met the configured crouch threshold");
        fflush(stdout);
        return RemoteAwaitRise;
    }
    if (stage == RemoteAwaitRise && vr->position_tracked && drop > -.18f && drop < -.12f &&
        vr_head_crouch(true, true, drop, .20f) && !vr_head_crouch(false, true, drop, .20f) &&
        !vr_head_crouch_ratio(true, true, drop, .86f)) {
        puts("OpenXR remote input: crouch stayed active during a partial rise with the metre threshold");
        puts("OpenXR remote input: the percentage threshold released during the same rise");
        fflush(stdout);
        return RemoteAwaitStand;
    }
    if (stage == RemoteAwaitStand && vr->position_tracked && fabsf(drop) < .01f &&
        !vr_head_crouch(true, true, drop, .20f)) {
        puts("OpenXR remote input: crouch released at the calibrated height");
        fflush(stdout);
        return getenv("SVENVR_PROBE_ONE_HAND_TEST") ? RemoteAwaitSoloPress : RemoteAwaitPress;
    }
#endif
    if (stage == RemoteAwaitSoloPress && right->primary && vr_hand_button_ready(right, VR_PRIMARY)) {
        VrOneHandActions action = vr_controls_one_hand(solo, right, false, now);
        if (action.duck || !solo->duck_pending) return stage;
        puts("OpenXR remote input: one-hand crouch stayed off on press");
        fflush(stdout);
        return RemoteAwaitSoloRelease;
    }
    if (stage == RemoteAwaitSoloRelease && !right->primary && vr_hand_button_ready(right, VR_PRIMARY)) {
        if (!vr_controls_one_hand(solo, right, false, now).duck) return stage;
        puts("OpenXR remote input: one-hand crouch toggled on release");
        fflush(stdout);
        return RemoteAwaitPress;
    }
    if (stage == RemoteAwaitPress && right->trigger > .8f && right->squeeze > .8f && left->stick.y > .6f &&
        right->stick_active && right->stick.x > .6f &&
        right->grip_velocity_valid && fabsf(right->grip_velocity.x + 1.f) < .05f &&
        fabsf(right->grip_velocity.y - .5f) < .05f && fabsf(right->grip_velocity.z + 2.f) < .05f &&
        vr->hands[wave_hand].grip.position.y > vr->hands[1-wave_hand].grip.position.y + .15f) {
        XrPath index = XR_NULL_PATH;
        if (XR_FAILED(xrStringToPath(vr->instance, "/interaction_profiles/valve/index_controller", &index)))
            return stage;
        for (unsigned hand = 0; hand < 2; ++hand) {
            XrInteractionProfileState state = {.type = XR_TYPE_INTERACTION_PROFILE_STATE};
            if (XR_FAILED(xrGetCurrentInteractionProfile(vr->session, vr->controls.hands[hand], &state)) ||
                state.interactionProfile != index) return stage;
        }
        XrPosef aim[2];
        if (!vr_controls_locate_aim(vr->controls.aim[0], vr->head, vr->time, &aim[0]) ||
            !vr_controls_locate_aim(vr->controls.aim[1], vr->head, vr->time, &aim[1]) ||
            aim[1].position.x <= aim[0].position.x + .1f) return stage;
        VrMovementButtons normal = vr_controls_movement_buttons(
            vr_controls_roles(VR_LAYOUT_DEFAULT, 1, false), vr->hands);
        VrMovementButtons swapped = vr_controls_movement_buttons(
            vr_controls_roles(VR_LAYOUT_DEFAULT, 1, true), vr->hands);
        if (!normal.jump || normal.duck || swapped.jump || !swapped.duck) return stage;
        if (vr_controls_weapon(weapon, right, false, now, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY) return stage;
        puts("OpenXR remote input: detected a raised hand, grip velocity, trigger and stick on the Index profile");
        puts("OpenXR remote input: located both controller pointers in headset-relative space");
        puts("OpenXR remote input: mapped Index A to jump and to crouch in the swapped layout");
        fflush(stdout);
        return getenv("SVENVR_PROBE_POSE_WAVE") ? RemoteAwaitReachLimit : RemoteAwaitDropout;
    }
    if (stage == RemoteAwaitRecovery && !right->stick_active && left->stick.y > .6f &&
        (right->trigger > .8f || isnan(right->trigger)) && (right->squeeze > .8f || isnan(right->squeeze))) {
        VrWeaponActions action = vr_controls_weapon(weapon, right, false, now, VR_RELOAD_WINDOW_MS);
        if (action.fire || action.reload || weapon->grip_down) return stage;
        puts("OpenXR remote input: recovered tracking with held inputs still blocked");
        fflush(stdout);
        return RemoteAwaitRelease;
    }
    if (stage == RemoteAwaitRelease && right->trigger < .1f && right->squeeze < .1f &&
        right->stick_active && fabsf(right->stick.x) < .05f && fabsf(left->stick.y) < .05f) {
        VrWeaponActions action = vr_controls_weapon(weapon, right, false, now, VR_RELOAD_WINDOW_MS);
        if (action.fire || action.reload || weapon->trigger_blocked || weapon->grip_blocked)
            return stage;
        puts("OpenXR remote input: detected trigger, grip and stick release");
        fflush(stdout);
        return RemoteAwaitStickReuse;
    }
    if (stage == RemoteAwaitStickReuse && right->stick_active && right->stick.x > .6f) {
        puts("OpenXR remote input: recovered stick movement after centering");
        fflush(stdout);
        return RemoteInputComplete;
    }
    return stage;
}

#ifdef SVENVR_HAVE_WORLD
static FILE *pose_wave_output;
static uint32_t pose_wave_time;
static unsigned pose_wave_attempts, pose_wave_samples;
static unsigned reliable_wave_stops;
static bool pose_wave_probed, reject_wave_stop, reject_reliable_wave_stop;

static void monado_connection_status(TestStatus *out)
{
    *out = (TestStatus){.connected = 1, .remote.type = 1};
}

static int capture_pose_command(const char *command)
{
    ++pose_wave_attempts;
    if (!strcmp(command, ".svenvrpose 0 4")) pose_wave_probed = true;
    if (reject_wave_stop && !strcmp(command, ".svenvrpose stop")) {
        reject_wave_stop = false;
        return 0;
    }
    if (!pose_wave_output ||
        (strncmp(command, ".svenvrpose 4 ", 14) && strcmp(command, ".svenvrpose stop"))) return 1;
    if (fprintf(pose_wave_output, "%s\n", command) < 0) return 0;
    ++pose_wave_samples;
    return 1;
}

static int capture_reliable_wave_stop(const char *command)
{
    if (reject_reliable_wave_stop) {
        reject_reliable_wave_stop = false;
        return 0;
    }
    if (strcmp(command, ".svenvrpose stop") || !pose_wave_output ||
        fprintf(pose_wave_output, "%s\n", command) < 0) return 0;
    ++reliable_wave_stops;
    return 1;
}

static void send_remote_pose(VrTrackedPose *sample)
{
    pose_wave_time += 150;
    vr_pose_net_send(pose_wave_time, sample->mask, sample->yaw, sample->hands,
        sample->twist, sample->head_tilt, sample->wrist);
}

static bool start_pose_wave(VrTrackedPose *sample)
{
    static const TestNetApi net = {.status = monado_connection_status};
    static const TestPoseEngine engine = {.net = &net, .send = capture_pose_command};
    if (unsetenv("SVENVR_POSE_SERVER")) return false;
    vr_pose_net_bind(&engine);
    send_remote_pose(sample);
    if (pose_wave_attempts || !vr_pose_net_select_current()) return false;
    send_remote_pose(sample);
    if (!pose_wave_probed) return false;
    vr_pose_net_accept_capability(pose_wave_time, 4);
    return vr_pose_net_status(pose_wave_time).capability == 4;
}

static bool write_remote_pose(FILE *file, const VrSession *vr, const XrVector3f *center,
    int expected_mask, bool first)
{
    VrTrackedPose sample;
    if (!vr_pose_track_sample(vr->hands, vr->views[0].pose.orientation, center, false, 0, 26, &sample) ||
        sample.mask != expected_mask || (first && !start_pose_wave(&sample))) return false;
    unsigned prior = pose_wave_samples;
    pose_wave_output = file;
    send_remote_pose(&sample);
    pose_wave_output = NULL;
    return pose_wave_samples == prior + 1 && vr_pose_net_status(pose_wave_time).recent_pose;
}

static bool record_remote_pose(const VrSession *vr, const char *path, unsigned stage)
{
    if (!vr->position_tracked || vr->head_orientation_lost) return false;
    XrVector3f left = vr->views[0].pose.position, right = vr->views[1].pose.position;
    XrVector3f head = {(left.x+right.x)*.5f, (left.y+right.y)*.5f, (left.z+right.z)*.5f};
    bool first = stage == RemoteAwaitPress;
    FILE *file = fopen(path, first ? "w" : "a");
    if (!file) return false;
    bool written = write_remote_pose(file, vr, &head, stage == RemoteAwaitDropout ? 1 : 3, first);
    /* After actual controller recovery, replay the tracked head without a positional reference. */
    if (written && stage == RemoteAwaitRelease) written = write_remote_pose(file, vr, NULL, 0, false);
    if (written && stage == RemoteInputComplete) {
        unsigned prior = pose_wave_samples;
        uint32_t paused_at = pose_wave_time + 150;
        pose_wave_output = file;
        if (getenv("SVENVR_PROBE_POSE_OPT_OUT")) {
            unsigned attempts = pose_wave_attempts;
            reject_reliable_wave_stop = reject_wave_stop = true;
            vr_pose_net_stop_sharing(paused_at, capture_reliable_wave_stop, 0);
            vr_pose_net_poll(paused_at + 249);
            written = !reject_reliable_wave_stop && !reject_wave_stop && !reliable_wave_stops &&
                pose_wave_attempts == attempts + 1 && pose_wave_samples == prior && !vr_pose_net_configured();
            vr_pose_net_poll(paused_at + 250);
            written = written && reliable_wave_stops == 1 && pose_wave_attempts == attempts + 1;
            if (written) puts("OpenXR remote input: captured the wave and the reliable opt-out stop after queue refusal");
        } else {
            reject_wave_stop = true;
            vr_pose_net_suspend(paused_at);
            written = !reject_wave_stop && pose_wave_samples == prior &&
                !vr_pose_net_status(paused_at).recent_pose;
            vr_pose_net_suspend(paused_at + 125);
            written = written && pose_wave_samples == prior + 1;
            if (written) puts("OpenXR remote input: captured the wave and a stop retried after queue refusal");
        }
        pose_wave_output = NULL;
    }
    return fclose(file) == 0 && written;
}
#endif

static bool begin_drawable_frame(VrSession *vr)
{
    for (unsigned attempt = 0; attempt < 80 && !vr->stopping; ++attempt) {
        if (vr_begin_frame(vr)) {
            if (vr->render) return true;
            vr_end_frame(vr, false, false);
        }
        SDL_Delay(10);
    }
    return false;
}

static bool window_matches_wide_view(int width, int height)
{
    unsigned char top[4], bottom[4];
    glReadPixels(width/2, 3*height/4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, top);
    glReadPixels(width/2, height/4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, bottom);
    return top[0] == 255 && top[1] == 0 && top[2] == 0 &&
        bottom[0] == 0 && bottom[1] == 0 && bottom[2] == 255;
}

static bool check_scope_mirror(VrSession *vr, unsigned source, int width, int height)
{
    if (!begin_drawable_frame(vr)) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_FRAMEBUFFER_SRGB);
    paint(width, height);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    vr_save_desktop_view(vr, width, height);
    if (!vr->mirror_saved || !glIsEnabled(GL_SCISSOR_TEST) ||
        !glIsEnabled(GL_FRAMEBUFFER_SRGB)) return false;

    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, source);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!vr_capture(vr, &vr->scope, source, width, height)) return false;
    vr_finish_readbacks(vr);
    const unsigned char *pixels = vr->scope.vk_upload.pixels;
    size_t sample = (size_t)vr->scope.width * (vr->scope.height*3/8) + vr->scope.width*3/8;
    if (!pixels || pixels[4*sample+1] != 255) return false;

    glEnable(GL_SCISSOR_TEST);
    vr_restore_desktop_view(vr, width, height);
    GLint read, draw;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    if ((unsigned)read != source || (unsigned)draw != source || vr->mirror_saved ||
        !glIsEnabled(GL_SCISSOR_TEST) || !glIsEnabled(GL_FRAMEBUFFER_SRGB)) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!window_matches_wide_view(width, height)) return false;
    vr_save_desktop_view(vr, width, height);
    if (!vr->mirror_saved) return false;
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_COLOR_BUFFER_BIT);
    vr_restore_desktop_view(vr, width + 1, height);
    if (vr->mirror_saved || window_matches_wide_view(width, height) || glGetError() != GL_NO_ERROR)
        return false;
    printf("The window retained its wide view after scope capture%s, with GL state restored.\n",
        source ? " from a four-sample framebuffer" : "");
    return true;
}

static bool grid_probe_eyes(VrSession *vr, GLuint source, int width, int height)
{
    if (!begin_drawable_frame(vr)) return false;
    paint(width, height);
    return vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
}

static bool grid_probe_end(VrSession *vr, XrPosef pose, bool grid, bool scope)
{
    grid_image = vr->weapon_grid.swapchain;
    grid_probe_scope = vr->scope.swapchain;
    grid_space = vr->local;
    grid_expected_y = pose.position.y - vr->eye_height_adjust;
    check_grid_layers = true;
    expect_grid = grid;
    expect_grid_scope = scope;
    bool submitted = vr_end_frame(vr, true, false);
    check_grid_layers = false;
    return submitted && vr->weapon_grid_submitted == grid;
}

static bool grid_highlight(const VrImage *image, unsigned cell)
{
    if (!image->vk_upload.pixels) return false;
    const uint8_t *pixels = image->vk_upload.pixels;
    unsigned blue = image->staging_read_format == GL_BGRA ? 0 : 2;
    const uint8_t *header = pixels + 4*(5*VrGridWidth + 10);
    const uint8_t *first = pixels + 4*(50*VrGridWidth + 20);
    const uint8_t *second = first + 4*(VrGridWidth/VrGridColumns);
    return first[3] == 255 && second[3] == 255 &&
        (cell == 1 ? first[blue] > second[blue] + 20 : second[blue] > first[blue] + 20) &&
        header[blue] < first[blue] && header[blue] < second[blue];
}

static bool check_weapon_grid(VrSession *vr, GLuint source, int width, int height)
{
    uint32_t layers = vr->max_layers;
    if (layers < 2) return false;
    vr->max_layers = 2;
    VrWeaponGrid grid = {.open = true, .count = 2, .hover = 1, .revision = 1,
        .items = {{.name = "weapon_crossbow", .id = 6}, {.name = "weapon_crowbar", .id = 1}}};
    VrHand support = {.aim.orientation.w = 1, .grip.position = {-.25f, 1.2f, -.3f}};
    XrPosef pose = vr_weapon_grid_mount(&support, 0);
    for (unsigned attempt = 0; !vr->weapon_grid_cached && attempt < 5; ++attempt) {
        if (!grid_probe_eyes(vr, source, width, height)) return false;
        vr->eye_height_adjust = .10f;
        bool captured = vr_capture_weapon_grid(vr, &grid, pose);
        if (!grid_probe_end(vr, pose, captured, false)) return false;
    }
    if (!vr->weapon_grid_submitted || !grid_highlight(&vr->weapon_grid, 1)) return false;
    probe_late_eye = vr->weapon_grid.swapchain;
    probe_late_eye_acquires = probe_late_eye_waits = probe_late_eye_releases = 0;
    if (!grid_probe_eyes(vr, source, width, height)) return false;
    pose.position.x -= .12f;
    if (!vr_capture_weapon_grid(vr, &grid, pose) || !grid_probe_end(vr, pose, true, false) || probe_late_eye_acquires)
        return false;

    if (!grid_probe_eyes(vr, source, width, height)) return false;
    if (!vr_capture_weapon_grid(vr, &grid, pose) || !vr_capture(vr, &vr->scope, source, width, height)) return false;
    vr->scope_ready = true;
    if (!grid_probe_end(vr, pose, false, true)) return false;

    ++grid.revision;
    grid.hover = 2;
    if (!grid_probe_eyes(vr, source, width, height)) return false;
    /* Let the previous upload retire before injecting just the OpenXR wait timeout. */
    if (vkWaitForFences(vr->vulkan.binding.device, 1, &vr->weapon_grid.vk_upload.fence,
            VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS ||
        vr_capture_weapon_grid(vr, &grid, pose) || vr->stopping || probe_late_eye_acquires != 1 ||
        !vr->weapon_grid.image_wait.pending || !grid_probe_end(vr, pose, false, false)) return false;
    for (unsigned attempt = 0; vr->weapon_grid.image_wait.pending && attempt < 5; ++attempt) {
        if (!grid_probe_eyes(vr, source, width, height)) return false;
        bool captured = vr_capture_weapon_grid(vr, &grid, pose);
        if (!grid_probe_end(vr, pose, captured, false)) return false;
    }
    probe_late_eye = XR_NULL_HANDLE;
    if (!vr->weapon_grid_submitted || probe_late_eye_acquires != 1 || probe_late_eye_releases != 1 ||
        !grid_highlight(&vr->weapon_grid, 2) || glGetError() != GL_NO_ERROR) return false;
    vr->max_layers = layers;
    if (layers >= 3) {
        if (!grid_probe_eyes(vr, source, width, height) ||
            !vr_capture_weapon_grid(vr, &grid, pose) || !vr_capture(vr, &vr->scope, source, width, height))
            return false;
        vr->scope_ready = reject_grid_and_scope = true;
        if (grid_probe_end(vr, pose, true, true) || reject_grid_and_scope || !vr->scope_layer_exclusive)
            return false;
        if (!grid_probe_eyes(vr, source, width, height) ||
            !vr_capture_weapon_grid(vr, &grid, pose) || !vr_capture(vr, &vr->scope, source, width, height))
            return false;
        vr->scope_ready = true;
        if (!grid_probe_end(vr, pose, false, true)) return false;
        vr->scope_layer_exclusive = false;
        puts("Monado accepted stereo and the scope after an injected rejection of concurrent overlays.");
    }
    puts("Monado accepted the wrist weapon grid with stereo, reused its pixels during pose changes, and recovered from an overlay wait timeout.");
    puts("Grid pixels matched the highlighted cell and the scope retained priority with a two-layer limit.");
    return true;
}

static bool eye_wait_recovery(VrSession *vr, GLuint source, int width, int height)
{
    if (!begin_drawable_frame(vr) || !vr_capture(vr, &vr->eyes[0], source, width, height) ||
        !vr_capture(vr, &vr->eyes[1], source, width, height) || !vr_end_frame(vr, true, false) ||
        !begin_drawable_frame(vr)) return false;
    const XrCompositionLayerProjectionView shown = probe_projection[1];
    vr->views[0].pose.position.x += .01f;
    vr->views[1].pose.position.x += .01f;
    const XrPosef left_pose = vr->views[0].pose;
    probe_late_eye = vr->eyes[1].swapchain;
    bool left = vr_capture(vr, &vr->eyes[0], source, width, height);
    bool right = vr_capture(vr, &vr->eyes[1], source, width, height);
    if (!left || right || vr->stopping || !vr->stereo_wait_deferred || !vr->eyes[1].image_wait.pending ||
        probe_late_eye_acquires != 1 || probe_late_eye_waits != 1 || probe_late_eye_releases ||
        vr_end_frame(vr, false, false) || vr->stereo_wait_deferred)
        return false;
    /* The left eye has a new image. The right eye still shows the previous one. */
    if (!probe_frame_stereo || probe_projection[0].subImage.swapchain != vr->eyes[0].swapchain ||
        memcmp(&probe_projection[0].pose, &left_pose, sizeof(left_pose)) ||
        probe_projection[1].subImage.swapchain != shown.subImage.swapchain ||
        memcmp(&probe_projection[1].pose, &shown.pose, sizeof(shown.pose)) || !begin_drawable_frame(vr)) {
        fputs("A late right eye did not repeat its previous image and pose.\n", stderr);
        return false;
    }

    bool stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    if (!stereo || vr->stopping || vr->eyes[1].image_wait.pending ||
        probe_late_eye_acquires != 1 || probe_late_eye_waits != 2 ||
        !vr_end_frame(vr, true, false) || probe_late_eye_releases != 1)
        return false;
    probe_late_eye = XR_NULL_HANDLE;
    /* A late menu image leaves the shown panel and its pointer in place. */
    if (!begin_drawable_frame(vr) || !vr_capture(vr, &vr->panel, source, width, height) ||
        !vr_end_frame(vr, false, true) || !begin_drawable_frame(vr)) return false;
    probe_late_eye_acquires = probe_late_eye_waits = probe_late_eye_releases = 0;
    probe_late_eye = vr->panel.swapchain;
    bool panel = vr_capture(vr, &vr->panel, source, width, height);
    bool pending = vr->panel.image_wait.pending;
    if (!panel || !pending || vr->stereo_wait_deferred || !vr_end_frame(vr, false, panel) || probe_frame_stereo ||
        probe_frame_layers != 1 || !begin_drawable_frame(vr) || !vr_capture(vr, &vr->panel, source, width, height) ||
        probe_late_eye_acquires != 1 || !vr_end_frame(vr, false, true)) {
        fputs("A late menu image did not keep the previous panel.\n", stderr);
        return false;
    }
    probe_late_eye = XR_NULL_HANDLE;
    puts("A late menu image kept the previous panel on screen");
    puts("A late right-eye image repeated its previous projection and recovered stereo with no second acquire");
    return true;
}

static bool scope_upload_deferral(VrSession *vr, GLuint source, int width, int height)
{
    if (!vr->scope.vk_upload.pending || !begin_drawable_frame(vr)) return false;
    bool stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    monitored_scope = vr->scope.swapchain;
    defer_scope_fence = vr->scope.vk_upload.fence;
    bool lens = vr_capture(vr, &vr->scope, source, width, height);
    defer_scope_fence = VK_NULL_HANDLE;
    monitored_scope = XR_NULL_HANDLE;
    if (lens || !stereo || vr->stopping || !vr->scope.vk_upload.pending ||
        scope_deferrals != 1 || scope_acquires || !vr_end_frame(vr, true, false)) return false;

    /* Let the real software queue finish the earlier upload before checking the retry. */
    if (vkWaitForFences(vr->scope.vk_upload.device, 1, &vr->scope.vk_upload.fence,
            VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS || !begin_drawable_frame(vr)) return false;
    stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    vr->scope_ready = stereo && vr_capture(vr, &vr->scope, source, width, height);
    if (!vr->scope_ready || !vr_end_frame(vr, true, false)) return false;
    if (!begin_drawable_frame(vr) || !vr->eyes[1].vk_upload.pending) return false;
    defer_scope_fence = vr->eyes[1].vk_upload.fence;
    bool late = vr_capture(vr, &vr->eyes[1], source, width, height);
    defer_scope_fence = VK_NULL_HANDLE;
    if (late || blocking_deferrals || !vr->stereo_wait_deferred || vr->stopping ||
        !vr->eyes[1].vk_upload.pending || vr_end_frame(vr, false, false) || probe_frame_layers < 2 ||
        !probe_frame_stereo ||
        !begin_drawable_frame(vr) || !vr_capture(vr, &vr->eyes[0], source, width, height) ||
        !vr_capture(vr, &vr->eyes[1], source, width, height) || !vr_end_frame(vr, true, false))
        return false;
    puts("A busy captured eye repeated the last stereo pair and scope, then resumed without restarting XR");
    puts("A busy scope upload left the stereo frame intact and the next lens frame recovered");
    return true;
}

#ifdef SVENVR_HAVE_WORLD
static bool hud_upload_deferral(VrSession *vr, GLuint source, int width, int height)
{
    if (vr->max_layers < 3 || !vr->hud.vk_upload.pending || !begin_drawable_frame(vr)) return false;
    bool stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    monitored_hud = vr->hud.swapchain;
    expected_scope = vr->scope.swapchain;
    defer_hud_fence = vr->hud.vk_upload.fence;
    int redraw = vr_capture_hud(vr, width, height, redraw_sample, 3, 0);
    defer_hud_fence = VK_NULL_HANDLE;
    if (!redraw || vr->hud_ready || !stereo || vr->stopping || !vr->hud.vk_upload.pending ||
        hud_waits != 1 || hud_timeout || hud_acquires) {
        fputs("A busy HUD upload blocked, acquired an image, or interrupted stereo.\n", stderr);
        return false;
    }
    vr->scope_ready = vr_capture(vr, &vr->scope, source, width, height);
    vr->hud_shown = false; /* The frame before this probe showed a panel. */
    check_hud_layers = true;
    bool submitted = vr_end_frame(vr, true, false);
    check_hud_layers = false;
    if (!submitted ||
        vkWaitForFences(vr->hud.vk_upload.device, 1, &vr->hud.vk_upload.fence,
            VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS ||
        vkWaitForFences(vr->scope.vk_upload.device, 1, &vr->scope.vk_upload.fence,
            VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS ||
        !begin_drawable_frame(vr)) return false;

    stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    vr->scope_ready = stereo && vr_capture(vr, &vr->scope, source, width, height);
    if (!vr->scope_ready || !capture_hud_sample(vr, width, height) || hud_acquires != 1) return false;
    expect_hud = check_hud_layers = true;
    submitted = vr_end_frame(vr, true, false);
    check_hud_layers = expect_hud = false;
    monitored_hud = expected_scope = XR_NULL_HANDLE;
    if (submitted) puts("A busy HUD upload skipped only the HUD and recovered alongside stereo and scope");
    return submitted;
}
#endif

static bool scope_upload_recovery(VrSession *vr, GLuint source, int width, int height)
{
    if (vr_vulkan_upload_begin(&vr->scope.vk_upload, VrVulkanUploadWaitNs) != VK_SUCCESS ||
        !begin_drawable_frame(vr)) return false;
    paint(width, height);
    bool stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    unsigned prior_failures = probe_view_submit_failures, prior_releases = probe_submit_releases;
    probe_fail_view_submit = vr->scope.vk_upload.commands;
    probe_submit_images[0] = vr->scope.swapchain;
    vr->scope_ready = vr_capture(vr, &vr->scope, source, width, height);
    stereo = vr_finish_readbacks(vr) && stereo;
    bool lens = vr->scope_ready;
    probe_fail_view_submit = VK_NULL_HANDLE;
    probe_submit_images[0] = XR_NULL_HANDLE;
    if (lens || !stereo || vr->stopping || vr->scope.vk_upload.pending ||
        probe_view_submit_failures != prior_failures + 1 || probe_submit_releases != prior_releases + 1 ||
        !vr_end_frame(vr, true, false) || !begin_drawable_frame(vr)) {
        fputs("A failed captured scope upload interrupted stereo or leaked its image.\n", stderr);
        return false;
    }

    stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    vr->scope_ready = stereo && vr_capture(vr, &vr->scope, source, width, height);
    if (!vr->scope_ready || !vr_end_frame(vr, true, false)) return false;
    puts("Released the failed scope upload, preserved stereo, and recovered the captured lens");
    return true;
}

static bool check_missing_color_source(VrSession *vr, SDL_Window *window)
{
    if (!begin_drawable_frame(vr)) return false;
    GLuint source, color;
    glGenFramebuffers(1, &source);
    glGenRenderbuffers(1, &color);
    int width, height;
    SDL_GL_GetDrawableSize(window, &width, &height);

    /* The exact-size fast path still needs a readable color attachment. */
    bool incomplete_skipped = !vr_capture(vr, &vr->eyes[0], source, vr->eyes[0].width, vr->eyes[0].height);
    glBindFramebuffer(GL_FRAMEBUFFER, source);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glReadBuffer(GL_NONE);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    bool no_read_buffer_skipped = !vr_capture(vr, &vr->eyes[0], source, width, height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    bool missing_attachment_skipped = !vr_capture(vr, &vr->eyes[0], source, width, height);
    GLint read, draw;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glDeleteRenderbuffers(1, &color);
    glDeleteFramebuffers(1, &source);
    bool clean = glGetError() == GL_NO_ERROR && !read && !draw;

    paint(width, height);
    bool eyes = vr_capture(vr, &vr->eyes[0], 0, width, height) &&
        vr_capture(vr, &vr->eyes[1], 0, width, height);
    vr->scope_ready = eyes && vr_capture(vr, &vr->scope, 0, width, height);
    bool scope = vr->scope_ready;
    bool submitted = vr_end_frame(vr, eyes, false);
    if (!incomplete_skipped || !complete || !no_read_buffer_skipped || !missing_attachment_skipped || !clean ||
        !scope || !submitted || glGetError() != GL_NO_ERROR) {
        fprintf(stderr, "Missing OpenGL color source: incomplete skipped=%d, draw-only skipped=%d, "
            "unattached read buffer skipped=%d, recovered=%d\n",
            incomplete_skipped, no_read_buffer_skipped, missing_attachment_skipped, scope && submitted);
        return false;
    }
    puts("OpenGL skipped missing color sources and recovered stereo and scope");
    return true;
}

static bool check_graphics_fallback(SDL_Window *window)
{
    VrSession vr = {0};
    if (unsetenv("SVENVR_GRAPHICS") != 0 || unsetenv("SVENVR_VULKAN_WORLD") != 0) return false;
    bool opened_default = vr_session_create(&vr) && !vr.vulkan.binding.device &&
        !vulkan_attempts && other_attempts == 1;
    bool captured_default = opened_default && check_missing_color_source(&vr, window);
    vr_session_destroy(&vr);
    if (!captured_default) return false;
    puts("The default OpenXR session opened OpenGL on its first attempt");

    vulkan_attempts = other_attempts = 0;
    if (setenv("SVENVR_GRAPHICS", "vulkan", 1) != 0) return false;
    reject_vulkan = XR_ERROR_GRAPHICS_DEVICE_INVALID;
    bool created = vr_session_create(&vr);
    bool strict = !created && !vr.stopping && vulkan_attempts == 1 && !other_attempts;
    vr_session_destroy(&vr);
    if (!strict || setenv("SVENVR_GRAPHICS", "prefer-vulkan", 1) != 0) return false;

    vulkan_attempts = other_attempts = 0;
    reject_vulkan = XR_ERROR_SESSION_LOST;
    created = vr_session_create(&vr);
    bool lost = !created && vr.stopping && vulkan_attempts == 1 && !other_attempts;
    vr_session_destroy(&vr);
    if (!lost) return false;

    vulkan_attempts = other_attempts = 0;
    reject_vulkan = XR_ERROR_GRAPHICS_DEVICE_INVALID;
    created = vr_session_create(&vr);
    bool fallback = created && !vr.vulkan.binding.device &&
        vulkan_attempts == 1 && other_attempts == 1;
    if (!fallback)
        fprintf(stderr, "Fallback session setup failed: created=%d, Vulkan attempts=%u, other attempts=%u\n",
            created, vulkan_attempts, other_attempts);
    else if (!begin_drawable_frame(&vr)) {
        fputs("Fallback OpenGL session had no drawable frame.\n", stderr);
        fallback = false;
    }
    if (fallback) {
        int width, height;
        SDL_GL_GetDrawableSize(window, &width, &height);
        paint(width, height);
        bool eyes = vr_capture(&vr, &vr.eyes[0], 0, width, height) &&
            vr_capture(&vr, &vr.eyes[1], 0, width, height);
        vr.scope_ready = eyes && vr_capture(&vr, &vr.scope, 0, width, height);
        bool scope = vr.scope_ready;
        bool submitted = vr_end_frame(&vr, eyes, false);
        fallback = submitted && scope && begin_drawable_frame(&vr);
        if (!fallback) {
            fprintf(stderr, "Fallback stereo or scope failed: eyes=%d, scope=%d, submitted=%d\n",
                eyes, scope, submitted);
        } else {
            vr.panel_layout = (VrPanelLayout){.width = 1.6f, .height = .9f, .distance = 2};
            bool panel = vr_capture(&vr, &vr.panel, 0, width, height);
            submitted = vr_end_frame(&vr, false, panel);
            GLenum gl_error = glGetError();
            fallback = submitted && panel && gl_error == GL_NO_ERROR;
            if (!fallback)
                fprintf(stderr, "Fallback panel failed: captured=%d, submitted=%d, OpenGL error=%#x\n",
                    panel, submitted, gl_error);
        }
    }
    vr_session_destroy(&vr);
    if (fallback) puts("Vulkan rejection fell back to OpenGL stereo with scope and menu. Strict mode and session loss did not retry.");
    return fallback;
}

static bool check_runtime_restart(VrSession *vr, unsigned source, int width, int height)
{
    if (!begin_drawable_frame(vr)) return false;
    vr->stopping = true;
    if (!vr_session_restart(vr) || vr->begun || vr->stopping || !vr->panel.swapchain ||
        !vr->scope.swapchain || !begin_drawable_frame(vr)) return false;

    paint(width, height);
    bool stereo = vr_capture(vr, &vr->eyes[0], source, width, height) &&
        vr_capture(vr, &vr->eyes[1], source, width, height);
    vr->scope_ready = stereo && vr_capture(vr, &vr->scope, source, width, height);
    bool captured = vr->scope_ready;
    /* Both eyes and the scope share one wait for the GPU at the end of the frame. */
    if (vr->vulkan.binding.device && (!vr->eyes[0].readback_pending || !vr->eyes[1].readback_pending ||
        !vr->scope.readback_pending)) return false;
    if (!vr_end_frame(vr, stereo, false) || !captured || !vr->scope_shown || vr->eyes[0].readback_pending) return false;
    puts("Recreated the OpenXR session after a simulated loss and submitted both eyes and the scope");
    return true;
}

static bool faded_red(const unsigned char *pixels, bool brighter)
{
    unsigned red = pixels[0] > pixels[2] ? pixels[0] : pixels[2];
    return pixels[1] == 0 && (!pixels[0] || !pixels[2]) &&
        (brighter ? red > 185 && red < 230 : red > 58 && red < 145);
}

static bool check_cinema_frame(VrSession *vr, int width, int height, bool camera)
{
    glClearColor(camera ? 1 : 0, camera ? 0 : 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    float light = camera ? .75f : .25f;
    bool captured = vr_capture_cinema(vr, camera, width, height, light);
    if (!vr_end_frame(vr, false, captured)) return false;
    /* Check both linear and sRGB destinations. The cached pixel must stay red
       even though the game has already rendered a green first-person frame. */
    return faded_red(vr->panel.vk_upload.pixels, camera);
}

static bool check_cinema_stereo(VrSession *vr, int width, int height)
{
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    vr->world_dark = .75f;
    bool eyes = vr_capture(vr, &vr->eyes[0], 0, width, height) &&
        vr_capture(vr, &vr->eyes[1], 0, width, height);
    bool submitted = vr_end_frame(vr, eyes, false);
    vr->world_dark = 0;
    return submitted && faded_red(vr->eyes[0].vk_upload.pixels, false) &&
        faded_red(vr->eyes[1].vk_upload.pixels, false);
}

static bool check_input_session_loss(VrSession *vr)
{
    inject_sync_loss = true;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (vr_begin_frame(vr)) {
            bool stopped = vr->stopping && !vr->render && !vr->focused && !vr->position_tracked;
            vr_end_frame(vr, false, false);
            if (sync_loss_seen) {
                if (!stopped || loss_ends != 1 || loss_acquires || vr_begin_frame(vr)) return false;
                puts("Controller session loss ended an empty frame without acquiring a swapchain image");
                return true;
            }
        }
        SDL_Delay(20);
    }
    return false;
}

#ifdef SVENVR_HAVE_WORLD
static bool check_gl_hands(SDL_Window *window, bool flashlight)
{
    VrSession vr = {0};
    VrStudioGl gl = {0};
    VrStudioFrame hands = {0};
    VrBoneMatrix left = {{{1,0,0,-12}, {0,0,-1,0}, {0,1,0,0}}};
    VrBoneMatrix right = {{{1,0,0,12}, {0,0,-1,0}, {0,1,0,0}}};
    bool ok = false;
    int depth_bits;
    float lens[3];
    bool right_mesh = flashlight ? vr_studio_append_flashlight(&hands, (float[3]){10, 0, 0},
        (float[3]){0, 0, 1}, (float[3]){0, 1, 0}, lens) : vr_studio_append_hand(&hands, false, &right);
    if (!right_mesh || !vr_studio_append_hand(&hands, true, &left) ||
        SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &depth_bits) || !depth_bits ||
        setenv("SVENVR_GRAPHICS", "opengl", 1) || !vr_session_create(&vr) ||
        vr.vulkan.binding.device || !begin_drawable_frame(&vr)) goto finish;
    int width, height;
    SDL_GL_GetDrawableSize(window, &width, &height);
    if (width != 96 || height != 80) goto finish;
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-25, 25, -14, 14, -50, 50);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(.125f, .25f, 0);
    glMatrixMode(GL_MODELVIEW);
    for (unsigned eye = 0; eye < 2; ++eye) {
        glLoadIdentity();
        glTranslatef(eye ? .6f : -.6f, 0, 0);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (eye) {
            glEnable(GL_DEPTH_TEST);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glBegin(GL_QUADS);
            glVertex3f(-25, -14, 40);
            glVertex3f(0, -14, 40);
            glVertex3f(0, 14, 40);
            glVertex3f(-25, 14, 40);
            glEnd();
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDisable(GL_DEPTH_TEST);
        }
        glActiveTexture(GL_TEXTURE1);
        glEnable(GL_TEXTURE_2D);
        float origin[] = {eye ? -.6f : .6f, 0, 50};
        if (!vr_studio_gl_draw(&gl, &hands, origin)) goto finish;
        GLint active_unit, matrix_mode;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active_unit);
        glGetIntegerv(GL_MATRIX_MODE, &matrix_mode);
        if (active_unit != GL_TEXTURE1 || matrix_mode != GL_MODELVIEW ||
            !glIsEnabled(GL_TEXTURE_2D) || glIsEnabled(GL_DEPTH_TEST)) goto finish;
        glDisable(GL_TEXTURE_2D);
        glActiveTexture(GL_TEXTURE0);
        float texture_matrix[16];
        glGetFloatv(GL_TEXTURE_MATRIX, texture_matrix);
        if (texture_matrix[12] != .125f || texture_matrix[13] != .25f) goto finish;
        unsigned char pixels[80][96][4];
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        unsigned visible[2] = {0};
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (pixels[y][x][0] || pixels[y][x][1] || pixels[y][x][2]) ++visible[x >= width / 2];
        if (visible[1] < 15 || (eye ? visible[0] != 0 : visible[0] < 15)) {
            fprintf(stderr, "Glove pixels in eye %u: left %u, right %u\n", eye, visible[0], visible[1]);
            goto finish;
        }
        if (!vr_capture(&vr, &vr.eyes[eye], 0, width, height)) goto finish;
    }
    ok = vr_end_frame(&vr, true, false) && glGetError() == GL_NO_ERROR;
finish:
    vr_studio_gl_destroy(&gl);
    vr_studio_frame_destroy(&hands);
    vr_session_destroy(&vr);
    if (ok) puts(flashlight ?
        "Submitted both OpenGL eyes with Sven's textured flashlight prop and verified world depth occlusion." :
        "Submitted both OpenGL eyes with textured gloves, verified world depth occlusion and restored GL state.");
    return ok;
}

/* The default layout keeps the HUD on the GPU and shows it to both eyes. */
static bool check_gl_head_hud(SDL_Window *window)
{
    VrSession vr = {0};
    bool ok = false;
    if (setenv("SVENVR_GRAPHICS", "opengl", 1) || unsetenv("SVENVR_HUD") || !vr_session_create(&vr) ||
        !vr.captured_hud || !vr.hud.swapchain || vr.gl_hud_pixels || vr.hud_wrist || vr.max_layers < 2) goto finish;
    int width, height;
    SDL_GL_GetDrawableSize(window, &width, &height);
    wrist_fixture = true;
    gl_hud_session = &vr;
    const unsigned layouts[] = {GlHudHead, GlHudBusy, GlHudHead};
    for (unsigned step = 0; step < sizeof(layouts)/sizeof(layouts[0]); ++step) {
        gl_hud_frame = layouts[step];
        if (!begin_drawable_frame(&vr)) goto finish;
        paint(width, height);
        if (!vr_capture(&vr, &vr.eyes[0], 0, width, height) ||
            !vr_capture(&vr, &vr.eyes[1], 0, width, height)) goto finish;
        gl_hud_pixels_ok = false;
        glMatrixMode(GL_PROJECTION);
        gl_hud_wait_busy = gl_hud_frame == GlHudBusy;
        bool captured = capture_hud_sample(&vr, width, height);
        GLint mode;
        GLboolean mask[4];
        glGetIntegerv(GL_MATRIX_MODE, &mode);
        glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        if (captured != (gl_hud_frame != GlHudBusy) || captured != gl_hud_pixels_ok || gl_hud_wait_busy ||
            mode != GL_PROJECTION || !mask[0] || !mask[3] || glIsEnabled(GL_BLEND) || glIsEnabled(GL_TEXTURE_2D)) {
            fprintf(stderr, "OpenGL HUD capture failed in step %u (captured %d, pixels %d)\n", step, captured, gl_hud_pixels_ok);
            goto finish;
        }
        gl_hud_verify_layout = true;
        bool submitted = vr_end_frame(&vr, true, false);
        gl_hud_verify_layout = false;
        if (!submitted || vr.stopping) goto finish;
    }
    ok = glGetError() == GL_NO_ERROR;
finish:
    gl_hud_wait_busy = false;
    gl_hud_session = NULL;
    vr_session_destroy(&vr);
    if (ok) puts("OpenGL stereo submitted one head-relative HUD for both eyes and kept it during a busy image wait.");
    return ok;
}

static bool check_gl_wrist_hud(SDL_Window *window)
{
    VrSession vr = {0};
    bool ok = false;
    if (setenv("SVENVR_GRAPHICS", "opengl", 1) || setenv("SVENVR_HUD", "wrist", 1) ||
        !vr_session_create(&vr) || !vr.gl_hud_pixels || !vr.hud_wrist || vr.max_layers < 4) goto finish;
    int width, height;
    SDL_GL_GetDrawableSize(window, &width, &height);
    wrist_fixture = true;
    gl_hud_session = &vr;
    const unsigned layouts[] = {GlHudWrist, GlHudBusy, GlHudHead, GlHudScope,
        GlHudWrist, GlHudHead, GlHudOff};
    for (unsigned step = 0; step < sizeof(layouts)/sizeof(layouts[0]); ++step) {
        gl_hud_frame = layouts[step];
        reject_hud = step == 4 ? XR_ERROR_LAYER_LIMIT_EXCEEDED : step == 5 ? XR_ERROR_LAYER_INVALID : XR_SUCCESS;
        if (!begin_drawable_frame(&vr)) goto finish;
        vr.hud_weapon_hand = 1;
        vr.focused = vr.position_tracked = true;
        vr.max_layers = step >= 4 || gl_hud_frame == GlHudWrist ? 4 : 2;
        for (unsigned hand = 0; hand < 2; ++hand) {
            vr.hands[hand] = (VrHand){.grip_valid = true, .aim_valid = true, .aim.orientation.w = 1,
                .grip.position = {hand ? .25f : -.25f, 1.25f, -.5f}};
        }
        paint(width, height);
        if (!vr_capture(&vr, &vr.eyes[0], 0, width, height) ||
            !vr_capture(&vr, &vr.eyes[1], 0, width, height)) goto finish;
        gl_hud_pixels_ok = false;
        if (step == 6) {
            if (!vr.hud_layer_unavailable) goto finish;
            vr.hud_ready = true; /* Even a stale ready flag cannot revive the rejected layer. */
        } else if (gl_hud_frame == GlHudBusy) {
            gl_hud_wait_busy = true;
            if (capture_hud_sample(&vr, width, height) || gl_hud_wait_busy ||
                !vr.hud.image_wait.pending || vr.stopping || gl_hud_acquires != 2) goto finish;
        } else {
            if (!capture_hud_sample(&vr, width, height) || !gl_hud_pixels_ok) goto finish;
            if (step == 2 && gl_hud_acquires != 2) goto finish;
        }
        if (gl_hud_frame == GlHudScope) {
            vr.scope_ready = vr_capture(&vr, &vr.scope, 0, width, height);
            if (!vr.scope_ready) goto finish;
        }
        gl_hud_verify_layout = true;
        bool submitted = vr_end_frame(&vr, true, false);
        gl_hud_verify_layout = false;
        if (submitted != (reject_hud == XR_SUCCESS) || vr.stopping) goto finish;
    }
    ok = glGetError() == GL_NO_ERROR;
finish:
    gl_hud_wait_busy = false;
    gl_hud_session = NULL;
    vr_session_destroy(&vr);
    if (ok) puts("OpenGL stereo submitted both wrist HUDs with bottom-left image rectangles, fell back to a head-relative HUD, and gave the scope priority.");
    return ok;
}
#endif

int main(int argc, char **argv)
{
    if (argc > 2) return 1;
#ifndef SVENVR_HAVE_WORLD
    if (argc > 1) return 1;
    (void)argv;
#endif
    const char *icd = getenv("VK_DRIVER_FILES");
    if (!getenv("SVENVR_TEST_OUTPUT") || !getenv("DISPLAY") || !icd || !strcmp(icd, "/dev/null") ||
        access("/dev/dri", F_OK) == 0 || access("/dev/nvidiactl", F_OK) == 0 ||
        access("/dev/kfd", F_OK) == 0) {
        fputs("Use the isolated runner with private X11 and software Vulkan.\n", stderr);
        return 1;
    }
    if (SDL_Init(SDL_INIT_VIDEO) < 0) return 2;
    if (SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8) != 0) return 2;
    const char *msaa = getenv("SVENVR_PROBE_MSAA");
    bool multisample = msaa != NULL;
    SDL_Window *window = SDL_CreateWindow("SvenVR Vulkan transport probe", 0, 0, 96, 80, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
    if (!context) {
        fprintf(stderr, "Could not create the software OpenGL window: %s\n", SDL_GetError());
        return 3;
    }
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    if (!renderer || !strstr(renderer, "llvmpipe")) return 4;
    if (setenv("SVENVR_GRAPHICS", "vulkan", 1) != 0 || setenv("SVENVR_STEREO", "1", 1) != 0) return 5;
#ifdef SVENVR_HAVE_WORLD
    if (setenv("SVENVR_VULKAN_WORLD", "1", 1) != 0) return 5;
    bool gl_hud = getenv("SVENVR_PROBE_GL_WRIST_HUD") != NULL;
    bool gl_head_hud = getenv("SVENVR_PROBE_GL_HUD") != NULL;
    bool gl_flashlight = getenv("SVENVR_PROBE_GL_FLASHLIGHT") != NULL;
    if (gl_hud || gl_head_hud || gl_flashlight || getenv("SVENVR_PROBE_GL_HANDS")) {
        bool ok = gl_head_hud ? check_gl_head_hud(window) : gl_hud ? check_gl_wrist_hud(window) : check_gl_hands(window, gl_flashlight);
        SDL_GL_DeleteContext(context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ok ? 0 : 13;
    }
#endif

    if (getenv("SVENVR_PROBE_GRAPHICS_FALLBACK")) {
        /* This fixture exercises ordinary Vulkan, then the OpenGL session. */
        if (setenv("SVENVR_FOVEATION_LEVEL", "0", 1) != 0) return 5;
        bool fallback = check_graphics_fallback(window);
        SDL_GL_DeleteContext(context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return fallback ? 0 : 11;
    }

    int status = 6;
    bool input_loss_fixture = getenv("SVENVR_PROBE_INPUT_SESSION_LOSS") != NULL;
    VrSession vr = {0};
    GLuint source = 0, source_color = 0;
    if (!vr_session_create(&vr) || !vr.vulkan.binding.device || !vr.scope.swapchain) goto done;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(vr.vulkan.binding.physicalDevice, &properties);
#ifdef SVENVR_HAVE_WORLD
    wrist_fixture = vr.hud_wrist;
#endif
    if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) goto done;
#ifdef SVENVR_HAVE_WORLD
    if (!check_deferred_ordinary_eyes(&vr)) goto done;
    VkCommandBuffer left_commands = vr.eyes[0].vk_upload.commands, right_commands = vr.eyes[1].vk_upload.commands;
#endif
    if (input_loss_fixture) {
        status = check_input_session_loss(&vr) ? 0 : 12;
        goto done;
    }
    vr.panel_layout = (VrPanelLayout){.width = 1.6f, .height = .9f, .distance = 2};
    unsigned stereo_frames = 0, panel_frames = 0;
    unsigned cinema_frames = 0;
    bool cinema_test = getenv("SVENVR_PROBE_CINEMA") != NULL && argc == 1 && !multisample;
    bool remote = getenv("SVENVR_PROBE_REMOTE_INPUT") != NULL;
    fail_profile_query = getenv("SVENVR_PROBE_PROFILE_RETRY") != NULL;
    const char *wave_side = getenv("SVENVR_TEST_WAVE_HAND");
    unsigned wave_hand = wave_side && !strcmp(wave_side, "left") ? 0 : 1;
    unsigned input_stage = remote ? 0 : RemoteInputComplete, attempts = remote ? 500 : 40;
    VrWeaponInput remote_weapon = {0};
    VrOneHandInput remote_solo = {0};
    float neutral_height = 0;
    int width, height;
    SDL_GL_GetDrawableSize(window, &width, &height);
    if (multisample) {
        glGenRenderbuffers(1, &source_color);
        glBindRenderbuffer(GL_RENDERBUFFER, source_color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4,
            !strcmp(msaa, "srgb") ? GL_SRGB8_ALPHA8 : GL_RGBA8, width, height);
        glGenFramebuffers(1, &source);
        glBindFramebuffer(GL_FRAMEBUFFER, source);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, source_color);
        GLint samples = 0;
        glGetIntegerv(GL_SAMPLES, &samples);
        if (samples != 4 || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto done;
        printf("OpenGL capture source uses %d samples\n", samples);
    }
    if (getenv("SVENVR_PROBE_SCOPE_MIRROR")) {
        status = check_scope_mirror(&vr, source, width, height) ? 0 : 17;
        goto cleanup;
    }
    for (unsigned attempt = 0; attempt < attempts && panel_frames < 2 && !vr.stopping; ++attempt) {
        if (!vr_begin_frame(&vr)) {
            SDL_Delay(20);
            continue;
        }
        if (!vr.render) {
            vr_end_frame(&vr, false, false);
            continue;
        }
        if (input_stage < RemoteInputComplete) {
            unsigned next_stage = check_remote_input(&vr, &remote_weapon, &remote_solo, input_stage, &neutral_height, wave_hand);
#ifdef SVENVR_HAVE_WORLD
            const char *pose_wave = getenv("SVENVR_PROBE_POSE_WAVE");
            if (pose_wave && input_stage != next_stage && (next_stage == RemoteAwaitPress ||
                    next_stage == RemoteAwaitReachLimit || next_stage == RemoteAwaitDropout ||
                    next_stage == RemoteAwaitRelease || next_stage == RemoteInputComplete) &&
                !record_remote_pose(&vr, pose_wave, next_stage)) {
                fputs("Could not record tracked grip pose for the stock relay.\n", stderr);
                vr_end_frame(&vr, false, false);
                goto done;
            }
#endif
            input_stage = next_stage;
            vr_end_frame(&vr, false, false);
            SDL_Delay(10);
            continue;
        }
        if (cinema_test && cinema_frames < 3) {
            bool passed = cinema_frames < 2 ? check_cinema_frame(&vr, width, height, cinema_frames == 0) :
                check_cinema_stereo(&vr, width, height);
            if (!passed) {
                fputs("Cinema fade or last-frame retention failed.\n", stderr);
                goto done;
            }
            if (++cinema_frames == 3) puts("Verified cinema fade, retained camera pixels and both captured eye fades");
            continue;
        }
#ifdef SVENVR_HAVE_WORLD
        if (argc == 2) {
            if (vr.max_layers >= 3 && !capture_hud_sample(&vr, width, height)) goto done;
            bool captures_fallback = getenv("SVENVR_PROBE_CAPTURED_SCOPE") ||
                getenv("SVENVR_PROBE_SCOPE_DRAW_FALLBACK") || getenv("SVENVR_PROBE_SCOPE_TARGET_RETRY") ||
                getenv("SVENVR_PROBE_MAP_RETRY");
            status = probe_bsp_draw(&vr, argv[1], width, height) &&
                (captures_fallback || check_native_capture_fallback(&vr, width, height)) ? 0 : 7;
            goto done;
        }
#endif
        paint(width, height);
        if (stereo_frames < 2) {
            vr.aim_dot[0] = (VrPanelHit){.u = .40f, .v = .75f, .inside = stereo_frames == 0};
            if (multisample) {
                glEnable(GL_SCISSOR_TEST);
                glScissor(0, 0, 1, 1);
            }
            bool eyes = vr_capture(&vr, &vr.eyes[0], source, width, height) &&
                vr_capture(&vr, &vr.eyes[1], source, width, height);
            if (multisample) {
                GLint read, draw;
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
                glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
                if (!glIsEnabled(GL_SCISSOR_TEST) || (GLuint)read != source || (GLuint)draw != source) goto done;
                glDisable(GL_SCISSOR_TEST);
            }
            eyes = vr_finish_readbacks(&vr) && eyes;
            if (!eyes || !aim_dot_pixel(&vr.eyes[0], stereo_frames == 0) || !aim_dot_pixel(&vr.eyes[1], false)) {
                fputs("Captured aim dot did not match the expected eye and position.\n", stderr);
                goto done;
            }
#ifdef SVENVR_HAVE_WORLD
            if ((stereo_frames == 0 || vr.max_layers >= 3) && !capture_hud_sample(&vr, width, height))
                goto done;
            if (wrist_fixture) {
                vr.hud_weapon_hand = 1;
                vr.position_tracked = true;
                XrVector3f head = vr.views[0].pose.position;
                for (unsigned hand = 0; hand < 2; ++hand) {
                    vr.hands[hand] = (VrHand){.grip_valid = true, .aim_valid = true, .aim.orientation.w = 1,
                        .grip.position = {head.x + (hand == 0 ? -.26f : .26f), head.y - .28f, head.z - .48f}};
                }
                if (!vr.hud_regions[VrHudStatus].extent.width || !vr.hud_regions[VrHudAmmo].extent.width)
                    goto done;
            }
#endif
            if (stereo_frames == 1) {
                glClearColor(0, 1, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
                if (!multisample) {
                    unsigned char pixel[4];
                    glReadPixels(width/2, height/2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
                    if (pixel[3] != 0) goto done;
                }
                vr.scope_ready = vr_capture(&vr, &vr.scope, source, width, height);
                vr_finish_readbacks(&vr);
                if (!vr.scope_ready) goto done;

                const unsigned char *pixels = vr.scope.vk_upload.pixels;
                const unsigned char *center = pixels + ((size_t)(vr.scope.height/2)*vr.scope.width + vr.scope.width/2)*4;
                const unsigned char *crosshair = center + 10*4;
                const unsigned char *surround = crosshair + (size_t)vr.scope.width*10*4;
                const unsigned char *ring = center + ((size_t)vr.scope.width*48/100)*4;
                if (pixels[0] || pixels[1] || pixels[2] || pixels[3] ||
                    ring[0] || ring[1] || ring[2] || ring[3] != 255 ||
                    center[0] < 230 || crosshair[0] < 230 || crosshair[1] < 230 ||
                    crosshair[2] < 230 || crosshair[3] != 255 ||
                    surround[1] != 255 || surround[0] || surround[3] != 255) {
                    fputs("Scope capture did not preserve the opaque scene, reticle, and ring inside transparent corners.\n", stderr);
                    goto done;
                }
                puts("Verified the scope's transparent corners, opaque scene and ring, and crosshair");
            }
            if (!vr_end_frame(&vr, eyes, false) ||
                !top_down_pixels(&vr.eyes[0]) || !top_down_pixels(&vr.eyes[1]))
                goto done;
            ++stereo_frames;
        } else {
            vr.keyboard.visible = panel_frames == 1;
            if (vr.keyboard.visible) {
                const XrVector3f head = vr.views[0].pose.position;
                vr_panel_anchor_update(&vr.panel_anchor, true,
                    (float[3]){head.x, head.y, head.z}, .2f, .2f);
                if (!vr.panel_anchor.active) goto done;
                vr.panel_pointer = (VrPanelHit){.u = .25f, .v = .96f, .valid = true, .inside = true};
            }
            bool panel = vr_capture(&vr, &vr.panel, source, width, height);
            if (!vr_end_frame(&vr, false, panel) ||
                !(vr.keyboard.visible ? keyboard_panel_pixels(&vr.panel) : top_down_pixels(&vr.panel))) goto done;
            ++panel_frames;
        }
    }
    if (stereo_frames == 2 && panel_frames == 2 && glGetError() == GL_NO_ERROR) {
        if (getenv("SVENVR_PROBE_SCOPE_FENCE_DEFERRAL") &&
            !scope_upload_deferral(&vr, source, width, height)) goto done;
#ifdef SVENVR_HAVE_WORLD
        if (getenv("SVENVR_PROBE_HUD_FENCE_DEFERRAL") &&
            !hud_upload_deferral(&vr, source, width, height)) goto done;
#endif
        printf("Submitted %u Vulkan stereo frames, one scope inset, and %u panels from OpenGL on %s\n",
            stereo_frames, panel_frames, properties.deviceName);
#ifdef SVENVR_HAVE_WORLD
        printf("Checked transparent gameplay HUD across %u redraws\n", redraw_calls);
#endif
        puts("Verified the aim dot appears only in the selected eye and clears on the next frame");
        status = 0;
    }

done:
#ifdef SVENVR_HAVE_WORLD
    if (!status && getenv("SVENVR_PROBE_DEPTH")) {
        bool reject = getenv("SVENVR_PROBE_REJECT_DEPTH") != NULL;
        if (reject ? probe_depth_creates != 2 || probe_depth_submissions : probe_depth_submissions < 2)
            status = 15;
        else puts(reject ? "Recovered color-only stereo after the right depth swapchain was refused" :
            "OpenXR accepted paired native color and depth before and after a depth wait timeout");
    }
    if (!status && !input_loss_fixture && (!vr.eyes[0].swapchain || !vr.eyes[1].swapchain ||
        vr.eyes[0].vk_upload.commands != left_commands || vr.eyes[1].vk_upload.commands != right_commands))
        status = 8;
    if (!status && !input_loss_fixture && wrist_fixture && !vr.reported_wrist_hud) status = 9;
    if (!status && !input_loss_fixture) puts("Ordinary eye swapchains reused both command slots");
#endif
    if (!status && !input_loss_fixture && getenv("SVENVR_PROBE_EYE_WAIT_RECOVERY") &&
        !eye_wait_recovery(&vr, source, width, height))
        status = 14;
    if (!status && !input_loss_fixture && getenv("SVENVR_PROBE_WEAPON_GRID") &&
        !check_weapon_grid(&vr, source, width, height))
        status = 16;
    if (!status && !input_loss_fixture && getenv("SVENVR_PROBE_SCOPE_UPLOAD_RECOVERY") &&
        !scope_upload_recovery(&vr, source, width, height))
        status = 13;
    if (!status && !input_loss_fixture && getenv("SVENVR_PROBE_RESTART") && !check_runtime_restart(&vr, source, width, height))
        status = 10;
cleanup:
    if (source) glDeleteFramebuffers(1, &source);
    if (source_color) glDeleteRenderbuffers(1, &source_color);
    vr_session_destroy(&vr);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
