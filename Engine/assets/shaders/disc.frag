#version 330 core
uniform sampler2D source;
uniform float aperture;
in vec2 uv;
out vec4 color;
void main() {
    // At infinity the disc approaches the aperture in units of frame
    // height. Keep the weight for interpolation across occluded texels.
    vec2 size=vec2(textureSize(source,0));
    float radius=min(.032,.90*aperture)*size.y;
    float lod=clamp(log2(radius*.32),0.,3.);
    vec2 axis=vec2(1,0);
    vec4 sum=textureLod(source,uv,lod);
    for(int i=1;i<=32;i++) {
        axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
        vec2 delta=axis*radius*sqrt(float(i)/32.)/size;
        sum+=textureLod(source,uv+delta,lod);
    }
    color=sum/33.;
}
