#ifndef SVEN_VR_SESSION_H
#define SVEN_VR_SESSION_H
#include "aim_beam.h"
#include "controls.h"
#include "hud_wrist.h"
#include "menu_keyboard.h"
#include "scope_view.h"
#include "weapon_grid.h"
#include "xr_swapchain.h"
#ifdef SVENVR_HAVE_VULKAN
#include "vulkan_upload.h"
#endif
#ifdef SVENVR_HAVE_WORLD
#include "vulkan_foveation.h"
typedef enum { VrFoveatedNone, VrFoveatedFixed, VrFoveatedEyeTracked } VrFoveatedFrame;
#endif

typedef struct {
    XrSwapchain swapchain;
    VrXrImageWait image_wait;
    int width, height;
    unsigned count;
    unsigned *textures;
#ifdef _WIN32
    struct XrSwapchainImageD3D11KHR *d3d_images;
    void *staging_pixels;
#endif
#ifdef SVENVR_HAVE_VULKAN
    XrSwapchainImageVulkan2KHR *vk_images;
    VkFormat vk_format;
    VrVulkanUpload vk_upload;
#endif
    unsigned staging_texture, staging_read_format;
} VrImage;

typedef struct {
    XrInstance instance;
    XrSession session;
    XrSpace local, head;
    XrView views[2];
    XrTime time;
    VrControls controls;
    VrHand hands[2];
    VrImage eyes[2], panel, scope, weapon_grid;
    int64_t eye_format;
    bool scope_ready, stereo_wait_deferred;
    VrScopePlacement scope_placement;
    XrPosef weapon_grid_pose;
    unsigned weapon_grid_fbo, weapon_grid_texture;
    uint32_t weapon_grid_revision, weapon_grid_texture_revision;
    bool weapon_grid_ready, weapon_grid_cached, weapon_grid_submitted, weapon_grid_unavailable;
    uint32_t max_layers;
    unsigned blit_fbo, keyboard_fbo, keyboard_texture;
    unsigned resolve_fbo, resolve_texture, resolve_format;
    int resolve_width, resolve_height;
    unsigned cinema_fbo, cinema_texture;
    bool cinema_cached;
    unsigned mirror_fbo, mirror_texture, mirror_format;
    int mirror_width, mirror_height;
    bool mirror_saved;
    int keyboard_hover;
    bool keyboard_shifted;
    VrKeyboard keyboard;
#ifdef SVENVR_HAVE_VULKAN
    VrVulkanDevice vulkan;
#endif
#ifdef SVENVR_HAVE_WORLD
    VrFoveation foveation;
    VrVulkanEye foveated_eyes[2];
    VrFoveatedFrame foveated_frame;
    unsigned reported_foveated_layers, foveated_rejections;
    XrCompositionLayerDepthInfoKHR depth_frame[2];
    float depth_near, depth_far;
    bool depth_composition, reported_depth;
    struct VrVulkanScene *native_scene;
#endif
    VrImage hud;
    unsigned char *gl_hud_pixels;
    unsigned hud_fbo, hud_texture;
    int hud_width, hud_height;
    bool hud_ready, hud_wrist, hud_docked, reported_wrist_hud, hud_layer_unavailable;
    unsigned hud_weapon_hand;
    XrRect2Di hud_regions[VrHudRegions];
#ifdef _WIN32
    struct ID3D11Device *d3d_device;
    struct ID3D11DeviceContext *d3d_context;
#endif
    VrPanelLayout panel_layout;
    VrPanelAnchor panel_anchor;
    XrTime *local_origin_changes;
    size_t local_origin_count;
    bool local_origin_changed;
    VrPanelHit panel_pointer, aim_dot[2];
    VrAimBeam aim_beam;
    float comfort_level;
    float world_dark;
    float eye_height_adjust; /* Applied vertical offset in tracking metres. */
    bool running, focused, begun, render, stopping, position_tracked;
    bool head_orientation_lost; /* An attempted view locate lacks tracked orientation. */
    bool scope_layer_exclusive, scope_layer_unavailable;
} VrSession;

static inline bool vr_session_has_scope(const VrSession *vr)
{
    return vr->max_layers >= 2 && vr->scope.swapchain && !vr->scope_layer_unavailable;
}

bool vr_session_create(VrSession *vr);
bool vr_session_restart(VrSession *vr);
void vr_session_destroy(VrSession *vr);
bool vr_session_prepare_ordinary_eyes(VrSession *vr);
#ifdef SVENVR_HAVE_WORLD
/* Call only after retiring outstanding eye draws and freeing their framebuffers. */
void vr_session_release_foveation(VrSession *vr);
#endif
bool vr_begin_frame(VrSession *vr);
bool vr_capture(VrSession *vr, VrImage *image, unsigned source, int width, int height);
bool vr_capture_weapon_grid(VrSession *vr, const VrWeaponGrid *grid, XrPosef pose);
int vr_capture_hud(VrSession *vr, int width, int height, int (*redraw)(float, int),
    float time, int intermission);
bool vr_end_frame(VrSession *vr, bool stereo, bool panel);
bool vr_capture_cinema(VrSession *vr, bool camera, int width, int height, float light);
void vr_save_desktop_view(VrSession *vr, int width, int height);
void vr_restore_desktop_view(VrSession *vr, int width, int height);
#endif
