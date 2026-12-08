#ifndef SVENVR_LADDER_COMMAND_H
#define SVENVR_LADDER_COMMAND_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

enum { SVENVR_LADDER_MARKER = 60, SVENVR_LADDER_DIRECTION_BUTTONS = 0x618 };
#define SVENVR_LADDER_PROBE ".svenvrladder 1"
#define SVENVR_LADDER_REPLY "\002SVLD1"

/* Sven transmits impact coordinates in eighths. Offset the signed pitch so
 * neither angle requires a sign bit, and reserve the third coordinate. */
static inline bool vr_ladder_pack(float pitch, float yaw, float packed[3])
{
    if (!(pitch >= -89.f && pitch <= 89.f) || !isfinite(yaw)) return false;
    yaw = fmodf(yaw, 360.f);
    if (yaw < 0.f) yaw += 360.f;
    packed[0] = roundf((pitch + 89.f)*8.f)*.125f;
    packed[1] = roundf(yaw*8.f)*.125f;
    if (packed[1] == 360.f) packed[1] = 0.f;
    packed[2] = 0.f;
    return true;
}

static inline bool vr_ladder_unpack(const float packed[3], float angles[3])
{
    if (!(packed[0] >= 0.f && packed[0] <= 178.f && packed[1] >= 0.f && packed[1] < 360.f) ||
        packed[2] != 0.f || floorf(packed[0]*8.f) != packed[0]*8.f ||
        floorf(packed[1]*8.f) != packed[1]*8.f)
        return false;
    angles[0] = packed[0] - 89.f;
    angles[1] = packed[1];
    angles[2] = 0.f;
    return true;
}
#endif
