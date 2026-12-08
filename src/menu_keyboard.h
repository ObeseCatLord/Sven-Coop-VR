#ifndef SVENVR_MENU_KEYBOARD_H
#define SVENVR_MENU_KEYBOARD_H

#include "menu_panel.h"

enum { VrKeyboardWidth = 400, VrKeyboardHeight = 168 };
#define VR_KEYBOARD_TOP .42f

typedef enum {
    VR_KEY_NONE = 0, VR_KEY_SHIFT = 256, VR_KEY_BACK, VR_KEY_ENTER, VR_KEY_DONE,
    VR_KEY_HOME, VR_KEY_LEFT, VR_KEY_UP, VR_KEY_DOWN, VR_KEY_RIGHT, VR_KEY_END, VR_KEY_DELETE, VR_KEY_TAB
} VrSpecialKey;
typedef struct {
    bool visible, shifted, chat, ready, toggle_ready, external;
    int repeat_index;
    uint32_t repeat_from, repeat_delay;
} VrKeyboard;

bool vr_keyboard_toggle(VrKeyboard *keyboard, bool available, bool pressed);
int vr_keyboard_hit(VrPanelHit hit);
int vr_keyboard_press(VrKeyboard *keyboard, int index, float trigger, uint32_t now);
void vr_keyboard_pixels(uint8_t *pixels, bool shift, int hover);
void vr_panel_pixels_rect(uint8_t *pixels, unsigned stride, unsigned x, unsigned y,
    unsigned width, unsigned height, const uint8_t color[4]);
void vr_panel_pixels_label(uint8_t *pixels, unsigned stride, unsigned x, unsigned y,
    unsigned width, unsigned height, const char *label, const uint8_t color[4]);

#endif
