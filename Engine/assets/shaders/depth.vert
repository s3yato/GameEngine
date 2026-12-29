#version 330 core
layout(location=0) in vec3 position;
layout(location=5) in float taper;
out float tip;
layout(location=2) in vec2 uv;
centroid out vec2 texcoord;
uniform mat4 mvp;
#include "vegetation.glsl"
void main() {
    tip=taper;
    texcoord=uv;
    gl_Position=mvp*sway(position);
}
