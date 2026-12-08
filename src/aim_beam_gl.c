#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <GL/gl.h>
#include "aim_beam_gl.h"

void vr_draw_aim_beam_gl(const VrAimBeam *beam, const float eye[3])
{
    float along[3], side[3], corners[4][3];
    if (!vr_aim_beam_axes(beam, eye, along, side)) return;
    for (unsigned i = 0; i < 3; ++i) {
        corners[0][i] = beam->start[i] - side[i];
        corners[1][i] = beam->start[i] + side[i];
        corners[2][i] = corners[1][i] + along[i];
        corners[3][i] = corners[0][i] + along[i];
    }

    /* The stock transparent pass has already set the world matrices and depth range. */
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glColor4f(VR_AIM_BEAM_RGB, VR_AIM_BEAM_OPACITY);
    glBegin(GL_TRIANGLE_FAN);
    for (unsigned i = 0; i < 4; ++i) glVertex3fv(corners[i]);
    glEnd();
    glPopAttrib();
}
