#include "world_sky.h"
#include "bsp_wad.h"
#include <stdlib.h>
#include <string.h>

bool vr_sky_decode(VrSkyImage *image, const unsigned char *data, size_t length)
{
    enum { Header = 18, MaxDimension = 2048 };
    if (length < Header || data[1] || (data[2] != 2 && data[2] != 10) ||
        (data[16] != 24 && data[16] != 32) || (data[17] & 0xc0) || data[0] > length-Header)
        return false;
    unsigned width = data[12] | (unsigned)data[13]<<8;
    unsigned height = data[14] | (unsigned)data[15]<<8;
    if (!width || !height || width > MaxDimension || height > MaxDimension) return false;
    size_t offset = Header+data[0];
    unsigned stride = data[16]/8, count = width*height, written = 0;
    unsigned char *rgb = malloc((size_t)count*3);
    if (!rgb) return false;
    bool compressed = data[2] == 10;
    while (written < count) {
        unsigned run = 1;
        bool repeated = false;
        if (compressed) {
            if (offset == length) break;
            unsigned packet = data[offset++];
            run = (packet & 127) + 1;
            repeated = (packet & 128) != 0;
        }
        size_t bytes = (repeated ? 1 : run)*stride;
        if (run > count-written || bytes > length-offset) break;
        for (unsigned i = 0; i < run; ++i, ++written) {
            unsigned x = written % width, y = written / width;
            if (data[17] & 0x10) x = width-1-x;
            if (!(data[17] & 0x20)) y = height-1-y;
            unsigned char *out = rgb + ((size_t)y*width+x)*3;
            const unsigned char *in = data+offset+(repeated ? 0 : i*stride);
            out[0] = in[2];
            out[1] = in[1];
            out[2] = in[0];
        }
        offset += bytes;
    }
    if (written == count) {
        *image = (VrSkyImage){rgb, width, height};
        return true;
    }
    free(rgb);
    return false;
}

static bool read_face(VrSkyImage *image, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    unsigned char *bytes = length > 0 && length <= 24*1024*1024 ? malloc((size_t)length) : NULL;
    bool loaded = bytes && !fseek(file, 0, SEEK_SET) &&
        fread(bytes, 1, (size_t)length, file) == (size_t)length &&
        vr_sky_decode(image, bytes, (size_t)length);
    free(bytes);
    fclose(file);
    return loaded;
}

bool vr_sky_read(VrSkyImage images[VrSkyFaceCount], const char *map,
    const unsigned char *entities, size_t length)
{
    const char *maps = vr_bsp_maps_path(map);
    if (!maps || maps-map > 400) return false;
    const unsigned char *name;
    size_t size = vr_bsp_worldspawn_value(entities, length, "skyname", &name);
    if (!size) {
        name = (const unsigned char *)"desert";
        size = 6;
    }
    char sky[64];
    if (size >= sizeof(sky)) return false;
    memcpy(sky, name, size);
    sky[size] = 0;
    if (strspn(sky, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != size)
        return false;

    /* Faces in +X, -X, +Y, -Y, +Z, -Z order. */
    static const char *const suffix[] = {"rt", "lf", "bk", "ft", "up", "dn"};
    for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
        char path[512];
        snprintf(path, sizeof(path), "%.*sgfx/env/%s%s.tga", (int)(maps-map), map, sky, suffix[i]);
        if (!read_face(&images[i], path) || images[i].width != images[0].width ||
            images[i].height != images[0].height) {
            vr_sky_free(images);
            return false;
        }
    }
    return true;
}

void vr_sky_free(VrSkyImage images[VrSkyFaceCount])
{
    for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
        free(images[i].rgb);
        images[i] = (VrSkyImage){0};
    }
}
