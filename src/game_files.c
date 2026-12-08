#include "game_files.h"
#include <string.h>

static const char *const roots[] = {"svencoop_addon", "svencoop", "svencoop_downloads"};
static VrExpandGamePath engine_expand;

void vr_game_files_bind(VrExpandGamePath expand)
{
    engine_expand = expand;
}

bool vr_game_expanded_path(const char *name, char path[VrGamePathSize])
{
    memset(path, 0, VrGamePathSize);
    return engine_expand && engine_expand(name, path, VrGamePathSize) == 1 &&
        path[0] && memchr(path, 0, VrGamePathSize);
}

static bool joined_path(char path[VrGamePathSize], const char *directory, size_t prefix, const char *name)
{
    size_t length = strlen(name);
    if (prefix >= VrGamePathSize || length >= VrGamePathSize - prefix) return false;
    memcpy(path, directory, prefix);
    memcpy(path + prefix, name, length + 1);
    return true;
}

static FILE *open_file(const char *name, const char *directory, size_t prefix, char path[VrGamePathSize])
{
    FILE *file = vr_game_expanded_path(name, path) ? fopen(path, "rb") : NULL;
    if (!file && directory && joined_path(path, directory, prefix, name)) file = fopen(path, "rb");
    for (unsigned i = 0; !file && i < sizeof(roots)/sizeof(*roots); ++i) {
        int length = snprintf(path, VrGamePathSize, "%s/%s", roots[i], name);
        if (length > 0 && length < VrGamePathSize) file = fopen(path, "rb");
    }
    return file;
}

FILE *vr_game_open_file(const char *name, const char *directory, size_t prefix)
{
    char path[VrGamePathSize];
    return open_file(name, directory, prefix, path);
}

bool vr_game_map_path(const char *level, char path[VrGamePathSize])
{
    if (!level || (strncmp(level, "maps/", 5) && strncmp(level, "maps\\", 5))) return false;
    const char *name = level + 5;
    size_t length = strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
    if (!length || length > VrLevelNameSize - 10 || strcmp(name + length, ".bsp")) return false;
    char logical[VrLevelNameSize];
    snprintf(logical, sizeof(logical), "maps/%s", name);
    FILE *file = open_file(logical, NULL, 0, path);
    if (!file) return false;
    fclose(file);
    return true;
}
