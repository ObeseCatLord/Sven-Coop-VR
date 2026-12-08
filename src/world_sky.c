#include "game_files.h"
#include "world_sky.h"
#include "bsp_wad.h"
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#endif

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

static FILE *open_face(const char *path)
{
    FILE *file = fopen(path, "rb");
#ifndef _WIN32
    if (file) return file;
    const char *name = strrchr(path, '/');
    if (!name || name-path >= 511) return NULL;
    char directory[512];
    memcpy(directory, path, (size_t)(name-path));
    directory[name-path] = 0;
    DIR *dir = opendir(directory);
    if (!dir) return NULL;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (strcasecmp(entry->d_name, name+1)) continue;
        char match[512];
        int length = snprintf(match, sizeof(match), "%s/%s", directory, entry->d_name);
        if (length > 0 && (size_t)length < sizeof(match)) file = fopen(match, "rb");
        if (file) break;
    }
    closedir(dir);
#endif
    return file;
}

static bool read_face(VrSkyImage *image, const char *path)
{
    FILE *file = open_face(path);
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

static bool valid_name(const char *sky)
{
    size_t size = strspn(sky, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
    return size != 0 && size < VrSkyNameSize && !sky[size];
}

bool vr_sky_map_name(char sky[VrSkyNameSize], const unsigned char *entities, size_t length)
{
    const unsigned char *name;
    size_t size = vr_bsp_worldspawn_value(entities, length, "skyname", &name);
    if (!size) {
        name = (const unsigned char *)"desert";
        size = 6;
    }
    if (size >= VrSkyNameSize || memchr(name, 0, size)) return false;
    memcpy(sky, name, size);
    sky[size] = 0;
    return valid_name(sky);
}

bool vr_sky_read_named(VrSkyImage images[VrSkyFaceCount], const char *map, const char *sky)
{
    const char *maps = vr_bsp_maps_path(map);
    if (!maps || !sky || !valid_name(sky)) return false;

    /* Faces in +X, -X, +Y, -Y, +Z, -Z order. */
    static const char *const suffix[] = {"rt", "lf", "bk", "ft", "up", "dn"};
    static const char *const roots[] = {"svencoop_addon", "svencoop_downloads", "svencoop"};
    for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
        char logical[96], path[VrGamePathSize];
        snprintf(logical, sizeof(logical), "gfx/env/%s%s.tga", sky, suffix[i]);
        bool loaded = vr_game_expanded_path(logical, path) && read_face(&images[i], path);
        if (!loaded && (size_t)(maps-map) <= VrGamePathSize - sizeof(logical)) {
            snprintf(path, sizeof(path), "%.*s%s", (int)(maps-map), map, logical);
            loaded = read_face(&images[i], path);
        }
        for (unsigned root = 0; !loaded && root < sizeof(roots)/sizeof(*roots); ++root) {
            snprintf(path, sizeof(path), "%s/%s", roots[root], logical);
            loaded = read_face(&images[i], path);
        }
        if (!loaded || images[i].width != images[0].width || images[i].height != images[0].height) {
            vr_sky_free(images);
            return false;
        }
    }
    return true;
}

void vr_sky_pack(const VrSkyImage images[VrSkyFaceCount], unsigned char *rgba, unsigned stride)
{
    unsigned width = images[0].width, height = images[0].height;
    for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
        unsigned x0 = i%3*(width+2), y0 = i/3*(height+2);
        for (unsigned y = 0; y < height+2; ++y) {
            unsigned src_y = y == 0 ? 0 : y > height ? height-1 : y-1;
            unsigned char *output = rgba + (size_t)(y0+y)*stride*4 + x0*4;
            for (unsigned x = 0; x < width+2; ++x) {
                unsigned src_x = x == 0 ? 0 : x > width ? width-1 : x-1;
                memcpy(output, images[i].rgb + ((size_t)src_y*width+src_x)*3, 3);
                output[3] = 255;
                output += 4;
            }
        }
    }
}

void vr_sky_free(VrSkyImage images[VrSkyFaceCount])
{
    for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
        free(images[i].rgb);
        images[i] = (VrSkyImage){0};
    }
}
