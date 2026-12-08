#ifndef SVENVR_AIM_BEAM_H
#define SVENVR_AIM_BEAM_H

#include <math.h>
#include <stdbool.h>

typedef struct { float start[3], end[3]; bool valid; } VrAimBeam;

#define VR_AIM_BEAM_RGB .84f, .13f, .13f
#define VR_AIM_BEAM_OPACITY .38f

/* The same camera-facing ribbon fits the GL and Vulkan depth passes. */
static inline bool vr_aim_beam_axes(const VrAimBeam *beam, const float eye[3],
    float along[3], float side[3])
{
    if (!beam->valid) return false;
    float view[3];
    for (unsigned i = 0; i < 3; ++i) {
        along[i] = beam->end[i] - beam->start[i];
        view[i] = eye[i] - beam->start[i];
    }
    side[0] = along[1]*view[2] - along[2]*view[1];
    side[1] = along[2]*view[0] - along[0]*view[2];
    side[2] = along[0]*view[1] - along[1]*view[0];
    float length = hypotf(hypotf(side[0], side[1]), side[2]);
    if (!isfinite(length) || length < .001f) return false;
    for (unsigned i = 0; i < 3; ++i) side[i] *= .25f/length;
    return true;
}

#endif
