#ifndef SVENVR_MENU_KEYBOARD_H
#define SVENVR_MENU_KEYBOARD_H

#include "menu_panel.h"

enum { VrKeyboardWidth = 400, VrKeyboardHeight = 144 };
#define VR_KEYBOARD_TOP .48f

typedef enum { VR_KEY_NONE = 0, VR_KEY_SHIFT = 256, VR_KEY_BACK, VR_KEY_ENTER, VR_KEY_DONE } VrSpecialKey;
typedef struct {
    bool visible, shifted, chat, ready, toggle_ready, external;
} VrKeyboard;

bool vr_keyboard_toggle(VrKeyboard *keyboard, bool available, bool pressed);
int vr_keyboard_hit(VrPanelHit hit);
int vr_keyboard_press(VrKeyboard *keyboard, int index, float trigger);
void vr_keyboard_pixels(uint8_t *pixels, bool shift, int hover);

#endif
