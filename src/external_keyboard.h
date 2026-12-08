#ifndef SVENVR_EXTERNAL_KEYBOARD_H
#define SVENVR_EXTERNAL_KEYBOARD_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    VR_EXTERNAL_PENDING, VR_EXTERNAL_FAILED, VR_EXTERNAL_ACCEPTED, VR_EXTERNAL_CANCELED, VR_EXTERNAL_DISMISSED,
} VrExternalKeyboardResult;

bool vr_external_keyboard_open(const char *provider, bool password);
VrExternalKeyboardResult vr_external_keyboard_poll(char *text, size_t size);
void vr_external_keyboard_close(void);

#endif
