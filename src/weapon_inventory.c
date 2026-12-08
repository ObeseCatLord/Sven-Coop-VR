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

static unsigned slot_weapon(const unsigned char *table, unsigned index, const char **name)
{
    const uintptr_t end = (uintptr_t)table;
    const size_t records_size = SvenWeaponRecordSize * SvenWeaponRecords;
    const uintptr_t base = end - records_size;
    uint32_t address;
    memcpy(&address, table + sizeof(address) * index, sizeof(address));
    uintptr_t offset = (uintptr_t)address - base;
    if (offset == 0 || offset >= records_size || offset % SvenWeaponRecordSize) return 0;
    const char *record = (const char *)(uintptr_t)address;
    uint32_t id;
    memcpy(&id, record + 0x9c, sizeof(id));
    if (id != offset / SvenWeaponRecordSize || !vr_weapon_command_name(record)) return 0;
    *name = record;
    return id;
}

int vr_weapon_inventory_find(const void *slots, const char *name)
{
    if (!slots || !vr_weapon_command_name(name)) return 0;
    for (unsigned i = 0; i < SvenWeaponSlots * SvenWeaponPositions; ++i) {
        /* Sven's slot commands walk positions 0–24 in each 26-pointer row. */
        if (i % SvenWeaponPositions == SvenWeaponPositions - 1) continue;
        const char *record;
        unsigned id = slot_weapon(slots, i, &record);
        if (id && !strcmp(record, name)) return (int)id;
    }
    return 0;
}

unsigned vr_weapon_inventory_snapshot(const void *slots, VrWeaponEntry entries[SvenWeaponRecords])
{
    if (!slots) return 0;
    bool seen[SvenWeaponRecords] = {0};
    unsigned count = 0;
    for (unsigned i = 0; i < SvenWeaponSlots * SvenWeaponPositions; ++i) {
        if (i % SvenWeaponPositions == SvenWeaponPositions - 1) continue;
        const char *name;
        unsigned id = slot_weapon(slots, i, &name);
        if (!id || seen[id]) continue;
        seen[id] = true;
        entries[count].id = id;
        memcpy(entries[count].name, name, strlen(name) + 1);
        ++count;
    }
    return count;
}
