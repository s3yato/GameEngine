#version 330 core
in vec2 local;
in vec3 radiance;
layout(location=0) out vec4 color;
void main() {
    vec2 weight=1.-abs(local);
    color=vec4(radiance*weight.x*weight.y,0.);
}
