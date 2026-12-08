#ifndef SVENVR_VULKAN_SCOPE_PIXELS_H
#define SVENVR_VULKAN_SCOPE_PIXELS_H

#include "session.h"

bool probe_scope_readback_requested(void);
void probe_scope_acquire(XrSwapchain swapchain, uint32_t index);
void probe_scope_release(XrSwapchain swapchain);
bool probe_scope_magnification(VrSession *vr, const float origin[3], const float eyes[2][3],
    const float matrices[2][16], float pitch, float yaw, float far_plane);

#endif
