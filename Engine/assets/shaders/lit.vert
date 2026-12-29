#version 330 core
invariant gl_Position;
layout(location=0) in vec3 position;
layout(location=5) in float taper;
out float tip;
layout(location=6) in float strain;
out float skinStrain;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec4 restPosition;
layout(location=4) in vec3 previousPosition;
uniform mat4 oldVP,oldModel;
uniform int tracking;
uniform float oldTime;
uniform vec3 oldFeet[2],oldSteps[2];
uniform bool oldBrush;
out vec3 priorClip;
out vec4 bindPoint;
centroid out vec2 texcoord;
uniform mat4 vp,model;
uniform vec3 eye;
uniform bool fiberRibbon,orientFibers;
uniform int mode;
uniform float mirrorLevel;
out vec3 world,N;
#include "vegetation.glsl"
void main() {
    tip=taper;
    skinStrain=strain;
    vec4 p=model*sway(position);
    N=transpose(inverse(mat3(model)))*normal;
    // Preserve the animated centreline and give the filament a round
    // silhouette. A flat ribbon almost vanishes at grazing angles.
    if(mode==0 && orientFibers && fiberRibbon) {
        vec3 offset=mat3(model)*restPosition.xyz;
        vec3 axis=cross(offset,N);
        vec3 center=p.xyz-offset;
        vec3 across=cross(eye-center,axis);
        float radius=length(offset);
        // Keep the original width on front-facing segments and limit the
        // added density on nearly edge-on bundles.
        float frontal=abs(dot(normalize(eye-center),normalize(N)));
        p.xyz=center+across*(radius*mix(.66,1.,frontal)/max(1e-10,length(across)));
    }
    priorClip=vec3(0);
    if(mode==0 && tracking>=0) {
        vec4 prior=p;
        if(tracking>0 || foliage>0.) {
            vec4 local=swayAt(tracking==2?previousPosition:position,oldTime,oldFeet,oldSteps,oldBrush);
            prior=tracking>0?oldModel*local:model*local;
        }
        priorClip=(oldVP*prior).xyw;
    }
    bindPoint=restPosition;
    // Align the sign on both sides of each strip before interpolation.
    if(fiberRibbon) {
        vec3 guide=cross(mat3(model)*restPosition.xyz,N);
        bindPoint.xyz=guide*((fract(uv.x)<.5?1.:-1.)/max(length(guide),1e-10));
    }
    texcoord=uv;
    world=p.xyz;
    gl_Position=vp*p;
    gl_ClipDistance[0]=mode==1?1.:p.y-mirrorLevel-.0001;
    if(mode==1) gl_Position.z=gl_Position.w;
}
