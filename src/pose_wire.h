#ifndef SVENVR_POSE_WIRE_H
#define SVENVR_POSE_WIRE_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { VrPackedPoseSize = 51 };

/* The relay encodes each field most significant digit first. */
static inline bool vr_pose_unpack(const char *packet, size_t length, int values[20])
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    static const unsigned widths[20] = {3, 1, 6, 3, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};
    if (length != VrPackedPoseSize || memcmp(packet, "\002SVIB ", 6) || packet[length - 1]) return false;
    const char *digit = packet + 6;
    for (unsigned field = 0; field < sizeof(widths)/sizeof(*widths); ++field) {
        uint64_t value = 0;
        for (unsigned i = 0; i < widths[field]; ++i) {
            const char *symbol = memchr(alphabet, *digit++, sizeof(alphabet) - 1);
            if (!symbol) return false;
            value = value * 64 + (unsigned)(symbol - alphabet);
        }
        if (value > INT_MAX) return false;
        values[field] = (int)value;
        if (field >= 5) values[field] -= 180;
    }
    ++values[1];
    return true;
}

#endif
