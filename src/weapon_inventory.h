#ifndef SVENVR_WEAPON_INVENTORY_H
#define SVENVR_WEAPON_INVENTORY_H

#include <stdbool.h>

enum {
    SvenWeaponNameLength = 128,
    SvenWeaponRecordSize = 0x35c,
    SvenWeaponRecords = 256,
    SvenWeaponSlots = 10,
    SvenWeaponPositions = 26,
};

typedef struct {
    char name[SvenWeaponNameLength];
    unsigned id;
} VrWeaponEntry;

bool vr_weapon_command_name(const char *name);
int vr_weapon_inventory_find(const void *slots, const char *name);
unsigned vr_weapon_inventory_snapshot(const void *slots, VrWeaponEntry entries[SvenWeaponRecords]);

#endif
