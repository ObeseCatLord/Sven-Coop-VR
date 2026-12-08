#include "bsp_wad.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { WadEntrySize = 32, WadMiptexType = 0x43, MaxEntries = 16384, MaxFile = 128*1024*1024 };

static uint32_t little_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static unsigned char ascii_lower(unsigned char ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static bool same_name(const unsigned char *a, const unsigned char *b)
{
    for (size_t i = 0; i < 16; ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
        if (!a[i]) return true;
    }
    return true;
}

void vr_bsp_wad_close(VrBspWad *wad)
{
    if (wad->file) fclose(wad->file);
    free(wad->directory);
    *wad = (VrBspWad){0};
}

static bool open_wad(VrBspWad *wad, const char *path)
{
    wad->file = fopen(path, "rb");
    if (!wad->file) return false;
    unsigned char header[12];
    long size = fseek(wad->file, 0, SEEK_END) ? -1 : ftell(wad->file);
    if (size < (long)sizeof(header) || size > MaxFile || fseek(wad->file, 0, SEEK_SET) ||
        fread(header, 1, sizeof(header), wad->file) != sizeof(header) || memcmp(header, "WAD3", 4))
        goto fail;
    size_t count = little_u32(header + 4), offset = little_u32(header + 8);
    if (!count || count > MaxEntries || offset > (size_t)size ||
        count * WadEntrySize > (size_t)size - offset)
        goto fail;
    wad->directory = malloc(count * WadEntrySize);
    if (!wad->directory || fseek(wad->file, (long)offset, SEEK_SET) ||
        fread(wad->directory, WadEntrySize, count, wad->file) != count) goto fail;
    wad->count = count;
    wad->size = (size_t)size;
    return true;
fail:
    vr_bsp_wad_close(wad);
    return false;
}

static bool quoted(const unsigned char **cursor, const unsigned char *end,
    const unsigned char **start, size_t *length)
{
    while (*cursor < end && **cursor && **cursor <= ' ') ++*cursor;
    if (*cursor == end || **cursor != '"') return false;
    *start = ++*cursor;
    while (*cursor < end && **cursor && **cursor != '"') ++*cursor;
    if (*cursor == end || **cursor != '"') return false;
    *length = (size_t)(*cursor - *start);
    ++*cursor;
    return true;
}

size_t vr_bsp_worldspawn_value(const unsigned char *entities, size_t length, const char *name,
    const unsigned char **out)
{
    const unsigned char *end = entities + length;
    while (entities < end && *entities && *entities <= ' ') ++entities;
    if (entities == end || *entities++ != '{') return 0;
    const unsigned char *key, *value;
    size_t name_length = strlen(name);
    size_t key_length, value_length;
    while (quoted(&entities, end, &key, &key_length) && quoted(&entities, end, &value, &value_length)) {
        if (key_length == name_length && !memcmp(key, name, name_length)) {
            *out = value;
            return value_length;
        }
    }
    return 0;
}

const char *vr_bsp_maps_path(const char *map)
{
    if (!map) return NULL;
    const char *maps = NULL;
    for (const char *p = map; *p; ++p)
        if ((p == map || p[-1] == '/' || p[-1] == '\\') &&
            (!strncmp(p, "maps/", 5) || !strncmp(p, "maps\\", 5))) maps = p;
    return maps;
}

static bool open_relative(VrBspWad *wad, const char *map, const unsigned char *name, size_t length)
{
    char path[512];
    const char *maps = vr_bsp_maps_path(map);
    if (!maps) return false;
    size_t prefix = (size_t)(maps - map);
    if (length <= 4 || length >= sizeof(path) || prefix >= sizeof(path) - length ||
        name[length-4] != '.' || ascii_lower(name[length-3]) != 'w' ||
        ascii_lower(name[length-2]) != 'a' || ascii_lower(name[length-1]) != 'd') return false;
    memcpy(path, map, prefix);
    for (size_t i = 0; i < length; ++i) {
        unsigned char ch = ascii_lower(name[i]);
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
              ch == '-' || ch == '_' || ch == '.' || ch == ' ')) return false;
        path[prefix + i] = (char)name[i];
    }
    path[prefix + length] = 0;
    if (open_wad(wad, path)) return true;
    for (size_t i = 0; i < length; ++i) path[prefix + i] = (char)ascii_lower(name[i]);
    return open_wad(wad, path);
}

size_t vr_bsp_wads_open(VrBspWad wads[VrBspMaxWads], const char *map_path,
    const unsigned char *entities, size_t length)
{
    const unsigned char *list = NULL;
    if (!map_path) return 0;
    size_t count = 0, remaining = vr_bsp_worldspawn_value(entities, length, "wad", &list);
    while (remaining && count < VrBspMaxWads) {
        size_t entry = 0, basename = 0;
        for (; entry < remaining && list[entry] != ';'; ++entry)
            if (list[entry] == '/' || list[entry] == '\\') basename = entry + 1;
        if (open_relative(&wads[count], map_path, list + basename, entry - basename)) ++count;
        if (entry == remaining) break;
        list += entry + 1;
        remaining -= entry + 1;
    }
    return count;
}

unsigned char *vr_bsp_wad_texture(VrBspWad *wad, const unsigned char name[16], size_t *size)
{
    for (size_t i = 0; i < wad->count; ++i) {
        const unsigned char *entry = wad->directory + i * WadEntrySize;
        if (entry[12] != WadMiptexType || entry[13] || !same_name(name, entry + 16)) continue;
        size_t offset = little_u32(entry), length = little_u32(entry + 4);
        if (length < 40 || length > 2*1024*1024 || offset > wad->size ||
            length > wad->size - offset || fseek(wad->file, (long)offset, SEEK_SET)) continue;
        unsigned char *bytes = malloc(length);
        if (bytes && fread(bytes, 1, length, wad->file) == length) {
            *size = length;
            return bytes;
        }
        free(bytes);
    }
    return NULL;
}
