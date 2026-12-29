uniform float foliage,time;
uniform vec3 contacts[2],footfalls[2];
uniform bool brush;

vec4 swayAt(vec3 pos,float t,vec3 feet[2],vec3 steps[2],bool interact) {
    if(foliage<=0.) return vec4(pos,1);
    float flex=clamp(uv.y,0.,1.);
    vec3 bend=vec3(0);
    // Forest batches are in world space. Keep the roots fixed in both passes.
    vec2 nearFoot=pos.xz-feet[0].xz;
    if(interact && dot(nearFoot,nearFoot)<6.25) {
        for(int i=0;i<2;i++) {
            vec3 delta=pos-feet[i];
            float height=smoothstep(-.19,.01,delta.y)*(1.-smoothstep(.38,1.12,delta.y));
            float push=height*(1.-smoothstep(.055,.36,length(delta.xz)));
            bend.xz+=.13*push*delta.xz*inversesqrt(.005+dot(delta.xz,delta.xz));
            bend.y-=.068*push;
            float age=t-steps[i].z;
            vec2 offset=pos.xz-steps[i].xy;
            if(age>=0. && age<.46)
                bend.y-=.052*(1.-smoothstep(.04,.25,length(offset)))*
                    (1.-smoothstep(.09,.46,age))*(1.-smoothstep(.24,.57,abs(delta.y)));
        }
    }
    float gust=sin(t*1.6+pos.z*.92+pos.x*.65);
    bend.x+=foliage*(gust+.32*sin(t*3.1+pos.y*2.));
    bend.z+=foliage*.36*sin(t*1.1+pos.x*.81-pos.z*.42);
    return vec4(pos+bend*flex,1);
}

vec4 sway(vec3 pos) { return swayAt(pos,time,contacts,footfalls,brush); }
