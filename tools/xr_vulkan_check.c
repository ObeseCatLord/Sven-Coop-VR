#define _POSIX_C_SOURCE 200809L
#include "controls.h"
#include "xr_proc.h"
#include "vulkan_device.h"
#include "vulkan_foveation.h"
#include "xr_view_size.h"
#include "xr_swapchain.h"
#ifdef SVENVR_HAVE_WORLD
#include "vulkan_depth.h"
#include "vulkan_upload.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const VkExtent2D menu_extent = {1280, 720};
static const VkExtent2D scope_extent = {512, 512};
#ifdef SVENVR_HAVE_WORLD
static const VkExtent2D hud_extent = {960, 540};
#endif

static XrResult check_formats(XrSession session, VkFormat *format)
{
    uint32_t count = 0;
    XrResult result = xrEnumerateSwapchainFormats(session, 0, &count, NULL);
    if (result != XR_SUCCESS) return result;
    if (!count) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    int64_t *formats = calloc(count, sizeof(*formats));
    if (!formats) return XR_ERROR_OUT_OF_MEMORY;
    result = xrEnumerateSwapchainFormats(session, count, &count, formats);
    if (result == XR_SUCCESS) *format = vr_vulkan_color_format(formats, count);
    free(formats);
    if (result == XR_SUCCESS && *format == VK_FORMAT_UNDEFINED) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    return result;
}

static XrResult check_swapchain(XrSession session, VkFormat format, VkExtent2D extent, XrSwapchain *swapchain)
{
    const XrSwapchainCreateInfo info = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO,
        .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
            XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT,
        .format = format, .sampleCount = 1, .width = extent.width, .height = extent.height,
        .faceCount = 1, .arraySize = 1, .mipCount = 1};
    XrResult result = xrCreateSwapchain(session, &info, swapchain);
    if (result != XR_SUCCESS) return result;
    uint32_t count = 0;
    result = xrEnumerateSwapchainImages(*swapchain, 0, &count, NULL);
    return result == XR_SUCCESS && !count ? XR_ERROR_RUNTIME_FAILURE : result;
}

#ifdef SVENVR_HAVE_WORLD
typedef struct {
    VrVulkanAttachments attachments;
    VrVulkanEyeTargets targets;
    VrVulkanUpload upload;
} CheckTarget;

typedef struct {
    VrVulkanEye image;
    VrVulkanUpload upload;
} CheckPanel;

static bool read_color_images(VrVulkanEye *eye, XrSwapchain swapchain, VkFormat format, VkExtent2D extent)
{
    uint32_t count = 0;
    if (xrEnumerateSwapchainImages(swapchain, 0, &count, NULL) != XR_SUCCESS || !count) return false;
    XrSwapchainImageVulkanKHR *images = calloc(count, sizeof(*images));
    if (!images) return false;
    for (uint32_t i = 0; i < count; ++i) images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
    uint32_t written = 0;
    XrResult status = xrEnumerateSwapchainImages(swapchain, count, &written,
        (XrSwapchainImageBaseHeader *)images);
    if (status == XR_SUCCESS && written == count)
        eye->images = calloc(count, sizeof(*eye->images));
    if (eye->images) {
        for (uint32_t i = 0; i < count; ++i) eye->images[i].color = images[i].image;
        eye->handle = swapchain;
        eye->count = count;
        eye->extent = extent;
        eye->color_format = format;
    }
    free(images);
    return eye->images != NULL;
}

static VkResult prepare_target(CheckTarget *target, const VrVulkanDevice *device,
    const VrVulkanEye *eye, bool density)
{
    VkResult status = VK_ERROR_FORMAT_NOT_SUPPORTED;
    for (unsigned samples = vr_vulkan_msaa_setting(); samples; samples >>= 1) {
        status = vr_vulkan_render_targets_create(&target->targets, &target->attachments, device, eye, density, samples);
        if (status == VK_SUCCESS || status == VK_ERROR_DEVICE_LOST) break;
    }
    if (status == VK_SUCCESS)
        status = vr_vulkan_upload_create(&target->upload, device, eye->extent.width, eye->extent.height);
    return status;
}

static bool draw_color(CheckTarget *target, XrSwapchain swapchain, VkClearColorValue color)
{
    uint32_t image;
    XrResult status = vr_xr_wait_image(swapchain, 1000000000, &image);
    if (status != XR_SUCCESS) {
        fprintf(stderr, "Probe swapchain acquire or wait failed (OpenXR %d)\n", (int)status);
        return false;
    }

    VrVulkanUpload *upload = &target->upload;
    VkCommandBuffer commands = upload->commands;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VkResult vk = vkResetCommandBuffer(commands, 0);
    if (vk == VK_SUCCESS) vk = vkBeginCommandBuffer(commands, &begin);
    if (vk == VK_SUCCESS) {
        if (vr_vulkan_eye_begin(&target->targets, image, commands, color)) {
            vkCmdEndRenderPass(commands);
            vk = vkEndCommandBuffer(commands);
        } else vk = VK_ERROR_INITIALIZATION_FAILED;
    }
    if (vk == VK_SUCCESS) {
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1, .pCommandBuffers = &commands};
        vk = vkResetFences(upload->device, 1, &upload->fence);
        if (vk == VK_SUCCESS) vk = vkQueueSubmit(upload->queue, 1, &submit, upload->fence);
    }
    if (vk == VK_SUCCESS)
        vk = vkWaitForFences(upload->device, 1, &upload->fence, VK_TRUE, 2000000000);
    status = vr_xr_release_image(swapchain);
    if (vk != VK_SUCCESS || status != XR_SUCCESS)
        fprintf(stderr, "Probe eye render or release failed (Vulkan %d, OpenXR %d)\n", (int)vk, (int)status);
    return vk == VK_SUCCESS && status == XR_SUCCESS;
}

static XrSwapchainSubImage sub_image(const VrVulkanEye *eye)
{
    return (XrSwapchainSubImage){.swapchain = eye->handle,
        .imageRect.extent = {(int32_t)eye->extent.width, (int32_t)eye->extent.height}};
}

static VkResult prepare_panel(CheckPanel *panel, const VrVulkanDevice *device,
    XrSwapchain swapchain, VkFormat format, VkExtent2D size, bool hud)
{
    if (!read_color_images(&panel->image, swapchain, format, size)) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult vk = vr_vulkan_upload_create(&panel->upload, device, size.width, size.height);
    if (vk == VK_SUCCESS) vk = vr_vulkan_upload_stage(&panel->upload, device->binding.physicalDevice);
    if (vk != VK_SUCCESS) return vk;
    uint32_t *pixels = panel->upload.pixels;
    for (uint32_t y = 0; y < size.height; ++y)
        for (uint32_t x = 0; x < size.width; ++x) {
            bool marker = y >= size.height / 2 && y < size.height * 5 / 8 && x < size.width / 4;
            pixels[(size_t)y * size.width + x] = hud ? (marker ? UINT32_C(0xffffffff) : 0) : UINT32_C(0xff303030);
        }
    return VK_SUCCESS;
}

static void free_panel(CheckPanel *panel)
{
    vr_vulkan_upload_destroy(&panel->upload);
    free(panel->image.images);
}

static bool upload_panel(CheckPanel *panel)
{
    const VrVulkanEye *image = &panel->image;
    uint32_t index;
    XrResult status = vr_xr_wait_image(image->handle, VrSwapchainWaitNs, &index);
    if (status != XR_SUCCESS) {
        fprintf(stderr, "Probe panel swapchain acquire or wait failed (OpenXR %d)\n", (int)status);
        return false;
    }
    VkResult vk = index < image->count ? vr_vulkan_upload_submit(&panel->upload, image->images[index].color) :
        VK_ERROR_INITIALIZATION_FAILED;
    status = vr_xr_release_image(image->handle);
    if (vk != VK_SUCCESS || status != XR_SUCCESS)
        fprintf(stderr, "Probe panel transfer or release failed (Vulkan %d, OpenXR %d)\n", (int)vk, (int)status);
    return vk == VK_SUCCESS && status == XR_SUCCESS;
}

typedef struct {
    VrHand hands[2];
    char profiles[2][XR_MAX_PATH_LENGTH];
    XrResult result;
} ControllerSample;

static bool sample_controllers(ControllerSample *sample, VrControls *controls, XrInstance instance,
    XrSession session, XrSpace local, XrTime time, bool native_frame)
{
    memset(sample, 0, sizeof(*sample));
    sample->result = vr_controls_read(controls, session, local, time, sample->hands);
    if (sample->result != XR_SUCCESS) return false;
    bool ready = true;
    for (unsigned i = 0; i < 2; ++i) {
        XrInteractionProfileState current = {.type = XR_TYPE_INTERACTION_PROFILE_STATE};
        uint32_t written = 0;
        XrResult result = xrGetCurrentInteractionProfile(session, controls->hands[i], &current);
        if (result == XR_SUCCESS && current.interactionProfile != XR_NULL_PATH)
            result = xrPathToString(instance, current.interactionProfile, sizeof(sample->profiles[i]),
                &written, sample->profiles[i]);
        if (vr_xr_session_lost(result)) {
            sample->result = result;
            return false;
        }
        if (result != XR_SUCCESS) sample->profiles[i][0] = 0;
        ready = ready && sample->profiles[i][0] && sample->hands[i].aim_valid && sample->hands[i].grip_valid &&
            (!native_frame || !strcmp(sample->profiles[i], SVENVR_FRAME_PROFILE));
    }
    return ready;
}

static void print_controllers(FILE *out, const ControllerSample *sample)
{
    const char *const names[2] = {"Left", "Right"};
    for (unsigned i = 0; i < 2; ++i) {
        const VrHand *hand = &sample->hands[i];
        const char *profile = sample->profiles[i][0] ? sample->profiles[i] : "unavailable";
        fprintf(out, "%s controller %s, aim %s, grip %s\n", names[i], profile,
            hand->aim_valid ? "tracked" : "unavailable", hand->grip_valid ? "tracked" : "unavailable");
    }
}

typedef struct {
    const char *name;
    XrActionType type;
    bool frame_required;
} ProbeBinding;

static const ProbeBinding probe_bindings[VR_ACTION_COUNT] = {
    [VR_GRIP] = {"Grip pose", XR_ACTION_TYPE_POSE_INPUT},
    [VR_AIM] = {"Aim pose", XR_ACTION_TYPE_POSE_INPUT},
    [VR_TRIGGER] = {"Trigger", XR_ACTION_TYPE_FLOAT_INPUT, true},
    [VR_SQUEEZE] = {"Squeeze", XR_ACTION_TYPE_FLOAT_INPUT, true},
    [VR_STICK] = {"Movement axis", XR_ACTION_TYPE_VECTOR2F_INPUT, true},
    [VR_STICK_CLICK] = {"Stick click", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_PRIMARY] = {"First button", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_SECONDARY] = {"Second button", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_MENU] = {"Menu", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_BUMPER] = {"Bumper", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_HAPTIC] = {"Haptics", XR_ACTION_TYPE_VIBRATION_OUTPUT},
    [VR_SQUEEZE_CLICK] = {"Grip click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_TRIGGER_CLICK] = {"Trigger click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_TRACKPAD_TOUCH] = {"Trackpad touch", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_PAD_POSITION] = {"Separate trackpad", XR_ACTION_TYPE_VECTOR2F_INPUT},
    [VR_PAD_CLICK] = {"Trackpad click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_KEYBOARD] = {"Keyboard", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_SCOREBOARD] = {"Scoreboard", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
};

static bool frame_input_active(XrSession session, const XrActionStateGetInfo *action, XrActionType type)
{
    if (type == XR_ACTION_TYPE_FLOAT_INPUT) {
        XrActionStateFloat state = {.type = XR_TYPE_ACTION_STATE_FLOAT};
        return xrGetActionStateFloat(session, action, &state) == XR_SUCCESS && state.isActive;
    }
    if (type == XR_ACTION_TYPE_VECTOR2F_INPUT) {
        XrActionStateVector2f state = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
        return xrGetActionStateVector2f(session, action, &state) == XR_SUCCESS && state.isActive;
    }
    XrActionStateBoolean state = {.type = XR_TYPE_ACTION_STATE_BOOLEAN};
    return xrGetActionStateBoolean(session, action, &state) == XR_SUCCESS && state.isActive;
}

static bool check_frame_bindings(XrSession session, const VrControls *controls)
{
    bool ready = true;
    for (unsigned i = 0; i < VR_ACTION_COUNT; ++i) {
        const ProbeBinding *binding = &probe_bindings[i];
        if (!binding->frame_required) continue;
        for (unsigned hand = 0; hand < 2; ++hand) {
            XrActionStateGetInfo action = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
                .action = controls->actions[i], .subactionPath = controls->hands[hand]};
            if (frame_input_active(session, &action, binding->type)) continue;
            fprintf(stderr, "%s controller has no active %s binding.\n",
                hand ? "Right" : "Left", binding->name);
            ready = false;
        }
    }
    return ready;
}

static void print_bound_sources(XrSession session, const VrControls *controls)
{
    puts("Runtime controller bindings:");
    for (unsigned i = 0; i < VR_ACTION_COUNT; ++i) {
        XrBoundSourcesForActionEnumerateInfo info = {.type = XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO,
            .action = controls->actions[i]};
        uint32_t count = 0;
        XrResult result = xrEnumerateBoundSourcesForAction(session, &info, 0, &count, NULL);
        const char *name = probe_bindings[i].name;
        if (XR_FAILED(result)) {
            printf("  %s: query failed (OpenXR %d)\n", name, (int)result);
            continue;
        }
        if (!count) {
            printf("  %s: unbound\n", name);
            continue;
        }
        XrPath *sources = calloc(count, sizeof(*sources));
        if (!sources) {
            printf("  %s: unable to list %u bound sources\n", name, count);
            continue;
        }
        result = xrEnumerateBoundSourcesForAction(session, &info, count, &count, sources);
        if (XR_SUCCEEDED(result)) {
            for (uint32_t j = 0; j < count; ++j) {
                XrInputSourceLocalizedNameGetInfo label = {.type = XR_TYPE_INPUT_SOURCE_LOCALIZED_NAME_GET_INFO,
                    .sourcePath = sources[j], .whichComponents = XR_INPUT_SOURCE_LOCALIZED_NAME_USER_PATH_BIT |
                        XR_INPUT_SOURCE_LOCALIZED_NAME_COMPONENT_BIT};
                char localized[XR_MAX_PATH_LENGTH];
                uint32_t length = 0;
                result = xrGetInputSourceLocalizedName(session, &label, sizeof(localized), &length, localized);
                printf("  %s: %s\n", name,
                    XR_SUCCEEDED(result) && length > 1 && length <= sizeof(localized) && !localized[length - 1]
                        ? localized : "(bound, name unavailable)");
            }
        } else printf("  %s: source list failed (OpenXR %d)\n", name, (int)result);
        free(sources);
    }
}

static bool submit_probe_frames(XrInstance instance, XrSession session, XrSpace local, XrSpace head,
    const VrVulkanEye eyes[3], CheckTarget targets[3], CheckPanel *menu, CheckPanel *hud, uint32_t max_layers,
    const VrFoveation *profile, bool require_eye_tracking, VrControls *controls)
{
    bool running = false, focused = false, submitted_stereo = false, submitted_menu = false;
    bool submitted_eye_tracking = false, submitted_hud = false;
    ControllerSample sample = {0};
    if (controls) puts("Wake the headset and hold both controllers where they can be tracked.");
    if (require_eye_tracking) puts("Wear the headset and look into the display while the probe waits for valid gaze.");
    /* The headset can need time to wake up before the runtime asks us to render. */
    const unsigned attempts = controls || require_eye_tracking ? 1200 : 400;
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        XrEventDataBuffer event = {.type = XR_TYPE_EVENT_DATA_BUFFER};
        XrResult status;
        while ((status = xrPollEvent(instance, &event)) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return false;
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                const XrEventDataSessionStateChanged *change = (const void *)&event;
                if (change->session != session) {
                    event = (XrEventDataBuffer){.type = XR_TYPE_EVENT_DATA_BUFFER};
                    continue;
                }
                focused = change->state == XR_SESSION_STATE_FOCUSED;
                if (change->state == XR_SESSION_STATE_STOPPING || change->state == XR_SESSION_STATE_EXITING ||
                    change->state == XR_SESSION_STATE_LOSS_PENDING)
                    return false;
                if (change->state == XR_SESSION_STATE_READY && !running) {
                    const XrSessionBeginInfo begin = {.type = XR_TYPE_SESSION_BEGIN_INFO,
                        .primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                    if (xrBeginSession(session, &begin) != XR_SUCCESS) return false;
                    running = true;
                }
            }
            event = (XrEventDataBuffer){.type = XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (status != XR_EVENT_UNAVAILABLE) return false;
        if (!running) {
#ifdef _WIN32
            Sleep(20);
#else
            nanosleep(&(const struct timespec){.tv_nsec = 20000000}, NULL);
#endif
            continue;
        }

        XrFrameWaitInfo wait = {.type = XR_TYPE_FRAME_WAIT_INFO};
        XrFrameState frame = {.type = XR_TYPE_FRAME_STATE};
        XrFrameBeginInfo begin = {.type = XR_TYPE_FRAME_BEGIN_INFO};
        status = xrWaitFrame(session, &wait, &frame);
        if (status != XR_SUCCESS) {
            fprintf(stderr, "Probe xrWaitFrame stopped (OpenXR %d)\n", (int)status);
            return false;
        }
        status = xrBeginFrame(session, &begin);
        XrFrameEndInfo end = {.type = XR_TYPE_FRAME_END_INFO, .displayTime = frame.predictedDisplayTime,
            .environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE};
        if (status != XR_SUCCESS && status != XR_FRAME_DISCARDED) {
            if (status == XR_SESSION_LOSS_PENDING) xrEndFrame(session, &end);
            fprintf(stderr, "Probe xrBeginFrame stopped (OpenXR %d)\n", (int)status);
            return false;
        }
        XrViewLocateInfo locate = {.type = XR_TYPE_VIEW_LOCATE_INFO, .space = local,
            .displayTime = frame.predictedDisplayTime, .viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
        XrViewState view_state = {.type = XR_TYPE_VIEW_STATE};
        XrView views[2] = {{.type = XR_TYPE_VIEW}, {.type = XR_TYPE_VIEW}};
        uint32_t count = 0;
        const XrViewStateFlags valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
        bool drawable = status == XR_SUCCESS && frame.shouldRender;
        if (drawable) {
            status = xrLocateViews(session, &locate, &view_state, 2, &count, views);
            if (vr_xr_session_lost(status)) {
                xrEndFrame(session, &end);
                fprintf(stderr, "Probe xrLocateViews stopped (OpenXR %d)\n", (int)status);
                return false;
            }
            drawable = status == XR_SUCCESS && count == 2 && (view_state.viewStateFlags & valid) == valid;
        }
        if (!drawable) {
            if (xrEndFrame(session, &end) != XR_SUCCESS) return false;
            continue;
        }

        bool controls_ready = !controls || (focused &&
            sample_controllers(&sample, controls, instance, session, local, frame.predictedDisplayTime, profile != NULL));
        if (vr_xr_session_lost(sample.result)) {
            fprintf(stderr, "Probe controller input stopped (OpenXR %d)\n", (int)sample.result);
            xrEndFrame(session, &end);
            return false;
        }
        bool draw_scope = !submitted_stereo || (require_eye_tracking && !submitted_eye_tracking);
        /* Match gameplay's scope priority at a two-layer limit. Test the
           HUD on its own stereo frame when it cannot accompany the scope. */
        bool draw_stereo = draw_scope || !submitted_hud;
        bool show_hud = draw_stereo && (!draw_scope || max_layers >= 3);
        bool tracked = false, drawn;
        if (draw_stereo) {
            const XrSwapchain foveated[2] = {eyes[0].handle, eyes[1].handle};
            XrResult update = profile ? vr_foveation_prepare_frame(profile, session, foveated, &tracked) : XR_SUCCESS;
            if (update != XR_SUCCESS) fprintf(stderr, "Probe foveation update failed (OpenXR %d)\n", (int)update);
            drawn = update == XR_SUCCESS &&
                draw_color(&targets[0], eyes[0].handle, (VkClearColorValue){.float32 = {.04f,.10f,.16f,1}}) &&
                draw_color(&targets[1], eyes[1].handle, (VkClearColorValue){.float32 = {.04f,.10f,.16f,1}}) &&
                (submitted_stereo || draw_color(&targets[2], eyes[2].handle,
                    (VkClearColorValue){.float32 = {.10f,.20f,.32f,1}})) &&
                (!show_hud || submitted_hud || upload_panel(hud));
        } else drawn = submitted_menu || upload_panel(menu);

        XrCompositionLayerProjectionView projection_views[2];
        for (unsigned i = 0; i < 2; ++i)
            projection_views[i] = (XrCompositionLayerProjectionView){.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW,
                .pose = views[i].pose, .fov = views[i].fov, .subImage = sub_image(&eyes[i])};
        XrCompositionLayerProjection projection = {.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION,
            .space = local, .viewCount = 2, .views = projection_views};
        XrCompositionLayerQuad scope = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = head,
            .layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
            .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = sub_image(&eyes[2]),
            .pose = {.orientation = {.w = 1}, .position = {.z = -1}}, .size = {.width = .25f, .height = .25f}};
        XrCompositionLayerQuad panel = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = head,
            .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = sub_image(&menu->image),
            .pose = {.orientation = {.w = 1}, .position = {.z = -2}},
            .size = {.width = 2, .height = 2.f * menu->image.extent.height / menu->image.extent.width}};
        XrCompositionLayerQuad hud_quad = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = head,
            .layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
            .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = sub_image(&hud->image),
            .pose = {.orientation = {.w = 1}, .position = {.y = -.20f, .z = -1.65f}},
            .size = {.width = 1.25f, .height = 1.25f * hud->image.extent.height / hud->image.extent.width}};
        const XrCompositionLayerBaseHeader *layers[3] = {draw_stereo ? (const void *)&projection : (const void *)&panel};
        uint32_t layer_count = 1;
        if (show_hud) layers[layer_count++] = (const void *)&hud_quad;
        if (draw_scope) layers[layer_count++] = (const void *)&scope;
        end.layers = drawn ? layers : NULL;
        end.layerCount = drawn ? layer_count : 0;
        status = xrEndFrame(session, &end);
        if (status != XR_SUCCESS)
            fprintf(stderr, "Probe %s xrEndFrame failed (OpenXR %d)\n",
                draw_stereo ? "stereo" : "menu", (int)status);
        if (!drawn || status != XR_SUCCESS) return false;
        if (draw_stereo) {
            if (draw_scope && (!submitted_stereo || tracked))
                printf("Submitted stereo and scope frame (%s)\n",
                    profile ? (tracked ? "eye-tracked foveation" : "fixed foveation") : "ordinary Vulkan");
            if (show_hud && !submitted_hud) puts(draw_scope ? "Submitted alpha HUD alongside stereo and scope" :
                "Submitted alpha HUD alongside stereo on a separate frame (two-layer limit)");
            submitted_stereo |= draw_scope;
            submitted_eye_tracking |= draw_scope && tracked;
            submitted_hud |= show_hud;
            continue;
        }
        if (!submitted_menu) {
            puts("Submitted floating menu frame (Vulkan transfer)");
            submitted_menu = true;
        }
        if (controls_ready) {
            if (!controls) return true;
            print_controllers(stdout, &sample);
            print_bound_sources(session, controls);
            return !profile || check_frame_bindings(session, controls);
        }
    }
    if (require_eye_tracking && submitted_stereo && !submitted_eye_tracking) {
        fputs("Fixed foveation submitted, but no frame with valid gaze and eye-tracked foveation completed.\n", stderr);
    } else if (controls && submitted_menu) {
        fputs(profile ? "Both hands must track on the native Steam Frame controller profile.\n" :
            "Both controllers must report aim and grip tracking in the same frame.\n", stderr);
        print_controllers(stderr, &sample);
    } else if (submitted_stereo && !submitted_hud) {
        fputs("No renderable stereo frame arrived for the alpha HUD check.\n", stderr);
    } else if (submitted_stereo) {
        fputs("No renderable floating menu frame arrived. Wake the headset and run the check again.\n", stderr);
    } else {
        fputs("No renderable OpenXR frame arrived. Wake the headset and run the check again.\n", stderr);
    }
    return false;
}

static bool check_frame_submission(XrInstance instance, XrSystemId system, XrSession session,
    VrVulkanDevice *device, VkFormat format, const VkExtent2D extents[2], const XrSwapchain swapchains[5],
    uint32_t max_layers, bool density, bool eye_tracking, bool require_eye_tracking, XrFoveationLevelFB strength, VrControls *controls)
{
    VrFoveation profile = {0};
    VrVulkanEye eyes[3] = {0};
    CheckTarget targets[3] = {0};
    CheckPanel menu = {0}, hud = {0};
    XrSpace local = XR_NULL_HANDLE, head = XR_NULL_HANDLE;
    bool ok = false;
    if (density) {
        XrResult status = vr_vulkan_foveated_pair_open(eyes, &profile, instance, system, session,
            format, extents, device, eye_tracking, strength);
        if (status != XR_SUCCESS) {
            fprintf(stderr, "Foveated eye swapchain setup failed (OpenXR %d)\n", (int)status);
            goto done;
        }
    } else {
        for (unsigned i = 0; i < 2; ++i)
            if (!read_color_images(&eyes[i], swapchains[i], format, extents[i])) goto done;
    }
    if (require_eye_tracking && !profile.eye_tracked) {
        fputs("The runtime did not create an eye-tracked foveation profile for this headset.\n", stderr);
        goto done;
    }
    if (!read_color_images(&eyes[2], swapchains[3], format, scope_extent)) goto done;
    VkResult panel_result = prepare_panel(&menu, device, swapchains[2], format, menu_extent, false);
    if (panel_result == VK_SUCCESS)
        panel_result = prepare_panel(&hud, device, swapchains[4], format, hud_extent, true);
    if (panel_result != VK_SUCCESS) {
        fprintf(stderr, "Probe menu or HUD transfer setup failed (Vulkan %d)\n", (int)panel_result);
        goto done;
    }
    for (unsigned i = 0; i < 3; ++i) {
        VkResult vk = prepare_target(&targets[i], device, &eyes[i], density && i < 2);
        if (vk != VK_SUCCESS) {
            fprintf(stderr, "Probe framebuffer or command setup failed (Vulkan %d)\n", (int)vk);
            goto done;
        }
    }
    printf("Framebuffer samples: left %ux, right %ux, scope %ux\n",
        targets[0].targets.samples, targets[1].targets.samples, targets[2].targets.samples);
    if (density)
        printf("Foveated eye framebuffers: %s images, fixed profile, density maps and depth ready%s\n",
            eyes[0].subsampled ? "subsampled" : "non-subsampled",
            profile.eye_tracked ? "; eye tracking will be tested in-frame" : "");
    XrReferenceSpaceCreateInfo create = {.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO,
        .referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL, .poseInReferenceSpace.orientation.w = 1};
    XrResult status = xrCreateReferenceSpace(session, &create, &local);
    if (status == XR_SUCCESS) {
        create.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        status = xrCreateReferenceSpace(session, &create, &head);
    }
    if (status != XR_SUCCESS) fprintf(stderr, "Probe reference space setup failed (OpenXR %d)\n", (int)status);
    else ok = submit_probe_frames(instance, session, local, head, eyes, targets, &menu, &hud,
        max_layers, density ? &profile : NULL, require_eye_tracking, controls);
done:
    vkDeviceWaitIdle(device->binding.device);
    if (head) xrDestroySpace(head);
    if (local) xrDestroySpace(local);
    for (unsigned i = 0; i < 3; ++i) {
        vr_vulkan_upload_destroy(&targets[i].upload);
        vr_vulkan_render_targets_destroy(&targets[i].targets, &targets[i].attachments);
        if (density && i < 2) vr_vulkan_eye_destroy(&eyes[i]);
        else free(eyes[i].images);
    }
    free_panel(&hud);
    free_panel(&menu);
    vr_foveation_destroy(&profile);
    return ok;
}
#endif

bool check_vulkan(XrInstance instance, XrSystemId system, bool require_frame, bool submit_frame, bool require_eye_tracking,
    VrFoveationExtensions foveation, XrFoveationLevelFB strength, VrControls *controls)
{
#ifndef SVENVR_HAVE_WORLD
    (void)require_eye_tracking;
    (void)strength;
    if (submit_frame) {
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
    if (result != XR_SUCCESS) goto done;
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
    if (result != XR_SUCCESS) goto done;
    if (controls) {
        stage = "OpenXR controller action attachment";
        result = vr_controls_attach(controls, session);
        if (result != XR_SUCCESS) goto done;
    }
    stage = "OpenXR RGBA8/BGRA8 swapchain selection";
    VkFormat format = VK_FORMAT_UNDEFINED;
    result = check_formats(session, &format);
    if (result != XR_SUCCESS) goto done;

    XrViewConfigurationView views[2] = {{.type = XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                        {.type = XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    uint32_t count = 0;
    stage = "OpenXR stereo view sizing";
    result = xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        2, &count, views);
    if (result != XR_SUCCESS) goto done;
    if (count != 2) {
        result = XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
        goto done;
    }

    XrSystemProperties limits = {.type = XR_TYPE_SYSTEM_PROPERTIES};
    result = xrGetSystemProperties(instance, system, &limits);
    if (result != XR_SUCCESS) goto done;
    XrExtent2Di eye_sizes[2];
    if (!vr_xr_eye_sizes(views, &limits.graphicsProperties, getenv(VR_EYE_SCALE_ENV), eye_sizes)) {
        result = XR_ERROR_RUNTIME_FAILURE;
        goto done;
    }
    printf("Eye targets: left %dx%d, right %dx%d\n",
        eye_sizes[0].width, eye_sizes[0].height, eye_sizes[1].width, eye_sizes[1].height);
    VkExtent2D extents[2];
    for (unsigned i = 0; i < 2; ++i) {
        extents[i] = (VkExtent2D){eye_sizes[i].width, eye_sizes[i].height};
        if (require_frame) continue;
        stage = i ? "right Vulkan eye swapchain" : "left Vulkan eye swapchain";
        result = check_swapchain(session, format, extents[i], &swapchains[i]);
        if (result != XR_SUCCESS) goto done;
    }
    stage = "Vulkan menu swapchain";
    result = check_swapchain(session, format, menu_extent, &swapchains[2]);
    if (result != XR_SUCCESS) goto done;
    stage = "Vulkan scope swapchain";
    result = check_swapchain(session, format, scope_extent, &swapchains[3]);
    if (result != XR_SUCCESS) goto done;
    puts(require_frame ? "Vulkan menu and scope swapchains: ready" :
        "Vulkan eye, menu and scope swapchains: ready");

    ready = true;
#ifdef SVENVR_HAVE_WORLD
    if (submit_frame) {
        stage = "Vulkan HUD swapchain";
        result = check_swapchain(session, format, hud_extent, &swapchains[4]);
        ready = result == XR_SUCCESS;
    }
    if (ready && submit_frame)
        ready = check_frame_submission(instance, system, session, &device, format, extents,
            swapchains, limits.graphicsProperties.maxLayerCount, require_frame, foveation.eye_tracked,
            require_eye_tracking, strength, controls);
#endif
done:
    if (result != XR_SUCCESS) fprintf(stderr, "%s failed (OpenXR %d, Vulkan %d)\n", stage, (int)result, (int)vk);
    for (unsigned i = 0; i < sizeof(swapchains)/sizeof(*swapchains); ++i)
        if (swapchains[i]) xrDestroySwapchain(swapchains[i]);
    if (controls) {
        for (unsigned i = 0; i < 2; ++i) {
            if (controls->aim[i]) xrDestroySpace(controls->aim[i]);
            if (controls->grip[i]) xrDestroySpace(controls->grip[i]);
        }
    }
    if (session) xrDestroySession(session);
    vr_vulkan_device_destroy(&device);
    return ready;
}
