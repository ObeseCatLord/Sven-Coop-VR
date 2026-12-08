#ifndef SVENVR_GRENADE_COMMAND_H
#define SVENVR_GRENADE_COMMAND_H

#include <math.h>
#include <stdbool.h>

/* Sven 5.26 allocates six bits for impact_index and eighth-unit precision
 * for impact_position. Each axis carries seven bits of hand offset and
 * eight bits of launch velocity. The accompanying stock attack release
 * carries the sample through command backup and loss as one record. */
enum { SVENVR_GRENADE_MARKER = 61 };
#define SVENVR_GRENADE_PROBE ".svenvrthrow 1"
#define SVENVR_GRENADE_REPLY "\002SVTG1"

static inline bool vr_grenade_pack(const float offset[3], const float speed[3], float packed[3])
{
    float distance_squared = 0, speed_squared = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (!(offset[i] >= -63.f && offset[i] <= 63.f && speed[i] >= -324.f && speed[i] <= 324.f))
            return false;
        unsigned position = (unsigned)(lroundf(offset[i]) + 64);
        unsigned velocity = (unsigned)(lroundf(speed[i] / 3.f) + 128);
        float p = (float)position - 64.f, v = ((float)velocity - 128.f) * 3.f;
        distance_squared += p*p;
        speed_squared += v*v;
        packed[i] = (position * 256 + velocity) * .125f;
    }
    return distance_squared <= 64.f*64.f && speed_squared >= 16.f*16.f && speed_squared <= 324.f*324.f;
}

static inline bool vr_grenade_unpack(const float packed[3], float offset[3], float speed[3])
{
    float distance_squared = 0, speed_squared = 0;
    for (unsigned i = 0; i < 3; ++i) {
        float raw = packed[i] * 8.f;
        if (!(raw >= 0.f && raw <= 32767.f)) return false;
        unsigned bits = (unsigned)raw;
        if ((float)bits != raw) return false;
        offset[i] = (float)(bits >> 8) - 64.f;
        speed[i] = ((float)(bits & 255u) - 128.f) * 3.f;
        distance_squared += offset[i]*offset[i];
        speed_squared += speed[i]*speed[i];
    }
    return distance_squared <= 64.f*64.f && speed_squared >= 16.f*16.f && speed_squared <= 324.f*324.f;
}

#endif
