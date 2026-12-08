#ifndef SVENVR_WORLD_SKY_H
#define SVENVR_WORLD_SKY_H

#include <stdbool.h>
#include <stddef.h>

enum { VrSkyFaceCount = 6 };
typedef struct {
    unsigned char *rgb;
    unsigned width, height;
} VrSkyImage;

/* Decode a true-color TGA to top-left RGB rows. */
bool vr_sky_decode(VrSkyImage *image, const unsigned char *data, size_t length);
bool vr_sky_read(VrSkyImage images[VrSkyFaceCount], const char *map,
    const unsigned char *entities, size_t length);
void vr_sky_free(VrSkyImage images[VrSkyFaceCount]);

#endif
