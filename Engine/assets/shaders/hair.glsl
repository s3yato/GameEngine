uniform vec3 hairDye;
// Luminance compression for photographed hair cards. Retain the high
// frequencies of the source and let the scene supply the broad highlights.
vec3 cardPigment(vec3 rgb,vec2 coord) {
    vec3 mean=textureLod(albedo,coord,4.5).rgb;
    const vec3 Y=vec3(.29,.57,.14);
    float detail=clamp((dot(rgb,Y)+.13)/(dot(mean,Y)+.13),.55,1.52);
    return mix(hairDye,base*pow(mean,vec3(2.2)),.14)*detail*detail;
}

// A two-lobe approximation to cylindrical fiber scattering. The signed
// half angle separates cuticle reflection from the pigmented internal path.
vec3 hairLight(vec3 t,vec3 n,vec3 v,vec3 l,float shift,float wet) {
    float tl=dot(t,l),vl=dot(v,l);
    float projected=sqrt(max(0.,1.-tl*tl));
    float theta=dot(t,v+l)*inversesqrt(max(.0001,2.+2.*vl));
    float a=theta-shift,b=theta+1.65*shift;
    float reflection=exp(-mix(49.,102.,wet)*a*a);
    float internal=exp(-mix(19.,42.,wet)*b*b);
    float wrap=clamp(.39+.61*dot(n,l),0.,1.);
    float back=max(-vl,0.);
    vec3 dye=sqrt(max(vec3(0),pigment));
    vec3 sheen=vec3((.016+.011*wet)*reflection)+dye*(.029*internal);
    vec3 transmitted=dye*(.086*back*back*back);
    return projected*(wrap*pigment/PI+sheen*(.4+.6*wrap)+transmitted);
}
