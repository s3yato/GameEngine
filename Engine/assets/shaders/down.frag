#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D source;
uniform bool extractLight;
void main() {
    vec2 d=1./vec2(textureSize(source,0));
    vec3 c=vec3(0);
    for(int i=-1;i<=1;i++) for(int j=-1;j<=1;j++)
        c+=texture(source,uv+vec2(i,j)*d).rgb*float((2-abs(i))*(2-abs(j)))/16.;
    if(extractLight) c*=smoothstep(.65,1.8,max(c.r,max(c.g,c.b)));
    color=vec4(c,1);
}
