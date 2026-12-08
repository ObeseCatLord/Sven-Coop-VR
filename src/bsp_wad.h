#ifndef SVENVR_BSP_WAD_H
#define SVENVR_BSP_WAD_H

#include <stddef.h>
#include <stdio.h>

enum { VrBspMaxWads = 16 };

typedef struct {
    FILE *file;
    unsigned char *directory;
    size_t count, size;
} VrBspWad;

size_t vr_bsp_wads_open(VrBspWad wads[VrBspMaxWads], const char *map_path,
    const unsigned char *entities, size_t length);
unsigned char *vr_bsp_wad_texture(VrBspWad *wad, const unsigned char name[16], size_t *size);
void vr_bsp_wad_close(VrBspWad *wad);
size_t vr_bsp_worldspawn_value(const unsigned char *entities, size_t length, const char *key,
    const unsigned char **value);
const char *vr_bsp_maps_path(const char *map);

#endif
