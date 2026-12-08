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

static unsigned char endpoint[0xb90];

static void *find_endpoint(int index)
{
    return index == 2 ? endpoint : NULL;
}

static bool beam_matches(const VrSpriteAsset *asset)
{
    unsigned char entity[0xb60] = {0};
    put32(entity, 3);
    put_real(entity+0x2e0, 1);
    put_real(entity+0x2f0, 2);
    put_real(entity+0xb48, 32);
    put32(entity+0x2f8, 1 | VrBeamShadeIn | VrBeamShadeOut);
    put32(entity+0x2e8, 2 | (1 << 12));
    put32(entity+0x2fc, 255);
    entity[0x301] = 192;
    put_real(entity+0x30c, .5f);
    put_real(entity+0x310, 1);
    put32(endpoint+0x2d8, 1);
    put_real(endpoint+0xb60, 132);

    VrSpriteFrame entities = {0};
    if (!vr_sprite_capture(&entities, 3, entity, "sprites/test.spr")) return false;
    vr_sprite_resolve_beams(&entities, find_endpoint);
    const VrSpriteInstance *beam = &entities.instances[0];
    if (beam->beam.target[0] != 132 || beam->tint[0] != 0 || beam->tint[1] != 192/255.f ||
        vr_beam_span_count(beam) != 2) return false;

    const float eye[3] = {0, 20, 0}, matrix[16] = {0};
    VrSpriteDraw draw;
    if (!vr_sprite_draw_info(&draw, asset, beam, eye, matrix, 1.25f) || draw.tile[0] != 0 ||
        draw.blend != VrBrushAdditive) return false;
    VrBeamSpan first, second;
    if (!vr_beam_span(&first, beam, eye, 1, 0, 2) || !vr_beam_span(&second, beam, eye, 1, 1, 2) ||
        first.origin[0] != 32 || first.origin[2] != -2 || first.axes[0][2] != 4 ||
        first.axes[1][0] != 50 || second.origin[0] != 82 || first.repeat != .5f ||
        first.phase != .25f || second.phase != .75f || first.brightness[0] != 0 ||
        first.brightness[1] != .5f || second.brightness[0] != .5f || second.brightness[1] != 0)
        return false;

    put32(entity+0x2f8, 2 | VrBeamSolid);
    put32(entity+0x2dc, 2);
    put_real(endpoint+0xb48, 32);
    put32(entity+0x314, 80);
    if (!vr_sprite_capture(&entities, 3, entity, "sprites/test.spr")) return false;
    vr_sprite_resolve_beams(&entities, find_endpoint);
    unsigned spans = vr_beam_span_count(beam);
    if (spans <= 2 || beam->beam.noise != .8f || beam->blend != VrBrushOpaque ||
        !vr_beam_span(&first, beam, eye, 1, 0, spans) ||
        !vr_beam_span(&second, beam, eye, 1, 1, spans)) return false;
    for (unsigned i = 0; i < 3; ++i)
        if (fabsf(first.origin[i] + first.axes[1][i] - second.origin[i]) > .0001f) return false;

    vr_sprite_resolve_beams(&entities, NULL);
    return !vr_beam_span_count(beam);
}

static bool client_sprites(const VrSpriteAsset *asset)
{
    unsigned char spark[0xb60] = {0}, smoke[0xb60] = {0};
    put32(spark+0x2ec, 128); /* The temporary sprite's flicker phase, not EF_NODRAW. */
    put32(spark+0x2f8, 5);
    put32(spark+0x2fc, 128);
    put_real(spark+0xb48, 32);
    put_real(smoke+0xb48, 48);
    VrSpriteFrame frame = {0};
    if (vr_sprite_capture(&frame, VrSpriteNetworked, spark, "sprites/spark1.spr") ||
        vr_sprite_capture(&frame, VrSpriteFragmented, spark, "sprites/spark1.spr") ||
        !vr_sprite_capture(&frame, VrSpriteTemporary, spark, "sprites/spark1.spr") ||
        !vr_sprite_capture(&frame, VrSpriteTemporary, smoke, "sprites/smoke.spr") ||
        !vr_sprite_capture(&frame, VrSpriteFragmented, smoke, "sprites/smoke.spr") ||
        vr_sprite_capture(&frame, VrSpriteTemporary, smoke, "models/p_crowbar.mdl") || frame.count != 3)
        return false;

    put_real(spark+0x2e0, 1);
    put_real(spark+0xb48, 42);
    if (!vr_sprite_capture(&frame, VrSpriteTemporary, spark, "sprites/spark1.spr") ||
        frame.count != 3 || frame.instances[0].origin[0] != 42 ||
        frame.instances[1].origin[0] != 48 || frame.instances[2].temporary)
        return false;
    const VrSpriteInstance *instance = &frame.instances[0];
    VrSpriteDraw draw;
    const float eye[3] = {0}, matrix[16] = {0};
    return instance->temporary && instance->opacity == 128/255.f &&
        vr_sprite_draw_info(&draw, asset, instance, eye, matrix, .75f) &&
        draw.tile[0] == 4 && draw.blend == VrBrushAdditive;
}

static const char *beam_model(int index)
{
    return index == 4 ? "sprites/test.spr" : "models/not-a-sprite.mdl";
}

static bool transient_beams(void)
{
    const uint32_t base = 0x70000000;
    VrEngineBeam pool[VrEngineBeamCount] = {
        {.next = base + 0x7c, .model = 4, .die = 4, .width = 8, .brightness = .8f,
            .source = {32,0,0}, .target = {132,0,0}, .color = {.1f,.2f,.5f}, .frequency = 1.5f, .speed = .5f},
        {.next = base + 2*0x7c, .model = 4, .die = 1, .width = 8, .brightness = .8f},
        {.next = base + 3*0x7c, .model = 4, .die = 4, .width = 8, .brightness = .8f,
            .flags = 0x10000001, .start = -1, .source = {32,0,0}, .target = {64,0,0}},
        {.next = base + 4*0x7c, .model = 4, .die = 4, .width = 8, .brightness = .8f,
            .flags = 1, .start = -1, .source = {32,0,0}, .target = {64,0,0}},
        {.next = base, .type = 22, .model = 4, .die = 4, .width = 8, .brightness = .8f},
    };
    VrSpriteFrame frame = {0};
    vr_sprite_capture_beams(&frame, pool, base, base, 2, beam_model, NULL);
    if (frame.count != 2 || !frame.instances[0].beam.transient || frame.instances[0].opacity != .8f ||
        frame.instances[0].tint[2] != .5f || frame.instances[1].beam.links[0] ||
        frame.instances[1].origin[0] != 32 || frame.instances[1].beam.target[0] != 64)
        return false;

    VrBeamSpan span;
    if (!vr_beam_span(&span, &frame.instances[0], (float[3]){0,20,0}, 2, 0, 1) ||
        span.phase != .75f || span.repeat != 1) return false;
    frame.count = 0;
    vr_sprite_capture_beams(&frame, pool, base, base+1, 2, beam_model, NULL);
    vr_sprite_capture_beams(&frame, pool, base, base+sizeof(pool), 2, beam_model, NULL);
    if (frame.count) return false;
    pool[0].next = base-4;
    vr_sprite_capture_beams(&frame, pool, base, base, 2, beam_model, NULL);
    return frame.count == 1;
}

static bool circular_beams(void)
{
    const float eye[3] = {64, 20, 50};
    VrSpriteInstance sprite = {.scale = 10, .opacity = 1,
        .beam = {.active = true, .transient = true, .shape = VrBeamCylinder, .frequency = .5f,
            .scroll = .5f, .segments = 17, .target = {0,0,30}}};
    VrBeamSpan first, last;
    unsigned count = vr_beam_span_count(&sprite);
    if (count != 16 ||
        !vr_beam_span(&first, &sprite, eye, 0, 0, count) ||
        !vr_beam_span(&last, &sprite, eye, 0, count-1, count) ||
        first.origin[1] != 20 || first.origin[2] != -10 ||
        first.axes[0][1] != -5 || first.axes[0][2] != 20 ||
        !first.shade_across || first.brightness[0] != 1 || first.brightness[1] != 0 ||
        first.axes[2][0] == 0 || first.phase != .25f || first.repeat != .5f/16)
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (fabsf(last.origin[i] + last.axes[1][i] - first.origin[i]) > .0001f ||
            fabsf(last.axes[0][i] + last.axes[2][i] - first.axes[0][i]) > .0001f)
            return false;

    sprite.beam.shape = VrBeamDisk;
    if (!vr_beam_span(&first, &sprite, eye, 0, 0, count) || first.shade_across ||
        first.origin[1] != 15 || first.axes[0][1] != -15 || first.origin[2] != 0 ||
        first.axes[0][2] != 0 || first.axes[1][0] != -first.axes[2][0]) return false;

    sprite.beam.shape = VrBeamTorus;
    if (!vr_beam_span(&first, &sprite, eye, 0, 0, count) || first.shade_across ||
        fabsf(first.origin[1] + .5f*first.axes[0][1] - 15) > .0001f) return false;
    sprite.beam.shape = VrBeamRing;
    sprite.beam.target[0] = 20;
    sprite.beam.target[2] = 0;
    count = vr_beam_span_count(&sprite);
    if (count <= 16 || !vr_beam_span(&first, &sprite, eye, 0, 0, count) ||
        fabsf(first.origin[0] + .5f*first.axes[0][0] - 10) > .0001f ||
        fabsf(first.origin[1] + .5f*first.axes[0][1] + 10) > .0001f) return false;

    sprite.beam.shape = VrBeamTorus;
    sprite.beam.frequency = 1e10f;
    sprite.beam.target[2] = 30;
    return !vr_beam_span(&first, &sprite, eye, 0, 0, count);
}

static bool beam_trail(void)
{
    const uint32_t base = 0x70000000, particle_address = 0x71000000;
    VrEngineBeam beams[VrEngineBeamCount] = {
        {.type = VrBeamFollow, .model = 4, .die = 4, .width = 2, .brightness = .8f,
            .amplitude = 2, .flags = 0x10000001, .source = {10,0,0}, .particles = particle_address},
    };
    VrEngineParticle items[] = {
        {.origin = {10,0,0}, .die = 4, .next = particle_address+0x38},
        {.origin = {1,2,0}, .die = 1, .next = particle_address+2*0x38},
        {.origin = {14,4,0}, .die = 3, .next = particle_address+3*0x38},
        {.origin = {22,4,0}, .die = 2.5f, .next = particle_address},
    };
    const VrEngineParticlePool pool = {items, particle_address, sizeof(items)/sizeof(*items)};
    VrSpriteFrame frame = {0};
    vr_sprite_capture_beams(&frame, beams, base, base, 2, beam_model, &pool);
    const VrSpriteInstance *sprite = &frame.instances[0];
    if (frame.count != 1 || frame.trail_count != 3 || vr_beam_span_count(sprite) != 2 ||
        frame.trail[0].position[0] != 10 || frame.trail[1].position[0] != 14 ||
        frame.trail[2].position[0] != 22 || frame.trail[0].brightness != 1 ||
        frame.trail[1].brightness != .5f || frame.trail[2].brightness != 0)
        return false;

    VrBeamSpan first, second;
    const float eye[] = {5,12,10};
    if (!vr_beam_trail_span(&first, sprite, frame.trail, eye, 0) ||
        !vr_beam_trail_span(&second, sprite, frame.trail, eye, 1) ||
        first.brightness[1] != second.brightness[0] ||
        vr_beam_trail_span(&second, sprite, frame.trail, eye, 2)) return false;
    for (unsigned i = 0; i < 3; ++i)
        if (fabsf(first.origin[i] + first.axes[1][i] - second.origin[i]) > .0001f ||
            fabsf(first.axes[0][i] + first.axes[2][i] - second.axes[0][i]) > .0001f)
            return false;

    frame.count = frame.trail_count = 0;
    items[0].next = particle_address + sizeof(items);
    vr_sprite_capture_beams(&frame, beams, base, base, 2, beam_model, &pool);
    if (frame.count || frame.trail_count) return false;
    beams[0].particles = particle_address + 1;
    vr_sprite_capture_beams(&frame, beams, base, base, 2, beam_model, &pool);
    return !frame.count && !frame.trail_count;
}

static bool standalone_particles(void)
{
    const uint32_t base = 0x71000000;
    VrEngineParticle items[] = {
        {.origin = {1,0,0}, .die = 1.125f, .color = 111, .next = base+0x38},
        {.origin = {2,0,0}, .die = 1.03125f, .color = 184, .type = 3, .next = base+2*0x38},
        {.origin = {3,0,0}, .die = 1.03125f, .color = 166, .next = base+3*0x38},
        {.origin = {4,0,0}, .die = .75f, .color = 166, .type = 3, .next = base+4*0x38},
        {.origin = {5,0,0}, .die = 2, .color = 500, .type = 3, .next = base+5*0x38},
        {.origin = {6,0,0}, .die = 2, .color = 82, .type = 6, .next = base+6*0x38},
        {.origin = {7,0,0}, .die = 2, .color = 82, .type = 6, .context = 255, .next = base},
    };
    const VrEngineParticlePool pool = {items, base, sizeof(items)/sizeof(*items)};
    VrSpriteFrame frame = {0};
    vr_sprite_capture_particles(&frame, &pool, base, 1);
    if (frame.particle_count != 4 || frame.particles[0].color != 111 ||
        frame.particles[1].color != 184 || frame.particles[1].alpha != 128 ||
        frame.particles[2].color != 166 || frame.particles[2].alpha != 255 ||
        frame.particles[3].position[0] != 7 || frame.particles[3].color != 82 ||
        frame.trail_count || frame.count)
        return false;
    frame.particle_count = 0;
    vr_sprite_capture_particles(&frame, &pool, base+1, 1);
    vr_sprite_capture_particles(&frame, &pool, base+sizeof(items), 1);
    if (frame.particle_count) return false;
    frame.particle_count = VrParticleMaxCount-1;
    vr_sprite_capture_particles(&frame, &pool, base, 1);
    return frame.particle_count == VrParticleMaxCount &&
        frame.particles[VrParticleMaxCount-1].color == 111;
}

static bool tracer_streaks(void)
{
    const uint32_t base = 0x71000000;
    VrEngineParticle items[] = {
        {.origin = {2,0,0}, .velocity = {100,0,0}, .ramp = 2, .die = 2,
            .color = 5, .packed_color = 0xab80, .next = base+0x38},
        {.origin = {4,0,0}, .velocity = {0,64,0}, .ramp = 2, .die = 1.03125f,
            .color = 999, .packed_color = 255, .type = 1, .next = base+2*0x38},
        {.velocity = {0,0,900}, .ramp = 2, .die = 1, .packed_color = 255, .next = base+3*0x38},
        {.velocity = {0,NAN,0}, .ramp = 2, .die = 2, .packed_color = 255, .next = base+4*0x38},
        {.ramp = 2, .die = 2, .packed_color = 255, .next = base},
    };
    const VrEngineParticlePool pool = {items, base, sizeof(items)/sizeof(*items)};
    const float color[] = {1, .5f, 0, .5f};
    VrSpriteFrame frame = {0};
    vr_sprite_capture_tracers(&frame, &pool, base, 1, color);
    if (frame.tracer_count != 2 || frame.particle_count ||
        frame.tracers[0].rgba != 0x8011a7ff || frame.tracers[0].half_width != 1.5f ||
        frame.tracers[0].start[0] != 2 || frame.tracers[0].end[0] != 22 ||
        frame.tracers[1].rgba != 0xff004080 || frame.tracers[1].half_width != .5f ||
        frame.tracers[1].end[0] != 4 || frame.tracers[1].end[1] != 4)
        return false;

    frame.tracer_count = 0;
    vr_sprite_capture_tracers(&frame, &pool, base + sizeof(items), 1, color);
    vr_sprite_capture_tracers(&frame, &pool, base + 1, 1, color);
    if (frame.tracer_count) return false;
    frame.tracer_count = VrTracerMaxCount - 1;
    vr_sprite_capture_tracers(&frame, &pool, base, 1, color);
    return frame.tracer_count == VrTracerMaxCount && frame.tracers[VrTracerMaxCount-1].end[0] == 22;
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
    if (!beam_matches(asset)) return 5;
    if (!client_sprites(asset)) return 6;
    if (!transient_beams()) return 7;
    if (!circular_beams()) return 8;
    if (!beam_trail()) return 9;
    if (!standalone_particles()) return 10;
    if (!tracer_streaks()) return 11;
    vr_sprite_cache_destroy(cache);
    return 0;
}
