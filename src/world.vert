#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 tile;
layout(location = 4) in vec2 light_uv;
layout(location = 5) in float light_stride;
layout(location = 6) in uvec4 light_styles;
layout(location = 7) in uint animation;
layout(location = 0) out vec3 vertex_color;
layout(location = 1) out vec2 material_uv;
layout(location = 2) flat out vec4 material_tile;
layout(location = 3) out vec2 lightmap_uv;
layout(location = 4) out vec3 sky_direction;
layout(location = 5) flat out float layer_stride;
layout(location = 6) flat out uvec4 layer_styles;
layout(location = 7) out vec3 surface_position;
layout(location = 8) flat out uvec2 texture_animation;
layout(push_constant) uniform Camera { mat4 view_projection; vec4 eye_origin; } camera;

void main()
{
    gl_Position = camera.view_projection * vec4(position, 1);
    vertex_color = color;
    material_uv = uv;
    material_tile = tile;
    lightmap_uv = light_uv;
    layer_stride = light_stride;
    layer_styles = light_styles;
    sky_direction = position - camera.eye_origin.xyz;
    surface_position = position;
    int tick = int(camera.eye_origin.w);
    uint alternate = tick < 0 ? 0x80000000u : 0u;
    texture_animation = uvec2(animation == 0u ? 0u : animation ^ alternate, uint(tick < 0 ? -tick - 1 : tick));
}
