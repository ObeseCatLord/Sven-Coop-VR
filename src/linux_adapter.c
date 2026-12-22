#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "desktop_adapter.h"
#include "weapon_inventory.h"
#include <dlfcn.h>
#include <link.h>
#include <stdbool.h>
#include <string.h>

typedef void (*Frustum)(double, double, double, double, double, double);
typedef void (*SwapWindow)(SDL_Window *);
typedef void *(*Dlsym)(void *, const char *);

typedef struct {
    uintptr_t base;
    bool bind_view_data;
    bool verified;
} ClientLookup;

static int find_client_build(struct dl_phdr_info *module, size_t size, void *lookup)
{
    (void)size;
    ClientLookup *client = lookup;
    if (module->dlpi_addr != client->base) return 0;

    /* Sven 5.26's normal view adds this event punch before decaying it. */
    enum { EventPunch = 0xaa3bdc, EventPunchSize = 3*sizeof(float), WeaponSlots = 0x6552c0 };
    const unsigned char build_note[] = {
        4, 0, 0, 0, 20, 0, 0, 0, 3, 0, 0, 0, 'G', 'N', 'U', 0,
        0xa9, 0x1d, 0x69, 0xe9, 0x35, 0x3e, 0x2f, 0x01, 0x0d, 0x07,
        0x3f, 0xd7, 0x3e, 0x48, 0x56, 0xa2, 0xf8, 0x40, 0xd1, 0xd7,
    };
    bool readable = false, weapons_readable = false;
    for (unsigned i = 0; i < module->dlpi_phnum; ++i) {
        const ElfW(Phdr) *segment = &module->dlpi_phdr[i];
        if (segment->p_type == PT_NOTE && segment->p_memsz == sizeof(build_note) &&
            !memcmp((const void *)(module->dlpi_addr + segment->p_vaddr), build_note, sizeof(build_note)))
            client->verified = true;
        if (client->bind_view_data && segment->p_type == PT_LOAD && (segment->p_flags & PF_R)) {
            uint64_t end = (uint64_t)segment->p_vaddr + segment->p_memsz;
            readable |= EventPunch >= segment->p_vaddr && EventPunch + EventPunchSize <= end;
            weapons_readable |= WeaponSlots - SvenWeaponRecordSize * SvenWeaponRecords >= segment->p_vaddr &&
                WeaponSlots + 4 * SvenWeaponSlots * SvenWeaponPositions <= end;
        }
    }
    if (client->verified && client->bind_view_data) {
        vr_desktop_set_event_punch(readable ? (const void *)(module->dlpi_addr + EventPunch) : NULL);
        vr_desktop_set_weapon_slots(weapons_readable ? (const void *)(module->dlpi_addr + WeaponSlots) : NULL);
    }
    return 1;
}

static int find_renderer_data(struct dl_phdr_info *module, size_t size, void *unused)
{
    (void)size;
    (void)unused;
    const char *file = strrchr(module->dlpi_name, '/');
    if (strcmp(file ? file+1 : module->dlpi_name, "hw.so")) return 0;

    const unsigned char build_note[] = {
        4, 0, 0, 0, 20, 0, 0, 0, 3, 0, 0, 0, 'G', 'N', 'U', 0,
        0x04, 0x55, 0x1e, 0x33, 0x8e, 0x7a, 0x40, 0x2f, 0xd1, 0x4c,
        0x51, 0x71, 0xf8, 0x53, 0x18, 0x5a, 0x66, 0xe0, 0x3d, 0x99,
    };
    enum { DynamicLights = 0x15cd500, EntityLights = 0x15cad00, LightTime = 0x181a4f4,
        WorldFlashlight = 0x1bda63c, EntityFlashlight = 0x1bda640,
        DynamicLightBytes = VrEngineLightCount * sizeof(VrEngineLight) };
    bool known_build = false, time_readable = false, pools_writable = false, flashlight_readable = false;
#ifdef SVENVR_HAVE_WORLD
    /* Sven 5.26's stock Unix renderer evaluates 256 fixed-point scales here. */
    enum { LightValues = 0x30f6920, LightValuesSize = 256*sizeof(int32_t) };
    enum { ActiveBeams = 0x79aae40, BeamPool = 0x79aae44 };
    enum { ParticleCount = 0x79aae24, ParticlePool = 0x79aae28, ActiveTracers = 0x79aae2c, ActiveParticles = 0x79aae34 };
    bool readable = false, dynamic_readable = false, beams_readable = false, particles_readable = false;
#endif
    for (unsigned i = 0; i < module->dlpi_phnum; ++i) {
        const ElfW(Phdr) *segment = &module->dlpi_phdr[i];
        if (segment->p_type == PT_NOTE && segment->p_memsz == sizeof(build_note) &&
            !memcmp((const void *)(module->dlpi_addr+segment->p_vaddr), build_note, sizeof(build_note)))
            known_build = true;
        if (segment->p_type == PT_LOAD && (segment->p_flags & PF_R)) {
            uint64_t end = (uint64_t)segment->p_vaddr + segment->p_memsz;
            time_readable |= LightTime >= segment->p_vaddr && LightTime + sizeof(double) <= end;
            flashlight_readable |= WorldFlashlight >= segment->p_vaddr && EntityFlashlight + sizeof(void *) <= end;
            pools_writable |= (segment->p_flags & PF_W) && EntityLights >= segment->p_vaddr &&
                DynamicLights + DynamicLightBytes <= end;
#ifdef SVENVR_HAVE_WORLD
            readable |= LightValues >= segment->p_vaddr && (uint64_t)LightValues + LightValuesSize <= end;
            dynamic_readable |= DynamicLights >= segment->p_vaddr && DynamicLights + DynamicLightBytes <= end;
            beams_readable |= ActiveBeams >= segment->p_vaddr && BeamPool + sizeof(void *) <= end;
            particles_readable |= ParticleCount >= segment->p_vaddr && ActiveParticles + sizeof(void *) <= end;
#endif
        }
    }
    if (known_build && pools_writable && flashlight_readable && time_readable)
        vr_desktop_set_stock_flashlight((VrEngineLight *const *)(module->dlpi_addr + WorldFlashlight),
            (VrEngineLight *const *)(module->dlpi_addr + EntityFlashlight),
            (VrEngineLight *)(module->dlpi_addr + DynamicLights),
            (VrEngineLight *)(module->dlpi_addr + EntityLights),
            (const void *)(module->dlpi_addr + LightTime));
#ifdef SVENVR_HAVE_WORLD
    if (known_build && readable)
        vr_desktop_set_light_styles((const int32_t *)(module->dlpi_addr + LightValues));
    if (known_build && dynamic_readable && time_readable)
        vr_desktop_set_dynamic_lights((const void *)(module->dlpi_addr + DynamicLights),
            (const void *)(module->dlpi_addr + LightTime));
    if (known_build && beams_readable && time_readable)
        vr_desktop_set_beam_pool((const void *)(module->dlpi_addr + BeamPool),
            (const void *)(module->dlpi_addr + ActiveBeams));
    if (known_build && particles_readable)
        vr_desktop_set_particle_pool((const void *)(module->dlpi_addr + ParticlePool),
            (const void *)(module->dlpi_addr + ParticleCount),
            (const void *)(module->dlpi_addr + ActiveParticles),
            (const void *)(module->dlpi_addr + ActiveTracers));
#endif
    return 1;
}

/* The wrappers interpret Sven 5.26 structures with a fixed client layout. */
void *dlsym(void *handle, const char *name)
{
    static Dlsym resolve;
    if (!resolve) resolve = (Dlsym)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0");
    void *address = resolve(handle, name);
    if (!address || (strcmp(name, "V_CalcRefdef") && strcmp(name, "CL_CreateMove") && strcmp(name, "HUD_PlayerMove") &&
                     strcmp(name, "Initialize") && strcmp(name, "HUD_GetStudioModelInterface") &&
                     strcmp(name, "HUD_UpdateClientData") && strcmp(name, "HUD_DrawTransparentTriangles") && strcmp(name, "HUD_Redraw") &&
#ifdef SVENVR_HAVE_WORLD
                     strcmp(name, "HUD_AddEntity") &&
#endif
                     strcmp(name, "HUD_TxferPredictionData") &&
                     strcmp(name, "HUD_Reset") && strcmp(name, "HUD_OnClientDisconnect")))
        return address;
    Dl_info info;
    if (!dladdr(address, &info) || !strstr(info.dli_fname, "/svencoop/cl_dlls/client.so"))
        return address;
    ClientLookup client = {.base = (uintptr_t)info.dli_fbase, .bind_view_data = !strcmp(name, "V_CalcRefdef")};
    dl_iterate_phdr(find_client_build, &client);
    if (!client.verified) return address;
    if (!strcmp(name, "Initialize")) dl_iterate_phdr(find_renderer_data, NULL);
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
