#ifndef SVEN_VR_DESKTOP_ADAPTER_H
#define SVEN_VR_DESKTOP_ADAPTER_H
#include <SDL.h>
#include <stdint.h>
#include "world_camera.h"

#ifdef SVENVR_HAVE_WORLD
void vr_desktop_set_light_styles(const int32_t *light_styles);
void vr_desktop_set_dynamic_lights(const void *lights, const void *time);
void vr_desktop_set_beam_pool(const void *pool_pointer, const void *active_pointer);
void vr_desktop_set_particle_pool(const void *pool_pointer, const void *count_pointer,
    const void *active_pointer, const void *tracer_pointer);
#endif
void vr_desktop_set_stock_flashlight(VrEngineLight *const *world, VrEngineLight *const *entity,
    VrEngineLight *world_pool, VrEngineLight *entity_pool, const void *time);
void vr_desktop_set_event_punch(const void *angles);
void vr_desktop_set_weapon_slots(const void *slots);
void *vr_desktop_client_export(const char *name, void *address);
void vr_desktop_projection(double *left, double *right, double *bottom, double *top, double near);
void vr_desktop_swap(SDL_Window *window, void (*original)(SDL_Window *));
#endif
