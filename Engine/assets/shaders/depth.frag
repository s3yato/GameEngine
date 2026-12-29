#version 330 core
uniform sampler2D albedo;
uniform float cutoff;
uniform bool tapered;
centroid in vec2 texcoord;
#include "hair_coverage.glsl"
void main() {
    if(cutoff>0. && clipped(texture(albedo,texcoord).a,cutoff,texcoord,tapered)) discard;
}
