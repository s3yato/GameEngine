#version 330 core
uniform float focus;
uniform sampler2DMS sceneSamples,filmSamples;
layout(location=0) out vec4 color;
layout(location=1) out vec4 film;
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    vec3 sum=vec3(0);
    float nearest=1e6,farthest=0.;
    int front=0;
    for(int i=0;i<4;i++) {
        vec4 tap=texelFetch(sceneSamples,pixel,i);
        farthest=max(farthest,tap.a);
        sum+=tap.rgb;
        if(tap.a<nearest) { nearest=tap.a; front=i; }
    }
    // Material tags and normals must come from the same depth layer.
    film=texelFetch(filmSamples,pixel,front);
    // A subpixel strand can cover only one sample. Background samples
    // should stay out of focus even when we preserve the nearer depth.
    if(nearest<focus+.36 && farthest>focus+.36) {
        // Preserve the actual fractional silhouette. Post composites
        // this layer over the same defocused background as adjacent gaps.
        // Negative alpha is reserved for uncovered hair samples.
        if(film.r< -1.5 && film.g>=0.) {
            vec3 foreground=vec3(0);
            float count=0.;
            for(int i=0;i<4;i++) {
                vec4 s=texelFetch(sceneSamples,pixel,i);
                if(s.a<=focus+.36) {foreground+=s.rgb; count+=1.;}
            }
            film.a=count*.25-1.;
            color=vec4(foreground/max(count,1.),nearest);
            return;
        }
        ivec2 size=textureSize(sceneSamples);
        vec3 blur=vec3(0);
        float weight=0.;
        vec2 axis=vec2(1,0);
        for(int i=1;i<=16;i++) {
            axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
            ivec2 q=pixel+ivec2(axis*sqrt(float(i))*.004*float(size.y));
            vec4 s=texelFetch(sceneSamples,clamp(q,ivec2(0),size-1),i%4);
            if(s.a>focus+.36) {blur+=min(s.rgb,vec3(2)); weight+=1.;}
        }
        if(weight>0.) {
            sum=vec3(0);
            for(int i=0;i<4;i++) {
                vec4 s=texelFetch(sceneSamples,pixel,i);
                sum+=s.a>focus+.36?blur/weight:s.rgb;
            }
        }
    }
    color=vec4(sum*.25,nearest);
}
