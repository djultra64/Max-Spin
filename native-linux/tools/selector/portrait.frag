#version 450
layout(location=0) in vec3 n;
layout(location=1) in vec2 uv;
layout(location=0) out vec4 color;
layout(binding=0) uniform sampler2D atlas;
layout(push_constant) uniform Parameters { vec4 rect; vec4 view; } p;
void main() {
    if (p.rect.z < 0.) {
        vec2 grid = abs(fract(uv * vec2(22.,17.)) - .5);
        if (length(uv-.5) > .477 || min(grid.x,grid.y) > .057) discard;
    }
    vec2 coord = (p.rect.xy + vec2(.5) + fract(uv)*(abs(p.rect.zw)-1.)) / textureSize(atlas,0);
    vec4 albedo = texture(atlas,coord);
    if(albedo.a < .42) discard;
    vec3 N = normalize(n);
    float key = max(0.,dot(N,normalize(vec3(-.43,.64,-.72))));
    float fill = max(0.,dot(N,normalize(vec3(.75,.26,-.58))));
    float edge = pow(1. - abs(N.z),3.) * max(.0,N.y+.48);
    vec3 light = vec3(.70,.69,.70) + key * vec3(.53,.505,.47) + fill * vec3(.17,.19,.23);
    color = vec4(albedo.rgb * light + edge * vec3(.2,.21,.23),1.);
}
