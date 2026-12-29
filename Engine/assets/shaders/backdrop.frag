#version 330 core
uniform sampler2D source, film;
uniform float focus;
uniform bool useFilm;
layout(location=0) out vec4 distant;
layout(location=1) out vec4 nearLayer;
void main() {
    ivec2 origin=ivec2(gl_FragCoord.xy)*4;
    ivec2 edge=textureSize(source,0)-1;
    vec4 farSum=vec4(0),nearSum=vec4(0);
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
        ivec2 p=min(origin+ivec2(x,y),edge);
        vec4 tap=texelFetch(source,p,0);
        if(tap.a>focus+.36) farSum+=vec4(tap.rgb,1.);
        else {
            float coverage=useFilm?1.+min(0.,texelFetch(film,p,0).a):1.;
            nearSum+=vec4(tap.rgb,1.)*coverage;
        }
    }
    distant=farSum/16.;
    nearLayer=nearSum/16.;
}
