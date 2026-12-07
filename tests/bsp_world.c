#include "bsp_world.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void write_u32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (8*i));
}

static void set_lump(unsigned char *file, unsigned index, unsigned offset, unsigned length)
{
    write_u32(file+4+index*8, offset);
    write_u32(file+8+index*8, length);
}

enum { TextureLength = 40 + 340 + 2 + 256*3, TextureOffset = 384, LightOffset = 1680, ModelOffset = 1700 };

static void make_texture(unsigned char *mip)
{
    memcpy(mip, "{test", 5);
    write_u32(mip + 16, 16);
    write_u32(mip + 20, 16);
    write_u32(mip + 24, 40);
    write_u32(mip + 28, 296);
    write_u32(mip + 32, 360);
    write_u32(mip + 36, 376);
    mip[40] = 1;
    mip[55] = 2;
    mip[280] = 3;
    mip[295] = 255;
    mip[381] = 1; /* A palette of 256 entries */
    mip[385] = 201;
    mip[389] = 202;
    mip[393] = 203;
}

static bool write_wad(const char *path, const unsigned char *mip)
{
    unsigned char wad[12 + TextureLength + 32] = {0};
    memcpy(wad, "WAD3", 4);
    write_u32(wad + 4, 1);
    write_u32(wad + 8, 12 + TextureLength);
    memcpy(wad + 12, mip, TextureLength);
    unsigned char *entry = wad + 12 + TextureLength;
    write_u32(entry, 12);
    write_u32(entry + 4, TextureLength);
    write_u32(entry + 8, TextureLength);
    entry[12] = 0x43;
    memcpy(entry + 16, "{TEST", 5);
    FILE *output = fopen(path, "wb");
    if (!output) return false;
    bool ok = fwrite(wad, 1, sizeof(wad), output) == sizeof(wad);
    return fclose(output) == 0 && ok;
}

static const unsigned char *pixel(const VrBspWorld *world, unsigned x, unsigned y)
{
    return world->atlas + (y*world->atlas_width+x)*4;
}

static bool check_samples(const VrBspWorld *world)
{
    const VrWorldVertex *vertex = world->vertices;
    unsigned x = (unsigned)vertex->tile[0], y = (unsigned)vertex->tile[1];
    unsigned lx = (unsigned)vertex->light_uv[0], ly = (unsigned)vertex->light_uv[1];
    return world->materials == 1 && world->lightmaps == 2 && vertex->tile[2] == 16 &&
        vertex[1].uv[0] == 1 && vertex[2].uv[1] == 1 &&
        pixel(world, x, y)[0] == 201 && pixel(world, x-1, y)[1] == 202 &&
        pixel(world, x, y-1)[2] == 203 && pixel(world, x+15, y+15)[3] == 0 &&
        pixel(world, lx, ly)[0] == 61 && pixel(world, lx+1, ly+1)[1] == 145 &&
        pixel(world, lx+2, ly+1)[1] == 145;
}

static int parse_fixture(void)
{
    unsigned char file[1900] = {0};
    write_u32(file, 30);
    set_lump(file, 2, TextureOffset, 8 + TextureLength);
    write_u32(file + TextureOffset, 1);
    write_u32(file + TextureOffset + 4, 8);
    unsigned char *mip = file + TextureOffset + 8;
    make_texture(mip);
    set_lump(file, 3, 124, 48); /* Vertices */
    set_lump(file, 6, 172, 40); /* Texture metadata */
    set_lump(file, 7, 212, 40); /* Two faces, one in the world model */
    set_lump(file, 8, LightOffset, 12); /* 2 by 2 RGB lightmap */
    set_lump(file, 12, 256, 20); /* Edges */
    set_lump(file, 13, 276, 16); /* Signed face edges */
    set_lump(file, 14, ModelOffset, 128); /* World and one inline model */
    write_u32(file+124+12, 0x3f800000u);
    write_u32(file+124+24, 0x3f800000u);
    write_u32(file+124+28, 0x3f800000u);
    write_u32(file+124+40, 0x3f800000u);
    file[220] = 4;
    file[240] = 3;
    file[LightOffset] = 61;
    file[LightOffset + 10] = 145;
    write_u32(file+172, 0x41800000u); /* 16 texture units per world unit */
    write_u32(file+172+20, 0x41800000u);
    file[260] = 0; file[262] = 1;
    file[264] = 2; file[266] = 1;
    file[268] = 2; file[270] = 3;
    file[272] = 3; file[274] = 0;
    write_u32(file+276, 1);
    write_u32(file+280, (uint32_t)-2);
    write_u32(file+284, 3);
    write_u32(file+288, 4);
    write_u32(file + ModelOffset + 60, 1);
    write_u32(file + ModelOffset + 64 + 56, 1);
    write_u32(file + ModelOffset + 64 + 60, 1);
    VrBspWorld world = {0};
    if (!vr_bsp_world_decode(&world, file, sizeof(file)) || world.count != 9 || world.model_count != 2 ||
        world.models[0].first || world.models[0].count != 6 ||
        world.models[1].first != 6 || world.models[1].count != 3 ||
        world.vertices[1].position[0] != 1 || world.vertices[2].position[1] != 1 ||
        world.vertices[4].position[0] != 1 || world.vertices[5].position[0] != 0 ||
        world.vertices[5].position[1] != 1 || !check_samples(&world))
        return 1;
    vr_bsp_world_destroy(&world);
    write_u32(file+280, 0x80000000u);
    if (vr_bsp_world_decode(&world, file, sizeof(file)) || world.vertices) return 2;
    write_u32(file+280, (uint32_t)-2);
    if (vr_bsp_world_decode(&world, file, 300)) return 3;
    char directory[] = "svenvr-bsp.XXXXXX";
    if (!mkdtemp(directory)) return 4;
    char wad[96], map[96];
    snprintf(wad, sizeof(wad), "%s/svenvr-fixture.wad", directory);
    snprintf(map, sizeof(map), "%s/maps/fixture.bsp", directory);
    if (!write_wad(wad, mip)) {
        remove(wad);
        remove(directory);
        return 4;
    }
    const unsigned char entities[] = "{\n\"wad\" \"C:\\old\\SVENVR-FIXTURE.WAD;\"\n}";
    memcpy(file + 1580, entities, sizeof(entities));
    set_lump(file, 0, 1580, sizeof(entities));
    set_lump(file, 2, TextureOffset, 48);
    memset(mip + 24, 0, 16);
    bool external = vr_bsp_world_decode_map(&world, file, sizeof(file), map) &&
        check_samples(&world);
    remove(wad);
    remove(directory);
    vr_bsp_world_destroy(&world);
    if (!external) return 5;

    set_lump(file, 2, TextureOffset, 8 + TextureLength);
    make_texture(mip);
    mip[381] = 0;
    bool missing_palette = vr_bsp_world_decode(&world, file, sizeof(file)) &&
        !world.materials && world.lightmaps == 2 && world.vertices[0].tile[2] == 1;
    vr_bsp_world_destroy(&world);
    if (!missing_palette) return 6;

    write_u32(file + ModelOffset + 64 + 56, 2);
    if (vr_bsp_world_decode(&world, file, sizeof(file))) return 7;
    write_u32(file + ModelOffset + 64 + 56, 1);
    set_lump(file, 3, 0xffffffffu, 48);
    if (vr_bsp_world_decode(&world, file, sizeof(file))) return 8;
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
    bool decoded = vr_bsp_world_decode_map(&world, bytes, (size_t)length, argv[1]);
    free(bytes);
    if (!decoded) return 7;
    printf("Decoded %u world triangles and %u inline triangles across %u submodels. "
           "%u material tiles and %u baked lightmaps\n", world.models[0].count/3,
        (world.count-world.models[0].count)/3, world.model_count-1, world.materials, world.lightmaps);
    vr_bsp_world_destroy(&world);
    return 0;
}
