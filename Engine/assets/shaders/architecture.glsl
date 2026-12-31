// Facade UVs count rooms across and floors up. The window reveals a
// box behind the wall, with a different visibility and light per room.
uniform int finishType;
vec3 facade(vec3 n,vec3 v,inout float rough,inout float metal,inout vec3 mapped,inout float ao,
            out float glazing,out vec3 reflectance) {
    vec2 st=texcoord, f=fract(st);
    vec2 axis=vec2(n.z,-n.x);
    vec2 id=floor(st)+floor(vec2(dot(world.xz,n.xz),dot(world.xz,axis)-2.774*st.x)+.5)*13.;
    float seed=hash(id);
    // Group rooms by the storefront along the same wall.
    vec2 building=floor(world.xz-axis*2.774*(st.x-2.5)+.5);
    float shop=hash(building+floor(n.xz*4.));
    vec2 edge=min(f,1.-f);
    vec2 aa=clamp(fwidth(st),.001,.25);
    bool lobby=st.y<1.;
    bool tower=finishType==2;
    vec2 inset=lobby?vec2(.065,.098):tower?vec2(.034,.079):vec2(.178,.208);
    vec2 opening=smoothstep(inset-aa,inset+aa,edge);
    float pane=opening.x*opening.y;
    float stripe=abs(f.x-.5);
    float frame=1.-smoothstep(.007,.007+aa.x,stripe);
    frame=max(frame,1.-smoothstep(.008,.008+aa.y,abs(f.y-.71)));
    vec3 wall=pigment*(.84+.22*noise(st*vec2(16.,.7))+.04*seed);
    wall*=.64+.36*smoothstep(0.,.042,edge.y);
    wall*=.63+.37*smoothstep(0.,.22,st.y);
    vec3 glass=mix(vec3(.016,.039,.068),vec3(.073,.131,.17),seed);
    glazing=pane*(1.-frame);
    float ci=clamp(dot(n,v),0.,1.);
    float thickness=tower?.012:.006;
    vec3 throughput;
    windowSlab(ci,thickness,tower?vec3(31.,14.,9.):vec3(9.,3.,5.),reflectance,throughput);
    // Slight bow at the centre of each pane, zero mean slope.
    vec2 slope=.0035*sin(6.28318*f)*(1.-smoothstep(.02,.12,max(aa.x,aa.y)));
    mapped=normalize(mix(mapped,n+vec3(axis.x*slope.x,slope.y,axis.y*slope.x),pane));
    ao=mix(ao,1.,pane);
    pigment=mix(wall,mix(glass,vec3(.046),frame),pane);
    rough=mix(rough,.13+.14*frame,pane);
    metal=mix(metal,.61*frame,pane);
    pigment*=1.-glazing;
    // Trace through the front face of a room in normalized cell space.
    // On side walls and the ceiling the depth is a texture coordinate.
    vec2 d=vec2(dot(v.xz,axis),v.y*.86)/max(.035,dot(n,v));
    // A hotel lobby spans all five bays. Keep window mullions in local
    // coordinates but continue the same interior ray across each pane.
    bool lounge=lobby && finishType==7;
    vec2 start=lounge?vec2(st.x,f.y):f;
    // The second interface restores the incident direction in room air.
    vec3 bent=refract(-v,n,1./1.52);
    start+=vec2(dot(bent.xz,axis),bent.y)*thickness/(vec2(2.774,3.22)*max(.1,-dot(n,bent)));
    vec2 room=lounge?vec2(5.,1.):vec2(1.);
    vec2 side=mix(room-start,start,step(vec2(0),d))/max(abs(d),vec2(.0001));
    float depth=lobby?1.32:1.;
    float reach=min(depth,min(side.x,side.y));
    vec2 hit=start-d*reach;
    bool end=reach==depth;
    bool vertical=side.x<side.y;
    vec2 wallUV=vec2(end?fract(hit.x):reach/depth,hit.y);
    if(lounge) {
        id=building*19.+vec2(end?floor(hit.x):6.,0.);
        seed=hash(id);
    }
    float light=(lobby?.56:mix(.035,.49,step(.58,seed)))*(.45+.85*hash(id+2.));
    vec3 tint=mix(vec3(1.,.51,.21),vec3(.41,.69,1.),step(.72,hash(id+7.)));
    if(lounge) light=.58+.24*shop;
    if(lobby) tint=mix(vec3(1.,.61,.32),vec3(.57,.74,.96),step(.73,shop));
    float fade=1.-smoothstep(.025,.1,max(aa.x,aa.y));
    float edgeLight=smoothstep(.01,.14,min(wallUV.x,1.-wallUV.x));
    float shade=(.11+.18*hit.y+.15*float(end))*(.62+.38*edgeLight);
    vec3 interior=vec3(shade);
    if(end || vertical) {
        vec2 q=wallUV*vec2(11.,6.);
        vec2 shelf=fract(q);
        vec2 bin=floor(q)+id*19.;
        float stock=hash(bin);
        float rack=step(.12,wallUV.x)*step(wallUV.x,.88)*step(.09,hit.y)*step(hit.y,.68);
        vec3 product=mix(vec3(.15,.093,.05),vec3(1.,.33,.16),stock);
        product=mix(product,vec3(.3,.78,1.),step(.7,hash(bin+1.)));
        float filled=step(shelf.y,.28+.66*stock)*step(.18,shelf.x);
        vec3 row=mix(vec3(.06),product*.52,filled)+.57*step(shelf.y,.052);
        if((lobby && shop<.38 && finishType!=7) || (!lobby && seed>.92))
            interior=mix(interior,row,rack*fade);
        if(lobby && (shop>=.38 || finishType==7)) {
            // Alternating wood panelling, framed art, and a backlit menu.
            float slats=smoothstep(.03,.13,fract(wallUV.x*21.));
            interior*=mix(vec3(.26,.17,.13),vec3(.82,.61,.41),slats*fade);
            vec2 poster=abs(wallUV-vec2(.5,.53));
            if(poster.x<.274 && poster.y<.243 && (seed>.6 || end)) {
                interior=vec3(.042);
                if(poster.x<.252 && poster.y<.22) {
                    if(shop<.68) {
                        float ink=step(.78,fract(hit.y*22.))*step(.24,fract(wallUV.x*23.))*step(poster.x,.11+.14*hash(floor(q.yy*3.67)));
                        interior+=vec3(.68,.56,.47)*ink*fade;
                    } else {
                        float wave=.52+.087*sin(wallUV.x*8.);
                        interior=hit.y>wave?vec3(.74,.58,.35):vec3(.08,.26,.33);
                    }
                }
            }
        }
        if(!lobby && seed<=.76) {
            vec2 photo=abs(wallUV-vec2(.5,.57));
            if(photo.x<.245 && photo.y<.164)
                interior*=photo.x<.22 && photo.y<.14?vec3(.42,.65,.82):vec3(.08);
        }
        interior+=vec3(.92,.69,.36)*exp(-23.*abs(hit.y-.936));
    } else {
        vec2 ceiling=vec2(hit.x,reach/depth);
        vec2 panel=abs(fract(ceiling*vec2(2.,3.))-.5);
        float fixture=(1.-smoothstep(.08,.14,length(panel)))*fade;
        interior=hit.y>.5?vec3(.21+fixture*4.2):vec3(.064);
    }
    // A counter in front of the shelves and a hanging pendant.
    if(lounge) {
        // The back bar, banquettes and a row of globe lamps at separate
        // depths all stay anchored as the camera travels past the windows.
        vec2 bar=start-d*.89;
        if(reach>.89 && bar.x>.83 && bar.x<4.17) {
            if(bar.y<.353) {
                float grooves=smoothstep(.04,.18,fract(31.*bar.x));
                interior=vec3(.11,.072,.044)*(.52+.48*grooves);
                if(bar.y>.317) interior=bar.y>.338?vec3(.07):vec3(1.38,.85,.39);
            }
            vec2 tile=fract(bar*vec2(14.,6.));
            if(bar.y>.35 && bar.y<.66 && abs(bar.x-2.5)<1.36) {
                float bottle=hash(floor(bar*vec2(14.,6.))+building);
                float h=.49+.46*bottle;
                float label=hash(floor(bar*vec2(14.,6.))+building+7.);
                float body=step(abs(tile.x-.5),tile.y<.64*h?.23+.17*label:.112)
                           *step(tile.y,h)*step(.18,label);
                vec3 drink=mix(vec3(.032,.15,.099),vec3(.21,.062,.024),bottle)*(.27+bottle);
                if(abs(tile.y-.31*h)<.117 && label<.73) drink=vec3(.67,.47,.29)*label;
                interior=mix(vec3(.64,.37,.18)*(.6+tile.y),drink,body);
                if(tile.y<.082 || fract(bar.x*2.)<.037) interior=vec3(.025);
            }
        }
        vec2 lamp=start-d*.46;
        if(reach>.46) {
            vec2 q=vec2((fract(lamp.x*1.6)-.5)*.54,lamp.y-.708);
            float r=length(q);
            interior+=vec3(.41,.19,.085)*exp(-r*13.);
            if(abs(q.x)<.003 && q.y>0.) interior*=.084;
            if(r<.043) interior=vec3(5.3,4.2,3.8)*(.74+.26*q.y/.043);
            if(abs(q.x)<.016 && abs(q.y-.043)<.011) interior=vec3(.19,.12,.074);
        }
        vec2 seat=start-d*.21;
        if(reach>.21 && abs(seat.x-2.5)>.49) {
            float x=abs(fract(seat.x*2.)-.5);
            if(seat.y<.307-.19*x*x && x<.395)
                interior=vec3(.073,.123,.132)*(.32+2.*seat.y);
            if(abs(seat.y-.264)<.011 || x<.025 && seat.y<.26)
                interior=vec3(.12,.066,.029);
            if(abs(seat.y-.277)<.005) interior=vec3(.69,.46,.221);
        }
    }
    vec2 front=f-d*.32;
    if(!lounge && reach>.32 && front.x>.13 && front.x<.87) {
        if(front.y<.28) interior=vec3(front.y>.25?.34:.045);
        float globe=length(front-vec2(.46,.79));
        if(seed>.47 && shop>.35) {
            if(globe<.046) interior=vec3(3.9,3.2,2.1);
            else if(abs(front.x-.46)<.005 && front.y>.79) interior*=.1;
        }
    }
    if(!lobby) {
        float blinds=step(.42+seed*.56,f.y);
        interior*=1.-blinds*(.57+.26*fade*sin(f.y*174.));
        interior*=.28+.72*smoothstep(.06,.19,edge.x);
    }
    vec3 inside=tint*light*glazing*interior*throughput;
    if(finishType==7) {
        // Concealed uplights at the sill and in the entrance soffit.
        float glow=exp(-f.y*9.)+.078*exp(-f.y*1.6);
        if(lobby) glow=.48*exp((f.y-1.)*7.);
        float wash=glow*(.71+.28*cos(6.283*st.x));
        inside+=emission*wall*(1.-pane)*wash;
        inside+=emission*.024*pane*exp(-edge.y*8.);
    }
    return inside;
}
// Cheap interior mapping for rigid car glazing. Intersect local seat
// backs, head rests and a dash, then sample the outside through the far pane.
uniform mat4 model;
vec3 cabin(vec3 v,vec3 incident) {
    mat3 toLocal=transpose(mat3(model));
    vec3 p=toLocal*(world-model[3].xyz),d=toLocal*(-v);
    vec3 colour=.22*incident+vec3(.012,.017,.024);
    float t=.0;
    for(int row=1;row>=0;--row) {
        if(abs(d.z)<.001) break;
        float z=row==1?1.06:.25;
        t=(z-p.z)/d.z;
        if(t<=0.) continue;
        vec2 q=(p+d*t).xy;
        float x=abs(abs(q.x)-.383);
        float y=q.y-(row==1?1.18:1.215);
        if(y<-.066 && x<.249 || length(vec2(x,y*1.52))<.151) {
            colour=vec3(.007,.005,.006)+vec3(.041,.032,.024)*smoothstep(.085,.156,x)*smoothstep(-.21,.08,y);
        }
    }
    if(d.y<-.001) {
        vec3 dash=p+d*((.94-p.y)/d.y);
        if(p.y<.94 || (dash.z<-.36 && abs(dash.x)<.88)) colour=vec3(.009,.013,.018);
        if(abs(dash.x)<.38 && dash.z<-.46 && dash.z>-.6) colour+=vec3(.021,.046,.069);
    }
    vec2 edge=min(texcoord,1.-texcoord);
    return colour*smoothstep(.018,.064,min(edge.x,edge.y));
}
uniform int vehicleCount;
uniform float vehicleLamps[12];
uniform vec4 vehiclePose[12],vehicleShape[12];
// Shared by the visible sky, the planar mirror and far geometry fade.
// Wrap azimuth at a whole number of buildings, independent of camera yaw.
uniform bool citySkyline;
vec3 cityHorizon(vec3 c,vec3 d) {
    float turn=atan(d.x,-d.z)*.15915494+.5;
    for(int layer=0;layer<2;layer++) {
        float count=layer==0?127.:88.;
        float u=turn*count+.517;
        float id=mod(floor(u),count);
        float seed=hash(vec2(id,count));
        float height=.025+.157*seed*seed*(layer==0?1.:.64);
        float x=fract(u);
        float base=height-.012*step(.29,abs(x-.5))*step(.42,seed);
        float border=min(base-d.y,(min(x,1.-x)-.057)*6.283/count);
        float cover=smoothstep(-.0012,.0012,border);
        vec2 st=vec2(11.*x,d.y*252.);
        vec2 cell=abs(fract(st)-.5);
        float lit=hash(floor(st)+vec2(id*21.,count));
        float window=1.-smoothstep(.15,.43,max(cell.x,cell.y));
        vec3 wall=horizon*(layer==0?.585:.39)+zenith*.17;
        wall+=.52*window*step(.65,lit)*mix(vec3(.18,.087,.032),vec3(.052,.13,.21),step(.88,lit));
        c=mix(c,wall,cover*smoothstep(0.,.013,d.y));
    }
    return c;
}
float vehicleVisibility(out vec3 spill) {
    spill=vec3(0);
    float opaque=0.;
    for(int i=0;i<vehicleCount;i++) {
        vec4 pose=vehiclePose[i];
        vec4 shape=vehicleShape[i];
        vec2 delta=world.xz-pose.xy;
        vec2 local=mat2(pose.z,pose.w,-pose.w,pose.z)*delta;
        vec2 q=abs(local);
        // Twin low beams and the short red footprint of the tail lights.
        float run=q.y-shape.y;
        if(vehicleLamps[i]>0. && run>0. && run<9. && q.x<3.6) {
            float side=q.x-.644;
            float fade=vehicleLamps[i]*(1.-smoothstep(25.,39.,length(eye.xz-pose.xy)));
            if(local.y<0.) {
                float width=.31+.23*run;
                float beam=exp(-side*side/(width*width))*smoothstep(.04,1.21,run);
                spill+=vec3(.62,.78,1.)*beam*fade*(1.-smoothstep(3.,9.,run))/(.69+.14*run*run);
            } else {
                spill+=vec3(1.,.017,.009)*fade*exp(-5.*side*side-1.6*run);
            }
        }
        vec2 edge=q-shape.xy;
        if(max(edge.x,edge.y)>.75) continue;
        float chassis=1.-smoothstep(-.46,.63,max(edge.x,edge.y));
        vec2 wheel=(q-shape.zw)*vec2(4.6,3.8);
        float tyre=exp(-dot(wheel,wheel));
        opaque=max(opaque,.78*chassis+.49*tyre);
    }
    return 1.-min(.94,opaque)*(1.-smoothstep(20.,32.,length(eye-world)));
}
void paving(inout float rough,inout vec3 n) {
    vec2 p=world.xz;
    float fine=noise(p*148.)-.5;
    float grit=noise(p*36.)-.5;
    float dirt=noise(p*.54)+.35*noise(p*6.);
    float footprint=max(fwidth(p.x),fwidth(p.y));
    fine*=1.-smoothstep(.002,.012,footprint);
    grit*=1.-smoothstep(.012,.065,footprint);
    pigment*=.63+.58*dirt+.24*fine+.19*grit;
    rough+=fine*.24+grit*.17;
    n=normalize(n+vec3(fine,0.,grit)*.11);
    if(finishType==4) {
        if(tileMetres>0.) return;
        vec2 tile=p*vec2(1.,.8);
        vec2 line=abs(fract(tile+.5)-.5);
        float seam=min(line.x,line.y);
        pigment*=(.44+.56*smoothstep(.003,.018,seam))*(.84+.22*hash(floor(tile)));
    } else {
        vec2 axis=abs(mod(p+24.,48.)-24.);
        float lane=min(axis.x,axis.y);
        float along=max(axis.x,axis.y);
        float wear=smoothstep(.13,.21,abs(abs(lane-1.91)-.76));
        pigment*=.68+.32*wear;
        rough-=.09*(1.-wear);
        float width=clamp(footprint*.42,.004,.067);
        float chips=clamp(.65+grit*.93+fine*.48+.48*(dirt-.6),.14,.97);
        float gutter=smoothstep(5.47,5.98,lane);
        pigment*=1.-.52*gutter;
        rough=clamp(rough,.19,.98);
        float paint=0.;
        if(along>8.5) {
            paint=1.-smoothstep(.059-width,.059+width,abs(lane-.116));
            if(paint>0.) pigment=mix(pigment,vec3(.78,.42,.048),paint*chips);
            if(abs(lane-3.66)<.06 && mod(along,5.)<2.6) pigment=mix(pigment,vec3(.63),chips);
        }
        if(along>6.35 && along<8.48 && lane<5.85 && mod(lane+.16,.91)<.53)
            pigment=mix(pigment,vec3(.58,.58,.54),chips);
        if(along>8.85 && along<9.21 && lane<3.64 && (axis.x<axis.y?p.x:p.y)*sin(.13089969*(axis.x<axis.y?p.y:p.x))>0.)
            pigment=mix(pigment,vec3(.68),chips);
        // Cast-iron access covers, concentric lips and diamond grip.
        vec2 delta=mod(p+24.,48.)-vec2(25.1,21.4);
        float radius=length(delta);
        if(radius<.42) {
            vec2 grip=abs(fract(vec2(delta.x+delta.y,delta.x-delta.y)*22.)-.5);
            float pattern=smoothstep(.31,.44,max(grip.x,grip.y))*(1.-smoothstep(.01,.04,footprint));
            float lip=abs(radius-.341);
            float rim=1.-smoothstep(.007,.021,lip);
            float cover=1.-smoothstep(.375-width,.375+width,radius);
            pigment=mix(pigment,vec3(.055,.058,.062)*(.55+.84*pattern)*(1.-.91*rim),cover);
            rough=mix(rough,.43+.19*pattern,cover);
            n=normalize(mix(n,vec3(delta.x*rim,1.,delta.y*rim),cover*.87));
        }
    }
}
