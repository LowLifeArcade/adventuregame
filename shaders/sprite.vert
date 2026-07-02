#version 450

layout(location = 0) in vec2 in_position;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;
layout(location = 0) out vec2 frag_uv;
layout(location = 1) out vec4 frag_color;

layout(push_constant) uniform View {
    vec2 size;
} view;

void main() {
    vec2 p = (in_position / view.size) * 2.0 - 1.0;
    gl_Position = vec4(p, 0.0, 1.0);
    frag_uv = in_uv;
    frag_color = in_color;
}
