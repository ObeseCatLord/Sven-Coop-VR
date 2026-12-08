#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "desktop_adapter.h"
#include <dlfcn.h>
#include <string.h>

typedef void (*Frustum)(double, double, double, double, double, double);
typedef void (*SwapWindow)(SDL_Window *);
typedef void *(*Dlsym)(void *, const char *);

/* Resolve the stock export first. Only wrap callbacks from Sven's own client. */
void *dlsym(void *handle, const char *name)
{
    static Dlsym resolve;
    if (!resolve) resolve = (Dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0");
    void *address = resolve(handle, name);
    if (!address || (strcmp(name, "V_CalcRefdef") && strcmp(name, "CL_CreateMove") &&
                     strcmp(name, "Initialize") && strcmp(name, "HUD_GetStudioModelInterface") &&
                     strcmp(name, "HUD_UpdateClientData") &&
#ifdef SVENVR_HAVE_WORLD
                     strcmp(name, "HUD_AddEntity") && strcmp(name, "HUD_Redraw") &&
#endif
                     strcmp(name, "HUD_Reset")))
        return address;
    Dl_info info;
    if (!dladdr(address, &info) || !strstr(info.dli_fname, "/svencoop/cl_dlls/client.so"))
        return address;
    return vr_desktop_client_export(name, address);
}

void glFrustum(double left, double right, double bottom, double top, double near, double far)
{
    static Frustum original;
    if (!original) original = (Frustum)dlsym(RTLD_NEXT, "glFrustum");
    vr_desktop_projection(&left, &right, &bottom, &top, near);
    original(left, right, bottom, top, near, far);
}

void SDL_GL_SwapWindow(SDL_Window *win)
{
    static SwapWindow original;
    if (!original) original = (SwapWindow)dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    vr_desktop_swap(win, original);
}
