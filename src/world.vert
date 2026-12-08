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
layout(location = 9) out vec3 world_position;
layout(std430, set = 0, binding = 1) readonly buffer Lighting {
    vec4 scales[64];
    vec4 point_origin_radius[16];
    vec4 point_color_minimum[16];
    uvec4 point_count;
    uvec4 sky_size;
    mat3x4 brush_rows[1024];
    uvec4 particles[2048];
    uvec4 tracer_endpoints[2048];
} lights;
const uint SolidColor = 2u;
const uint SpriteMode = 3u;
const uint BeamMode = 4u;
const uint ParticleMode = 6u;
const uint TracerMode = 7u;
layout(push_constant) uniform Camera {
    mat4 view_projection;
    vec4 eye_origin;
    float game_time;
    float opacity;
    uint mode;
    uint wave_bits;
} camera;

vec2 studio_chrome_uv()
{
    // Recover the eye's right axis from the projection, including asymmetric eye frusta.
    mat4 vp = camera.view_projection;
    vec3 row_x = vec3(vp[0].x, vp[1].x, vp[2].x);
    vec3 forward = normalize(vec3(vp[0].w, vp[1].w, vp[2].w));
    vec3 camera_right = normalize(row_x - forward * dot(row_x, forward));

    // Xash3D projects the bone normal onto a basis facing the eye.
    vec3 to_bone = vec3(uv, light_stride) - camera.eye_origin.xyz;
    vec3 ray = dot(to_bone, to_bone) > 0.0001 ? normalize(to_bone) : forward;
    vec3 up = cross(ray, camera_right);
    if (dot(up, up) < 0.000001) up = cross(forward, camera_right);
    up = normalize(up);
    vec3 right = normalize(cross(up, ray));
    vec3 normal = normalize(vec3(light_styles.xyz) / 127.5 - 1.0);
    return (vec2(dot(normal, right), dot(normal, up)) + 1.0) * 32.0;
}

void draw_particle()
{
    uvec4 particle = lights.particles[gl_InstanceIndex];
    vec3 center = uintBitsToFloat(particle.xyz);
    vec4 rgba = unpackUnorm4x8(particle.w);
    mat4 vp = camera.view_projection;
    vec3 forward = normalize(vec3(vp[0].w, vp[1].w, vp[2].w));
    vec3 row_x = vec3(vp[0].x, vp[1].x, vp[2].x);
    vec3 right = normalize(row_x - forward * dot(row_x, forward));
    vec3 up = cross(right, forward);

    // Match Lambda1VR's depth-dependent radius so distant particles remain visible.
    float depth = dot(center - camera.eye_origin.xyz, forward) + 1.0;
    float radius = depth < 20.0 ? 1.0 : 1.0 + depth * 0.002;
    material_uv = uv * 2.0 - 1.0;
    vec3 vertex = center + radius * (right * material_uv.x + up * material_uv.y);
    gl_Position = vp * vec4(vertex, 1);
    vertex_color = pow(rgba.rgb, vec3(2.2));
    layer_stride = rgba.a;
}

void draw_tracer()
{
    uvec4 a = lights.tracer_endpoints[2 * gl_InstanceIndex];
    uvec4 b = lights.tracer_endpoints[2 * gl_InstanceIndex + 1];
    vec3 start = uintBitsToFloat(a.xyz);
    vec3 end = uintBitsToFloat(b.xyz);
    vec4 rgba = unpackUnorm4x8(a.w);
    mat4 vp = camera.view_projection;
    vec3 side = cross(normalize(end - start), (start + end) * 0.5 - camera.eye_origin.xyz);
    float side_length = length(side);
    if (side_length > 0.00001) side /= side_length;
    material_uv = vec2(uv.x * 2.0 - 1.0, uv.y);
    vec3 vertex = mix(start, end, uv.y) + side * (uintBitsToFloat(b.w) * material_uv.x);
    gl_Position = vp * vec4(vertex, 1);
    vertex_color = pow(rgba.rgb, vec3(2.2));
    layer_stride = rgba.a;
}

void main()
{
    if (camera.mode == TracerMode) {
        draw_tracer();
        return;
    }
    if (camera.mode == ParticleMode) {
        draw_particle();
        return;
    }
    vec3 vertex = position;
    if (tile.z > 0.0 && tile.w < 0.0 && camera.mode != SolidColor && camera.wave_bits != 0u) {
        // Xash3D water uses two turbulence phases in the brush's local XY plane.
        float wave_height = uintBitsToFloat(camera.wave_bits);
        float time = mod(camera.game_time, 256.0);
        vec2 phase = vec2(time * 160.0 + position.x + position.y,
                          position.x * 5.0 + time * 171.0 - position.y);
        vec2 wave = 8.0 + 8.0 * sin(mod(trunc(phase), 256.0) * (6.28318530718 / 256.0));
        if (position.z >= camera.eye_origin.z) wave_height = -wave_height;
        vertex.z += wave_height * (wave.x + 0.8 * wave.y);
    }
    gl_Position = camera.view_projection * vec4(vertex, 1);
    vertex_color = color;
    bool studio_chrome = tile.z < 0.0 && tile.w < 0.0 && light_styles.w != 0u;
    material_uv = studio_chrome ? studio_chrome_uv() : uv;
    material_tile = tile;
    if (camera.mode == SpriteMode || camera.mode == BeamMode) {
        material_tile = camera.eye_origin;
        material_uv = camera.mode == BeamMode ? uv : uv * material_tile.zw;
    }
    lightmap_uv = light_uv;
    layer_stride = light_stride;
    layer_styles = light_styles;
    sky_direction = position - camera.eye_origin.xyz;
    surface_position = vertex;
    world_position = vertex;
    if (gl_InstanceIndex > 0 && lights.point_count.x != 0u)
        world_position = vec4(vertex, 1.0) * lights.brush_rows[gl_InstanceIndex-1];
    int tick = int(camera.eye_origin.w);
    uint alternate = tick < 0 ? 0x80000000u : 0u;
    bool studio = tile.z < 0.0 && tile.w < 0.0;
    uint address = animation != 0u && !studio ? animation ^ alternate : animation;
    texture_animation = uvec2(address, uint(tick < 0 ? -tick - 1 : tick));
}
