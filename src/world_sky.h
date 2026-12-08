#ifndef SVENVR_WORLD_SKY_H
#define SVENVR_WORLD_SKY_H

#include <stdbool.h>
#include <stddef.h>

enum { VrSkyFaceCount = 6, VrSkyNameSize = 64 };
typedef struct {
    unsigned char *rgb;
    unsigned width, height;
} VrSkyImage;

/* Decode a true-color TGA to top-left RGB rows. */
bool vr_sky_decode(VrSkyImage *image, const unsigned char *data, size_t length);
bool vr_sky_map_name(char sky[VrSkyNameSize], const unsigned char *entities, size_t length);
bool vr_sky_read_named(VrSkyImage images[VrSkyFaceCount], const char *map, const char *sky);
/* Pack a 3-by-2 grid of RGBA faces, each with a one-pixel filter gutter. */
void vr_sky_pack(const VrSkyImage images[VrSkyFaceCount], unsigned char *rgba, unsigned stride);
void vr_sky_free(VrSkyImage images[VrSkyFaceCount]);

#endif
