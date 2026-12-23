#ifndef SVENVR_SVEN_ACTIONS_H
#define SVENVR_SVEN_ACTIONS_H

/* Sven Co-op commands that a flat player reaches from the keyboard. */
typedef enum {
    VrActionNow,      /* Send the command when the tile is chosen. */
    VrActionAim,      /* Send it when the player next pulls the trigger, using that aim or as a confirmation. */
    VrActionTertiary, /* Press Sven's +alt1 on the next trigger pull. */
} VrActionKind;
typedef struct {
    const char *label, *command;
    VrActionKind kind;
} VrSvenAction;

enum { VrActionsPerPage = 12, VrActionPages = 3, VrMenuChoices = 10 };

/* Both return NULL for an empty tile. */
const VrSvenAction *vr_sven_action(unsigned page, unsigned cell);
const VrSvenAction *vr_sven_menu_choice(unsigned cell, unsigned slots);

#endif
