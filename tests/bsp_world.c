#include "bsp_world.h"
#include <stdio.h>
#include <stdlib.h>

static void write_u32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (8*i));
}

static void set_lump(unsigned char *file, unsigned index, unsigned offset, unsigned length)
{
    write_u32(file+4+index*8, offset);
    write_u32(file+8+index*8, length);
}

static int parse_fixture(void)
{
    unsigned char file[512] = {0};
    write_u32(file, 30);
    set_lump(file, 3, 124, 48); /* Vertices */
    set_lump(file, 6, 172, 40); /* Texture metadata */
    set_lump(file, 7, 212, 40); /* Two faces, one in the world model */
    set_lump(file, 8, 252, 3);  /* Light sample */
    set_lump(file, 12, 256, 20); /* Edges */
    set_lump(file, 13, 276, 16); /* Signed face edges */
    set_lump(file, 14, 292, 64); /* Model 0 */
    write_u32(file+124+12, 0x3f800000u);
    write_u32(file+124+24, 0x3f800000u);
    write_u32(file+124+28, 0x3f800000u);
    write_u32(file+124+40, 0x3f800000u);
    file[220] = 4;
    file[252] = 255;
    file[260] = 0; file[262] = 1;
    file[264] = 2; file[266] = 1;
    file[268] = 2; file[270] = 3;
    file[272] = 3; file[274] = 0;
    write_u32(file+276, 1);
    write_u32(file+280, (uint32_t)-2);
    write_u32(file+284, 3);
    write_u32(file+288, 4);
    write_u32(file+352, 1);
    VrBspWorld world = {0};
    if (!vr_bsp_world_decode(&world, file, sizeof(file)) || world.count != 6 ||
        world.vertices[1].position[0] != 1 || world.vertices[2].position[1] != 1 ||
        world.vertices[4].position[0] != 1 || world.vertices[5].position[0] != 0 ||
        world.vertices[5].position[1] != 1 || world.vertices[5].color[0] != 1)
        return 1;
    vr_bsp_world_destroy(&world);
    write_u32(file+280, 0x80000000u);
    if (vr_bsp_world_decode(&world, file, sizeof(file)) || world.vertices) return 2;
    write_u32(file+280, (uint32_t)-2);
    if (vr_bsp_world_decode(&world, file, 300)) return 3;
    set_lump(file, 3, 0xffffffffu, 48);
    if (vr_bsp_world_decode(&world, file, sizeof(file))) return 4;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) return parse_fixture();
    if (argc != 2) return 5;
    FILE *input = fopen(argv[1], "rb");
    if (!input || fseek(input, 0, SEEK_END)) return 6;
    long length = ftell(input);
    if (length <= 0 || fseek(input, 0, SEEK_SET)) return 6;
    void *bytes = malloc((size_t)length);
    if (!bytes || fread(bytes, 1, (size_t)length, input) != (size_t)length) return 6;
    fclose(input);
    VrBspWorld world = {0};
    bool decoded = vr_bsp_world_decode(&world, bytes, (size_t)length);
    free(bytes);
    if (!decoded) return 7;
    printf("Decoded %u static world triangles\n", world.count/3);
    vr_bsp_world_destroy(&world);
    return 0;
}
