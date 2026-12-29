// The prepass, shadow caster and colour pass must cut identical ends.
// UV-stable thresholds stagger the visible lengths of neighboring fibers.
in float tip;
bool clipped(float alpha,float cutoff,vec2 coord,bool tapered) {
    if(alpha<cutoff) return true;
    if(!tapered || tip<=0.) return false;
    float x=coord.x*1450.;
    float phase=fract(floor(x)*.61803399);
    float strand=fract(phase*(phase+17.17));
    float clump=sin(coord.x*570.+sin(coord.x*122.));
    float edge=.69+.09*clump+.40*(strand-.5);
    return tip>edge;
}
