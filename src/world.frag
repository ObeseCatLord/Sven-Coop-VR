#version 450
layout(location = 0) in vec3 vertex_color;
layout(location = 1) in vec2 material_uv;
layout(location = 2) flat in vec4 material_tile;
layout(location = 3) in vec2 lightmap_uv;
layout(location = 4) in vec3 sky_direction;
layout(set = 0, binding = 0) uniform sampler2D atlas;
layout(push_constant) uniform Material { layout(offset = 80) vec4 parameters; } material;
layout(location = 0) out vec4 pixel;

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
    vec2 size = vec2(-material_tile.z, material_tile.w);
    vec2 origin = material_tile.xy + vec2(face % 3, face / 3) * (size + 2.0);
    return pow(texture(atlas, (origin + uv * size) * texel).rgb, vec3(2.2));
}

void main()
{
    float opacity = material.parameters.y;
    if (material_tile.z == 0) {
        pixel = vec4(vertex_color, opacity);
        return;
    }
    vec2 texel = 1.0 / vec2(textureSize(atlas, 0));
    if (material_tile.z < 0) {
        if (material_tile.w > 0) {
            pixel = vec4(sky_color(texel), opacity);
            return;
        }
        vec2 uv = material_tile.xy + clamp(material_uv, vec2(0.5), -material_tile.zw - 0.5);
        vec4 surface = texture(atlas, uv * texel);
        if (surface.a < 0.5)
            discard;
        pixel = vec4(pow(surface.rgb, vec3(2.2)) * vertex_color, opacity);
        return;
    }
    if (material_tile.w < 0) {
        vec2 warped = material_uv + 8.0 * sin(material_uv.yx * 0.125 + material.parameters.x);
        vec2 uv = material_tile.xy + fract(warped / 64.0) * vec2(material_tile.z, -material_tile.w);
        pixel = vec4(pow(texture(atlas, uv * texel).rgb, vec3(2.2)), opacity);
        return;
    }
    vec2 color_uv = material_tile.xy + fract(material_uv) * material_tile.zw;
    vec4 surface = texture(atlas, color_uv * texel);
    if (surface.a < 0.5)
        discard;
    vec3 baked = texture(atlas, lightmap_uv * texel).rgb;
    vec3 albedo = pow(surface.rgb, vec3(2.2));
    pixel = vec4(albedo * vertex_color * (0.12 + 0.88 * baked), opacity);
}
