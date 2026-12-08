#ifndef SVENVR_GAME_FILES_H
#define SVENVR_GAME_FILES_H

#include <stdbool.h>
#include <stdio.h>

enum { VrGamePathSize = 1024, VrLevelNameSize = 74 };

typedef int (*VrExpandGamePath)(const char *name, char *path, int size);

void vr_game_files_bind(VrExpandGamePath expand);
bool vr_game_expanded_path(const char *name, char path[VrGamePathSize]);
FILE *vr_game_open_file(const char *name, const char *directory, size_t prefix);
bool vr_game_map_path(const char *level, char path[VrGamePathSize]);

#endif
