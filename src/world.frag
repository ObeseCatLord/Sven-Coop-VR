#version 450
layout(location = 0) in vec3 vertex_color;
layout(location = 1) in vec2 material_uv;
layout(location = 2) flat in vec4 material_tile;
layout(location = 3) in vec2 lightmap_uv;
layout(location = 4) in vec3 sky_direction;
layout(location = 5) flat in float layer_stride;
layout(location = 6) flat in uvec4 layer_styles;
layout(location = 7) in vec3 surface_position;
layout(location = 8) flat in uvec2 texture_animation;
layout(location = 9) in vec3 world_position;
layout(set = 0, binding = 0) uniform sampler2D atlas;
layout(std430, set = 0, binding = 1) readonly buffer Lighting {
    vec4 scales[64];
    vec4 point_origin_radius[16];
    vec4 point_color_minimum[16];
    uvec4 point_count;
    uvec4 sky_size;
} lights;
layout(set = 0, binding = 2) uniform sampler2D changed_sky;
layout(push_constant) uniform Material {
    layout(offset = 80) vec2 parameters;
    uvec2 mode_color;
    vec4 fog;
    vec3 flashlight_origin;
    uint flashlight_beam;
} material;
layout(location = 0) out vec4 pixel;
const uint Additive = 1u;
const uint SolidColor = 2u;
const uint SpriteMode = 3u;
const uint BeamMode = 4u;
const uint ScopeMaskMode = 5u;
const uint ParticleMode = 6u;
const uint TracerMode = 7u;
const uint RemapColors = 1u << 16u;
const uint RemapTexture = 1u << 17u;

vec3 sky_color(vec2 texel)
{
    vec3 ray = sky_direction;
    vec3 magnitude = abs(ray);
    float major = max(max(magnitude.x, magnitude.y), magnitude.z);
    int face;
    vec2 st;
    if (major == magnitude.x) {
        face = ray.x >= 0 ? 0 : 1;
        st = vec2(face == 0 ? -ray.y : ray.y, ray.z);
    } else if (major == magnitude.y) {
        face = ray.y >= 0 ? 2 : 3;
        st = vec2(face == 2 ? ray.x : -ray.x, ray.z);
    } else {
        face = ray.z >= 0 ? 4 : 5;
        st = vec2(-ray.y, face == 4 ? -ray.x : ray.x);
    }
    vec2 uv = vec2(0.5) + 0.5 * vec2(st.x, -st.y) / max(major, 0.0001);
    vec2 slot = vec2(face % 3, face / 3);
    if (lights.sky_size.x != 0u) {
        vec2 size = vec2(lights.sky_size.xy);
        vec2 pixel = vec2(1.0) + slot * (size + 2.0) + uv * size;
        return pow(texture(changed_sky, pixel / vec2(textureSize(changed_sky, 0))).rgb, vec3(2.2));
    }
    if (material_tile.w == 0.0) return vec3(0.0);
    vec2 size = vec2(-material_tile.z, material_tile.w);
    vec2 origin = material_tile.xy + slot * (size + 2.0);
    return pow(texture(atlas, (origin + uv * size) * texel).rgb, vec3(2.2));
}

vec2 material_origin()
{
    uint address = texture_animation.x;
    if (address == 0u) return material_tile.xy;
    ivec2 table = ivec2(address & 65535u, (address >> 16u) & 32767u);
    uvec2 lengths = uvec2(round(texelFetch(atlas, table, 0).rg * 255.0));
    bool second = (address & 0x80000000u) != 0u;
    if (lengths[second ? 1 : 0] == 0u) second = !second;
    uint frames = lengths[second ? 1 : 0];
    if (frames == 0u) return material_tile.xy;
    int offset = 1 + int((second ? lengths.x : 0u) + texture_animation.y % frames);
    uvec4 xy = uvec4(round(texelFetch(atlas, table + ivec2(offset, 0), 0) * 255.0));
    return vec2(xy.x | (xy.y << 8u), xy.z | (xy.w << 8u));
}

float flashlight_attenuation()
{
    uint beam = material.flashlight_beam;
    float range = float(beam >> 20u);
    if (range == 0.0) return 0.0;

    // Octahedral direction, encoded as two 10-bit coordinates by world_camera.c.
    vec2 oct = vec2(beam & 1023u, (beam >> 10u) & 1023u) / 511.5 - 1.0;
    vec3 axis = vec3(oct, 1.0 - abs(oct.x) - abs(oct.y));
    float fold = max(-axis.z, 0.0);
    axis.xy -= mix(vec2(-fold), vec2(fold), greaterThanEqual(axis.xy, vec2(0.0)));
    axis = normalize(axis);
    vec3 ray = surface_position - material.flashlight_origin;
    float axial = dot(ray, axis);
    if (axial <= 0.0 || axial >= range + 12.0) return 0.0;
    float radius = length(ray - axis * axial);
    float cone = 1.0 - smoothstep(0.075, 0.19, radius / max(8.0, axial));
    float extent = 1.0 - smoothstep(range + 4.0, range + 12.0, axial);
    float falloff = min(1.0, 500.0 / axial);
    return cone * extent * falloff * falloff;
}

vec3 remap_hue(uint value)
{
    float hue = float(value) * (6.0 / 255.0);
    float f = fract(hue);
    float rise = f / (2.0 - f), fall = (1.0 - f) / (1.0 + f);
    switch (int(hue) % 6) {
        case 0: return vec3(1.0, rise, 0.0);
        case 1: return vec3(fall, 1.0, 0.0);
        case 2: return vec3(0.0, 1.0, rise);
        case 3: return vec3(0.0, fall, 1.0);
        case 4: return vec3(rise, 0.0, 1.0);
        default: return vec3(1.0, 0.0, fall);
    }
}

vec4 remap_texel(ivec2 coord, vec3 top, vec3 bottom, bool use_colors)
{
    vec4 texel = texelFetch(atlas, coord, 0);
    int tag = int(round(texel.a * 255.0));
    if (use_colors && (tag == 64 || tag == 128)) {
        float low = min(min(texel.r, texel.g), texel.b);
        float high = max(max(texel.r, texel.g), texel.b);
        texel.rgb = mix(vec3(low), vec3(high), tag == 64 ? top : bottom);
    }
    return vec4(texel.rgb, tag != 0 ? 1.0 : 0.0);
}

vec4 studio_surface(vec2 uv, vec2 texel)
{
    uint remap = texture_animation.x;
    if ((remap & RemapTexture) == 0u) return texture(atlas, uv * texel);
    vec2 sample_pos = uv - vec2(0.5);
    ivec2 base = ivec2(floor(sample_pos));
    ivec2 last = ivec2(material_tile.xy - material_tile.zw) - ivec2(1);
    ivec2 next = min(base + ivec2(1), last);
    vec2 f = fract(sample_pos);
    bool use_colors = (remap & RemapColors) != 0u;
    vec3 top = remap_hue(remap & 255u), bottom = remap_hue((remap >> 8u) & 255u);
    // Apply palette replacement before filtering to keep sharp range and mask boundaries.
    return mix(mix(remap_texel(base, top, bottom, use_colors),
                   remap_texel(ivec2(next.x, base.y), top, bottom, use_colors), f.x),
               mix(remap_texel(ivec2(base.x, next.y), top, bottom, use_colors),
                   remap_texel(next, top, bottom, use_colors), f.x), f.y);
}

vec3 dynamic_lighting()
{
    vec3 result = vec3(0.0);
    for (uint i = 0u; i < min(lights.point_count.x, 16u); ++i) {
        vec4 light = lights.point_origin_radius[i];
        vec4 color = lights.point_color_minimum[i];
        vec3 offset = light.xyz - world_position;
        float extent = max(0.0, light.w - color.w);
        float distance2 = dot(offset, offset);
        if (distance2 < extent * extent)
            result += color.rgb * min(1.0, (light.w - sqrt(distance2)) / 256.0);
    }
    return result;
}

vec3 surface_color()
{
    if (material.mode_color.x == SolidColor)
        return pow(unpackUnorm4x8(material.mode_color.y).rgb, vec3(2.2));
    if (material_tile.z == 0) return vertex_color;
    vec2 texel = 1.0 / vec2(textureSize(atlas, 0));
    if (material_tile.z < 0) {
        if (material_tile.w >= 0) return sky_color(texel);
        vec2 uv = material_tile.xy + clamp(material_uv, vec2(0.5), -material_tile.zw - 0.5);
        vec4 surface = studio_surface(uv, texel);
        if (surface.a < 0.5)
            discard;
        vec3 color = pow(surface.rgb, vec3(2.2));
        return material.mode_color.x == Additive ? color :
            color * clamp(vertex_color + dynamic_lighting(), vec3(0.0), vec3(1.0));
    }
    if (material_tile.w < 0) {
        vec2 warped = material_uv + 8.0 * sin(material_uv.yx * 0.125 + material.parameters.x);
        vec2 uv = material_tile.xy + fract(warped / 64.0) * vec2(material_tile.z, -material_tile.w);
        return pow(texture(atlas, uv * texel).rgb, vec3(2.2));
    }
    vec2 color_uv = material_origin() + fract(material_uv) * material_tile.zw;
    vec4 surface = texture(atlas, color_uv * texel);
    if (surface.a < 0.5)
        discard;
    if (material.mode_color.x == Additive) return pow(surface.rgb, vec3(2.2));
    vec3 baked = vec3(0.0);
    if (layer_styles.x == 255u) {
        baked = texture(atlas, lightmap_uv * texel).rgb;
    } else {
        for (int layer = 0; layer < 4 && layer_styles[layer] != 255u; ++layer) {
            uint style = layer_styles[layer];
            vec2 uv = lightmap_uv + vec2(layer * layer_stride, 0.0);
            baked += texture(atlas, uv * texel).rgb * lights.scales[style / 4u][style % 4u];
        }
    }
    vec3 illumination = vertex_color * (0.12 + 0.88 * clamp(baked + dynamic_lighting(), vec3(0.0), vec3(1.0)));
    illumination = mix(illumination, vec3(1.0), flashlight_attenuation());
    return pow(surface.rgb, vec3(2.2)) * illumination;
}

void main()
{
    if (material.mode_color.x == TracerMode) {
        float alpha = layer_stride * (1.0 - smoothstep(0.15, 1.0, abs(material_uv.x)));
        pixel = vec4(vertex_color, alpha);
        return;
    }
    if (material.mode_color.x == ParticleMode) {
        float alpha = layer_stride * (1.0 - smoothstep(0.6, 1.0, length(material_uv)));
        if (alpha <= 0.0) discard;
        vec3 color = vertex_color;
        if (material.fog.w > 0) {
            float visibility = exp(-material.fog.w / max(gl_FragCoord.w, 0.000001));
            color = mix(material.fog.xyz, color, visibility);
        }
        pixel = vec4(color, alpha);
        return;
    }
    if (material.mode_color.x == ScopeMaskMode) {
        float radius = length(surface_position.xy);
        if (radius < material.parameters.x) discard;
        pixel = vec4(0, 0, 0, radius <= 1.0 ? 1.0 : 0.0);
        return;
    }
    bool beam = material.mode_color.x == BeamMode;
    if (material.mode_color.x == SpriteMode || beam) {
        vec2 uv = material_uv;
        if (beam)
            uv = vec2(uv.x, fract(material.parameters.x + uv.y * uintBitsToFloat(material.mode_color.y))) *
                material_tile.zw;
        vec2 texel = material_tile.xy + clamp(uv, vec2(0.5), material_tile.zw - 0.5);
        vec4 sprite = texture(atlas, texel / vec2(textureSize(atlas, 0)));
        uint blend = material.flashlight_beam & 255u;
        if (sprite.a < (blend == 0u ? 0.5 : 0.004)) discard;
        vec3 color = pow(sprite.rgb * material.flashlight_origin, vec3(2.2));
        if (beam) {
            vec2 shade = vec2((material.flashlight_beam >> 8u) & 255u, (material.flashlight_beam >> 16u) & 255u) / 255.0;
            bool shade_across = (material.flashlight_beam & (1u << 24u)) != 0u;
            color *= mix(shade.x, shade.y, shade_across ? material_uv.x : material_uv.y);
        }
        if (material.fog.w > 0) {
            float visibility = exp(-material.fog.w / max(gl_FragCoord.w, 0.000001));
            color = blend == 2u ? color * visibility : mix(material.fog.xyz, color, visibility);
        }
        pixel = vec4(color, sprite.a * material.parameters.y);
        return;
    }
    vec3 color = surface_color();
    if (material.fog.w > 0) {
        float visibility = exp(-material.fog.w / max(gl_FragCoord.w, 0.000001));
        // Additive layers fade their own light contribution into the fog.
        color = material.mode_color.x == Additive ? color * visibility : mix(material.fog.xyz, color, visibility);
    }
    pixel = vec4(color, material.parameters.y);
}
