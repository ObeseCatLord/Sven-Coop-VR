#define GL_GLEXT_PROTOTYPES
#include "eye_mask.h"
#include "aim_beam_gl.h"
#include <GL/gl.h>
#include <SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { Width = 61, Height = 35 };

static bool verify_pixels(int border_x, int border_y, unsigned char alpha)
{
    unsigned char pixels[Height][Width][4];
    glReadPixels(0, 0, Width, Height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    for (int y = 0; y < Height; ++y)
        for (int x = 0; x < Width; ++x) {
            bool edge = x < border_x || x >= Width - border_x ||
                y < border_y || y >= Height - border_y;
            unsigned char rgb = edge ? 0 : 255;
            const unsigned char *pixel = pixels[y][x];
            if (pixel[0] != rgb || pixel[1] != rgb || pixel[2] != rgb || pixel[3] != alpha)
                return false;
        }
    return true;
}

static bool beam_respects_depth(void)
{
    GLuint depth;
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, Width, Height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete) {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClearDepth(1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(Width/2, 0, Width, Height);
        glClearDepth(.25);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);

        const VrAimBeam beam = {.start = {-.8f,0,0}, .end = {.8f,0,0}, .valid = true};
        vr_draw_aim_beam_gl(&beam, (float[3]){0,0,1});
        unsigned char visible[4], blocked[4];
        float retained_depth;
        glReadPixels(Width/4, Height/2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, visible);
        glReadPixels(3*Width/4, Height/2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, blocked);
        glReadPixels(Width/4, Height/2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &retained_depth);
        complete = visible[0] > 70 && visible[1] < 20 && visible[3] == 255 &&
            blocked[0] == 0 && blocked[3] == 255 && retained_depth == 1 &&
            glIsEnabled(GL_CULL_FACE) && !glIsEnabled(GL_DEPTH_TEST) && !glIsEnabled(GL_BLEND) &&
            glGetError() == GL_NO_ERROR;
    }
    glDeleteRenderbuffers(1, &depth);
    return complete;
}

int main(void)
{
    if (!getenv("SVENVR_TEST_OUTPUT") || !getenv("DISPLAY") ||
        access("/dev/dri", F_OK) == 0 || access("/dev/nvidiactl", F_OK) == 0) {
        fputs("Use scripts/run-isolated-test.sh --x11 to run the software GL check.\n", stderr);
        return 1;
    }
    if (SDL_Init(SDL_INIT_VIDEO) < 0) return 2;
    SDL_Window *window = SDL_CreateWindow("SvenVR software mask test", 0, 0, Width, Height,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
    if (!context) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 3;
    }
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    if (!renderer || !strstr(renderer, "llvmpipe")) return 4;

    GLuint framebuffer, texture;
    glGenFramebuffers(1, &framebuffer);
    glGenTextures(1, &texture);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, Width, Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return 5;

    glClearColor(1, 1, 1, .5f);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char center[4];
    glReadPixels(Width/2, Height/2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center);
    vr_draw_eye_mask(Width, Height, 0);
    if (!verify_pixels(0, 0, center[3])) return 6;

    glEnable(GL_SCISSOR_TEST);
    glScissor(2, 3, 5, 7);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
    glClearColor(.25f, .5f, .75f, .5f);
    vr_draw_eye_mask(Width, Height, .4f);
    if (!verify_pixels(12, 7, center[3])) return 7;
    GLint box[4];
    GLfloat color[4];
    GLboolean mask[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, color);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    if (!glIsEnabled(GL_SCISSOR_TEST) || box[0] != 2 || box[1] != 3 || box[2] != 5 || box[3] != 7 ||
        color[0] != .25f || color[1] != .5f || color[2] != .75f || color[3] != .5f ||
        !mask[0] || mask[1] || !mask[2] || !mask[3])
        return 8;
    glDisable(GL_SCISSOR_TEST);
    vr_draw_eye_mask(Width, Height, 1);
    if (glIsEnabled(GL_SCISSOR_TEST) || !verify_pixels(31, 18, center[3]) || glGetError())
        return 9;
    if (!beam_respects_depth()) return 10;
    printf("Verified comfort-mask pixels, beam depth occlusion and restored GL state on %s\n", renderer);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
