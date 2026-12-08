#ifndef SVENVR_VIEW_AXES_H
#define SVENVR_VIEW_AXES_H

#include <math.h>

static inline void vr_world_view_axes(float pitch, float yaw, float roll, float right[3], float up[3], float forward[3])
{
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
    float cr = cosf(roll), sr = sinf(roll);
    right[0] = cr*sy - sr*sp*cy;
    right[1] = -cr*cy - sr*sp*sy;
    right[2] = -sr*cp;
    up[0] = cr*sp*cy + sr*sy;
    up[1] = cr*sp*sy - sr*cy;
    up[2] = cr*cp;
    forward[0] = cp*cy;
    forward[1] = cp*sy;
    forward[2] = -sp;
}

static inline void vr_model_view_projection(float out[16], const float view_projection[16],
    const float origin[3], const float columns[3][3])
{
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 3; ++column)
            out[column*4 + row] = view_projection[row]*columns[column][0] +
                view_projection[4 + row]*columns[column][1] + view_projection[8 + row]*columns[column][2];
        out[12 + row] = view_projection[row]*origin[0] + view_projection[4 + row]*origin[1] +
            view_projection[8 + row]*origin[2] + view_projection[12 + row];
    }
}

#endif
