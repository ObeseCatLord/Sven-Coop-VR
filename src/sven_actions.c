#include "sven_actions.h"
#include <stddef.h>

/* The commands are the entries of Sven's stock kb_act.lst and commandmenu.txt. */
static const VrSvenAction actions[VrActionPages][VrActionsPerPage] = {
    {
        {"Call medic", "medic", VrActionNow},
        {"Grenade warning", "grenade", VrActionNow},
        {"Tertiary fire", NULL, VrActionTertiary},
        {"Last weapon", "lastinv", VrActionNow},
        {"Drop weapon", "drop", VrActionNow},
        {"Drop ammo", "dropammo", VrActionNow},
        {"NPC return", "npc_return", VrActionNow},
        {"NPC find cover", "npc_findcover", VrActionNow},
        {"Drop 2nd ammo", "dropsecammo", VrActionNow},
        {"NPC move there", "npc_moveto", VrActionAim},
        {"NPC attack", "npc_attackmytarget", VrActionAim},
        {"Vote menu", "votemenu", VrActionNow},
    },
    {
        {"Inventory", "inventory", VrActionNow},
        {"Unstuck", "unstuck", VrActionNow},
        {"Spray logo", "impulse 201", VrActionAim},
        {"Map briefing", "missionbriefing", VrActionNow},
        {"Server info", "servermotd", VrActionNow},
        {"Vote yes", "voteyes", VrActionNow},
        {"Vote no", "voteno", VrActionNow},
        {"Classic vote", "voteclassicmode", VrActionNow},
        {"Survival vote", "votesurvivalmode", VrActionNow},
        {"Suicide", "kill", VrActionAim},
        {"Third person", "thirdperson", VrActionNow},
        {"First person", "firstperson", VrActionNow},
    },
    {
        {"Need backup", "say Need backup!", VrActionNow},
        {"Follow me", "say Follow me!", VrActionNow},
        {"Stay together", "say Stay together team!", VrActionNow},
        {"Enemy spotted", "say Enemy spotted...", VrActionNow},
        {"Affirmative", "say Affirmative", VrActionNow},
        {"Negative", "say Negative", VrActionNow},
        {"Low on health", "say I'm low on health", VrActionNow},
        {"Low on ammo", "say I'm low on ammo", VrActionNow},
        {"Media player", "MediaPlayer", VrActionNow},
        {"Next song", "NextSong", VrActionNow},
        {"Previous song", "LastSong", VrActionNow},
        {"Stop song", "StopSong", VrActionNow},
    },
};

static const VrSvenAction menu_choices[VrMenuChoices] = {
    {"1", "slot1", VrActionNow}, {"2", "slot2", VrActionNow}, {"3", "slot3", VrActionNow},
    {"4", "slot4", VrActionNow}, {"5", "slot5", VrActionNow}, {"6", "slot6", VrActionNow},
    {"7", "slot7", VrActionNow}, {"8", "slot8", VrActionNow}, {"9", "slot9", VrActionNow},
    {"0", "slot10", VrActionNow},
};

const VrSvenAction *vr_sven_action(unsigned page, unsigned cell)
{
    if (page >= VrActionPages || cell >= VrActionsPerPage || !actions[page][cell].label) return NULL;
    return &actions[page][cell];
}

const VrSvenAction *vr_sven_menu_choice(unsigned cell, unsigned slots)
{
    return cell < VrMenuChoices && slots & (1u << cell) ? &menu_choices[cell] : NULL;
}
