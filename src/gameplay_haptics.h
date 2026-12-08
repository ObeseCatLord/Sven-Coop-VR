#ifndef SVENVR_GAMEPLAY_HAPTICS_H
#define SVENVR_GAMEPLAY_HAPTICS_H
#include <stdbool.h>

typedef enum {
    VrShotNone, VrShotLight, VrShotGauss, VrShotAutomatic, VrShotHeavy, VrShotShotgun,
} VrShotCue;

typedef struct {
    VrShotCue shot;
    unsigned damage;
    float damage_origin[3];
    unsigned geiger_range;
    bool gauss_charging;
} VrGameplayFeedback;

#endif
