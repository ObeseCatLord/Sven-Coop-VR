#ifndef SVENVR_WEAPON_GRID_H
#define SVENVR_WEAPON_GRID_H

#include "controls.h"
#include "menu_panel.h"
#include "sven_actions.h"
#include "weapon_inventory.h"

enum { VrGridWidth = 576, VrGridHeight = 336, VrGridColumns = 3, VrGridRows = 4,
    VrGridPageSize = VrGridColumns * VrGridRows };
#define VR_GRID_WIDTH_METRES .42f
#define VR_GRID_HEIGHT_METRES (VR_GRID_WIDTH_METRES * VrGridHeight / VrGridWidth)

typedef struct {
    VrWeaponEntry items[SvenWeaponRecords];
    unsigned count, page, hover, presented, active_weapon;
    unsigned menu_slots; /* Sven's numbered text menu, or zero when none is open. */
    uint32_t revision;
    bool armed, open, page_ready;
} VrWeaponGrid;

typedef struct { const VrWeaponEntry *weapon; const VrSvenAction *action; } VrGridChoice;

/* Floats the panel ahead of the player, for layouts without a support hand. */
XrPosef vr_weapon_grid_mount_ahead(XrVector3f head, float yaw);
XrPosef vr_weapon_grid_mount(const VrHand *support, unsigned support_hand);
VrPanelHit vr_weapon_grid_ray(XrPosef pose, XrPosef aim);
VrGridChoice vr_weapon_grid_step(VrWeaponGrid *grid, const void *slots, bool available,
    bool button, float grip, float page_axis, VrPanelHit hit, unsigned active_weapon, unsigned menu_slots);
void vr_weapon_grid_presented(VrWeaponGrid *grid, bool submitted);
void vr_weapon_grid_pixels(uint8_t *pixels, const VrWeaponGrid *grid);

#endif
