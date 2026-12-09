#include "hud_wrist.h"
#include <math.h>
#include <stddef.h>

void vr_hud_split_rects(XrRect2Di rects[VrHudRegions], const unsigned char *pixels,
    int width, int height, bool bottom_up)
{
    /* Partition the stock HUD into two lower corners and two head-relative
     * regions. Every source pixel belongs to exactly one region. */
    const int bottom = height * 3 / 4, left = width * 2 / 5, right = width - left;
    const int bounds[VrHudRegions][4] = {
        {0, 0, width, bottom}, {left, bottom, right, height},
        {0, bottom, left, height}, {right, bottom, width, height},
    };
    for (unsigned i = 0; i < VrHudRegions; ++i) {
        rects[i] = (XrRect2Di){0};
        const int *box = bounds[i];
        int x_min = box[2], y_min = box[3], x_max = -1, y_max = -1;
        for (int y = box[1]; y < box[3]; ++y) {
            unsigned row = bottom_up ? height - 1 - y : y;
            const unsigned char *alpha = pixels + ((size_t)row * width + box[0])*4 + 3;
            for (int x = box[0]; x < box[2]; ++x, alpha += 4) {
                if (!*alpha) continue;
                if (x < x_min) x_min = x;
                if (x > x_max) x_max = x;
                if (y < y_min) y_min = y;
                y_max = y;
            }
        }
        if (x_max >= 0) rects[i] = (XrRect2Di){
            {x_min, y_min}, {x_max-x_min+1, y_max-y_min+1}
        };
    }
}

static XrQuaternionf multiply(XrQuaternionf a, XrQuaternionf b)
{
    return (XrQuaternionf){
        a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
        a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
        a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
        a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z
    };
}

static void mount_wrist(XrCompositionLayerQuad *quad, const VrHand *hand, unsigned side,
    bool weapon_mount)
{
    /* Match Lambda1VR's aim-relative mounting at the tracked palm. */
    const float degrees = .01745329252f, inward = side == 0 ? 1.f : -1.f;
    float tilt = (weapon_mount ? 0.f : -20.f) * .5f * degrees;
    float yaw = (weapon_mount ? 20.f : 90.f) * inward * .5f * degrees;
    XrQuaternionf lean = {sinf(tilt), 0, 0, cosf(tilt)}, turn = {0, sinf(yaw), 0, cosf(yaw)};
    quad->pose.orientation = multiply(hand->aim.orientation, multiply(turn, lean));
    XrVector3f offset = weapon_mount ? (XrVector3f){.01f*inward, .02f, -.05f} :
        (XrVector3f){.025f*inward, .035f, -.02f};
    offset = vr_tracking_rotate(hand->aim.orientation, offset);
    quad->pose.position = (XrVector3f){hand->grip.position.x + offset.x,
        hand->grip.position.y + offset.y, hand->grip.position.z + offset.z};
}

unsigned vr_hud_wrist_quads(XrCompositionLayerQuad quads[VrHudRegions],
    const XrCompositionLayerQuad *full, const XrRect2Di rects[VrHudRegions], XrSpace local,
    const VrHand hands[2], unsigned weapon_hand, bool docked, unsigned available_layers)
{
    const unsigned support_hand = docked ? weapon_hand : 1u - weapon_hand;
    unsigned total = 0;
    if (weapon_hand > 1 || !local || (!rects[VrHudStatus].extent.width && !rects[VrHudAmmo].extent.width))
        return 0;
    if (rects[VrHudStatus].extent.width && (!hands[support_hand].grip_valid || !hands[support_hand].aim_valid))
        return 0;
    if (rects[VrHudAmmo].extent.width && (!hands[weapon_hand].grip_valid || !hands[weapon_hand].aim_valid))
        return 0;
    float width = full->subImage.imageRect.extent.width, height = full->subImage.imageRect.extent.height;
    for (unsigned i = 0; i < VrHudRegions; ++i) {
        const XrRect2Di rect = rects[i];
        if (!rect.extent.width) continue;
        if (total == available_layers) return 0;
        XrCompositionLayerQuad *quad = &quads[total++];
        *quad = *full;
        quad->subImage.imageRect = rect;
        if (i == VrHudStatus || i == VrHudAmmo) {
            unsigned side = i == VrHudAmmo ? weapon_hand : support_hand;
            quad->space = local;
            const float metres_per_pixel = .0005f;
            quad->size.width = rect.extent.width * metres_per_pixel;
            quad->size.height = rect.extent.height * metres_per_pixel * (full->size.height / full->size.width) * width / height;
            mount_wrist(quad, &hands[side], side, i == VrHudAmmo || docked);
            if (i == VrHudStatus && docked && rects[VrHudAmmo].extent.height) {
                float metres_per_row = quad->size.height / rect.extent.height;
                float gap = .005f + (rect.extent.height + rects[VrHudAmmo].extent.height) * metres_per_row * .5f;
                XrVector3f up = vr_tracking_rotate(quad->pose.orientation, (XrVector3f){0, gap, 0});
                quad->pose.position.x -= up.x;
                quad->pose.position.y -= up.y;
                quad->pose.position.z -= up.z;
            }
        } else {
            quad->size.width *= rect.extent.width / width;
            quad->size.height *= rect.extent.height / height;
            quad->pose.position.x += ((rect.offset.x + rect.extent.width*.5f) / width - .5f) * full->size.width;
            quad->pose.position.y -= ((rect.offset.y + rect.extent.height*.5f) / height - .5f) * full->size.height;
        }
    }
    return total;
}
