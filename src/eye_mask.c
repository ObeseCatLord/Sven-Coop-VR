#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <GL/gl.h>
#include "eye_mask.h"

void vr_draw_eye_mask(int width, int height, float level)
{
    if (!(level > 0 && level <= 1) || width <= 0 || height <= 0) return;
    int inset_x = (int)(width * (level * .5f) + .5f);
    int inset_y = (int)(height * (level * .5f) + .5f);
    if (!inset_x && !inset_y) return;

    GLint previous_box[4];
    GLfloat previous_clear[4];
    GLboolean previous_mask[4];
    GLboolean previous_scissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, previous_box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, previous_clear);
    glGetBooleanv(GL_COLOR_WRITEMASK, previous_mask);
    glEnable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glClearColor(0, 0, 0, 1);

    glScissor(0, 0, width, inset_y);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(0, height - inset_y, width, inset_y);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(0, 0, inset_x, height);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(width - inset_x, 0, inset_x, height);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(previous_box[0], previous_box[1], previous_box[2], previous_box[3]);
    glClearColor(previous_clear[0], previous_clear[1], previous_clear[2], previous_clear[3]);
    glColorMask(previous_mask[0], previous_mask[1], previous_mask[2], previous_mask[3]);
    if (!previous_scissor) glDisable(GL_SCISSOR_TEST);
}
