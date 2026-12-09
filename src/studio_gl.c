#include <SDL.h>
#include <SDL_opengl.h>
#include <math.h>
#include <string.h>
#include "studio_gl.h"

void vr_studio_gl_destroy(VrStudioGl *gl)
{
    if (gl->texture && gl->context == SDL_GL_GetCurrentContext())
        glDeleteTextures(1, &gl->texture);
    *gl = (VrStudioGl){0};
}

static float dot(const float a[3], const float b[3])
{
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

static void cross(float out[3], const float a[3], const float b[3])
{
    out[0] = a[1]*b[2] - a[2]*b[1];
    out[1] = a[2]*b[0] - a[0]*b[2];
    out[2] = a[0]*b[1] - a[1]*b[0];
}

static bool normalize(float v[3])
{
    float length = sqrtf(dot(v, v));
    if (!(length > .001f)) return false;
    for (unsigned i = 0; i < 3; ++i) v[i] /= length;
    return true;
}

static void chrome_uv(float uv[2], const VrWorldVertex *vertex, const float eye[3], const float view[16])
{
    const float eye_right[] = {view[0], view[4], view[8]};
    const float forward[] = {-view[2], -view[6], -view[10]};
    float ray[] = {vertex->uv[0] - eye[0], vertex->uv[1] - eye[1], vertex->light_stride - eye[2]};
    float up[3], right[3];
    if (!normalize(ray)) memcpy(ray, forward, sizeof(ray));
    cross(up, ray, eye_right);
    if (!normalize(up)) {
        memcpy(ray, forward, sizeof(ray));
        cross(up, ray, eye_right);
        if (!normalize(up)) return;
    }
    cross(right, up, ray);
    float normal[] = {vertex->light_styles[0]/127.5f - 1,
        vertex->light_styles[1]/127.5f - 1, vertex->light_styles[2]/127.5f - 1};
    if (!normalize(normal)) return;
    uv[0] = (dot(normal, right) + 1) * 32;
    uv[1] = (dot(normal, up) + 1) * 32;
}

bool vr_studio_gl_draw(VrStudioGl *gl, const VrStudioFrame *frame, const float eye[3])
{
    void *context = SDL_GL_GetCurrentContext();
    if (!context || !frame->count) return false;
    unsigned revision, rows;
    const unsigned char *atlas = vr_studio_atlas(frame, &revision, &rows);
    if (!atlas || !rows) return false;

    PFNGLACTIVETEXTUREPROC active_texture = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    PFNGLBINDBUFFERPROC bind_buffer = (PFNGLBINDBUFFERPROC)SDL_GL_GetProcAddress("glBindBuffer");
    PFNGLUSEPROGRAMPROC use_program = (PFNGLUSEPROGRAMPROC)SDL_GL_GetProcAddress("glUseProgram");
    if (!active_texture || !bind_buffer || !use_program) return false;
    if (gl->context != context) *gl = (VrStudioGl){.context = context};
    if (!gl->texture) glGenTextures(1, &gl->texture);
    if (!gl->texture) return false;

    GLint previous_unit, program, units;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_unit);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT |
        GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_TRANSFORM_BIT);
    use_program(0);
    for (GLint unit = 1; unit < units; ++unit) {
        active_texture(GL_TEXTURE0 + unit);
        glDisable(GL_TEXTURE_2D);
    }
    active_texture(GL_TEXTURE0);
    float texture_matrix[16];
    glGetFloatv(GL_TEXTURE_MATRIX, texture_matrix);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glBindTexture(GL_TEXTURE_2D, gl->texture);
    if (gl->revision != revision || gl->rows != rows) {
        GLint unpack;
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        bind_buffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, VrStudioAtlasSize, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPopClientAttrib();
        bind_buffer(GL_PIXEL_UNPACK_BUFFER, unpack);
        gl->revision = revision;
        gl->rows = rows;
    }
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, .125f);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    float view[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, view);
    glBegin(GL_TRIANGLES);
    for (uint32_t i = 0; i < frame->count; ++i) {
        const VrWorldVertex *vertex = &frame->vertices[i];
        float uv[2] = {vertex->uv[0], vertex->uv[1]};
        if (vertex->light_styles[3]) chrome_uv(uv, vertex, eye, view);
        float u = vertex->tile[0] + fmaxf(.5f, fminf(uv[0], -vertex->tile[2] - .5f));
        float v = vertex->tile[1] + fmaxf(.5f, fminf(uv[1], -vertex->tile[3] - .5f));
        glTexCoord2f(u / VrStudioAtlasSize, v / rows);
        glColor3fv(vertex->color);
        glVertex3fv(vertex->position);
    }
    glEnd();
    glLoadMatrixf(texture_matrix);
    glPopAttrib();
    active_texture(previous_unit);
    use_program(program);
    return true;
}
