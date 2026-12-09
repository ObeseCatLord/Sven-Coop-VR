#ifndef SVENVR_HUD_WRIST_H
#define SVENVR_HUD_WRIST_H

#include "controls.h"

enum { VrHudUpper, VrHudCenter, VrHudStatus, VrHudAmmo, VrHudRegions };

/* Rectangles are measured from the top for layout, regardless of memory order. */
void vr_hud_split_rects(XrRect2Di rects[VrHudRegions], const unsigned char *pixels,
    int width, int height, bool bottom_up);
/* Return zero when the caller should submit the full head-relative HUD. */
unsigned vr_hud_wrist_quads(XrCompositionLayerQuad quads[VrHudRegions],
    const XrCompositionLayerQuad *full, const XrRect2Di rects[VrHudRegions], XrSpace local,
    const VrHand hands[2], unsigned weapon_hand, bool docked, unsigned available_layers);

#endif
