"""Generate the close-up mesh and fit Elvaerwyn's Ashley May hair to Ranger."""
import numpy as np
from zipfile import ZipFile

def unit(v):
    return v/np.maximum(np.linalg.norm(v,axis=1,keepdims=True),1e-10)

def rebuild(j, b, start, blob, at, acc, add, primitive, normals, mesh, skin_pack, hair_pack, scan):
    def store(data):
        blob.extend(bytes(-len(blob)%4))
        j['bufferViews'].append(dict(buffer=0,byteOffset=len(blob),byteLength=len(data)))
        blob.extend(data)
        return len(j['bufferViews'])-1

    def png(name,data):
        j['images'].append(dict(bufferView=store(data),mimeType='image/png',name=name))
        j['textures'].append(dict(sampler=0,source=len(j['images'])-1))
        return len(j['textures'])-1

    assert [j['nodes'][j['skins'][0]['joints'][i]]['name'] for i in [36,45,46,47]]==['Head','Ponytail1','Ponytail2','Ponytail3']
    base=mesh(0)
    p=at(0).astype(float)
    t=acc(base['indices']).reshape(-1,3)
    # Share inserted points across triangles. Split transition triangles on
    # only the selected edges, so the neck never acquires T junctions.
    edges=np.sort(t[:,[[0,1],[1,2],[2,0]]].reshape(-1,2),1)
    edges=np.unique(edges[np.min(p[edges,1],axis=1)>1.519],axis=0)
    mid={tuple(e):i+len(p) for i,e in enumerate(edges)}
    def split(v):
        return np.vstack((v,v[edges].mean(1)))
    tris=[]
    for a,b0,c in t:
        ring=[a,b0,c]
        m=[mid.get(tuple(sorted((ring[i],ring[(i+1)%3])))) for i in range(3)]
        if all(m):
            d,e,f=m
            tris.extend([(a,d,f),(d,b0,e),(f,e,c),(d,e,f)])
        else:
            local=[[a,b0,c]]
            for i,k in enumerate(m):
                if k is None: continue
                u,v=ring[i],ring[(i+1)%3]
                piece=next(q for q in local if u in q and v in q)
                local.remove(piece)
                w=next(pt for pt in piece if pt not in (u,v))
                local.extend([[u,k,w],[k,v,w]])
            tris.extend(local)
    tris=np.array(tris)
    n=at(0,'NORMAL')
    u,v=edges.T
    d=p[v]-p[u]
    p=split(p)
    # Hermite midpoint projected using the original tangent planes.
    p[len(n):]+=(n[v]*(n[v]*d).sum(1)[:,None]-n[u]*(n[u]*d).sum(1)[:,None])*.125
    # Weld the geometric samples at duplicate UV corners before sculpting.
    _,groups=np.unique(np.round(split(at(0)),6),axis=0,return_inverse=True)
    groups=groups.ravel()
    def weld(values):
        out=np.zeros((groups.max()+1,3))
        np.add.at(out,groups,values)
        return (out/np.bincount(groups)[:,None])[groups]
    p=weld(p)
    rest=p.copy()
    x,y,z=rest.T
    def zone(cx,cy,cz,sx,sy,sz):
        return np.exp(-((abs(x)-cx)/sx)**2-((y-cy)/sy)**2-((z-cz)/sz)**2)
    cheek=zone(.045,1.623,.13,.024,.021,.036)
    jaw=zone(.048,1.565,.107,.026,.032,.054)
    chin=zone(0,1.544,.14,.026,.019,.032)
    tip=zone(0,1.611,.171,.014,.011,.014)
    bridge=zone(0,1.639,.161,.011,.022,.021)
    nostril=zone(.012,1.606,.162,.005,.006,.009)
    mouth=zone(.014,1.579,.15,.019,.011,.016)
    philtrum=zone(0,1.593,.155,.003,.008,.009)
    orbit=zone(.032,1.651,.144,.024,.008,.022)
    crease=zone(.019+.48*(1.605-y),1.593,.144,.0038,.014,.018)
    p[:,0]+=np.tanh(96*x)*(.002*cheek-.005*jaw-.0035*chin+.001*mouth-.0017*tip-.0013*bridge)
    p[:,1]+=.004*chin+.0017*cheek+.0013*tip+.0006*mouth*np.tanh(x*130)
    p[:,2]+=.004*cheek-.002*jaw+.003*chin-.0038*bridge-.001*tip+.0017*nostril
    p[:,2]+=.0015*mouth-.00058*philtrum-.00076*crease-.0012*orbit
    p[:,2]+=.0013*zone(.032,1.669,.137,.025,.009,.023)
    from scan_fit import transfer
    transfer(p,scan)
    # Sculpt in millimetres on the fitted face. Move both sides of the
    # lip contact line together to preserve the seal during expressions.
    x,y,z=p.copy().T*1000
    def pad(cx,cy,cz,rx,ry,rz):
        return np.exp(-((abs(x)-cx)/rx)**2-((y-cy)/ry)**2-((z-cz)/rz)**2)
    cupid=pad(5,1587,166,3.8,5.1,8)
    ridge=pad(3.9,1594,163,1.9,6.6,8)
    tubercle=pad(0,1583,164,4.4,4.1,7)
    lower=pad(7,1575,162,7.8,5.3,7)
    corner=pad(23,1579,152,5.6,5.1,8)
    seal=pad(0,1581,160,20,7.5,12)
    p[:,1]+=.001*(1.12*cupid-.88*tubercle+.96*corner-.37*lower+.28*np.sin(.27*x)*seal)
    p[:,2]+=.001*(.23*ridge+.51*cupid-.34*pad(0,1589,167,3.5,5,7)
                  +.63*tubercle+.87*lower-1.09*corner-.95*pad(0,1565,155,17,4.6,9))
    # Lower orbital fat pad, tear trough and upper lid crease. Taper
    # before the lash roots so the existing blink keys retain contact.
    arc=1659.4-.014*(abs(x)-32)**2+.07*(abs(x)-32)
    trough=1641.6-.21*(abs(x)-25)
    p[:,2]+=.001*(.59*pad(32,1644,145,12,2.1,8)-.47*pad(26,trough,144,11,1.85,10)
                  -.54*pad(33,arc,146,13,1.45,10)+.53*pad(32,1657,146,11,1.8,8))
    # Plane change from the wing of the nose to the cheek.
    p[:,2]+=.001*(.94*pad(14,1607,163,4.8,5,9)-.98*pad(18,1608,158,2.8,6,9)
                  -.65*pad(19+.5*(1602-y),1596,155,3.4,11,11))
    normal=unit(weld(split(n)+normals(p,tris)-normals(rest,tris)))
    # Reject local folds in the bridge and nasal tip.
    assert np.min(np.sum(normal*split(n),axis=1)[tip>.4])>.5
    # Transfer bone envelopes by joint ID, independent of weight ordering.
    joint=at(0,'JOINTS_0')
    dense=np.zeros((len(n),len(j['skins'][0]['joints'])))
    np.add.at(dense,(np.arange(len(n))[:,None],joint),at(0,'WEIGHTS_0'))
    dense=split(dense)
    ids=np.argsort(-dense,axis=1)[:,:4]
    w=np.take_along_axis(dense,ids,axis=1)
    assert len(p)<65536 and np.min(w.sum(1))>0
    base.update(primitive(p,normal,split(at(0,'TEXCOORD_0')),ids,w/w.sum(1)[:,None],tris,base['material']))
    # Preserve sparse morph channels instead of expanding every expression.
    geom=normals(p,tris)
    for target in base['targets']:
        for name in ('POSITION','NORMAL'):
            if name not in target: continue
            idx=target[name]
            ac=j['accessors'][idx]
            sp=ac['sparse']
            def data(field,fmt,num):
                view=j['bufferViews'][sp[field]['bufferView']]
                offset=start+view['byteOffset']+sp[field].get('byteOffset',0)
                return np.frombuffer(b,dtype=fmt,offset=offset,count=num*sp['count'])
            delta=np.zeros_like(n)
            ix=data('indices',{5121:'u1',5123:'<u2'}[sp['indices']['componentType']],1)
            delta[ix]=data('values','<f',3).reshape(-1,3)
            delta=split(delta)
            if name=='POSITION':
                # The original normal deltas predate retopology and the
                # scan fit. Rebuild them on the new expression surface.
                posed=normals(p+delta,tris)
                normal_delta=unit(normal+weld(posed-geom))-normal
            elif 'POSITION' in target:
                delta=normal_delta.astype(np.float32)
                delta[np.linalg.norm(delta,axis=1)<1e-6]=0
                assert np.isfinite(delta).all()
            active=np.flatnonzero(np.any(delta!=0,axis=1))
            sp.update(count=len(active),indices=dict(componentType=5123,bufferView=store(active.astype('<u2').tobytes())),
                      values=dict(bufferView=store(delta[active].astype('<f').tobytes())))
            ac.update(count=len(p),min=delta.min(0).tolist(),max=delta.max(0).tolist())
    print('Base triangles',len(t),'->',len(tris),'morphs',len(base['targets']))
    with ZipFile(skin_pack) as pack:
        skin=png('OnlyTheGhosts',pack.read('skins/onlytheghosts_young_eurasian_female/young_eurasian_female_diffuse.png'))
    j['materials'][base['material']]['pbrMetallicRoughness']['baseColorTexture']['index']=skin
    with ZipFile(hair_pack) as pack:
        folder='hair/elvs_ashley_may_hair/'
        lines=pack.read(folder+'elvs_ashley_mayhair1.obj').decode().splitlines()
        color=png('Ashley May',pack.read(folder+'80shairtex1.png'))
        detail=png('Ashley May normal',pack.read(folder+'80snormals.png'))
    obj=np.array([l.split()[1:4] for l in lines if l.startswith('v ')],float)
    uv=np.array([l.split()[1:3] for l in lines if l.startswith('vt ')],float)
    uv[:,1]=1-uv[:,1]
    faces=[l.split()[1:] for l in lines if l.startswith('f ')]
    flat=[[int(i)-1 for i in token.split('/')[:2]] for f in faces for k in range(2,len(f)) for token in (f[0],f[k-1],f[k])]
    pairs,inv=np.unique(flat,axis=0,return_inverse=True)
    t=inv.reshape(-1,3)
    def groom(points):
        # Off-centre part and a tapered silhouette. Use the same deformation
        # on the surface, guide splines and wisps in bind space.
        x,y,z=points.T
        temple=np.exp(-((y-1.654)/.078)**2)
        crown=np.clip((y-1.64)/.119,0,1)
        front=np.clip((z-.045)/.084,0,1)
        part=np.exp(-(x/.062)**2)*crown*np.clip((1.788-y)/.086,0,1)
        q=points.copy()
        q[:,0]-=.032*part+.12*x*temple
        q[:,0]+=.009*np.tanh(90*x)*front*temple
        q[:,1]-=.007*front*temple*np.tanh(x*48)
        q[:,1]-=.015*temple*np.clip((abs(x)-.066)/.05,0,1)
        q[:,2]-=.016*temple*front*np.clip((abs(x)-.045)/.048,0,1)
        q[:,2]+=.003*(1+np.sin(104*x+41*y))*front*crown
        return q
    def fit(points):
        pos=(points-[0,7.8643,.46])*[.113,.104,.108]+[0,1.776,.047]
        # Open up the part above the brows and ease the side locks backward.
        x,y,z=pos.T
        temple=np.exp(-((y-1.653)/.081)**2)*np.clip((z-.071)*16,0,1)
        pos[:,0]+=.012*np.tanh(x*78)*temple
        pos[:,1]+=.008*temple
        pos[:,2]+=.008*temple-.012*np.clip((1.63-y)*10,0,1)
        return groom(pos)
    def envelope(pos):
        bend=np.clip((1.66-pos[:,1])*10,0,1)
        end=np.clip((1.56-pos[:,1])*13,0,1)
        tip=np.clip((1.515-pos[:,1])*22,0,1)*end
        w=np.stack([1-bend,bend-end,end-tip,tip],axis=1)
        return np.tile([36,45,46,47],(len(w),1)),w
    pos=fit(obj[pairs[:,0]])
    ids,w=envelope(pos)
    mat=mesh(5)['material']
    j['materials'][mat]['pbrMetallicRoughness']['baseColorTexture']['index']=color
    j['materials'][mat]['normalTexture']=dict(index=detail)
    # Share shading normals along duplicated UV vertices on each hair card.
    hair_normals=normals(fit(obj),pairs[t,0])[pairs[:,0]]
    mesh(5).clear()
    mesh(5).update(primitive(pos,hair_normals,uv[pairs[:,1]],ids,w,t,mat))
    j['meshes'][5]['name']='Waves'
    # Recover longitudinal guides from UV-aligned edges of the cards. The
    # ribbons use the same skin weights, including at the scarf and shoulders.
    directions={}
    for tri in t:
        for i,k in zip(tri,np.roll(tri,1)):
            a0,b0=pairs[i]
            c0,d0=pairs[k]
            dx,dy=uv[d0]-uv[b0]
            if abs(dx)<.001 and abs(dy)>.0001:
                if dy<0: a0,c0=c0,a0
                directions[a0]=c0
    curves=[]
    for k in sorted(set(directions)-set(directions.values())):
        path=[k]
        while k in directions and directions[k] not in path:
            k=directions[k]
            path.append(k)
        if len(path)>6: curves.append(path)
    rng=np.random.default_rng(921)
    model=fit(obj)
    # Asymmetric fine locks soften the front edge of the parting.
    from scipy.interpolate import CubicSpline
    fringe=[]
    for group in range(70):
        side=1 if group%3 else -1
        length=rng.uniform(.45,1)
        w=rng.uniform(-.009,.01)
        drop=rng.uniform(0,.019)
        guide=np.array([[-.006,1.729,.147],[.018*side,1.713-drop,.163],
                        [.044*side,1.693-drop,.165],[.065*side,1.66-drop,.154],
                        [.074*side,1.61,.143],[.083*side,1.561,.128],[.105*side,1.535,.074]])
        guide[:,0]+=w*np.array([.4,.7,1,1,1,1,1])
        guide[:,2]+=rng.uniform(-.007,.006)
        fringe.append(CubicSpline(np.linspace(0,1,len(guide)),guide)(np.linspace(0,length,26)))
    # Wisps spanning the gap from the hairline to the temple. Stagger
    # their endpoints so the front locks break up against the background.
    for i in range(26):
        side=1 if i%2 else -1
        guide=np.array([[.003,1.732,.151],[.025,1.704,.165],[.049,1.678,.161],
                        [.064,1.648,.15],[.066,1.606,.137],[.078,1.569,.121]])
        guide[:,0]*=side
        guide[:,0]+=rng.uniform(-.009,.009)
        guide[:,1]+=rng.uniform(-.012,.003)
        guide[:,2]+=rng.uniform(0,.01)
        fringe.append(CubicSpline(np.linspace(0,1,len(guide)),guide)(np.linspace(0,rng.uniform(.36,1),30)))
    fringe=[groom(line) for line in fringe]
    # Groups follow a curved guide, with progressively shorter and thinner
    # strands at the edges. Keep the roots under the swept cards.
    loose=[]
    for i in range(60):
        side=1 if i<36 else -1
        weight=rng.uniform(0,1)
        if i%4==0:
            guide=np.array([[0,1.746,.14],[.007,1.715,.167],[.018,1.692,.171],
                            [.031,1.683,.169],[.056,1.672,.161],[.071,1.641,.15]])
            guide[:,1]-=weight*np.array([0,0,.005,.012,.014,.006])
        else:
            guide=np.array([[.005,1.747,.144],[.029,1.716,.165],[.05,1.683,.166],
                            [.061,1.645,.163],[.059,1.609,.153],[.071,1.576,.139],
                            [.092,1.548,.117],[.095,1.514,.088]])
            guide[:,0]+=weight*np.array([0,.007,.012,.018,.021,.022,.018,.008])
            guide[:,2]-=weight*np.array([0,0,.005,.011,.014,.022,.026,.034])
        guide[:,0]*=side
        guide[:,0]+=rng.uniform(-.005,.005)
        guide[:,2]+=rng.uniform(-.003,.005)
        loose.append(groom(CubicSpline(np.linspace(0,1,len(guide)),guide)(np.linspace(0,rng.uniform(.65,1),44))))
    # Interpolate scalp depth at the part, then sweep short roots up
    # into the long locks. Use a separate seed to preserve guide placement.
    from scipy.interpolate import LinearNDInterpolator
    scalp=p[(p[:,1]>1.665)&(p[:,2]>.094)]
    surface=LinearNDInterpolator(scalp[:,:2],scalp[:,2])
    roots=np.random.default_rng(998)
    for i in range(35):
        x=roots.uniform(-.041,.006)
        side=-1 if x<-.019 else 1
        y=1.700-.16*abs(x+.019)+roots.uniform(-.006,.002)
        z=float(surface(x,y))
        if not np.isfinite(z): raise ValueError("Missing scalp at hairline")
        guide=np.array([[x,y,z-.0015],[x+.0004*side,y+.002,z+.004],
                        [x+.002*side,y+.008,z+.016],[x+.007*side,y+.014,z+.024],
                        [x+.024*side,y+.021,z+.017]])
        guide[:,1]+=np.array([0,0,.25,.6,1])*roots.uniform(-.008,.007)
        fringe.append(CubicSpline(np.linspace(0,1,5),guide)(np.linspace(0,1,16)))
    # Short transition hairs emerge from the actual scalp. Vary their
    # rooting depth and sweep through the part before joining longer locks.
    transition=[]
    for i in range(100):
        x=roots.uniform(-.046,.009)
        side=-1 if x<-.018 else 1
        y=1.697+.10*(x+.019)-.12*abs(x+.019)+roots.uniform(-.004,.003)
        z=float(surface(x,y))
        if not np.isfinite(z): raise ValueError("Missing scalp at part")
        sweep=roots.uniform(.008,.028)*side
        guide=np.array([[x,y,z-.001],[x+.05*sweep,y+.003,z+.0035],
                        [x+.32*sweep,y+.009,z+.011],[x+sweep,y+.019,z+.021],
                        [x+1.6*sweep,y+.026,z+.012]])
        guide[2:,1]+=roots.uniform(-.005,.003)
        transition.append(CubicSpline(np.linspace(0,1,5),guide)(np.linspace(0,1,28)))
    # Fine, individually curved temple strands, with a bias to the swept side.
    for i in range(40):
        side=1 if i%3 else -1
        t=roots.uniform(0,1)
        guide=np.array([[-.011,1.744,.137],[.021*side,1.708,.166],
                        [(.047+.016*t)*side,1.675,.168-.012*t],
                        [(.062+.019*t)*side,1.628,.153-.015*t],
                        [(.068+.029*t)*side,1.583,.139-.018*t],
                        [(.083+.022*t)*side,1.523,.115-.017*t]])
        guide[1:,0]+=roots.uniform(-.007,.006)
        guide[1:,2]+=roots.uniform(-.004,.008)
        guide[1:3,1]-=roots.uniform(.002,.021)
        if side<0:
            guide[1:4,0]-=np.array([.008,.009,.002])*roots.uniform(.65,1.42)
            guide[1,1]+=.008
            guide[2,1]-=.003
        transition.append(CubicSpline(np.linspace(0,1,6),guide)(np.linspace(0,roots.uniform(.58,1),28)))
    for layer in range(5):
        pts=[]; norms=[]; coords=[]; indices=[]; cursor=0
        guides=transition if layer==4 else loose if layer==3 else fringe if layer==2 else (model[path] for path in curves)
        for line in guides:
            tangent=unit(np.gradient(line,axis=0))
            outward=unit(line-[0,1.64,.04])
            across=unit(np.cross(tangent,outward))
            f=np.linspace(0,1,len(line))[:,None]
            for strand in range(8 if layer==4 else 12 if layer==3 else 10 if layer==2 else 5):
                phase=rng.uniform(0,6.28)
                shade=rng.random()
                spread=.0025+(.006 if strand==0 else .002)
                if layer==2: spread*=.56
                if layer==3: spread*=.33+float(strand==0)*.61
                center=line+across*(spread*(.64*np.sin(f*7+phase)+rng.uniform(-.6,.6)))
                center+=outward*(.001+spread*(.45+.32*np.cos(f*10+phase)))
                center+=tangent*(f*f*rng.uniform(-.009,.014))
                width=across*rng.uniform(.00007,.00023)*(1-.91*f**3)
                if layer==2 and len(line)==30: width*=.84
                if layer==2 and len(line)==16:
                    center=line+(center-line)*(.64+.15*f)
                    width*=.41
                if layer==3:
                    width=across*rng.uniform(.00009,.00022)*(1-.96*f**2)
                    center+=across*(.0011*np.sin(16*f+phase)*f**2)
                if layer==4:
                    center=line+(center-line)*(.11+.14*f)
                    width=across*rng.uniform(.000046,.000094)*(1-.96*f**2)
                pts.append(np.stack((center-width,center+width),axis=1).reshape(-1,3))
                norms.append(np.repeat(outward,2,axis=0))
                coords.append(np.repeat(np.column_stack((np.full(len(line),shade),f)),2,axis=0))
                for i in range(len(line)-1):
                    k=cursor+2*i
                    indices.extend([[k,k+1,k+2],[k+1,k+3,k+2]])
                cursor+=2*len(line)
        assert cursor<65536
        points=np.vstack(pts)
        ids,w=envelope(points)
        material=len(j['materials'])
        j['materials'].append(dict(name='Chestnut',doubleSided=True))
        j['nodes'][75]['children'].append(len(j['nodes']))
        name='Silk'+str(layer)
        j['nodes'].append(dict(mesh=len(j['meshes']),name=name,skin=0))
        j['meshes'].append(dict(name=name,primitives=[primitive(points,np.vstack(norms),np.vstack(coords),ids,w,np.array(indices),material)]))
    print((len(curves)+len(fringe))*10+len(loose)*12+len(transition)*8,'fiber ribbons')
