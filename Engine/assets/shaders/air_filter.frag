#version 330 core
// Denoise only in-scattered radiance at the ray-march resolution. Spatial
// filtering after compositing would also blur bark, rain and fine hair.
uniform sampler2D source;
uniform float rangeMetres;
out vec4 filtered;
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy),limit=textureSize(source,0)-1;
    vec4 center=texelFetch(source,pixel,0);
    float z=min(center.a,rangeMetres);
    float tolerance=.045+.048*z;
    vec3 sum=center.rgb;
    float weight=1.;
    // Pair samples across the ray. Both sky and opaque surfaces beyond
    // the end of the integration range share the same column of fog.
    for(int y=-2;y<=2;y++) for(int x=-2;x<=2;x++) {
        int r2=x*x+y*y;
        if(r2==0 || r2>5) continue;
        vec4 tap=texelFetch(source,clamp(pixel+ivec2(x,y),ivec2(0),limit),0);
        float dz=(min(tap.a,rangeMetres)-z)/tolerance;
        float w=exp2(-.43*float(r2))/(1.+dz*dz*dz*dz);
        sum+=tap.rgb*w;
        weight+=w;
    }
    filtered=vec4(sum/weight,center.a);
}
