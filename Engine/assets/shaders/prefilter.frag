#version 330 core
in vec2 uv;
out vec4 color;
uniform samplerCube radiance;
uniform int face;
uniform float roughness;
const float pi=3.14159265;
vec3 normalForFace(vec2 p) {
    if(face==0) return vec3(1,-p.y,-p.x);
    if(face==1) return vec3(-1,-p.y,p.x);
    if(face==2) return vec3(p.x,1,p.y);
    if(face==3) return vec3(p.x,-1,-p.y);
    if(face==4) return vec3(p.x,-p.y,1);
    return vec3(-p.x,-p.y,-1);
}
// GGX importance sampling at V=N. The last level integrates the cosine
// hemisphere and doubles as low-frequency diffuse incident radiance.
void main() {
    vec3 n=normalize(normalForFace(2.*uv-1.));
    vec3 axis=abs(n.z)<.999?vec3(0,0,1):vec3(0,1,0);
    vec3 x=normalize(cross(axis,n)), y=cross(n,x);
    float size=float(textureSize(radiance,0).x);
    float a2=pow(roughness,4.);
    vec3 sum=vec3(0);
    float weight=0.;
    int samples=roughness>.6?96:32;
    vec2 ring=vec2(1.,0.);
    for(int i=0;i<samples;i++) {
        float u=(float(i)+.5)/float(samples);
        float h2=(1.-u)/(1.+(a2-1.)*u);
        float cosine=2.*h2-1.;
        if(cosine<=0.) break;
        vec3 l=cosine*n+sqrt(max(0.,1.-cosine*cosine))*(ring.x*x+ring.y*y);
        float d=h2*(a2-1.)+1.;
        float pdf=a2/(4.*pi*d*d);
        float lod=.5*log2(6.*size*size/(4.*pi*float(samples)*pdf));
        sum+=textureLod(radiance,l,max(lod,0.)).rgb*cosine;
        weight+=cosine;
        ring=mat2(-.73737,.67549,-.67549,-.73737)*ring;
    }
    color=vec4(sum/max(weight,.00001),1.);
}
