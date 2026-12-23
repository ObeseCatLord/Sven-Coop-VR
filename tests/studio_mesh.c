#include "game_files.h"
#include "studio_mesh.h"
#include <stdio.h>
#include <string.h>

enum {
    Part = 244, Model = 320, EmptyModel = 432, Mesh = 544, Positions = 564,
    VertexBones = 612, Normals = 616, NormalBones = 628, Commands = 630, Length = 700,
};

static void write_le(unsigned char *data, unsigned width, uint32_t value)
{
    for (unsigned i = 0; i < width; ++i) data[i] = (unsigned char)(value >> (8*i));
}

static void write_float(unsigned char *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    write_le(data, 4, bits);
}

static void fixture(unsigned char data[Length])
{
    memcpy(data, "IDST", 4);
    write_le(data+4, 4, 10);
    write_le(data+72, 4, Length);
    write_le(data+140, 4, 2);
    write_le(data+204, 4, 1);
    write_le(data+208, 4, Part);
    write_le(data+Part+64, 4, 2);
    write_le(data+Part+68, 4, 1);
    write_le(data+Part+72, 4, Model);
    write_le(data+Model+72, 4, 1);
    write_le(data+Model+76, 4, Mesh);
    write_le(data+Model+80, 4, 4);
    write_le(data+Model+84, 4, VertexBones);
    write_le(data+Model+88, 4, Positions);
    write_le(data+Model+92, 4, 1);
    write_le(data+Model+96, 4, NormalBones);
    write_le(data+Model+100, 4, Normals);
    write_le(data+Mesh+4, 4, Commands);
    for (unsigned i = 0; i < 4; ++i) {
        write_float(data+Positions+i*12, (float)i);
        data[VertexBones+i] = i % 2;
    }
    write_float(data+Normals+8, 1);
    write_le(data+Commands, 2, 4);
    write_le(data+Commands+34, 2, 65536-4);
    for (unsigned i = 0; i < 4; ++i) {
        write_le(data+Commands+2+i*8, 2, i);
        write_le(data+Commands+36+i*8, 2, i);
    }
}

static bool check_materials(VrStudioFrame *frame, unsigned char model_data[Length],
    const void *model, const VrBoneMatrix bones[2])
{
    enum { TextureTable = 244, SkinTable = 404, Pixels = 408, TextureBytes = 770 };
    unsigned char data[Pixels+2*TextureBytes] = {0};
    memcpy(data, "IDST", 4);
    write_le(data+4, 4, 10);
    write_le(data+72, 4, sizeof(data));
    write_le(data+180, 4, 2);
    write_le(data+184, 4, TextureTable);
    write_le(data+188, 4, Pixels);
    write_le(data+192, 4, 1);
    write_le(data+196, 4, 2);
    write_le(data+200, 4, SkinTable);
    data[SkinTable+2] = 1;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned char *texture = data+TextureTable+i*80;
        const char *name = i ? "DM_Base.bmp" : "remap1_001_126_255.bmp";
        memcpy(texture, name, strlen(name));
        unsigned offset = Pixels+i*TextureBytes;
        write_le(texture+64, 4, i ? 0x60 : 0x22);
        write_le(texture+68, 4, 2);
        write_le(texture+72, 4, 1);
        write_le(texture+76, 4, offset);
        data[offset] = i ? 160 : 1;
        data[offset+1] = 255;
        data[offset+2+3*data[offset]] = i ? 125 : 246;
    }
    const VrStudioSkin *skin = vr_studio_skin_decode(frame, data, sizeof(data));
    const VrStudioTexture *a = vr_studio_skin_texture(skin, 0, 0);
    const VrStudioTexture *b = vr_studio_skin_texture(skin, 1, 0);
    unsigned revision, rows;
    const unsigned char *atlas = vr_studio_atlas(frame, &revision, &rows);
    if (!a || !b || !a->remappable || !b->remappable || !a->additive || !a->chrome || b->additive || b->chrome || a->tile[0] != 0 || b->tile[0] != 2 || b->tile[2] != -2 ||
        vr_studio_skin_texture(skin, 2, 0) != a || vr_studio_skin_texture(skin, 0, 1) ||
        !atlas || revision != 2 || rows != 1 || atlas[0] != 246 || atlas[3] != 64 || atlas[7] != 128 ||
        atlas[8] != 125 || atlas[11] != 64 || atlas[15] != 0) return false;
    write_le(model_data+Commands+6, 2, 65534);
    write_le(model_data+Commands+8, 2, 3);
    unsigned start = frame->count;
    if (!vr_studio_append(frame, model_data, Length, model, bones, 2, skin, 1, 0) ||
        frame->vertices[start].tile[0] != 2 || frame->vertices[start].uv[0] != -2 ||
        frame->vertices[start].uv[1] != 3 || frame->vertices[start].animation != VrStudioRemapTexture ||
        frame->vertices[start].light_uv[VrStudioOpacity]) return false;
    uint32_t glow_start = frame->count;
    model_data[NormalBones] = 1;
    uint32_t colors = VrStudioRemapColors | (170u << 8) | 85u;
    if (!vr_studio_append(frame, model_data, Length, model, bones, 2, skin, 0, colors)) return false;
    for (unsigned i = glow_start; i < frame->count; ++i) {
        const VrWorldVertex *vertex = &frame->vertices[i];
        if (vertex->light_uv[VrStudioOpacity] != VrStudioMaterialGlow || vertex->light_uv[VrStudioDrawGroup] ||
            vertex->animation != (VrStudioRemapTexture | colors) || vertex->uv[0] != 10 || vertex->uv[1] != 0 || vertex->light_stride != 0 ||
            vertex->light_styles[0] != 128 || vertex->light_styles[1] != 128 ||
            vertex->light_styles[2] != 255 || vertex->light_styles[3] != 1)
            return false;
    }
    float opacity;
    if (vr_studio_vertex_blend(&frame->vertices[glow_start], false, &opacity) != VrBrushOpaque || opacity != 1 ||
        vr_studio_vertex_blend(&frame->vertices[glow_start], true, &opacity) != VrBrushAdditive || opacity != 1)
        return false;
    vr_studio_mark_entity(frame, start, 2, 128, true);
    if (vr_studio_vertex_blend(&frame->vertices[start], true, &opacity) != VrBrushAlpha ||
        opacity != 128.f/255 || frame->vertices[start].light_uv[VrStudioDrawGroup] >= 0 ||
        vr_studio_vertex_blend(&frame->vertices[glow_start], true, &opacity) != VrBrushAdditive ||
        opacity != 128.f/255)
        return false;
    vr_studio_mark_entity(frame, start, 5, 64, false);
    if (vr_studio_vertex_blend(&frame->vertices[start], false, &opacity) != VrBrushAdditive ||
        opacity != 64.f/255 || frame->vertices[start].light_uv[VrStudioDrawGroup] <= 0)
        return false;
    vr_studio_mark_entity(frame, start, 2, 0, false);
    if (frame->count != start) return false;
    vr_studio_clear_materials(frame);
    return frame->atlas_generation == 1 && !vr_studio_atlas(frame, &revision, &rows) && !revision && !rows;
}

enum { SkinPixels = 332, SkinSize = 512, SkinBytes = SkinPixels + SkinSize*SkinSize + 768 };
static unsigned char skin_file[SkinBytes];
static const char skin_path[] = "studio-mesh-test-skin.mdl";

static int expand_skin(const char *name, char *path, int size)
{
    unsigned number;
    if (sscanf(name, "models/skin%u.mdl", &number) != 1) return 0;
    int length = snprintf(path, (size_t)size, "%s", skin_path);
    if (length <= 0 || length >= size) return 0;
    /* Every model has its own color. */
    skin_file[SkinBytes - 768] = (unsigned char)number;
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    bool written = fwrite(skin_file, 1, SkinBytes, file) == SkinBytes;
    return !fclose(file) && written;
}

static const VrStudioTexture *load_skin(VrStudioFrame *frame, unsigned number)
{
    char name[32];
    snprintf(name, sizeof(name), "models/skin%u.mdl", number);
    return vr_studio_skin_texture(vr_studio_skin_load(frame, name), 0, 0);
}

static bool skin_color_at(VrStudioFrame *frame, const VrStudioTexture *texture, unsigned number, unsigned size)
{
    unsigned revision, rows;
    const unsigned char *atlas = vr_studio_atlas(frame, &revision, &rows);
    if (!texture || !atlas) return false;
    unsigned x = (unsigned)texture->tile[0], y = (unsigned)texture->tile[1];
    return texture->tile[2] == -(float)size && texture->tile[3] == -(float)size &&
        texture->shrink == (size == SkinSize ? 0 : 1) &&
        y + size <= rows && rows <= vr_studio_atlas_height(frame) &&
        atlas[((size_t)y*VrStudioAtlasSize + x)*4] == number &&
        atlas[((size_t)(y + size - 1)*VrStudioAtlasSize + x + size - 1)*4] == number;
}

static bool skin_color(VrStudioFrame *frame, const VrStudioTexture *texture, unsigned number)
{
    return skin_color_at(frame, texture, number, SkinSize);
}

/* A busy server fills the atlas, grows it, and then replaces models that left. */
static bool check_crowded_atlas(void)
{
    enum { First = VrStudioAtlasSize/SkinSize * (VrStudioAtlasSize/SkinSize),
        Full = VrStudioAtlasSize/SkinSize * (VrStudioAtlasMaxRows/SkinSize) };
    memcpy(skin_file, "IDST", 4);
    write_le(skin_file+4, 4, 10);
    write_le(skin_file+72, 4, SkinBytes);
    write_le(skin_file+180, 4, 1);
    write_le(skin_file+184, 4, 244);
    write_le(skin_file+188, 4, SkinPixels);
    write_le(skin_file+192, 4, 1);
    write_le(skin_file+196, 4, 1);
    write_le(skin_file+200, 4, 324);
    memcpy(skin_file+244, "skin.bmp", 8);
    write_le(skin_file+244+68, 4, SkinSize);
    write_le(skin_file+244+72, 4, SkinSize);
    write_le(skin_file+244+76, 4, SkinPixels);
    vr_game_files_bind(expand_skin);
    VrStudioFrame frame = {0};
    bool passed = false;
    for (unsigned i = 0; i < Full; ++i) {
        if (!skin_color(&frame, load_skin(&frame, i), i)) goto end;
        if (vr_studio_atlas_height(&frame) != (i < First ? VrStudioAtlasSize : VrStudioAtlasMaxRows)) goto end;
    }
    /* Half of the players leave. A newcomer takes their space at full size. */
    unsigned generation = frame.atlas_generation;
    if (load_skin(&frame, Full)) goto end;
    for (unsigned step = 0; step < 200; ++step) {
        vr_studio_trim_materials(&frame);
        for (unsigned i = Full/2; i <= Full; ++i) load_skin(&frame, i);
    }
    if (frame.atlas_generation != generation + 1) goto end;
    for (unsigned i = Full/2; i <= Full; ++i)
        if (!skin_color(&frame, load_skin(&frame, i), i)) goto end;
    /* Everyone returns. Large textures shrink once so that every model keeps its skin. */
    for (unsigned step = 0; step < 200; ++step) {
        vr_studio_trim_materials(&frame);
        for (unsigned i = 0; i <= Full; ++i) load_skin(&frame, i);
        if (step == 60 && frame.atlas_generation != generation + 1) goto end;
    }
    if (frame.atlas_generation != generation + 2) goto end;
    for (unsigned i = 0; i <= Full; ++i)
        if (!skin_color_at(&frame, load_skin(&frame, i), i, SkinSize/2)) {
            fprintf(stderr, "Skin %u is missing or has the wrong size after shrinking.\n", i);
            goto end;
        }
    passed = true;
end:
    vr_studio_frame_destroy(&frame);
    vr_game_files_bind(NULL);
    remove(skin_path);
    return passed;
}

int main(void)
{
    unsigned char data[Length] = {0};
    fixture(data);
    const void *model = vr_studio_body_model(data, sizeof(data), 0, 0);
    const void *empty = vr_studio_body_model(data, sizeof(data), 0, 1);
    if (model != data+Model || empty != data+EmptyModel ||
        vr_studio_body_model(data, sizeof(data), 1, 0) ||
        vr_studio_body_model(data, sizeof(data)-1, 0, 0))
        return 1;

    VrBoneMatrix bones[2] = {
        {.row = {{1,0,0,0},{0,1,0,0},{0,0,1,0}}},
        {.row = {{1,0,0,10},{0,1,0,0},{0,0,1,0}}},
    };
    const VrBoneMatrix yawed = {.row = {{0,-1,0,2},{1,0,0,3},{0,0,1,4}}};
    VrBoneMatrix reflected[2], already_mirrored[2];
    if (!vr_studio_mirror_pose(reflected, bones, 2, &yawed) ||
        reflected[0].row[0][3] != 4 || reflected[1].row[0][3] != -6 ||
        reflected[0].row[0][0] != -1 || reflected[0].row[2][2] != 1 ||
        vr_studio_mirror_pose(already_mirrored, reflected, 2, &yawed))
        return 4;

    VrStudioFrame frame = {0};
    int status = 2;
    if (!vr_studio_append(&frame, data, sizeof(data), empty, bones, 2, NULL, 0, 0) || frame.count)
        goto end;
    if (!vr_studio_append(&frame, data, sizeof(data), model, bones, 2, NULL, 0, 0) || frame.count != 12)
        goto end;
    const float expected[] = {0,11,2,2,11,13,0,11,2,0,2,13};
    for (unsigned i = 0; i < 12; ++i)
        if (frame.vertices[i].position[0] != expected[i] || frame.vertices[i].color[0] <= .18f)
            goto end;
    /* Malformed index in the final triangle must roll back the entire append. */
    data[Commands+60] = 8;
    status = 3;
    if (vr_studio_append(&frame, data, sizeof(data), model, bones, 2, NULL, 0, 0) || frame.count != 12)
        goto end;
    data[Commands+60] = 3;
    status = 5;
    if (!check_materials(&frame, data, model, bones)) goto end;
    status = 6;
    if (!check_crowded_atlas()) goto end;
    status = 0;
end:
    vr_studio_frame_destroy(&frame);
    return status;
}
