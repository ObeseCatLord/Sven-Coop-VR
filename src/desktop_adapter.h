#ifndef SVEN_VR_DESKTOP_ADAPTER_H
#define SVEN_VR_DESKTOP_ADAPTER_H
#include <SDL.h>

void *vr_desktop_client_export(const char *name, void *address);
void vr_desktop_projection(double *left, double *right, double *bottom, double *top, double near);
void vr_desktop_swap(SDL_Window *window, void (*original)(SDL_Window *));
#endif
