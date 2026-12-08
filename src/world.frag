#version 450
layout(location = 0) in vec3 vertex_color;
layout(location = 1) in vec2 material_uv;
layout(location = 2) flat in vec4 material_tile;
layout(location = 3) in vec2 lightmap_uv;
layout(set = 0, binding = 0) uniform sampler2D atlas;
layout(location = 0) out vec4 pixel;

void main()
{
    if (material_tile.z == 0) {
        pixel = vec4(vertex_color, 1.0);
        return;
    }
    vec2 texel = 1.0 / vec2(textureSize(atlas, 0));
    if (material_tile.z < 0) {
        vec2 uv = material_tile.xy + clamp(material_uv, vec2(0.5), -material_tile.zw - 0.5);
        vec4 surface = texture(atlas, uv * texel);
        if (surface.a < 0.5)
            discard;
        pixel = vec4(pow(surface.rgb, vec3(2.2)) * vertex_color, 1.0);
        return;
    }
    vec2 color_uv = material_tile.xy + fract(material_uv) * material_tile.zw;
    vec4 surface = texture(atlas, color_uv * texel);
    if (surface.a < 0.5)
        discard;
    vec3 baked = texture(atlas, lightmap_uv * texel).rgb;
    vec3 albedo = pow(surface.rgb, vec3(2.2));
    pixel = vec4(albedo * vertex_color * (0.12 + 0.88 * baked), 1.0);
}
