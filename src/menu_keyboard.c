#include "menu_keyboard.h"
#include <math.h>
#include <string.h>

enum { Columns = 10, TextRows = 5, Rows = 7,
    KeyWidth = VrKeyboardWidth / Columns, KeyHeight = VrKeyboardHeight / Rows };

static const char lower[TextRows][Columns+1] = {
    "1234567890", "qwertyuiop", "asdfghjkl;", "zxcvbnm,./", "-=[]\\'`",
};
static const char upper[TextRows][Columns+1] = {
    "!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL:", "ZXCVBNM<>?", "_+{}|\"~",
};
typedef struct {
    unsigned row, start, width;
    int code;
    const char *label;
    bool repeat;
} KeyboardAction;

static const KeyboardAction actions[] = {
    {5, 0, 2, VR_KEY_SHIFT, "SHIFT", false}, {5, 2, 3, ' ', "SPACE", false},
    {5, 5, 1, VR_KEY_BACK, "BKSP", true}, {5, 6, 2, VR_KEY_ENTER, "ENTER", false},
    {5, 8, 2, VR_KEY_DONE, "DONE", false},
    {6, 0, 2, VR_KEY_HOME, "HOME", false}, {6, 2, 1, VR_KEY_LEFT, "LEFT", true},
    {6, 3, 1, VR_KEY_UP, "UP", true}, {6, 4, 1, VR_KEY_DOWN, "DOWN", true},
    {6, 5, 1, VR_KEY_RIGHT, "RIGHT", true}, {6, 6, 1, VR_KEY_END, "END", false},
    {6, 7, 1, VR_KEY_DELETE, "DEL", true}, {6, 8, 2, VR_KEY_TAB, "TAB", false},
};

static const KeyboardAction *key_action(unsigned row, unsigned column)
{
    for (unsigned i = 0; i < sizeof(actions)/sizeof(*actions); ++i)
        if (row == actions[i].row && column >= actions[i].start && column < actions[i].start+actions[i].width)
            return &actions[i];
    return NULL;
}

/* Five columns per glyph, with the low bit at the top. */
static const uint8_t glyphs[128][5] = {
    ['A']={0x7e,0x09,0x09,0x09,0x7e}, ['B']={0x7f,0x49,0x49,0x49,0x36},
    ['C']={0x3e,0x41,0x41,0x41,0x22}, ['D']={0x7f,0x41,0x41,0x22,0x1c},
    ['E']={0x7f,0x49,0x49,0x49,0x41}, ['F']={0x7f,0x09,0x09,0x09,0x01},
    ['G']={0x3e,0x41,0x49,0x49,0x7a}, ['H']={0x7f,0x08,0x08,0x08,0x7f},
    ['I']={0x00,0x41,0x7f,0x41,0x00}, ['J']={0x20,0x40,0x41,0x3f,0x01},
    ['K']={0x7f,0x08,0x14,0x22,0x41}, ['L']={0x7f,0x40,0x40,0x40,0x40},
    ['M']={0x7f,0x02,0x04,0x02,0x7f}, ['N']={0x7f,0x02,0x04,0x08,0x7f},
    ['O']={0x3e,0x41,0x41,0x41,0x3e}, ['P']={0x7f,0x09,0x09,0x09,0x06},
    ['Q']={0x3e,0x41,0x51,0x21,0x5e}, ['R']={0x7f,0x09,0x19,0x29,0x46},
    ['S']={0x26,0x49,0x49,0x49,0x32}, ['T']={0x01,0x01,0x7f,0x01,0x01},
    ['U']={0x3f,0x40,0x40,0x40,0x3f}, ['V']={0x1f,0x20,0x40,0x20,0x1f},
    ['W']={0x7f,0x20,0x10,0x20,0x7f}, ['X']={0x63,0x14,0x08,0x14,0x63},
    ['Y']={0x03,0x04,0x78,0x04,0x03}, ['Z']={0x61,0x51,0x49,0x45,0x43},
    ['a']={0x20,0x54,0x54,0x54,0x78}, ['b']={0x7f,0x48,0x44,0x44,0x38},
    ['c']={0x38,0x44,0x44,0x44,0x20}, ['d']={0x38,0x44,0x44,0x48,0x7f},
    ['e']={0x38,0x54,0x54,0x54,0x18}, ['f']={0x08,0x7e,0x09,0x01,0x02},
    ['g']={0x0c,0x52,0x52,0x52,0x3e}, ['h']={0x7f,0x08,0x04,0x04,0x78},
    ['i']={0x00,0x44,0x7d,0x40,0x00}, ['j']={0x20,0x40,0x44,0x3d,0x00},
    ['k']={0x7f,0x10,0x28,0x44,0x00}, ['l']={0x00,0x41,0x7f,0x40,0x00},
    ['m']={0x7c,0x04,0x18,0x04,0x78}, ['n']={0x7c,0x08,0x04,0x04,0x78},
    ['o']={0x38,0x44,0x44,0x44,0x38}, ['p']={0x7c,0x14,0x14,0x14,0x08},
    ['q']={0x08,0x14,0x14,0x18,0x7c}, ['r']={0x7c,0x08,0x04,0x04,0x08},
    ['s']={0x48,0x54,0x54,0x54,0x20}, ['t']={0x04,0x3f,0x44,0x40,0x20},
    ['u']={0x3c,0x40,0x40,0x20,0x7c}, ['v']={0x1c,0x20,0x40,0x20,0x1c},
    ['w']={0x3c,0x40,0x30,0x40,0x3c}, ['x']={0x44,0x28,0x10,0x28,0x44},
    ['y']={0x0c,0x50,0x50,0x50,0x3c}, ['z']={0x44,0x64,0x54,0x4c,0x44},
    ['0']={0x3e,0x51,0x49,0x45,0x3e}, ['1']={0x00,0x42,0x7f,0x40,0x00},
    ['2']={0x42,0x61,0x51,0x49,0x46}, ['3']={0x21,0x41,0x45,0x4b,0x31},
    ['4']={0x18,0x14,0x12,0x7f,0x10}, ['5']={0x27,0x45,0x45,0x45,0x39},
    ['6']={0x3c,0x4a,0x49,0x49,0x30}, ['7']={0x01,0x71,0x09,0x05,0x03},
    ['8']={0x36,0x49,0x49,0x49,0x36}, ['9']={0x06,0x49,0x49,0x29,0x1e},
    ['!']={0,0,0x5f,0,0}, ['@']={0x3e,0x41,0x5d,0x55,0x1e},
    ['#']={0x14,0x7f,0x14,0x7f,0x14}, ['$']={0x24,0x2a,0x7f,0x2a,0x12},
    ['%']={0x43,0x33,0x08,0x66,0x61}, ['^']={4,2,1,2,4},
    ['&']={0x36,0x49,0x56,0x20,0x50}, ['*']={0x14,8,0x3e,8,0x14},
    ['(']={0,0x1c,0x22,0x41,0}, [')']={0,0x41,0x22,0x1c,0},
    ['-']={8,8,8,8,8}, ['_']={0x40,0x40,0x40,0x40,0x40}, ['=']={0x14,0x14,0x14,0x14,0x14},
    ['+']={8,8,0x3e,8,8}, ['[']={0,0x7f,0x41,0x41,0}, [']']={0,0x41,0x41,0x7f,0},
    ['{']={8,0x36,0x41,0,0}, ['}']={0,0,0x41,0x36,8},
    ['\\']={1,2,4,8,0x10}, ['|']={0,0,0x7f,0,0}, ['\'']={0,0,3,0,0},
    ['"']={0,3,0,3,0}, ['`']={0,1,2,0,0}, ['~']={8,4,8,0x10,8},
    [';']={0,0x40,0x26,0,0}, [':']={0,0,0x36,0,0},
    [',']={0,0x40,0x20,0,0}, ['.']={0,0,0x60,0,0},
    ['/']={0x20,0x10,8,4,2}, ['?']={2,1,0x51,9,6},
    ['<']={8,0x14,0x22,0x41,0}, ['>']={0,0x41,0x22,0x14,8},
};

bool vr_keyboard_toggle(VrKeyboard *keyboard, bool available, bool pressed)
{
    if (!available || !pressed) {
        keyboard->toggle_ready = available;
        return false;
    }
    if (!keyboard->toggle_ready) return false;
    keyboard->toggle_ready = false;
    keyboard->ready = false;
    keyboard->repeat_index = -1;
    keyboard->shifted = false;
    keyboard->visible = !keyboard->visible;
    return true;
}

int vr_keyboard_hit(VrPanelHit hit)
{
    if (!hit.inside || !(hit.u >= 0 && hit.u < 1) || !(hit.v >= VR_KEYBOARD_TOP && hit.v < 1))
        return -1;
    unsigned row = (unsigned)fminf(Rows-1, (hit.v-VR_KEYBOARD_TOP) * Rows / (1-VR_KEYBOARD_TOP));
    unsigned column = (unsigned)fminf(Columns-1, hit.u*Columns);
    if (row < TextRows) return lower[row][column] ? (int)(row*Columns+column) : -1;
    const KeyboardAction *action = key_action(row, column);
    return action ? (int)(row*Columns+action->start) : -1;
}

int vr_keyboard_press(VrKeyboard *keyboard, int index, float trigger, uint32_t now)
{
    if (!keyboard->visible || !isfinite(trigger)) {
        keyboard->ready = false;
        keyboard->repeat_index = -1;
        return VR_KEY_NONE;
    }
    if (trigger <= .45f) {
        keyboard->ready = true;
        keyboard->repeat_index = -1;
    }
    if (index != keyboard->repeat_index) keyboard->repeat_index = -1;
    if (trigger <= .55f) return VR_KEY_NONE;
    unsigned row = (unsigned)index/Columns, column = (unsigned)index%Columns;
    const KeyboardAction *action = key_action(row, column);
    if (!keyboard->ready) {
        if (!action || index != keyboard->repeat_index || now - keyboard->repeat_from < keyboard->repeat_delay)
            return VR_KEY_NONE;
        keyboard->repeat_from = now;
        keyboard->repeat_delay = 75;
        return action->code;
    }
    keyboard->ready = false;
    if (index < 0 || index >= Rows*Columns) return VR_KEY_NONE;
    if (row < TextRows) {
        int key = (keyboard->shifted ? upper : lower)[row][column];
        keyboard->shifted = false;
        return key;
    }
    if (!action) return VR_KEY_NONE;
    if (action->code == VR_KEY_SHIFT) keyboard->shifted = !keyboard->shifted;
    if (action->repeat) {
        keyboard->repeat_index = index;
        keyboard->repeat_from = now;
        keyboard->repeat_delay = 350;
    }
    return action->code;
}

void vr_panel_pixels_rect(uint8_t *pixels, unsigned stride, unsigned x, unsigned y,
    unsigned width, unsigned height, const uint8_t color[4])
{
    for (unsigned row = y; row < y+height; ++row)
        for (unsigned col = x; col < x+width; ++col)
            memcpy(pixels+4*(row*stride+col), color, 4);
}

void vr_panel_pixels_label(uint8_t *pixels, unsigned stride, unsigned x, unsigned y,
    unsigned width, unsigned height, const char *label, const uint8_t color[4])
{
    unsigned length = (unsigned)strlen(label), glyph_width = length ? 6*length-1 : 0;
    if (!length || glyph_width > width || height < 7) return;
    unsigned scale = glyph_width*2 <= width && height >= 14 ? 2 : 1;
    unsigned start = x + (width-glyph_width*scale)/2;
    for (unsigned i = 0; i < length; ++i) {
        unsigned char letter = (unsigned char)label[i];
        if (letter >= 128) letter = '?';
        for (unsigned col = 0; col < 5; ++col)
            for (unsigned row = 0; row < 7; ++row)
                if (glyphs[letter][col] & (1u << row))
                    vr_panel_pixels_rect(pixels, stride, start + (i*6+col)*scale,
                        y + (height-7*scale)/2 + row*scale, scale, scale, color);
    }
}

static void key_pixels(uint8_t *pixels, unsigned x, unsigned y, unsigned width,
    const char *label, bool hover, bool selected)
{
    const uint8_t regular[] = {40, 54, 76, 255}, highlighted[] = {40, 101, 152, 255};
    const uint8_t active[] = {64, 89, 135, 255}, text[] = {242, 248, 255, 255};
    vr_panel_pixels_rect(pixels, VrKeyboardWidth, x+1, y+1, width-2, KeyHeight-2,
        hover ? highlighted : selected ? active : regular);
    vr_panel_pixels_label(pixels, VrKeyboardWidth, x+1, y, width-2, KeyHeight, label, text);
}

void vr_keyboard_pixels(uint8_t *pixels, bool shift, int hover)
{
    const uint8_t background[] = {12, 18, 28, 255};
    vr_panel_pixels_rect(pixels, VrKeyboardWidth, 0, 0, VrKeyboardWidth, VrKeyboardHeight, background);
    for (unsigned row = 0; row < TextRows; ++row) {
        const char *keys = (shift ? upper : lower)[row];
        for (unsigned col = 0; keys[col]; ++col)
            key_pixels(pixels, col*KeyWidth, row*KeyHeight, KeyWidth,
                (const char[2]){keys[col], 0}, hover == (int)(row*Columns+col), false);
    }
    for (unsigned i = 0; i < sizeof(actions)/sizeof(*actions); ++i) {
        const KeyboardAction *action = &actions[i];
        key_pixels(pixels, action->start*KeyWidth, action->row*KeyHeight, action->width*KeyWidth,
            action->label, hover == (int)(action->row*Columns+action->start),
            shift && action->code == VR_KEY_SHIFT);
    }
}
