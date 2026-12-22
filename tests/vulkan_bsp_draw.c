#include "game_files.h"
#include "controls.h"
#include "vulkan_scene.h"
#include "vulkan_scope_pixels.h"
#include "bsp_world.h"
#include "locomotion.h"
#include "world_camera.h"
#include "studio_reference.h"
#include <GL/gl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern XrSwapchain probe_late_eye;
extern unsigned probe_late_eye_acquires, probe_late_eye_waits, probe_late_eye_releases;

static bool load_studio_pose(VrStudioFrame *frame, const char *path, const float position[3], float yaw,
    uint32_t colors, unsigned mode, int amount)
{
    const float origin[] = {position[0] + cosf(yaw)*96, position[1] + sinf(yaw)*96, position[2] - 24};
    StudioReference reference;
    if (!studio_reference_load(&reference, path, origin)) return false;
    bool loaded = true;
    const VrStudioSkin *skin = vr_studio_skin_decode(frame, reference.data, reference.length);
    for (unsigned i = 0; i < reference.parts && loaded; ++i) {
        const void *model = vr_studio_body_model(reference.data, reference.length, i, 0);
        loaded = model && vr_studio_append(frame, reference.data, reference.length, model,
            reference.bones, reference.count, skin, 0, colors);
    }
    free(reference.data);
    vr_studio_mark_entity(frame, 0, mode, amount, false);
    return loaded && frame->count > 0;
}

static bool has_textured_pose(const VrStudioFrame *studio)
{
    unsigned textured = 0, chrome = 0, recolored = 0;
    for (unsigned i = 0; i < studio->count; ++i) {
        const VrWorldVertex *vertex = &studio->vertices[i];
        if (vertex->tile[2] < 0) {
            ++textured;
            chrome += vertex->light_styles[3] != 0;
            const uint32_t remapped = VrStudioRemapTexture | VrStudioRemapColors;
            recolored += (vertex->animation & remapped) == remapped;
        }
    }
    if (chrome) printf("Studio reference pose has %u chrome vertices\n", chrome);
    if (recolored) printf("Studio reference pose has %u player-color vertices\n", recolored);
    return textured != 0;
}

static void world_axis(float out[3], XrVector3f vector, float yaw, float pitch)
{
    float sine = sinf(yaw), cosine = cosf(yaw);
    float horizontal = vector.z*cosf(pitch) - vector.y*sinf(pitch);
    out[0] = -horizontal*cosine + vector.x*sine;
    out[1] = -horizontal*sine - vector.x*cosine;
    out[2] = vector.y*cosf(pitch) + vector.z*sinf(pitch);
}

static const char *transient_beam_model(int index)
{
    if (index == 1) return getenv("SVENVR_PROBE_TEMP_BEAM");
    if (index == 2) return getenv("SVENVR_PROBE_CIRCLE_BEAM");
    return index == 3 ? getenv("SVENVR_PROBE_BEAM_TRAIL") : NULL;
}

static bool capture_test_lens(VrSession *vr, int width, int height)
{
    glClearColor(.6f, .2f, .1f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    vr->scope_ready = vr_capture(vr, &vr->scope, 0, width, height);
    vr_finish_readbacks(vr);
    const unsigned char *pixels = vr->scope.vk_upload.pixels;
    if (!vr->scope_ready || !pixels) return false;
    size_t center = ((size_t)(vr->scope.height/2)*vr->scope.width + vr->scope.width/2)*4;
    return !pixels[3] && pixels[center+3] == 255;
}

extern VkCommandBuffer probe_fail_view_begin;
extern unsigned probe_view_begin_failures;
extern VkFence probe_defer_eye_fence, defer_scope_fence;
extern unsigned blocking_deferrals, probe_frame_layers;
extern bool probe_frame_stereo;
extern XrCompositionLayerProjectionView probe_projection[2];
extern XrSwapchain probe_monitored_eyes[2];
extern unsigned probe_eye_deferrals, probe_eye_acquires;
extern bool probe_reject_framebuffer;
extern unsigned probe_rejected_framebuffers;
extern VkCommandBuffer probe_fail_view_submit;
extern unsigned probe_view_submit_failures;
extern XrSwapchain probe_submit_images[2];
extern unsigned probe_submit_releases;

static bool check_submit_recovery(VrSession *vr, const float matrices[2][16], const float origins[2][3],
    const float zoom[16], const float scope_origin[3], int width, int height, bool scope)
{
    if (!vr_begin_frame(vr)) return false;
    unsigned failures = probe_view_submit_failures;
    unsigned releases = probe_submit_releases;
    VrImage *failed_image = scope ? &vr->scope : &vr->eyes[1];
    probe_submit_images[0] = scope ? vr->scope.swapchain : vr->eyes[0].swapchain;
    probe_submit_images[1] = scope ? XR_NULL_HANDLE : vr->eyes[1].swapchain;
    probe_fail_view_submit = failed_image->vk_upload.commands;
    bool stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        zoom, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    probe_fail_view_submit = VK_NULL_HANDLE;
    probe_submit_images[0] = probe_submit_images[1] = XR_NULL_HANDLE;
    if (stereo != scope || vr->scope_ready || vr->stopping || failed_image->vk_upload.pending ||
        probe_view_submit_failures != failures + 1 || probe_submit_releases != releases + (scope ? 1 : 2))
        return false;
    bool panel = !scope && vr_capture(vr, &vr->panel, 0, width, height);
    if (!vr_end_frame(vr, stereo, panel) || !vr_begin_frame(vr)) return false;
    stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        zoom, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    bool recovered = stereo && vr->scope_ready;
    if (!vr_end_frame(vr, stereo, false) || !recovered || vr->stopping) return false;
    puts(scope ? "Released the failed scope image, preserved stereo, and recovered the scope" :
        "Released both eyes after a right-eye submission failure, submitted the panel, and recovered stereo and scope");
    return true;
}

static bool check_eye_target_recovery(VrSession *vr, const char *path, const float matrices[2][16],
    const float origins[2][3], const float zoom[16], const float scope_origin[3], int width, int height)
{
    struct VrVulkanScene *scene = vr->native_scene;
    if (!vr->eyes[1].vk_upload.pending) return false;
    probe_reject_framebuffer = true;
    probe_defer_eye_fence = vr->eyes[1].vk_upload.fence;
    bool rebuilt = vr_vulkan_scene_rebuild_ordinary_eyes(vr);
    probe_defer_eye_fence = VK_NULL_HANDLE;
    if (rebuilt || vr->stopping || probe_rejected_framebuffers || !probe_eye_deferrals) return false;

    for (unsigned i = 0; i < 2; ++i)
        if (vr_vulkan_upload_begin(&vr->eyes[i].vk_upload, VrVulkanUploadWaitNs) != VK_SUCCESS) return false;
    if (vr_vulkan_scene_rebuild_ordinary_eyes(vr) || !probe_rejected_framebuffers || vr->stopping) return false;
    unsigned failures = probe_rejected_framebuffers;
    if (vr_vulkan_scene_prepare(vr, path, 1000) || probe_rejected_framebuffers == failures) return false;
    failures = probe_rejected_framebuffers;
    probe_reject_framebuffer = false;
    if (vr_vulkan_scene_prepare(vr, path, 1999) || probe_rejected_framebuffers != failures || !vr_begin_frame(vr))
        return false;
    probe_monitored_eyes[0] = vr->eyes[0].swapchain;
    probe_monitored_eyes[1] = vr->eyes[1].swapchain;
    unsigned acquired = probe_eye_acquires;
    bool stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        zoom, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    bool panel = vr_capture(vr, &vr->panel, 0, width, height);
    if (!panel || !vr_end_frame(vr, false, panel) || stereo || probe_eye_acquires != acquired || vr->stopping)
        return false;
    if (!vr_vulkan_scene_prepare(vr, path, 2000) || vr->native_scene != scene || !vr_begin_frame(vr)) return false;
    stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        zoom, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    bool scope_ready = vr->scope_ready;
    bool submitted = vr_end_frame(vr, stereo, false);
    probe_monitored_eyes[0] = probe_monitored_eyes[1] = XR_NULL_HANDLE;
    if (!submitted || !stereo || (zoom && !scope_ready) || probe_eye_acquires != acquired + 2 || vr->stopping)
        return false;
    puts("Deferred in-flight eyes, submitted the panel during allocation failure, and recovered stereo on the same map");
    return true;
}

static bool check_native_scope_draw_fallback(VrSession *vr, const float matrices[2][16],
    const float origins[2][3], const float zoom[16], const float scope_origin[3], int width, int height)
{
    if (!vr_begin_frame(vr)) return false;
    unsigned prior_failures = probe_view_begin_failures;
    probe_fail_view_begin = vr->scope.vk_upload.commands;
    bool stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        zoom, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    probe_fail_view_begin = VK_NULL_HANDLE;
    bool scoped = vr->scope_ready;
    bool submitted = vr_end_frame(vr, stereo, false);
    if (!submitted || !stereo || scoped || vr->stopping || probe_view_begin_failures != prior_failures + 1 ||
        vr_vulkan_scope_prepare(vr, 0)) {
        fputs("A native scope command failure did not preserve stereo and select lens capture.\n", stderr);
        return false;
    }
    if (!vr_begin_frame(vr)) return false;
    bool captured = capture_test_lens(vr, width, height);
    stereo = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        NULL, scope_origin, 2.0f, 0, NULL, NULL, NULL);
    bool scope_ready = vr->scope_ready;
    submitted = vr_end_frame(vr, stereo, false);
    bool fallback = captured && stereo && scope_ready && submitted &&
        !vr->eyes[0].vk_upload.pixels && !vr->eyes[1].vk_upload.pixels;
    if (fallback) puts("Native scope command failure preserved both eyes and captured the lens on the next frame");
    else fputs("Failed to submit native stereo with the recovered lens.\n", stderr);
    return fallback;
}

static bool check_map_retry(VrSession *vr, const char *path, const float matrices[2][16],
    const float origins[2][3], int width, int height)
{
    const char *output = getenv("SVENVR_TEST_OUTPUT");
    char maps[VrGamePathSize], staged[VrGamePathSize];
    int size = snprintf(maps, sizeof(maps), "%s/maps", output);
    if (size <= 0 || (size_t)size >= sizeof(maps) || path[0] != '/' || mkdir(maps, 0700))
        return false;
    size = snprintf(staged, sizeof(staged), "%s/map-retry.bsp", maps);
    if (size <= 0 || (size_t)size >= sizeof(staged)) return false;
    FILE *incomplete = fopen(staged, "wb");
    if (!incomplete) return false;
    bool written = fputs("partial download", incomplete) >= 0;
    if (fclose(incomplete) || !written) return false;

    const uint32_t start = UINT32_MAX - 500;
    if (vr_vulkan_scene_prepare(vr, staged, start) || vr->stopping ||
        vr_vulkan_scene_prepare(vr, staged, start + 1000) || vr->stopping ||
        !vr_begin_frame(vr))
        return false;
    glClearColor(.4f, .2f, .1f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    bool fallback = vr_capture(vr, &vr->eyes[0], 0, width, height) &&
        vr_capture(vr, &vr->eyes[1], 0, width, height);
    if (!vr_end_frame(vr, fallback, false) || !fallback || unlink(staged) || symlink(path, staged))
        return false;

    if (vr_vulkan_scene_prepare(vr, staged, start + 1999) || vr->stopping ||
        !vr_vulkan_scene_prepare(vr, staged, start + 2000) || !vr_begin_frame(vr))
        return false;
    bool native = vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
        NULL, origins[0], 2.0f, 0, NULL, NULL, NULL);
    bool submitted = vr_end_frame(vr, native, false);
    if (native && submitted) puts("Captured both eyes while the BSP was incomplete and resumed native stereo at the same map path");
    return native && submitted;
}

static bool defer_sky_for_scope(VrSession *vr, const char *sky)
{
    VkDevice device = vr->vulkan.binding.device;
    VkFence blocker;
    VkFenceCreateInfo create = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateFence(device, &create, NULL, &blocker) != VK_SUCCESS) return false;
    VrVulkanUpload *scope = &vr->scope.vk_upload;
    VrVulkanUpload original = *scope;
    /* An unsubmitted fence safely simulates a scope draw still sampling the sky. */
    scope->fence = blocker;
    scope->pending = true;
    bool deferred = !vr_vulkan_scene_set_sky(vr, sky) && !vr->stopping;
    *scope = original;
    vkDestroyFence(device, blocker, NULL);
    if (deferred) puts("Sky switch deferred while the scope draw fence was unsignaled");
    else fputs("Sky switch did not respect the scope draw fence.\n", stderr);
    return deferred;
}

static float hand_edge(const VrWorldVertex *a, const VrWorldVertex *b)
{
    return hypotf(hypotf(a->position[0] - b->position[0], a->position[1] - b->position[1]),
        a->position[2] - b->position[2]);
}

static bool probe_hand_models(VrStudioFrame *studio, const float origin[3],
    const float forward[3], const float right[3], const float up[3])
{
    const VrBoneMatrix identity = {.row = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}}};
    for (unsigned hand = 0; hand < 2; ++hand) {
        bool left = hand == 0;
        float side = left ? -1 : 1;
        uint32_t first = studio->count;
        if (!vr_studio_append_hand(studio, left, &identity)) return false;
        uint32_t second = studio->count;
        VrBoneMatrix placed;
        for (unsigned axis = 0; axis < 3; ++axis) {
            placed.row[axis][0] = up[axis];
            placed.row[axis][1] = side * right[axis];
            placed.row[axis][2] = side * forward[axis];
            placed.row[axis][3] = origin[axis] + 30*forward[axis] + 9*side*right[axis] - 9*up[axis];
        }
        if (!vr_studio_append_hand(studio, left, &placed) || studio->count - second != second - first)
            return false;
        bool chrome = false;
        for (uint32_t i = 0; first + i < second; ++i) {
            const VrWorldVertex *local = &studio->vertices[first+i], *world = &studio->vertices[second+i];
            const float *v = local->position;
            for (unsigned axis = 0; axis < 3; ++axis)
                if (fabsf(v[axis]) > 10) return false; /* No forearm or other body geometry. */
            if (!world->tile[2] || world->light_uv[VrStudioDrawGroup] >= 0) return false;
            if (world->light_styles[3]) chrome = true;
            uint32_t previous = i % 3 ? i-1 : i+2;
            if (fabsf(hand_edge(local, &studio->vertices[first+previous]) -
                      hand_edge(world, &studio->vertices[second+previous])) > .001f)
                return false;
        }
        if (!chrome) return false;
        uint32_t count = second - first;
        memmove(studio->vertices+first, studio->vertices+second, count * sizeof(*studio->vertices));
        studio->count = first + count;
        vr_studio_mark_entity(studio, first, 0, 255, true);
    }
    return true;
}

bool probe_bsp_draw(VrSession *vr, const char *path, int width, int drawable_height)
{
    const char *camera = getenv("SVENVR_PROBE_CAMERA");
    float position[3], yaw_degrees, pitch_degrees = 0;
    if (!camera || sscanf(camera, "%f %f %f %f %f", &position[0], &position[1], &position[2],
        &yaw_degrees, &pitch_degrees) < 4) {
        fputs("Provide SVENVR_PROBE_CAMERA with X Y Z and yaw (optionally pitch) in game coordinates.\n", stderr);
        return false;
    }
    char resolved[VrGamePathSize];
    if (getenv("SVENVR_PROBE_LEVEL_PATH")) {
        if (!vr_game_map_path(path, resolved)) return false;
        path = resolved;
    }
    bool retry_startup_eyes = getenv("SVENVR_PROBE_EYE_STARTUP_RETRY") != NULL;
    if (retry_startup_eyes) {
        unsigned failures = probe_rejected_framebuffers;
        probe_reject_framebuffer = true;
        bool prepared = vr_vulkan_scene_prepare(vr, path, 0);
        probe_reject_framebuffer = false;
        if (prepared || vr->stopping || probe_rejected_framebuffers == failures) return false;
        struct VrVulkanScene *scene = vr->native_scene;
        if (vr_vulkan_scene_prepare(vr, path, 999) ||
            !vr_capture(vr, &vr->panel, 0, width, drawable_height) ||
            !vr_end_frame(vr, false, true) ||
            !vr_vulkan_scene_prepare(vr, path, 1000) || vr->native_scene != scene ||
            !vr_begin_frame(vr)) {
            fputs("Could not recover eye targets after initial allocation failure.\n", stderr);
            return false;
        }
        puts("Recovered stereo targets after initial allocation failure without reloading the map");
    } else if (!vr_vulkan_scene_prepare(vr, path, 0)) return false;
    float matrices[2][16], origins[2][3];
    float yaw = yaw_degrees * .01745329252f, pitch = pitch_degrees * .01745329252f;
    float zoom_matrix[16], scope_origin[3];
    memcpy(scope_origin, position, sizeof(scope_origin));
    const char *scope_position = getenv("SVENVR_PROBE_SCOPE_ORIGIN");
    if (scope_position && sscanf(scope_position, "%f %f %f",
        &scope_origin[0], &scope_origin[1], &scope_origin[2]) != 3) return false;
    float zmax = 0;
    const char *draw_distance = getenv("SVENVR_PROBE_ZMAX");
    if (draw_distance && sscanf(draw_distance, "%f", &zmax) != 1) return false;
    float far_plane = vr_world_far_clip(zmax);
    bool captured_scope = getenv("SVENVR_PROBE_CAPTURED_SCOPE") != NULL;
    bool scoped = !captured_scope && getenv("SVENVR_PROBE_NATIVE_SCOPE") != NULL;
    bool retry_scope = scoped && getenv("SVENVR_PROBE_SCOPE_TARGET_RETRY");
    if (retry_scope) {
        unsigned failures = probe_rejected_framebuffers;
        probe_reject_framebuffer = true;
        bool prepared = vr_vulkan_scope_prepare(vr, 1000);
        probe_reject_framebuffer = false;
        if (prepared || vr->stopping || probe_rejected_framebuffers == failures ||
            vr_vulkan_scope_prepare(vr, 1999)) {
            fputs("Could not defer native scope allocation retry.\n", stderr);
            return false;
        }
    }
    if (scoped && !vr_world_scope_projection(zoom_matrix, scope_origin, pitch, yaw, .025f, far_plane)) return false;
    if (scoped && !retry_scope && !vr_vulkan_scope_prepare(vr, 0)) return false;
    if (captured_scope) {
        /* Fail native target validation without submitting invalid Vulkan work. */
        int scope_width = vr->scope.width;
        vr->scope.width = 0;
        bool native_scope = vr_vulkan_scope_prepare(vr, 0);
        vr->scope.width = scope_width;
        if (native_scope || vr->stopping || vr_vulkan_scope_prepare(vr, 0) ||
            !capture_test_lens(vr, width, drawable_height)) return false;
    }
    float eye_right[2][3], eye_up[2][3], eye_forward[2][3];
    for (unsigned i = 0; i < 2; ++i) {
        XrQuaternionf q = vr->views[i].pose.orientation;
        world_axis(eye_right[i], vr_tracking_rotate(q, (XrVector3f){1,0,0}), yaw, pitch);
        world_axis(eye_up[i], vr_tracking_rotate(q, (XrVector3f){0,1,0}), yaw, pitch);
        world_axis(eye_forward[i], vr_tracking_rotate(q, (XrVector3f){0,0,-1}), yaw, pitch);
        for (unsigned axis = 0; axis < 3; ++axis)
            origins[i][axis] = position[axis] + (i ? 1.25f : -1.25f) * eye_right[i][axis];
    }
    const char *height = getenv("SVENVR_HEIGHT_ADJUST");
    float adjustment = 0;
    if (height) {
        float metres;
        if (sscanf(height, "%f", &metres) != 1 || !isfinite(metres)) return false;
        adjustment = vr_adjust_stereo_height(origins, metres, NULL);
        vr->eye_height_adjust = adjustment;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const XrView *view = &vr->views[i];
        if (!vr_world_view_projection(matrices[i], origins[i], eye_right[i], eye_up[i], eye_forward[i],
            tanf(view->fov.angleLeft), tanf(view->fov.angleRight), tanf(view->fov.angleDown),
            tanf(view->fov.angleUp), 2, far_plane))
            return false;
    }
    vr->depth_near = 2.f / GameUnitsPerMetre;
    vr->depth_far = far_plane / GameUnitsPerMetre;
    if (probe_scope_readback_requested())
        return scoped && probe_scope_magnification(vr, scope_origin, origins, matrices, pitch, yaw, far_plane);
    if (retry_scope) {
        if (!capture_test_lens(vr, width, drawable_height) ||
            !vr_vulkan_scene_draw(vr, matrices, origins, NULL, NULL, NULL,
                NULL, scope_origin, 2.0f, 0, NULL, NULL, NULL) ||
            !vr_end_frame(vr, true, false) ||
            vr_vulkan_upload_begin(&vr->scope.vk_upload, VrVulkanUploadWaitNs) != VK_SUCCESS ||
            !vr_vulkan_scope_prepare(vr, 2000) || !vr_begin_frame(vr)) {
            fputs("Could not submit the captured lens and recover its native target.\n", stderr);
            return false;
        }
        puts("Submitted the captured lens during allocation failure and recovered its native target");
    }
    VrBrushFrame brushes = {0};
    const char *brush = getenv("SVENVR_PROBE_BRUSH");
    if (brush) {
        VrBrushInstance *instance = &brushes.instances[0];
        unsigned model;
        if (sscanf(brush, "%u %f %f %f %f %f %f", &model,
                &instance->origin[0], &instance->origin[1], &instance->origin[2],
                &instance->angles[0], &instance->angles[1], &instance->angles[2]) != 7 ||
            !model || model >= VrWorldMaxModels) {
            fputs("Provide SVENVR_PROBE_BRUSH with MODEL X Y Z PITCH YAW ROLL.\n", stderr);
            return false;
        }
        for (unsigned axis = 0; axis < 3; ++axis)
            if (!isfinite(instance->origin[axis]) || !isfinite(instance->angles[axis])) return false;
        instance->model = model;
        const char *medium = getenv("SVENVR_PROBE_BRUSH_CONTENTS");
        int contents;
        if (medium) {
            if (sscanf(medium, "%d", &contents) != 1 || !vr_bsp_liquid_contents(contents)) return false;
            instance->contents = (int16_t)contents;
        }
        const char *alpha = getenv("SVENVR_PROBE_BRUSH_ALPHA");
        if (alpha) {
            if (sscanf(alpha, "%f", &instance->opacity) != 1 ||
                !(instance->opacity >= 0 && instance->opacity <= 1)) return false;
            instance->blend = getenv("SVENVR_PROBE_BRUSH_ADDITIVE") ? VrBrushAdditive : VrBrushAlpha;
        }
        const char *color = getenv("SVENVR_PROBE_BRUSH_COLOR");
        if (color) {
            unsigned rgb[3];
            if (instance->blend != VrBrushAlpha ||
                sscanf(color, "%u %u %u", &rgb[0], &rgb[1], &rgb[2]) != 3) return false;
            for (unsigned i = 0; i < 3; ++i) {
                if (rgb[i] > 255) return false;
                instance->color[i] = (uint8_t)rgb[i];
            }
            instance->solid_color = true;
        }
        const char *brush_wave = getenv("SVENVR_PROBE_BRUSH_WAVE");
        if (brush_wave && (sscanf(brush_wave, "%f", &instance->wave_height) != 1 ||
                !isfinite(instance->wave_height))) return false;
        brushes.count = 1;
    }
    VrStudioFrame studio = {0};
    const char *model = getenv("SVENVR_PROBE_STUDIO");
    const char *refresh = getenv("SVENVR_PROBE_STUDIO_REFRESH");
    uint32_t colors = 0;
    const char *remap = getenv("SVENVR_PROBE_STUDIO_COLORS");
    if (remap) {
        unsigned top, bottom;
        if (sscanf(remap, "%u %u", &top, &bottom) != 2 || top > 255 || bottom > 255) return false;
        colors = VrStudioRemapColors | top | (bottom << 8);
    }
    unsigned studio_mode = 0;
    int studio_amount = 255;
    const char *studio_blend = getenv("SVENVR_PROBE_STUDIO_BLEND");
    if (studio_blend && sscanf(studio_blend, "%u %d", &studio_mode, &studio_amount) != 2) return false;
    bool ready = !model || (load_studio_pose(&studio, model, position, yaw, colors, studio_mode, studio_amount) &&
        has_textured_pose(&studio));
    if (!ready) fputs("Could not build the textured Studio model's reference pose.\n", stderr);
    VrFlashlight flashlight = {0};
    const char *test_flashlight = getenv("SVENVR_PROBE_FLASHLIGHT");
    if (test_flashlight && (sscanf(test_flashlight, "%f %f %f %f %f %f %f",
        &flashlight.origin[0], &flashlight.origin[1], &flashlight.origin[2],
        &flashlight.direction[0], &flashlight.direction[1], &flashlight.direction[2],
        &flashlight.range) != 7 || !vr_world_flashlight_pack(&flashlight))) return false;
    const char *held_flashlight = getenv("SVENVR_PROBE_HELD_FLASHLIGHT");
    if (held_flashlight) {
        float grip[3], forward[3];
        bool reverse = !strcmp(held_flashlight, "reverse");
        for (unsigned axis = 0; axis < 3; ++axis) {
            grip[axis] = position[axis] + 32*eye_forward[0][axis] -
                10*eye_right[0][axis] - 8*eye_up[0][axis];
            forward[axis] = reverse ? -eye_forward[0][axis] : eye_forward[0][axis];
            flashlight.direction[axis] = forward[axis];
        }
        uint32_t first = studio.count;
        flashlight.range = 640;
        if (!vr_studio_append_flashlight(&studio, grip, forward, eye_up[0], flashlight.origin) ||
            !vr_world_flashlight_pack(&flashlight)) {
            vr_studio_frame_destroy(&studio);
            return false;
        }
        float near = INFINITY, far = -INFINITY;
        for (uint32_t i = first; i < studio.count; ++i) {
            const VrWorldVertex *vertex = &studio.vertices[i];
            float axial = 0;
            for (unsigned axis = 0; axis < 3; ++axis)
                axial += (vertex->position[axis] - flashlight.origin[axis]) * forward[axis];
            near = fminf(near, axial);
            far = fmaxf(far, axial);
            if (!vertex->tile[2] || vertex->light_uv[VrStudioDrawGroup] >= 0) ready = false;
        }
        if (!(far >= -.2f && far <= .2f && far - near > 15)) ready = false;
    }
    bool hands = getenv("SVENVR_PROBE_HAND_MODELS") != NULL;
    if (hands && !probe_hand_models(&studio, position, eye_forward[0], eye_right[0], eye_up[0])) {
        fputs("Could not place both rigid textured hands.\n", stderr);
        ready = false;
    }
    int32_t light_styles[VrLightStyleCount];
    const char *test_light_styles = getenv("SVENVR_PROBE_LIGHT_STYLES");
    for (unsigned i = 0; i < VrLightStyleCount; ++i) light_styles[i] = i ? 0 : 256;
    float world_wave = 0;
    const char *test_wave = getenv("SVENVR_PROBE_WATER_WAVE");
    if (test_wave && (sscanf(test_wave, "%f", &world_wave) != 1 || !isfinite(world_wave))) {
        vr_studio_frame_destroy(&studio);
        return false;
    }
    const char *sky = getenv("SVENVR_PROBE_SKY");
    const char *next_sky = getenv("SVENVR_PROBE_SKY_NEXT");
    if (sky && !vr_vulkan_scene_set_sky(vr, sky)) ready = false;
    VrEngineLight engine_light = {.expires = 2.25f};
    VrDynamicLights lights;
    const char *test_dlight = getenv("SVENVR_PROBE_DYNAMIC_LIGHT");
    if (test_dlight) {
        unsigned r, g, b;
        if (sscanf(test_dlight, "%f %f %f %f %u %u %u",
                &engine_light.origin[0], &engine_light.origin[1], &engine_light.origin[2],
                &engine_light.radius, &r, &g, &b) != 7 || r > 255 || g > 255 || b > 255) {
            vr_studio_frame_destroy(&studio);
            return false;
        }
        engine_light.color[0] = (uint8_t)r;
        engine_light.color[1] = (uint8_t)g;
        engine_light.color[2] = (uint8_t)b;
    }
    vr_world_dynamic_lights(&lights, &engine_light, 1, 2, position, NULL);
    if (test_dlight && !lights.count[0]) ready = false;
    if (getenv("SVENVR_PROBE_AIM_DOT")) {
        vr->aim_dot[0] = (VrPanelHit){.u = .35f, .v = .65f, .inside = true};
        vr->aim_dot[1] = (VrPanelHit){.u = .40f, .v = .65f, .inside = true};
    }
    bool beam = getenv("SVENVR_PROBE_AIM_BEAM") != NULL;
    if (beam) {
        float forward[3];
        world_axis(forward, (XrVector3f){0, 0, -1}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i) {
            vr->aim_beam.start[i] = position[i] + 10*forward[i];
            vr->aim_beam.end[i] = position[i] + 150*forward[i];
        }
        vr->aim_beam.valid = true;
    }
    bool mask = getenv("SVENVR_PROBE_COMFORT_MASK") != NULL;
    vr->comfort_level = mask ? .6f : 0;
    VrSpriteFrame sprites = {0};
    const char *sprite = getenv("SVENVR_PROBE_SPRITE");
    if (sprite) {
        VrSpriteInstance *instance = &sprites.instances[0];
        if (strlen(sprite) >= sizeof(instance->path)) return false;
        strcpy(instance->path, sprite);
        float forward[3];
        world_axis(forward, (XrVector3f){0, 0, -1}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i)
            instance->origin[i] = position[i] + 48*forward[i];
        instance->tint[0] = instance->tint[1] = instance->tint[2] = 1;
        instance->opacity = 1;
        instance->scale = .75f;
        sprites.count = 1;
    }
    const char *temp_sprite = getenv("SVENVR_PROBE_TEMP_SPRITE");
    unsigned char temp_entity[0xb60] = {0};
    if (temp_sprite) {
        float forward[3], origin[3], scale = .75f;
        int mode = 5, amount = 220;
        world_axis(forward, (XrVector3f){0, 0, -1}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i) origin[i] = position[i] + 40*forward[i];
        memcpy(temp_entity+0x2f0, &scale, sizeof(scale));
        memcpy(temp_entity+0x2f8, &mode, sizeof(mode));
        memcpy(temp_entity+0x2fc, &amount, sizeof(amount));
        memcpy(temp_entity+0xb48, origin, sizeof(origin));
        if (!vr_sprite_capture(&sprites, VrSpriteTemporary, temp_entity, temp_sprite)) return false;
    }
    const char *map_beam = getenv("SVENVR_PROBE_BEAM");
    if (map_beam) {
        VrSpriteInstance *instance = &sprites.instances[sprites.count++];
        if (strlen(map_beam) >= sizeof(instance->path)) return false;
        strcpy(instance->path, map_beam);
        float forward[3], right[3];
        world_axis(forward, (XrVector3f){0, 0, -1}, yaw, pitch);
        world_axis(right, (XrVector3f){1, 0, 0}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i) {
            instance->origin[i] = position[i] + 48*forward[i] - 10*right[i];
            instance->beam.target[i] = position[i] + 48*forward[i] + 10*right[i];
        }
        instance->tint[0] = instance->tint[2] = .25f;
        instance->tint[1] = 1;
        instance->opacity = .8f;
        instance->scale = 2;
        instance->blend = VrBrushAdditive;
        instance->beam.active = true;
        instance->beam.flags = VrBeamShadeOut;
        instance->beam.scroll = .25f;
        instance->beam.noise = .8f;
    }
    if (transient_beam_model(1)) {
        const uintptr_t pool_address = 0x70000000;
        VrEngineBeam pool[VrEngineBeamCount] = {
            {.model = 1, .die = 4, .width = 2, .amplitude = .8f,
                .brightness = .85f, .color = {.3f,.65f,1}, .frequency = 1, .speed = .5f},
        };
        float forward[3], right[3], up[3];
        world_axis(forward, (XrVector3f){0,0,-1}, yaw, pitch);
        world_axis(right, (XrVector3f){1,0,0}, yaw, pitch);
        world_axis(up, (XrVector3f){0,1,0}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i) {
            pool[0].source[i] = position[i] + 48*forward[i] - 8*right[i] + 3*up[i];
            pool[0].target[i] = position[i] + 48*forward[i] + 8*right[i] + 3*up[i];
        }
        unsigned before = sprites.count;
        vr_sprite_capture_beams(&sprites, pool, pool_address, pool_address, 2, transient_beam_model, NULL);
        if (sprites.count != before+1) return false;
    }
    if (transient_beam_model(2)) {
        const uintptr_t pool_address = 0x70000000;
        const VrBeamShape shapes[] = {VrBeamTorus, VrBeamDisk, VrBeamCylinder, VrBeamRing};
        VrEngineBeam pool[VrEngineBeamCount] = {0};
        float forward[3], right[3];
        world_axis(forward, (XrVector3f){0,0,-1}, yaw, pitch);
        world_axis(right, (XrVector3f){1,0,0}, yaw, pitch);
        unsigned count = sizeof(shapes)/sizeof(*shapes);
        for (unsigned i = 0; i < count; ++i) {
            pool[i] = (VrEngineBeam){.next = i+1 < count ? pool_address + (i+1)*sizeof(*pool) : 0,
                .type = shapes[i], .model = 2, .die = 4, .width = 4, .segments = 16,
                .brightness = .85f, .color = {.4f,1,.5f}, .frequency = .3f, .speed = .5f};
            for (unsigned j = 0; j < 3; ++j) {
                pool[i].source[j] = position[j] + 64*forward[j] + (5.f*i - 8.f)*right[j];
                pool[i].target[j] = pool[i].source[j] + 8*right[j];
            }
            if (shapes[i] != VrBeamRing) pool[i].target[2] += 12;
        }
        unsigned before = sprites.count;
        vr_sprite_capture_beams(&sprites, pool, pool_address, pool_address, 2, transient_beam_model, NULL);
        if (sprites.count != before+count) return false;
    }
    if (transient_beam_model(3)) {
        const uintptr_t beam_address = 0x70000000, particle_address = 0x71000000;
        VrEngineBeam beams[VrEngineBeamCount] = {
            {.type = VrBeamFollow, .model = 3, .die = 4, .width = 2, .amplitude = 2,
                .brightness = .9f, .color = {.2f,1,.3f}, .flags = 0x10000001,
                .particles = particle_address},
        };
        VrEngineParticle trail[3] = {0};
        float forward[3], right[3], up[3];
        world_axis(forward, (XrVector3f){0,0,-1}, yaw, pitch);
        world_axis(right, (XrVector3f){1,0,0}, yaw, pitch);
        world_axis(up, (XrVector3f){0,1,0}, yaw, pitch);
        for (unsigned axis = 0; axis < 3; ++axis) {
            beams[0].source[axis] = position[axis] + 40*forward[axis] + 12*right[axis];
            for (unsigned i = 0; i < 3; ++i)
                trail[i].origin[axis] = beams[0].source[axis] + 8*(i+1)*forward[axis] -
                    9*(i+1)*right[axis] + (float)(i*i)*up[axis];
        }
        for (unsigned i = 0; i < 3; ++i) {
            trail[i].die = 4 - .5f*i;
            trail[i].next = i+1 < 3 ? particle_address + (i+1)*sizeof(*trail) : 0;
        }
        const VrEngineParticlePool pool = {trail, particle_address, 3};
        unsigned before = sprites.count;
        vr_sprite_capture_beams(&sprites, beams, beam_address, beam_address, 2, transient_beam_model, &pool);
        if (sprites.count != before+1 || sprites.instances[before].beam.trail_count != 4) return false;
    }
    if (getenv("SVENVR_PROBE_PARTICLES")) {
        const uintptr_t address = 0x71000000;
        VrEngineParticle samples[48] = {0};
        float forward[3], right[3], up[3];
        world_axis(forward, (XrVector3f){0,0,-1}, yaw, pitch);
        world_axis(right, (XrVector3f){1,0,0}, yaw, pitch);
        world_axis(up, (XrVector3f){0,1,0}, yaw, pitch);
        for (unsigned i = 0; i < 48; ++i) {
            samples[i].type = 3;
            samples[i].color = 224 + i%8;
            samples[i].die = 2.0625f - .0125f*(i%4);
            samples[i].next = i+1 < 48 ? address+(i+1)*sizeof(*samples) : 0;
            for (unsigned axis = 0; axis < 3; ++axis)
                samples[i].origin[axis] = position[axis] + (42.f+i%7)*forward[axis] +
                    (float)((int)(i%8)-4)*.7f*right[axis] + (float)(i/8)*.75f*up[axis];
        }
        const VrEngineParticlePool pool = {samples, address, sizeof(samples)/sizeof(*samples)};
        vr_sprite_capture_particles(&sprites, &pool, address, 2);
        if (sprites.particle_count != 48) return false;
    }
    if (getenv("SVENVR_PROBE_TRACERS")) {
        const uintptr_t address = 0x71000000;
        VrEngineParticle samples[3] = {0};
        float forward[3], right[3], up[3];
        world_axis(forward, (XrVector3f){0,0,-1}, yaw, pitch);
        world_axis(right, (XrVector3f){1,0,0}, yaw, pitch);
        world_axis(up, (XrVector3f){0,1,0}, yaw, pitch);
        for (unsigned i = 0; i < 3; ++i) {
            samples[i].type = i;
            samples[i].color = 5 + i;
            samples[i].packed_color = 230;
            samples[i].die = 2.125f;
            samples[i].ramp = 1;
            samples[i].next = i+1 < 3 ? address+(i+1)*sizeof(*samples) : 0;
            for (unsigned axis = 0; axis < 3; ++axis) {
                samples[i].origin[axis] = position[axis] + 48*forward[axis] -
                    5*right[axis] + (float)(i*3)*up[axis];
                samples[i].velocity[axis] = 100*right[axis] + (float)(i*10)*up[axis];
            }
        }
        const VrEngineParticlePool pool = {samples, address, sizeof(samples)/sizeof(*samples)};
        vr_sprite_capture_tracers(&sprites, &pool, address, 2, (float[4]){.8f,.8f,.4f,.5f});
        if (sprites.tracer_count != 3) return false;
    }
    bool follow_scope = scoped && getenv("SVENVR_PROBE_SCOPE_FOLLOW");
    bool mount_scope = scoped && getenv("SVENVR_PROBE_SCOPE_MOUNT");
    if (follow_scope || mount_scope) {
        const XrVector3f left = vr->views[0].pose.position, right = vr->views[1].pose.position;
        const XrVector3f head = {(left.x + right.x)*.5f, (left.y + right.y)*.5f, (left.z + right.z)*.5f};
        if (mount_scope) {
            float viewer[3], gun[3], forward[3];
            world_axis(forward, (XrVector3f){0, 0, -1}, yaw, pitch);
            for (unsigned i = 0; i < 3; ++i) {
                viewer[i] = (origins[0][i] + origins[1][i]) * .5f;
                gun[i] = viewer[i] + 16*forward[i];
            }
            vr->scope_placement = vr_scope_mount(head, viewer, gun, (float[3]){-pitch_degrees, yaw_degrees, 0},
                yaw, (float[4]){4, 2, 3, 4}, false);
            double tangent = vr_scope_mount_tangent(vr->scope_placement, head, .025);
            if (!vr_world_scope_projection(zoom_matrix, scope_origin, pitch, yaw, tangent, far_plane)) return false;
        } else {
            const XrVector3f grip = {head.x + .15f, head.y - .1f - adjustment, head.z - .38f};
            vr->scope_placement = vr_scope_follow(head, grip, (float[3]){pitch_degrees, yaw_degrees}, yaw);
        }
        if (vr->scope_placement.width <= 0) return false;
    }
    if (getenv("SVENVR_PROBE_CINEMA")) vr->world_dark = .5f;
    bool drawn = ready && vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
        scoped ? zoom_matrix : NULL, scope_origin, 2.0f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
    if ((scoped || captured_scope) && !vr->scope_ready) drawn = false;
    XrSwapchain right_depth = vr->depth_frame[1].subImage.swapchain;
    if (captured_scope && (vr->eyes[0].vk_upload.pixels || vr->eyes[1].vk_upload.pixels ||
        vr->eyes[0].staging_texture || vr->eyes[1].staging_texture)) drawn = false;
    bool native_grid = getenv("SVENVR_PROBE_NATIVE_GRID") != NULL;
    if (native_grid && drawn) {
        VrWeaponGrid grid = {.count = 2, .hover = 1, .revision = 1, .open = true,
            .items = {{.name = "weapon_crossbow", .id = 6}, {.name = "weapon_crowbar", .id = 1}}};
        VrHand support = {.aim.orientation.w = 1, .grip.position = {-.25f, 1.2f, -.3f}};
        bool scope_ready = vr->scope_ready;
        if (!vr_capture_weapon_grid(vr, &grid, vr_weapon_grid_mount(&support, 0)) ||
            vr->scope_ready != scope_ready || vr->eyes[0].vk_upload.pixels || vr->eyes[1].vk_upload.pixels)
            return false;
    }
    bool complete = vr_end_frame(vr, drawn, false);
    if (native_grid) {
        if (!complete || !vr->weapon_grid_submitted) return false;
        puts("Submitted the weapon grid with native Vulkan stereo without staging either eye");
    }
    if (drawn && complete && scoped && sprites.particle_count && studio.count) {
        if (!vr_begin_frame(vr) || !vr->scope.vk_upload.pending) return false;
        defer_scope_fence = vr->scope.vk_upload.fence;
        sprites.particles[0].alpha ^= 1;
        drawn = vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, NULL,
            zoom_matrix, scope_origin, 2.1f, world_wave, NULL, &flashlight, &lights);
        defer_scope_fence = VK_NULL_HANDLE;
        sprites.particles[0].alpha ^= 1;
        if (!drawn || blocking_deferrals || vr->scope_ready || vr->stopping ||
            !vr->scope.vk_upload.pending || !vr_end_frame(vr, true, false) || probe_frame_layers < 2) return false;
        puts("Busy native scope kept its last image and preserved stereo without blocking shared particle and model updates");
    }
    bool setup_recovery = getenv("SVENVR_PROBE_EYE_SETUP_RECOVERY") != NULL;
    if (drawn && complete && (setup_recovery || getenv("SVENVR_PROBE_EYE_FENCE_DEFERRAL"))) {
        if (!vr_begin_frame(vr) || !vr->eyes[1].vk_upload.pending) return false;
        probe_monitored_eyes[0] = vr->eyes[0].swapchain;
        probe_monitored_eyes[1] = vr->eyes[1].swapchain;
        if (setup_recovery) probe_fail_view_begin = vr->eyes[1].vk_upload.commands;
        else probe_defer_eye_fence = vr->eyes[1].vk_upload.fence;
        bool deferred = !vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
            scoped ? zoom_matrix : NULL, scope_origin, 2.0f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
        probe_defer_eye_fence = VK_NULL_HANDLE;
        probe_fail_view_begin = VK_NULL_HANDLE;
        bool fault_reached = setup_recovery ? probe_view_begin_failures == 1 :
            probe_eye_deferrals == 1 && vr->eyes[1].vk_upload.pending;
        if (!deferred || vr->stopping || !fault_reached || probe_eye_acquires ||
            vr->stereo_wait_deferred == setup_recovery) {
            fputs("A right-eye preparation failure should defer both eyes before any acquisition.\n", stderr);
            vr_studio_frame_destroy(&studio);
            return false;
        }
        bool panel = setup_recovery && vr_capture(vr, &vr->panel, 0, width, drawable_height);
        const XrCompositionLayerProjectionView shown[2] = {probe_projection[0], probe_projection[1]};
        if (vr_end_frame(vr, false, panel) != setup_recovery || vr->stereo_wait_deferred ||
            probe_frame_stereo == setup_recovery ||
            (!setup_recovery && (memcmp(&shown[0].pose, &probe_projection[0].pose, sizeof(XrPosef)) ||
                memcmp(&shown[1].pose, &probe_projection[1].pose, sizeof(XrPosef)))) ||
            !vr_begin_frame(vr)) return false;
        drawn = vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
            scoped ? zoom_matrix : NULL, scope_origin, 2.0f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
        if (scoped && !vr->scope_ready) drawn = false;
        complete = vr_end_frame(vr, drawn, false);
        if (!drawn || !complete || probe_eye_acquires != 2) return false;
        probe_monitored_eyes[0] = probe_monitored_eyes[1] = XR_NULL_HANDLE;
        puts(setup_recovery ?
            "Deferred both native eyes after right-eye setup failed, submitted the panel, and recovered stereo" :
            "Deferred both native eyes for a busy right-eye fence, kept the gameplay view, and recovered stereo");
    }
    bool wait_depth = right_depth && getenv("SVENVR_PROBE_DEPTH");
    if (drawn && complete && (wait_depth || getenv("SVENVR_PROBE_NATIVE_EYE_WAIT_RECOVERY"))) {
        for (unsigned i = 0; i < 2; ++i) {
            VrVulkanUpload *upload = &vr->eyes[i].vk_upload;
            if (vkWaitForFences(upload->device, 1, &upload->fence, VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS)
                return false;
        }
        if (!vr_begin_frame(vr) || !vr->render) return false;
        probe_late_eye = wait_depth ? right_depth : vr->eyes[1].swapchain;
        bool deferred = !vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
            NULL, scope_origin, 2.0f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
        if (!deferred || vr->stopping || !vr->stereo_wait_deferred || (!wait_depth && !vr->eyes[1].image_wait.pending) ||
            probe_late_eye_acquires != 1 || probe_late_eye_waits != 1 || probe_late_eye_releases ||
            vr_end_frame(vr, false, false) || vr->stereo_wait_deferred || !probe_frame_stereo ||
            !vr_begin_frame(vr) || !vr->render)
            return false;
        VrVulkanUpload *left = &vr->eyes[0].vk_upload;
        if (vkWaitForFences(left->device, 1, &left->fence, VK_TRUE, VrVulkanUploadWaitNs) != VK_SUCCESS)
            return false;
        drawn = vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
            scoped ? zoom_matrix : NULL, scope_origin, 2.0f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
        probe_late_eye = XR_NULL_HANDLE;
        if (!drawn || vr->stopping || vr->eyes[1].image_wait.pending ||
            probe_late_eye_acquires != 1 || probe_late_eye_waits != 2 || probe_late_eye_releases != 1 ||
            (scoped && !vr->scope_ready))
            return false;
        complete = vr_end_frame(vr, true, false);
        if (!complete) return false;
        puts(wait_depth ? "Recovered stereo after a right-eye depth wait timeout with no second acquire" :
            "Native Vulkan recovered stereo after a right-eye wait timeout with no second acquire");
    }
    if (vr->world_dark && drawn && complete) puts("Submitted the native stereo fade over the world");
    vr->world_dark = 0;
    vr->aim_beam.valid = false;
    vr->comfort_level = 0;
    if (height && complete && drawn) printf("Submitted stereo with a %.3f m eye height adjustment\n", adjustment);
    if (complete && drawn) {
        if (mount_scope) puts("Submitted the weapon-mounted scope quad alongside native stereo");
        else if (follow_scope) puts("Submitted the aim-following scope quad in tracking space");
    }
    if (beam && complete && drawn) puts("Submitted native stereo with a synthetic aim beam");
    if (mask && complete && drawn) puts("Submitted native stereo with the comfort mask");
    if (drawn && complete && (refresh || test_light_styles || test_wave || test_dlight || next_sky || (brushes.count && brushes.instances[0].wave_height))) {
        if (vr_begin_frame(vr)) {
            if (refresh) {
                studio.count = 0;
                ready = load_studio_pose(&studio, refresh, position, yaw, colors, studio_mode, studio_amount) &&
                    has_textured_pose(&studio);
            }
            if (sky && (vr_vulkan_scene_set_sky(vr, "../invalid-sky") ||
                        vr_vulkan_scene_set_sky(vr, "svenvr_missing_test_sky"))) ready = false;
            if (sky && !vr_vulkan_scene_set_sky(vr, sky)) ready = false;
            if (next_sky) {
                if (getenv("SVENVR_PROBE_DEFER_SKY") && !defer_sky_for_scope(vr, next_sky)) ready = false;
                if (ready && !vr_vulkan_scene_set_sky(vr, next_sky)) ready = false;
            }
            light_styles[32] = 275;
            vr_world_dynamic_lights(&lights, &engine_light, 1, 2.5, position, NULL);
            if (test_dlight && lights.count[0] != 0) ready = false;
            if (captured_scope && !capture_test_lens(vr, width, drawable_height)) ready = false;
            drawn = ready && vr_vulkan_scene_draw(vr, matrices, origins, &brushes, &sprites, &studio,
                scoped ? zoom_matrix : NULL, scope_origin, 2.5f, world_wave, test_light_styles ? light_styles : NULL, &flashlight, &lights);
            if ((scoped || captured_scope) && !vr->scope_ready) drawn = false;
            complete = vr_end_frame(vr, drawn, false);
        } else complete = false;
    }
    if (drawn && complete && getenv("SVENVR_PROBE_SCOPE_DRAW_FALLBACK"))
        complete = scoped && check_native_scope_draw_fallback(vr, matrices, origins,
            zoom_matrix, scope_origin, width, drawable_height);
    if (drawn && complete && getenv("SVENVR_PROBE_MAP_RETRY"))
        complete = check_map_retry(vr, path, matrices, origins, width, drawable_height);
    if (drawn && complete && getenv("SVENVR_PROBE_EYE_TARGET_RETRY"))
        complete = check_eye_target_recovery(vr, path, matrices, origins, scoped ? zoom_matrix : NULL,
            scope_origin, width, drawable_height);
    if (drawn && complete && getenv("SVENVR_PROBE_NATIVE_SUBMIT_RECOVERY"))
        complete = scoped && check_submit_recovery(vr, matrices, origins, zoom_matrix, scope_origin,
            width, drawable_height, false) && check_submit_recovery(vr, matrices, origins, zoom_matrix,
            scope_origin, width, drawable_height, true);
    vr_studio_frame_destroy(&studio);
    if (drawn && complete && next_sky) puts("Submitted frames across a native sky change");
    if (drawn && complete && test_dlight) puts("Submitted frames before and after dynamic light expiry");
    if (drawn && complete && held_flashlight) puts("Submitted Sven's flashlight model with the beam at its lens");
    if (drawn && complete && hands) puts("Submitted both rigid textured hand models");
    if (drawn && complete && captured_scope) puts("Submitted native Vulkan eyes with an OpenGL-captured scope");
    else if (drawn && complete) puts(scoped ?
        "Submitted a native Vulkan BSP scene with both eye projections and a separate scope layer" :
        "Submitted a depth-tested native Vulkan BSP scene with both eye projections");
    return drawn && complete;
}
