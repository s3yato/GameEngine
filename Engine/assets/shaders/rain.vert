#version 330 core
uniform mat4 vp,lightVP;
uniform sampler2DShadow shadowMap;
uniform sampler2D skyAccess;
uniform float accessScale;
uniform vec3 sunlight,zenith;
uniform vec3 eye;
uniform float time,splash,age;
uniform vec3 origin,travel;
out vec2 local;
out vec3 radiance;

float hash(float n) { return fract(sin(n)*43758.5453); }
void main() {
    float i=float(gl_InstanceID)+1.;
    vec3 seed=vec3(hash(i*1.7),hash(i*3.1),hash(i*5.3));
    vec3 velocity=vec3(.87,-8.-seed.z*3.,.46);
    vec3 span=vec3(21,13,21);
    vec3 offset=(fract(seed+(time*velocity-eye)/span)-.5)*span;
    float fade=1.;
    if(splash>0.) {
        // A short crown of ejected droplets, then independent ballistic arcs.
        float angle=6.283185*seed.x+dot(origin.xz,vec2(23.,17.));
        vec3 radial=vec3(cos(angle),0,sin(angle));
        vec3 launch=origin+radial*(.045+.038*seed.y);
        float t=age-.042*seed.z;
        velocity=radial*(.17+.95*seed.y)*sqrt(splash)+vec3(travel.x,0,travel.z)*.11;
        velocity.y=(.46+1.64*seed.z*seed.z)*sqrt(splash);
        vec3 delta=t*velocity-vec3(0,4.905*t*t,0);
        velocity.y-=9.81*t;
        offset=launch+delta-eye;
        fade=smoothstep(.0,.006,delta.y)*smoothstep(0.,.012,t);
    }
    float d=length(offset);
    vec3 across=normalize(cross(offset,velocity));
    local=vec2((gl_VertexID%2)*2-1,(gl_VertexID/2)*2-1);
    float width=splash>0.?.0016+.0022*seed.y:.0012+.00046*d;
    vec3 streak=velocity*.009;
    if(splash>0.) streak=velocity*.004+normalize(cross(across,offset))*width;
    vec3 p=eye+offset+streak*local.y+across*local.x*width;
    vec3 drop=eye+offset;
    float through=1.;
    if(accessScale>0.) {
        // Trace the falling streak back toward its opening in the canopy.
        vec4 field=textureLod(skyAccess,drop.xz*accessScale+.5,1.);
        float height=drop.y-(field.b*255.-128.)/24.;
        vec2 upstream=drop.xz+velocity.xz/velocity.y*max(0.,8.-height);
        float gap=textureLod(skyAccess,upstream*accessScale+.5,2.).r;
        through=mix(.14+.86*gap*gap,1.,smoothstep(4.,12.,height));
    }
    vec3 q=(lightVP*vec4(drop,1)).xyz*.5+.5;
    vec3 extent=abs(q-.5);
    float edge=smoothstep(.4,.49,max(extent.x,max(extent.y,extent.z)));
    float direct=mix(textureLod(shadowMap,q-vec3(0,0,.0001),0.),1.,edge);
    float brightness=(.07+.19*seed.x)*smoothstep(.42,1.3,d)*(1.-smoothstep(6.,10.,d));
    if(splash>0.) brightness=(.18+.76*seed.x)*fade*(1.-smoothstep(5.,12.,d));
    radiance=brightness*through*(vec3(.27,.34,.41)+1.55*zenith+.23*direct*sunlight);
    gl_Position=vp*vec4(p,1.);
}
