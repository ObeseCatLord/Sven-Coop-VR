#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(push_constant) uniform Camera { mat4 view_projection; } camera;

void main()
{
    gl_Position = camera.view_projection * vec4(position, 1);
    vertex_color = color;
}
