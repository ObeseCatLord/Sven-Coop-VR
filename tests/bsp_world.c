#include "bsp_world.h"
#include "game_files.h"
#include "world_sky.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void write_u32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (8*i));
}

static void set_lump(unsigned char *file, unsigned index, unsigned offset, unsigned length)
{
    write_u32(file+4+index*8, offset);
    write_u32(file+8+index*8, length);
}

enum { TextureLength = 40 + 340 + 2 + 256*3, TextureOffset = 384, LightOffset = 1680, ModelOffset = 1712 };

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

static char mounted_wad[96];

static int expand_test_path(const char *name, char *path, int size)
{
    const char *mounted = NULL;
    if (!strcmp(name, "maps/fixture.bsp")) mounted = "svencoop_downloads/maps/fixture.bsp";
    else if (!strcmp(name, "svenvr-fixture.wad")) mounted = mounted_wad;
    if (!mounted) return 0;
    int length = snprintf(path, (size_t)size, "%s", mounted);
    return length >= 0 && length < size;
}

static bool check_map_paths(void)
{
    const char *const bases[] = {"svencoop_addon", "svencoop_downloads"};
    const char *const paths[] = {"svencoop_addon/maps/fixture.bsp", "svencoop_downloads/maps/fixture.bsp"};
    char path[VrGamePathSize];
    bool valid = true;
    for (unsigned i = 0; i < 2; ++i) {
        char maps[40];
        snprintf(maps, sizeof(maps), "%s/maps", bases[i]);
        if (mkdir(bases[i], 0700) || mkdir(maps, 0700)) return false;
        FILE *file = fopen(paths[i], "wb");
        if (!file || fclose(file)) return false;
        valid = valid && vr_game_map_path("maps/fixture.bsp", path) && !strcmp(path, paths[0]);
    }
    vr_game_files_bind(expand_test_path);
    valid = valid && vr_game_map_path("maps\\fixture.bsp", path) && !strcmp(path, paths[1]) &&
        !vr_game_map_path("maps/../fixture.bsp", path) && !vr_game_map_path("maps/fixture.bsp.bak", path);
    vr_game_files_bind(NULL);
    remove(paths[0]);
    valid = valid && vr_game_map_path("maps/fixture.bsp", path) && !strcmp(path, paths[1]);
    remove(paths[1]);
    for (unsigned i = 0; i < 2; ++i) {
        char maps[40];
        snprintf(maps, sizeof(maps), "%s/maps", bases[i]);
        remove(maps);
        remove(bases[i]);
    }
    return valid;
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

static bool check_sky(unsigned char *bsp, size_t size)
{
    const unsigned char compressed[] = {
        0,0,10, 0,0,0,0,0, 0,0,0,0, 2,0,2,0,24,0x30,
        0x81, 0,0,250, 1, 0,0,150, 0,0,50,
    };
    VrSkyImage image = {0};
    if (vr_sky_decode(&image, compressed, sizeof(compressed)-1) ||
        !vr_sky_decode(&image, compressed, sizeof(compressed))) return false;
    bool valid = image.width == 2 && image.height == 2 && image.rgb[0] == 250 &&
        image.rgb[6] == 50 && image.rgb[9] == 150;
    free(image.rgb);
    if (!valid) return false;

    static const char *const suffix[] = {"rt", "lf", "BK", "ft", "up", "dn"};
    char directory[] = "svenvr-sky.XXXXXX";
    if (!mkdtemp(directory)) return false;
    char gfx[96], env[96], map[96], paths[VrSkyFaceCount][96] = {0};
    snprintf(gfx, sizeof(gfx), "%s/gfx", directory);
    snprintf(env, sizeof(env), "%s/gfx/env", directory);
    snprintf(map, sizeof(map), "%s/maps/fixture.bsp", directory);
    valid = mkdir(gfx, 0700) == 0 && mkdir(env, 0700) == 0;
    for (unsigned i = 0; valid && i < VrSkyFaceCount; ++i) {
        unsigned char tga[] = {
            0,0,2, 0,0,0,0,0, 0,0,0,0, 2,0,2,0,24,0,
            0,0,1, 0,0,2, 0,0,(unsigned char)(21+i), 0,0,4,
        };
        snprintf(paths[i], sizeof(paths[i]), "%s/gfx/env/testsky%s.tga", directory, suffix[i]);
        FILE *file = fopen(paths[i], "wb");
        if (!file) { valid = false; break; }
        valid = fwrite(tga, 1, sizeof(tga), file) == sizeof(tga);
        valid = fclose(file) == 0 && valid;
    }

    const unsigned char entities[] = "{\n\"skyname\" \"testsky\"\n}";
    memset(bsp+TextureOffset+8, 0, 16);
    memcpy(bsp+TextureOffset+8, "sky", 3);
    memcpy(bsp+1580, entities, sizeof(entities));
    set_lump(bsp, 0, 1580, sizeof(entities));
    write_u32(bsp+172+36, 1);
    VrBspWorld world = {0};
    if (valid) {
        valid = vr_bsp_world_decode_map(&world, bsp, size, map) && world.sky_faces == 1 &&
            !world.lightmaps && world.models[0].count == 6 && !world.models[1].count &&
            world.vertices[0].tile[2] == -2 && world.vertices[0].tile[3] == 2;
        if (valid) {
            unsigned x = (unsigned)world.vertices[0].tile[0], y = (unsigned)world.vertices[0].tile[1];
            for (unsigned i = 0; i < VrSkyFaceCount; ++i) {
                unsigned sx = x+(i%3)*4, sy = y+(i/3)*4;
                if (pixel(&world, sx, sy)[0] != 21+i || pixel(&world, sx-1, sy)[0] != 21+i ||
                    pixel(&world, sx, sy+1)[0] != 1) valid = false;
            }
        }
    }
    vr_bsp_world_destroy(&world);
    for (unsigned i = 0; i < VrSkyFaceCount; ++i)
        if (paths[i][0]) remove(paths[i]);
    if (valid) valid = vr_bsp_world_decode_map(&world, bsp, size, map) &&
        !world.sky_faces && world.has_sky_portals &&
        world.vertices[0].tile[2] == -1 && world.vertices[0].tile[3] == 0;
    vr_bsp_world_destroy(&world);
    remove(env);
    remove(gfx);
    remove(directory);
    return valid;
}

static bool check_animations(const unsigned char *source, size_t size)
{
    static const char *const names[] = {"+1test", "+atest", "+0test", "+3test"};
    const unsigned count = sizeof(names)/sizeof(*names);
    const unsigned header = 4 + count*4;
    const unsigned lump_size = header + count*TextureLength;
    unsigned char *bsp = calloc(1, size+lump_size);
    if (!bsp) return false;
    memcpy(bsp, source, size);
    set_lump(bsp, 2, (unsigned)size, lump_size);
    unsigned char *lump = bsp + size;
    write_u32(lump, count);
    for (unsigned i = 0; i < count; ++i) {
        unsigned offset = header + i*TextureLength;
        write_u32(lump + 4 + i*4, offset);
        unsigned char *mip = lump + offset;
        make_texture(mip);
        memset(mip, 0, 16);
        memcpy(mip, names[i], strlen(names[i]));
        mip[385] = 40 + i;
    }
    VrBspWorld world = {0};
    bool valid = vr_bsp_world_decode(&world, bsp, size+lump_size);
    uint32_t address = valid ? world.vertices[0].animation : 0;
    unsigned x = address & 65535u, y = address >> 16;
    valid = valid && world.animations == 1 && x > 0 && x + 3 < world.atlas_width &&
        y > 0 && y < world.atlas_height;
    if (valid) {
        const unsigned char *table = pixel(&world, x, y);
        const unsigned expected[] = {42, 40, 41};
        valid = table[0] == 2 && table[1] == 1;
        for (unsigned i = 0; valid && i < 3; ++i) {
            const unsigned char *frame = table + (i+1)*4;
            unsigned u = frame[0] | (unsigned)frame[1] << 8;
            unsigned v = frame[2] | (unsigned)frame[3] << 8;
            valid = u < world.atlas_width && v < world.atlas_height && pixel(&world, u, v)[0] == expected[i];
        }
    }
    vr_bsp_world_destroy(&world);
    write_u32(bsp+172+32, 1);
    valid = valid && vr_bsp_world_decode(&world, bsp, size+lump_size) &&
        world.vertices[0].animation == (address | UINT32_C(0x80000000));
    vr_bsp_world_destroy(&world);
    write_u32(bsp+172+32, 3);
    valid = valid && vr_bsp_world_decode(&world, bsp, size+lump_size) && !world.vertices[0].animation;
    vr_bsp_world_destroy(&world);
    free(bsp);
    return valid;
}

/* Every index names the same large texture, so a small file needs a tall atlas. */
static bool check_large_atlas(const unsigned char *source, size_t size)
{
    enum { Count = 12, Side = 1024, Pixels = Side*Side, Mips = Pixels + Pixels/4 + Pixels/16 + Pixels/64,
        Header = 4 + Count*4, Length = Header + 40 + Mips + 2 + 256*3 };
    unsigned char *bsp = calloc(1, size + Length);
    if (!bsp) return false;
    memcpy(bsp, source, size);
    set_lump(bsp, 2, (unsigned)size, Length);
    unsigned char *lump = bsp + size, *mip = lump + Header;
    write_u32(lump, Count);
    for (unsigned i = 0; i < Count; ++i) write_u32(lump + 4 + i*4, Header);
    memcpy(mip, "large", 5);
    write_u32(mip + 16, Side);
    write_u32(mip + 20, Side);
    for (unsigned i = 0, offset = 40; i < 4; ++i) {
        write_u32(mip + 24 + i*4, offset);
        offset += Pixels >> (2*i);
    }
    memset(mip + 40, 1, Pixels);
    mip[40 + Mips + 1] = 1;
    mip[40 + Mips + 2 + 3] = 77;
    write_u32(bsp+172+32, Count-1);
    VrBspWorld world = {0};
    bool valid = vr_bsp_world_decode(&world, bsp, size + Length) && world.materials == Count &&
        world.lightmaps == 2 && !world.lost_tiles && world.atlas_height > world.atlas_width;
    if (valid) {
        const float *tile = world.vertices[0].tile;
        unsigned x = (unsigned)tile[0], y = (unsigned)tile[1];
        valid = tile[2] == Side && y + Side < world.atlas_height && y > 3*Side &&
            pixel(&world, x, y)[0] == 77 && pixel(&world, x+Side, y+Side)[0] == 77 &&
            pixel(&world, (unsigned)world.vertices[0].light_uv[0], (unsigned)world.vertices[0].light_uv[1])[0] == 61;
    }
    vr_bsp_world_destroy(&world);
    /* A device with a 4096-row limit still loads the map and reports the loss. */
    world.atlas_limit = 4096;
    valid = valid && vr_bsp_world_decode(&world, bsp, size + Length) && world.materials == 9 &&
        world.lost_tiles == 3 && world.atlas_height <= 4096;
    vr_bsp_world_destroy(&world);
    free(bsp);
    return valid;
}

static bool check_liquid_mesh(const VrBspWorld *world)
{
    double area[2] = {0};
    for (unsigned model = 0; model < 2; ++model) {
        VrWorldMesh range = world->models[model];
        for (unsigned i = range.first; i < range.first + range.count; i += 3) {
            const VrWorldVertex *v = &world->vertices[i];
            float min_x = 128, max_x = 0, min_y = 128, max_y = 0;
            for (unsigned k = 0; k < 3; ++k) {
                float x = v[k].position[0], y = v[k].position[1];
                if (x < 0 || x > 128 || y < 0 || y > 128 || v[k].position[2] != 0 ||
                    v[k].uv[0] != 16*x || v[k].uv[1] != 16*y || v[k].tile[3] != -16)
                    return false;
                min_x = fminf(min_x, x);
                max_x = fmaxf(max_x, x);
                min_y = fminf(min_y, y);
                max_y = fmaxf(max_y, y);
            }
            if ((min_x < 64 && max_x > 64) || (min_y < 64 && max_y > 64)) return false;
            double twice_area =
                (v[1].position[0]-v[0].position[0]) * (v[2].position[1]-v[0].position[1]) -
                (v[1].position[1]-v[0].position[1]) * (v[2].position[0]-v[0].position[0]);
            if (twice_area <= 0) return false;
            area[model] += .5*twice_area;
        }
    }
    return area[0] == 128*128 && area[1] == 128*128/2;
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
    memset(file+225, 255, 3);
    memset(file+245, 255, 3);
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
    if (!check_animations(file, sizeof(file))) return 11;
    if (!check_large_atlas(file, sizeof(file))) return 14;

    file[225] = 32;
    file[LightOffset+12] = 93;
    set_lump(file, 8, LightOffset, 24);
    if (!vr_bsp_world_decode(&world, file, sizeof(file))) return 8;
    const VrWorldVertex *layered = world.vertices;
    unsigned lx = (unsigned)(layered->light_uv[0]+layered->light_stride);
    unsigned ly = (unsigned)layered->light_uv[1];
    bool layers = check_samples(&world) && layered->light_styles[0] == 0 &&
        layered->light_styles[1] == 32 && layered->light_styles[2] == 255 &&
        layered->light_stride == 4 && pixel(&world, lx, ly)[0] == 93 &&
        pixel(&world, lx-1, ly)[0] == 93 && world.vertices[6].light_styles[1] == 255;
    vr_bsp_world_destroy(&world);
    if (!layers) return 9;

    set_lump(file, 8, LightOffset, 12);
    if (!vr_bsp_world_decode(&world, file, sizeof(file)) || world.vertices[0].light_styles[1] != 255)
        return 10;
    vr_bsp_world_destroy(&world);
    file[225] = 255;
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
    vr_bsp_world_destroy(&world);
    snprintf(mounted_wad, sizeof(mounted_wad), "%s", wad);
    vr_game_files_bind(expand_test_path);
    bool cross_mount = vr_bsp_world_decode_map(&world, file, sizeof(file), "svencoop_downloads/maps/test.bsp") &&
        check_samples(&world);
    vr_game_files_bind(NULL);
    remove(wad);
    remove(directory);
    vr_bsp_world_destroy(&world);
    if (!external || !cross_mount) return 5;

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
    set_lump(file, 3, 124, 48);
    if (!check_sky(file, sizeof(file))) return 9;
    memset(mip, 0, 16);
    memcpy(mip, "!water", 6);
    mip[381] = 1;
    mip[382+9] = 33;
    mip[382+10] = 52;
    mip[382+11] = 91;
    mip[382+12] = 162;
    write_u32(file+172+12, 0x42000000u); /* Liquid warp ignores the texinfo shift. */
    bool water = vr_bsp_world_decode(&world, file, sizeof(file)) && world.liquid_faces == 2 &&
        world.models[0].count == 6 && world.models[1].count == 3 && !world.lightmaps &&
        world.vertices[0].tile[3] == -16 && world.vertices[0].uv[0] == 0 &&
        world.vertices[1].uv[0] == 16 && world.liquid_volumes[1].fog.available &&
        world.liquid_volumes[1].fog.rgb[2] == 91 && world.liquid_volumes[1].fog.density == 162;
    vr_bsp_world_destroy(&world);
    if (!water) return 10;
    /* Enlarge both liquid faces to exercise subdivision of world and inline polygons. */
    write_u32(file+124+12, 0x43000000u);
    write_u32(file+124+24, 0x43000000u);
    write_u32(file+124+28, 0x43000000u);
    write_u32(file+124+40, 0x43000000u);
    bool subdivided = vr_bsp_world_decode(&world, file, sizeof(file)) && world.liquid_faces == 2 &&
        world.models[0].count == 24 && world.models[1].first == 24 && world.models[1].count == 12 &&
        world.liquid_triangles == 12 && check_liquid_mesh(&world);
    vr_bsp_world_destroy(&world);
    return subdivided ? 0 : 12;
}

int main(int argc, char **argv)
{
    if (argc == 1) return check_map_paths() ? parse_fixture() : 13;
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
           "%u material tiles, %u baked lightmaps, %u textured sky portals, %u liquid faces, %u atlas rows, %u tiles lost\n", world.models[0].count/3,
        (world.count-world.models[0].count)/3, world.model_count-1, world.materials, world.lightmaps,
        world.sky_faces, world.liquid_faces, world.atlas_height, world.lost_tiles);
    vr_bsp_world_destroy(&world);
    return 0;
}
