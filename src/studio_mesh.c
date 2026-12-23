#include "studio_mesh.h"
#include "sven_world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    HeaderSize = 244, BodyPartSize = 76, ModelSize = 112, MeshSize = 20, BoneSize = 112,
    MaxBodyParts = 32, MaxSubmodels = 128, MaxMeshes = 256,
};
typedef struct { const unsigned char *data; size_t size; } StudioData;
typedef struct {
    const unsigned char *vertices, *vertex_bones, *normals, *normal_bones;
    unsigned vertex_count, normal_count;
} ModelVertices;

bool vr_studio_mirror_pose(VrBoneMatrix *out, const VrBoneMatrix *bones, unsigned count,
    const VrBoneMatrix *entity)
{
    if (!bones || !entity || count < 1 || count > VR_STUDIO_BONES) return false;
    const float (*root)[4] = bones[0].row;
    float determinant = root[0][0]*(root[1][1]*root[2][2] - root[1][2]*root[2][1]) -
        root[0][1]*(root[1][0]*root[2][2] - root[1][2]*root[2][0]) +
        root[0][2]*(root[1][0]*root[2][1] - root[1][1]*root[2][0]);
    /* A negative determinant means the renderer already mirrored the pose. */
    if (!(determinant > 0)) return false;
    float side[3], origin[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        side[axis] = entity->row[axis][1];
        origin[axis] = entity->row[axis][3];
    }
    float length = sqrtf(side[0]*side[0] + side[1]*side[1] + side[2]*side[2]);
    if (!isfinite(length) || length < .001f) return false;
    for (unsigned axis = 0; axis < 3; ++axis) side[axis] /= length;
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned column = 0; column < 4; ++column) {
            float distance = 0;
            for (unsigned axis = 0; axis < 3; ++axis)
                distance += side[axis] * (bones[i].row[axis][column] - (column == 3 ? origin[axis] : 0));
            for (unsigned axis = 0; axis < 3; ++axis)
                out[i].row[axis][column] = bones[i].row[axis][column] - 2*side[axis]*distance;
        }
    }
    return true;
}

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1]<<8;
}

static float real32(const unsigned char *p)
{
    uint32_t bits = le32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool open_studio(StudioData *studio, const void *data, size_t size)
{
    if (!data || size < HeaderSize) return false;
    const unsigned char *bytes = data;
    size_t length = le32(bytes+72);
    if (memcmp(bytes, "IDST", 4) || le32(bytes+4) != 10 || length < HeaderSize || length > size)
        return false;
    *studio = (StudioData){bytes, length};
    return true;
}

static const unsigned char *section(StudioData studio, size_t offset, unsigned count, unsigned stride)
{
    if (offset < HeaderSize || offset >= studio.size || count > (studio.size-offset)/stride) return NULL;
    return studio.data + offset;
}

const void *vr_studio_body_model(const void *data, size_t size, unsigned part, unsigned body)
{
    StudioData studio;
    if (!open_studio(&studio, data, size)) return NULL;
    unsigned parts = le32(studio.data+204);
    if (part >= parts || parts > MaxBodyParts) return NULL;
    const unsigned char *table = section(studio, le32(studio.data+208), parts, BodyPartSize);
    if (!table) return NULL;
    const unsigned char *entry = table + part*BodyPartSize;
    unsigned count = le32(entry+64), base = le32(entry+68);
    if (!count || count > MaxSubmodels || !base) return NULL;
    const unsigned char *models = section(studio, le32(entry+72), count, ModelSize);
    return models ? models + (body/base % count)*ModelSize : NULL;
}

static bool model_vertices(ModelVertices *out, StudioData studio, const unsigned char *model)
{
    unsigned verts = le32(model+80), norms = le32(model+92);
    if (!verts || verts > 32768 || !norms || norms > 32768) return false;
    *out = (ModelVertices){
        .vertices = section(studio, le32(model+88), verts, 12),
        .vertex_bones = section(studio, le32(model+84), verts, 1),
        .normals = section(studio, le32(model+100), norms, 12),
        .normal_bones = section(studio, le32(model+96), norms, 1),
        .vertex_count = verts, .normal_count = norms,
    };
    return out->vertices && out->vertex_bones && out->normals && out->normal_bones;
}

static void transform(float out[3], const unsigned char *source, const VrBoneMatrix *matrix, bool point)
{
    const float x = real32(source), y = real32(source+4), z = real32(source+8);
    for (unsigned axis = 0; axis < 3; ++axis) {
        const float *row = matrix->row[axis];
        out[axis] = row[0]*x + row[1]*y + row[2]*z + (point ? row[3] : 0);
    }
}

static bool vertex(VrWorldVertex *out, const unsigned char *entry, const ModelVertices *mesh,
    const VrBoneMatrix *bones, unsigned bone_count, const VrStudioTexture *texture, uint32_t colors,
    const bool *selected_bones, bool *selected)
{
    unsigned position = le16(entry), normal = le16(entry+2);
    if (position >= mesh->vertex_count || normal >= mesh->normal_count) return false;
    unsigned position_bone = mesh->vertex_bones[position], normal_bone = mesh->normal_bones[normal];
    if (position_bone >= bone_count || normal_bone >= bone_count) return false;
    *out = (VrWorldVertex){0};
    *selected = !selected_bones || (selected_bones[position_bone] && selected_bones[normal_bone]);
    if (!*selected) return true;
    transform(out->position, mesh->vertices + position*12, &bones[position_bone], true);
    float n[3];
    transform(n, mesh->normals + normal*12, &bones[normal_bone], false);
    /* Animated models can extend past the map boundary. Bound extreme matrices without clipping edge poses. */
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(out->position[i]) || fabsf(out->position[i]) > 2*VrSvenWorldLimit ||
            !isfinite(n[i])) return false;
    float length = hypotf(hypotf(n[0], n[1]), n[2]);
    float diffuse = length > .001f && isfinite(length) ?
        fmaxf(0, (.36f*n[0] - .48f*n[1] + .8f*n[2])/length) : 0;
    float lighting = .18f + .52f*diffuse;
    for (unsigned i = 0; i < 3; ++i) out->color[i] = lighting;
    if (texture) {
        memcpy(out->tile, texture->tile, sizeof(out->tile));
        if (texture->additive) out->light_uv[VrStudioOpacity] = VrStudioMaterialGlow;
        if (texture->remappable) out->animation = VrStudioRemapTexture | colors;
        const VrBoneMatrix *basis = &bones[normal_bone];
        if (texture->chrome && isfinite(length) && length > .001f &&
            isfinite(basis->row[0][3]) && isfinite(basis->row[1][3]) && isfinite(basis->row[2][3])) {
            /* Studio chrome reuses the unused lightmap inputs for a world-space normal
             * and uses uv.xy and light_stride for the normal bone's world position. */
            for (unsigned i = 0; i < 3; ++i)
                out->light_styles[i] = (uint8_t)lroundf(127.5f * (1 + n[i]/length));
            out->light_styles[3] = 1;
            out->uv[0] = basis->row[0][3];
            out->uv[1] = basis->row[1][3];
            out->light_stride = basis->row[2][3];
        } else {
            for (unsigned i = 0; i < 2; ++i) {
                unsigned texel = le16(entry+4+2*i);
                float pixel = texel < 32768 ? (float)texel : (float)((int)texel - 65536);
                out->uv[i] = pixel / (float)(1u << texture->shrink);
            }
        }
    }
    return true;
}

void vr_studio_mark_entity(VrStudioFrame *frame, uint32_t first, unsigned mode, int amount, bool viewmodel)
{
    enum { NormalMode = 0, AdditiveMode = 5 };
    if (mode > AdditiveMode || (mode != NormalMode && amount <= 0)) {
        frame->count = first;
        return;
    }
    float opacity = fminf(amount / 255.0f, 1);
    float group = (viewmodel ? -1.f : 1.f) * (first/3 + 1);
    for (uint32_t i = first; i < frame->count; ++i) {
        float *flags = frame->vertices[i].light_uv;
        flags[VrStudioDrawGroup] = group;
        if (mode != NormalMode)
            flags[VrStudioOpacity] = mode == AdditiveMode || flags[VrStudioOpacity] == VrStudioMaterialGlow ?
                -opacity : opacity;
    }
}

VrBrushBlend vr_studio_vertex_blend(const VrWorldVertex *vertex, bool textured, float *opacity)
{
    float value = vertex->light_uv[VrStudioOpacity];
    if (value == VrStudioMaterialGlow) value = textured ? -1 : 0;
    *opacity = value == 0 ? 1 : fabsf(value);
    if (value < 0) return VrBrushAdditive;
    return value > 0 ? VrBrushAlpha : VrBrushOpaque;
}

static bool reserve(VrStudioFrame *frame, unsigned more)
{
    if (frame->count > VrStudioMaxFrameVertices || more > VrStudioMaxFrameVertices-frame->count)
        return false;
    unsigned needed = frame->count + more;
    if (needed <= frame->capacity) return true;
    unsigned capacity = frame->capacity ? frame->capacity*2 : 2048;
    if (capacity < needed) capacity = needed;
    if (capacity > VrStudioMaxFrameVertices) capacity = VrStudioMaxFrameVertices;
    VrWorldVertex *vertices = realloc(frame->vertices, capacity * sizeof(*vertices));
    if (!vertices) return false;
    frame->vertices = vertices;
    frame->capacity = capacity;
    return true;
}

static bool draw_mesh(VrStudioFrame *frame, StudioData studio, size_t offset, const ModelVertices *mesh,
    const VrBoneMatrix *bones, unsigned bone_count, const VrStudioTexture *texture, uint32_t colors,
    const bool *selected_bones)
{
    if (offset < HeaderSize || offset >= studio.size) return false;
    while (studio.size-offset >= 2) {
        unsigned command = le16(studio.data+offset);
        offset += 2;
        if (!command) return true;
        bool fan = (command & 0x8000u) != 0;
        unsigned count = fan ? 65536u-command : command;
        if (count < 3 || count > (studio.size-offset)/8 || !reserve(frame, 3*(count-2)))
            return false;
        VrWorldVertex a, b, c;
        bool use_a, use_b, use_c;
        if (!vertex(&a, studio.data+offset, mesh, bones, bone_count, texture, colors, selected_bones, &use_a) ||
            !vertex(&b, studio.data+offset+8, mesh, bones, bone_count, texture, colors, selected_bones, &use_b))
            return false;
        for (unsigned i = 2; i < count; ++i) {
            if (!vertex(&c, studio.data+offset+i*8, mesh, bones, bone_count, texture, colors, selected_bones, &use_c))
                return false;
            if (use_a && use_b && use_c) {
                bool reverse = !fan && (i & 1);
                frame->vertices[frame->count++] = reverse ? b : a;
                frame->vertices[frame->count++] = reverse ? a : b;
                frame->vertices[frame->count++] = c;
            }
            if (!fan) {
                a = b;
                use_a = use_b;
            }
            b = c;
            use_b = use_c;
        }
        offset += count*8;
    }
    return false;
}

static bool append_studio(VrStudioFrame *frame, const void *data, size_t size,
    const void *submodel, const VrBoneMatrix *bones, unsigned bone_count,
    const VrStudioSkin *skin, unsigned family, uint32_t colors, const bool *selected_bones)
{
    StudioData studio;
    if (!frame || !submodel || !bones || !open_studio(&studio, data, size) ||
        !bone_count || bone_count > VR_STUDIO_BONES || bone_count != le32(studio.data+140))
        return false;
    uintptr_t start = (uintptr_t)studio.data, model_address = (uintptr_t)submodel;
    if (model_address < start) return false;
    const unsigned char *model = section(studio, model_address-start, 1, ModelSize);
    if (!model) return false;
    unsigned mesh_count = le32(model+72);
    if (!mesh_count) return true; /* Empty selectable body part. */
    if (mesh_count > MaxMeshes) return false;
    const unsigned char *meshes = section(studio, le32(model+76), mesh_count, MeshSize);
    ModelVertices source;
    if (!meshes || !model_vertices(&source, studio, model)) return false;
    uint32_t first = frame->count;
    for (unsigned i = 0; i < mesh_count; ++i) {
        const unsigned char *mesh = meshes+i*MeshSize;
        const VrStudioTexture *texture = vr_studio_skin_texture(skin, family, le32(mesh+8));
        if (draw_mesh(frame, studio, le32(mesh+4), &source, bones, bone_count, texture, colors, selected_bones))
            continue;
        frame->count = first;
        return false;
    }
    return true;
}

bool vr_studio_append(VrStudioFrame *frame, const void *data, size_t size,
    const void *submodel, const VrBoneMatrix *bones, unsigned bone_count,
    const VrStudioSkin *skin, unsigned family, uint32_t colors)
{
    return append_studio(frame, data, size, submodel, bones, bone_count, skin, family, colors, NULL);
}

static VrBoneMatrix hand_bone_pose(const VrBoneMatrix *parent, const unsigned char *bone)
{
    float x = real32(bone+76), y = real32(bone+80), z = real32(bone+84);
    float sx = sinf(x), sy = sinf(y), sz = sinf(z);
    float cx = cosf(x), cy = cosf(y), cz = cosf(z);
    const float local[][4] = {
        {cz*cy, cz*sy*sx - sz*cx, cz*sy*cx + sz*sx, real32(bone+64)},
        {sz*cy, sz*sy*sx + cz*cx, sz*sy*cx - cz*sx, real32(bone+68)},
        {-sy, cy*sx, cy*cx, real32(bone+72)},
    };
    VrBoneMatrix world;
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned col = 0; col < 4; ++col)
            world.row[row][col] = parent->row[row][0]*local[0][col] +
                parent->row[row][1]*local[1][col] + parent->row[row][2]*local[2][col] +
                (col == 3 ? parent->row[row][3] : 0);
    return world;
}

bool vr_studio_hand_mesh(VrStudioFrame *mesh, const void *data, size_t size,
    const VrStudioSkin *skin, bool left)
{
    StudioData studio;
    if (!open_studio(&studio, data, size)) return false;
    unsigned count = le32(studio.data+140);
    const unsigned char *bones = section(studio, le32(studio.data+144), count, BoneSize);
    const void *body = vr_studio_body_model(data, size, 0, 0);
    if (!count || count > VR_STUDIO_BONES || !bones || !body) return false;

    const char *name = left ? "Bip01 L Hand" : "Bip01 R Hand";
    const VrBoneMatrix identity = {.row = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}}};
    VrBoneMatrix pose[VR_STUDIO_BONES];
    bool selected[VR_STUDIO_BONES] = {0};
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *bone = bones + i*BoneSize;
        unsigned parent = le32(bone+32);
        if (!strncmp((const char *)bone, name, 32)) {
            pose[i] = identity;
            selected[i] = true;
        } else if (parent < i && selected[parent]) {
            pose[i] = hand_bone_pose(&pose[parent], bone);
            selected[i] = true;
        }
    }
    unsigned first = mesh->count;
    return append_studio(mesh, data, size, body, pose, count, skin, 0, 0, selected) && mesh->count > first;
}

bool vr_studio_place_hand(VrStudioFrame *frame, const VrStudioFrame *mesh, const VrBoneMatrix *pose)
{
    if (!mesh->count || !reserve(frame, mesh->count)) return false;
    unsigned first = frame->count;
    for (unsigned i = 0; i < mesh->count; ++i) {
        VrWorldVertex vertex = mesh->vertices[i];
        const float *old = mesh->vertices[i].position;
        bool chrome = vertex.light_styles[3] != 0;
        const float normal[] = {vertex.light_styles[0]/127.5f - 1,
            vertex.light_styles[1]/127.5f - 1, vertex.light_styles[2]/127.5f - 1};
        const float joint[] = {vertex.uv[0], vertex.uv[1], vertex.light_stride};
        float chrome_origin[3] = {0};
        for (unsigned axis = 0; axis < 3; ++axis) {
            const float *row = pose->row[axis];
            vertex.position[axis] = row[0]*old[0] + row[1]*old[1] + row[2]*old[2] + row[3];
            if (!(fabsf(vertex.position[axis]) <= 2*VrSvenWorldLimit)) {
                frame->count = first;
                return false;
            }
            if (chrome) {
                float component = row[0]*normal[0] + row[1]*normal[1] + row[2]*normal[2];
                vertex.light_styles[axis] = (uint8_t)lroundf(127.5f*(1 + fmaxf(-1, fminf(1, component))));
                chrome_origin[axis] = row[0]*joint[0] + row[1]*joint[1] + row[2]*joint[2] + row[3];
            }
        }
        if (chrome) {
            vertex.uv[0] = chrome_origin[0];
            vertex.uv[1] = chrome_origin[1];
            vertex.light_stride = chrome_origin[2];
        }
        frame->vertices[frame->count++] = vertex;
    }
    vr_studio_mark_entity(frame, first, 0, 255, true);
    return true;
}

void vr_studio_frame_destroy(VrStudioFrame *frame)
{
    vr_studio_clear_materials(frame);
    free(frame->vertices);
    *frame = (VrStudioFrame){0};
}
