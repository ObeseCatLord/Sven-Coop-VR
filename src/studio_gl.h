#ifndef SVENVR_STUDIO_GL_H
#define SVENVR_STUDIO_GL_H

#include "studio_mesh.h"

typedef struct {
    unsigned texture, revision, rows;
    void *context;
} VrStudioGl;

bool vr_studio_gl_draw(VrStudioGl *gl, const VrStudioFrame *frame, const float eye[3]);
void vr_studio_gl_destroy(VrStudioGl *gl);

#endif
