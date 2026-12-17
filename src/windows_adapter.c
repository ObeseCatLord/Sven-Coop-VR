#include "diagnostics.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "desktop_adapter.h"
#include "weapon_inventory.h"
#include "windows_frame_check.h"
#include "windows_client.h"

/* Only the verified stock renderer's import slots are changed. Both slots
 * must still contain the ordinary loader bindings before activating VR. */
enum {
    HardwareTimeStamp = 0x675200f8,
    HardwareImageSize = 0x07a41000,
    ProcAddressSlot = 0x1610c4,
    FrustumSlot = 0x161298
};
typedef FARPROC (WINAPI *ClientProc)(HMODULE, LPCSTR);
typedef void (APIENTRY *Frustum)(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);
static bool active;

static bool bind_client_data(HMODULE module)
{
    enum { EventPunch = 0x645a88, WeaponSlots = 0x1f8328 };
    const BYTE *base = (const BYTE *)module;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    vr_desktop_set_event_punch(NULL);
    vr_desktop_set_weapon_slots(NULL);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 4096)
        return false;
    const IMAGE_NT_HEADERS32 *pe = (const IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        !vr_windows_client_supported(pe->FileHeader.TimeDateStamp, pe->OptionalHeader.SizeOfImage,
            (uintptr_t)base, (uintptr_t)GetProcAddress(module, "V_CalcRefdef")))
        return false;
    /* Sven 5.26's normal view adds this event punch before decaying it. */
    vr_desktop_set_event_punch(base + EventPunch);
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(pe);
    for (unsigned i = 0; i < pe->FileHeader.NumberOfSections; ++i) {
        uint64_t end = (uint64_t)section[i].VirtualAddress + section[i].Misc.VirtualSize;
        if (section[i].Characteristics & IMAGE_SCN_MEM_READ &&
            WeaponSlots - SvenWeaponRecordSize * SvenWeaponRecords >= section[i].VirtualAddress &&
            WeaponSlots + 4 * SvenWeaponSlots * SvenWeaponPositions <= end) {
            vr_desktop_set_weapon_slots(base + WeaponSlots);
            break;
        }
    }
    return true;
}

static FARPROC WINAPI client_proc(HMODULE module, LPCSTR name)
{
    FARPROC original = GetProcAddress(module, name);
    if (!original || IS_INTRESOURCE(name)) return original;
    WCHAR path[MAX_PATH];
    DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    const WCHAR client[] = L"\\svencoop\\cl_dlls\\client.dll";
    size_t suffix = sizeof(client) / sizeof(*client) - 1;
    if (length >= MAX_PATH || length < suffix ||
        _wcsicmp(path + length - suffix, client) != 0)
        return original;
    if (!bind_client_data(module)) return original;
    FARPROC callback = (FARPROC)vr_desktop_client_export(name, (void *)original);
    if (callback != original) {
        const char *trace = getenv("SVENVR_TRACE");
        if (trace && strcmp(trace, "1") == 0)
            vr_log("SvenVR: wrapped Windows %s\n", name);
    }
    return callback;
}

static void APIENTRY frustum(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top,
    GLdouble near_plane, GLdouble far_plane)
{
    vr_desktop_projection(&left, &right, &bottom, &top, near_plane);
    glFrustum(left, right, bottom, top, near_plane, far_plane);
}

static bool attach_renderer(void)
{
    HMODULE hardware = GetModuleHandleW(L"hw.dll");
    if (!hardware) return false;
    BYTE *base = (BYTE *)hardware;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 4096)
        return false;
    const IMAGE_NT_HEADERS32 *pe = (const IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.TimeDateStamp != HardwareTimeStamp ||
        pe->OptionalHeader.SizeOfImage != HardwareImageSize)
        return false;
    ClientProc *imports = (ClientProc *)(base + ProcAddressSlot);
    Frustum *projection = (Frustum *)(base + FrustumSlot);
    if (*imports != GetProcAddress || *projection != glFrustum)
        return false;
    SIZE_T length = FrustumSlot - ProcAddressSlot + sizeof(*projection);
    DWORD saved, unused;
    if (!VirtualProtect(imports, length, PAGE_READWRITE, &saved))
        return false;
    *imports = client_proc;
    *projection = frustum;
    VirtualProtect(imports, length, saved, &unused);
#ifdef SVENVR_HAVE_WORLD
    /* Sven 5.26's light-style loop writes fixed-point scales to this array. */
    const uint8_t store[] = {0x89, 0x0e, 0x83, 0xc7, 0x44, 0x83, 0xc6, 0x04};
    if (!memcmp(base + 0x52a9c, store, sizeof(store)))
        vr_desktop_set_light_styles((const int32_t *)(base + 0x22941f0));
    const uint8_t scan_lights[] = {0x39, 0x5e, 0x20, 0x74, 0x5c, 0x47, 0x83, 0xc6, 0x28};
    if (!memcmp(base + 0x256c2, scan_lights, sizeof(scan_lights)))
        vr_desktop_set_dynamic_lights(base + 0xa1e390, base + 0x64ba68);
    /* Stock R_DrawBeams checks the linked entry's flags and lifetime at these offsets. */
    const uint8_t scan_beams[] = {0x83, 0x79, 0x08, 0x00, 0x7c, 0x26, 0xd9, 0x41, 0x38};
    if (!memcmp(base + 0x834b2, scan_beams, sizeof(scan_beams)))
        vr_desktop_set_beam_pool(base + 0x685ec60, base + 0x685ec64);
    const uint8_t link_particles[] = {0x8d, 0x41, 0x38, 0x46, 0x03, 0xc2, 0x89, 0x44, 0x0a, 0x10};
    if (!memcmp(base + 0x82d00, link_particles, sizeof(link_particles)))
        vr_desktop_set_particle_pool(base + 0x685deb4, base + 0x685deb8, base + 0x685dea8, base + 0x685deb0);
#endif
    vr_log("SvenVR: attached Windows renderer callbacks\n");
    return true;
}

int SDLCALL svenvr_sdl_init(Uint32 flags)
{
    static bool tried;
    if (vr_windows_frame_check()) return SDL_InitSubSystem(flags);
    if (!tried && GetModuleHandleW(L"hw.dll")) {
        tried = true;
        active = attach_renderer();
        if (!active) vr_log("SvenVR: Windows renderer callbacks unavailable\n");
    }
    return SDL_InitSubSystem(flags);
}

void SDLCALL svenvr_sdl_swap(SDL_Window *window)
{
    if (!vr_windows_frame_check() && active)
        vr_desktop_swap(window, SDL_GL_SwapWindow);
    else
        SDL_GL_SwapWindow(window);
}
