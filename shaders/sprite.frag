#version 450

layout(set = 0, binding = 0) uniform sampler2D atlas;
layout(location = 0) in vec2 frag_uv;
layout(location = 1) in vec4 frag_color;
layout(location = 0) out vec4 out_color;

void main() {
    vec4 sampled = texture(atlas, frag_uv);
    if (sampled.a < 0.1) discard;
    out_color = sampled * frag_color;
}
