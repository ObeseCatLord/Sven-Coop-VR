#include "weapon_inventory.h"

#include <stdint.h>
#include <string.h>

bool vr_weapon_command_name(const char *name)
{
    if (!name || strncmp(name, "weapon_", 7) || !name[7]) return false;
    for (unsigned i = 7; i < SvenWeaponNameLength; ++i) {
        unsigned char letter = (unsigned char)name[i];
        if (!letter) return true;
        if (!((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
              (letter >= '0' && letter <= '9') || letter == '_')) return false;
    }
    return false;
}

int vr_weapon_inventory_find(const void *slots, const char *name)
{
    if (!slots || !vr_weapon_command_name(name)) return 0;
    const unsigned char *table = slots;
    const uintptr_t end = (uintptr_t)slots;
    const size_t records_size = SvenWeaponRecordSize * SvenWeaponRecords;
    const uintptr_t base = end - records_size;
    for (unsigned slot = 0; slot < SvenWeaponSlots; ++slot) {
        /* Sven's slot commands walk positions 0–24 in each 26-pointer row. */
        for (unsigned position = 0; position < SvenWeaponPositions - 1; ++position) {
            uint32_t address;
            memcpy(&address, table + 4 * (slot * SvenWeaponPositions + position), sizeof(address));
            uintptr_t offset = (uintptr_t)address - base;
            if (offset == 0 || offset >= records_size || offset % SvenWeaponRecordSize) continue;
            const char *record = (const char *)(uintptr_t)address;
            /* The name occupies the first 128 bytes. Never queue a string from another field. */
            if (strncmp(record, name, SvenWeaponNameLength)) continue;
            uint32_t id;
            memcpy(&id, record + 0x9c, sizeof(id));
            if (id == offset / SvenWeaponRecordSize) return (int)id;
        }
    }
    return 0;
}
