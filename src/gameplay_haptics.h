#ifndef SVENVR_GAMEPLAY_HAPTICS_H
#define SVENVR_GAMEPLAY_HAPTICS_H

typedef enum {
    VrShotNone, VrShotLight, VrShotAutomatic, VrShotHeavy, VrShotShotgun,
} VrShotCue;

typedef struct {
    VrShotCue shot;
    unsigned damage;
    float damage_origin[3];
    unsigned geiger_range;
} VrGameplayFeedback;

#endif
