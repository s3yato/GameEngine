// Air to dielectric. Average the s and p polarization power coefficients.
float interfacePower(float cosine,float eta) {
    float ci=clamp(cosine,0.,1.);
    float ct=sqrt(1.-(1.-ci*ci)/(eta*eta));
    vec2 a=vec2(ci,eta*ci), b=vec2(eta*ct,ct);
    vec2 r=(a-b)/(a+b);
    return .5*dot(r,r);
}
// Parallel slab, incoherent internal reflections. Distances in metres.
void windowSlab(float cosine,float thickness,vec3 extinction,
                out vec3 reflected,out vec3 transmitted) {
    float f=interfacePower(cosine,1.52);
    float ct=sqrt(1.-(1.-cosine*cosine)/(1.52*1.52));
    vec3 pass=exp(-extinction*(thickness/ct));
    transmitted=(1.-f)*(1.-f)*pass/(1.-f*f*pass*pass);
    reflected=f+f*pass*transmitted;
}
