#ifndef SVENVR_EYE_MASK_H
#define SVENVR_EYE_MASK_H

typedef struct { int x, y, width, height; } VrEyeMaskRect;

/* Symmetric framebuffer borders, shared by the GL and Vulkan eye passes. */
static inline unsigned vr_eye_mask_rects(VrEyeMaskRect rects[4], int width, int height, float level)
{
    if (!(level > 0 && level <= 1) || width <= 0 || height <= 0) return 0;
    int inset_x = (int)(width * (level * .5) + .5);
    int inset_y = (int)(height * (level * .5) + .5);
    if (inset_x >= width - inset_x || inset_y >= height - inset_y) {
        rects[0] = (VrEyeMaskRect){0, 0, width, height};
        return 1;
    }

    unsigned count = 0;
    if (inset_y) {
        rects[count++] = (VrEyeMaskRect){0, 0, width, inset_y};
        rects[count++] = (VrEyeMaskRect){0, height - inset_y, width, inset_y};
    }
    if (inset_x) {
        int center_height = height - 2*inset_y;
        rects[count++] = (VrEyeMaskRect){0, inset_y, inset_x, center_height};
        rects[count++] = (VrEyeMaskRect){width - inset_x, inset_y, inset_x, center_height};
    }
    return count;
}

/* Draw into the currently bound draw framebuffer. */
void vr_draw_eye_mask(int width, int height, float level);

#endif
