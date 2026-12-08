#include "world_sprite.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

static void put32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (i*8));
}

static void put_real(unsigned char *out, float number)
{
    uint32_t bits;
    memcpy(&bits, &number, sizeof(bits));
    put32(out, bits);
}

static unsigned char *cel(unsigned char *out, unsigned char value)
{
    put32(out, UINT32_MAX);
    put32(out+4, 2);
    put32(out+8, 2);
    put32(out+12, 1);
    out[16] = value;
    out[17] = 255;
    return out + 18;
}

static bool draw_matches(const VrSpriteAsset *asset, const VrSpriteInstance *instance)
{
    const float eye[3] = {0,0,0}, matrix[16] = {0,0,0,1, 1,0,0,0, 0,1,0,0, 0,0,0,0};
    VrSpriteDraw draw;
    if (!vr_sprite_draw_info(&draw, asset, instance, eye, matrix, .25f) ||
        draw.tile[0] != 2 || draw.tile[1] != 0 || draw.tile[2] != 2 || draw.tile[3] != 1 ||
        draw.blend != VrBrushAlpha ||
        draw.origin[0] != 32 || draw.origin[1] != 1 || draw.origin[2] != 2 ||
        draw.axes[0][1] != -2 || draw.axes[1][2] != -1)
        return false;
    if (!vr_sprite_draw_info(&draw, asset, instance, eye, matrix, .75f) || draw.tile[0] != 4 ||
        !vr_sprite_draw_info(&draw, asset, instance, eye, matrix, 1.25f) || draw.tile[0] != 2)
        return false;
    /* The same sprite turns towards the other eye. */
    return vr_sprite_draw_info(&draw, asset, instance, (float[3]){0,2,0}, matrix, .25f) &&
        draw.axes[0][0] < 0 && fabsf(hypotf(draw.axes[0][0], draw.axes[0][1]) - 2) < .001f;
}

int main(void)
{
    unsigned char bytes[900] = {0};
    memcpy(bytes, "IDSP", 4);
    put32(bytes+4, 2);
    put32(bytes+8, 2);
    put32(bytes+12, 2);
    put32(bytes+28, 2);
    bytes[41] = 1;
    unsigned char *last_color = bytes + 42 + 255*3;
    last_color[0] = 173;
    last_color[1] = 99;
    unsigned char *next = cel(bytes + 42 + 256*3 + 4, 12);
    put32(next, 1);
    put32(next+4, 2);
    put_real(next+8, .5f);
    put_real(next+12, 1.f);
    next = cel(next+16, 64);
    next = cel(next, 128);

    VrSpriteCache *cache = NULL;
    size_t size = next - bytes;
    if (vr_sprite_decode(&cache, bytes, size - 1)) return 1;
    const VrSpriteAsset *asset = vr_sprite_decode(&cache, bytes, size);
    unsigned revision, rows;
    const unsigned char *rgba = vr_sprite_atlas(cache, &revision, &rows);
    if (!asset || !rgba || revision != 3 || rows != 1 ||
        rgba[0] != 173 || rgba[1] != 99 || rgba[3] != 12 || rgba[11] != 64 || rgba[19] != 128)
        return 2;

    unsigned char entity[0xb60] = {0};
    put32(entity, 1);
    put_real(entity+0x2e0, 1);
    put_real(entity+0xb48, 32);
    VrSpriteFrame frame = {0};
    if (vr_sprite_capture(&frame, 0, entity, "sprites/../other.spr") ||
        !vr_sprite_capture(&frame, 0, entity, "sprites/test.spr") || frame.count != 1 ||
        !draw_matches(asset, &frame.instances[0]))
        return 3;
    put32(entity+0x2ec, 128);
    if (vr_sprite_capture(&frame, 0, entity, "sprites/test.spr")) return 4;
    vr_sprite_cache_destroy(cache);
    return 0;
}
