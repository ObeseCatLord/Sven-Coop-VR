#ifndef SVEN_VR_SESSION_H
#define SVEN_VR_SESSION_H
#include "controls.h"

#define SVENVR_PANEL_DISTANCE 2.0f
#define SVENVR_PANEL_WIDTH 2.0f

typedef struct {
    XrSwapchain swapchain;
    int width, height;
    unsigned count;
    unsigned *textures;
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
    float panel_height;
    bool running, focused, begun, render, stopping;
} VrSession;

bool vr_session_create(VrSession *vr);
void vr_session_destroy(VrSession *vr);
bool vr_begin_frame(VrSession *vr);
bool vr_capture(VrSession *vr, VrImage *image, int width, int height);
bool vr_end_frame(VrSession *vr, bool stereo, bool panel);
#endif
