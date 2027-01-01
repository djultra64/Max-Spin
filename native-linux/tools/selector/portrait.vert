#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=0) out vec3 n;
layout(location=1) out vec2 tex;
layout(push_constant) uniform Parameters { vec4 rect; vec4 view; } p;
void main() {
    n = normal;
    tex = uv;
    gl_Position = vec4((position.x - p.view.x) / p.view.z,
                       (p.view.y - position.y) / p.view.w, .5 + position.z / 360., 1.);
}
