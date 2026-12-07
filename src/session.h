#ifndef SVEN_VR_SESSION_H
#define SVEN_VR_SESSION_H
#include "controls.h"
#include "menu_panel.h"

typedef struct {
    XrSwapchain swapchain;
    int width, height;
    unsigned count;
    unsigned *textures;
#ifdef _WIN32
    struct XrSwapchainImageD3D11KHR *d3d_images;
    unsigned staging_texture, staging_read_format;
    void *staging_pixels;
#endif
} VrImage;

typedef struct {
    XrInstance instance;
    XrSession session;
    XrSpace local, head;
    XrView views[2];
    XrTime time;
    VrControls controls;
    VrHand hands[2];
    VrImage eyes[2], panel;
    unsigned blit_fbo;
#ifdef _WIN32
    struct ID3D11Device *d3d_device;
    struct ID3D11DeviceContext *d3d_context;
#endif
    VrPanelLayout panel_layout;
    VrPanelHit panel_pointer;
    float comfort_level;
    bool running, focused, begun, render, stopping, position_tracked;
} VrSession;

bool vr_session_create(VrSession *vr);
void vr_session_destroy(VrSession *vr);
bool vr_begin_frame(VrSession *vr);
bool vr_capture(VrSession *vr, VrImage *image, int width, int height);
bool vr_end_frame(VrSession *vr, bool stereo, bool panel);
#endif
