#include "weapon_inventory.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static struct {
    unsigned char records[SvenWeaponRecords][SvenWeaponRecordSize];
    uint32_t slots[SvenWeaponSlots][SvenWeaponPositions];
} fixture;

static uint32_t weapon_record(unsigned id, const char *name)
{
    uint32_t number = id;
    unsigned char *record = fixture.records[id];
    memcpy(record, name, strlen(name) + 1);
    memcpy(record + 0x9c, &number, sizeof(number));
    return (uint32_t)(uintptr_t)record;
}

int main(void)
{
    if (sizeof(void *) != 4 || sizeof(fixture.records) !=
        (size_t)((unsigned char *)fixture.slots - &fixture.records[0][0])) return 1;

    const char *custom = "weapon_custom_42";
    uint32_t custom_record = weapon_record(42, custom);
    uint32_t crowbar = weapon_record(1, "weapon_crowbar");
    uint32_t duplicate = weapon_record(77, custom);
    /* The list contains definitions for weapons the player does not own. */
    if (vr_weapon_inventory_find(fixture.slots, custom)) return 2;
    fixture.slots[0][0] = crowbar;
    fixture.slots[0][25] = custom_record;
    if (vr_weapon_inventory_find(fixture.slots, "weapon_crowbar") != 1 ||
        vr_weapon_inventory_find(fixture.slots, custom)) return 3;
    fixture.slots[9][24] = custom_record;
    if (vr_weapon_inventory_find(fixture.slots, custom) != 42) return 4;

    /* A dropped weapon drops out of the stock slot table immediately. */
    fixture.slots[9][24] = 0;
    fixture.slots[9][0] = 1;
    fixture.slots[9][1] = custom_record + 4;
    fixture.slots[9][2] = (uint32_t)(uintptr_t)fixture.slots;
    fixture.slots[9][3] = duplicate;
    memset(fixture.records[77] + 0x9c, 0, 4);
    if (vr_weapon_inventory_find(fixture.slots, custom)) return 5;

    char oversized[SvenWeaponNameLength + 1];
    memset(oversized, 'a', sizeof(oversized) - 1);
    memcpy(oversized, "weapon_", 7);
    oversized[sizeof(oversized) - 1] = '\0';
    if (vr_weapon_command_name("weapon_") || vr_weapon_command_name("weapon_bad;quit") ||
        vr_weapon_command_name("weapon_bad\nquit") || vr_weapon_command_name(oversized) ||
        vr_weapon_inventory_find(NULL, custom)) return 6;
    puts("Sven's read-only weapon slots resolve possessed stock and custom IDs and reject stale or invalid entries.");
    return 0;
}
