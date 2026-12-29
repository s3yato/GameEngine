"""Rebuild Ranger.glb from the CC0 TalkingHead sample and MakeHuman base OBJ.
Usage: python3 Tools/build_ranger.py /path/to/base.obj skins01_cc0.zip hair02_ccby.zip LeePerrySmith.glb
Requires numpy and scipy. Only the clothed avatar is used in Trail.
"""
import json
import struct
import sys
from pathlib import Path
import numpy as np
from scipy.interpolate import RBFInterpolator
from scipy.spatial import cKDTree

assets = Path(__file__).resolve().parents[1] / "Assets" / "Player"
b = (assets / "mpfb.glb").read_bytes()
j = json.loads(b[20:20+struct.unpack_from("<I",b,12)[0]])
start=28+struct.unpack_from('I',b,12)[0]
def acc(n):
 a=j['accessors'][n]; v=j['bufferViews'][a['bufferView']]
 return np.frombuffer(b,dtype={5126:'<f',5123:'<u2',5125:'<u4',5121:'u1'}[a['componentType']],offset=start+v.get('byteOffset',0)+a.get('byteOffset',0),count=a['count']*dict(SCALAR=1,VEC2=2,VEC3=3,VEC4=4)[a['type']]).reshape(a['count'],-1)
def mesh(i):return j['meshes'][i]['primitives'][0]
def at(i,key='POSITION'):return acc(mesh(i)['attributes'][key])
lines=Path(sys.argv[1]).read_text().splitlines()
uv=np.array([l.split()[1:3] for l in lines if l.startswith('vt ')],float)
uv[:,1]=1-uv[:,1]
v=np.array([l.split()[1:4] for l in lines if l.startswith('v ')],float)*.1
faces=[]
for l in lines:
 if l.startswith('g helper'):break
 if l.startswith('f '):faces.append([[int(k)-1 for k in a.split('/')[:2]] for a in l.split()[1:]])
pairs=np.array(sorted(set(tuple(x) for f in faces for x in f)))
src=v[pairs[:,0]]
tex=uv[pairs[:,1]]
dist,idx=cKDTree(tex).query(at(0,'TEXCOORD_0'))
assert max(dist)<1e-6 and len(np.unique(idx))==len(idx)
index={tuple(x):i for i,x in enumerate(pairs)}
quads=np.array([[index[tuple(k)] for k in f] for f in faces])
old=idx[acc(mesh(0)['indices']).reshape(-1,3)]
filled=set(tuple(sorted(g)) for g in old)
quads=np.array([q for q in quads if tuple(sorted(q[:3])) not in filled and tuple(sorted(q[[0,1,3]])) not in filled])
# Resolve the covered vertices against the same seam rings as the original.
assert len(old)+2*len(quads)==2*len(faces)
core,remap=np.unique(quads.flatten(),return_inverse=True)
quad=remap.reshape(-1,4)
tri=np.vstack((quad[:,[0,1,2]],quad[:,[0,2,3]]))
edge,ci,oi=np.intersect1d(core,idx,return_indices=True)
a=src[core].copy()
x,y,z=a.T
a[:,0]*=np.interp(y,[-.82,-.38,-.1,.14,.32,.5,.56],[.83,.91,.96,.96,.99,1.05,1])
a[:,1]=np.interp(y,[-.82,-.38,-.1,.14,.32,.5,.56],[0,.473,.78,1.028,1.221,1.418,1.48])
a[:,2]+=np.interp(a[:,1],[.08,.44,.86,1.08,1.23,1.4],[.012,.013,.012,.007,.013,-.009])
anchor=np.unique(a[ci],axis=0,return_index=True)[1]
d,near=cKDTree(a[ci]).query(a)
a+=RBFInterpolator(a[ci[anchor]],at(0)[oi[anchor]]-a[ci[anchor]],smoothing=.000001)(a)*np.exp(-(d[:,None]/.115)**2)
a[ci]=at(0)[oi]
def weights(p,i,k=10):
 d,near=cKDTree(at(i)).query(p,k=k)
 w=1/(.00003+d*d)
 weights=np.zeros((len(p),len(j['skins'][0]['joints'])))
 np.add.at(weights,(np.arange(len(p))[:,None,None],at(i,'JOINTS_0')[near]),at(i,'WEIGHTS_0')[near]*w[:,:,None])
 ids=weights.argsort(axis=1)[:,-4:][:,::-1]
 weights=np.take_along_axis(weights,ids,axis=1)
 return ids,weights/weights.sum(1,keepdims=True)
ids,w=weights(a,1)
ids[ci]=at(0,'JOINTS_0')[oi]; w[ci]=at(0,'WEIGHTS_0')[oi]
def normals(p,t):
 out=np.zeros_like(p)
 q=p[t]
 n=np.cross(q[:,1]-q[:,0],q[:,2]-q[:,0])
 for i in range(3):np.add.at(out,t[:,i],n)
 return out/np.maximum(np.linalg.norm(out,axis=1,keepdims=True),1e-10)
nor=normals(a,tri)
nor[ci]=at(0,'NORMAL')[oi]
blob=bytearray(b[start:])
def add(data,kind=5126):
 data=np.ascontiguousarray(data,dtype={5126:'<f',5123:'<u2',5121:'u1'}[kind])
 assert np.isfinite(data).all()
 blob.extend(bytes(-len(blob)%4))
 v=dict(buffer=0,byteOffset=len(blob),byteLength=data.nbytes)
 blob.extend(data.tobytes())
 ac=dict(bufferView=len(j['bufferViews']),componentType=kind,count=len(data),type={1:'SCALAR',2:'VEC2',3:'VEC3',4:'VEC4'}[data.shape[1]],min=data.min(0).tolist(),max=data.max(0).tolist())
 j['bufferViews'].append(v);j['accessors'].append(ac)
 return len(j['accessors'])-1
def primitive(pos,n,uv,joints,weights,t,material):
 return dict(attributes=dict(POSITION=add(pos),NORMAL=add(n),TEXCOORD_0=add(uv),JOINTS_0=add(joints,5121),WEIGHTS_0=add(weights)),indices=add(t.reshape(-1,1),5123),material=material)
j['nodes'][75]['children'].append(len(j['nodes']))
j['nodes'].append(dict(mesh=len(j['meshes']),name='Ranger.Underlayer',skin=0))
j['meshes'].append(dict(name='Underlayer',primitives=[primitive(a,nor,tex[core],ids,w,tri,mesh(0)['material'])]))
# Follow the original elbow palette on the rolled overshirt.
body=at(0)
xx,yy,zz=body.T
along=(abs(xx)-.202)*.69+(1.40-yy)*.70+zz*.23
mask=(abs(xx)>.174)&(along<.387)&(yy>1.085)
ts=acc(mesh(0)['indices']).reshape(-1,3)
arms=ts[np.all(mask[ts],axis=1)]
ix,inv=np.unique(arms.flatten(),return_inverse=True)
armtris=inv.reshape(-1,3)
coords=body[ix].copy()
d=along[ix]
norm=at(0,'NORMAL')[ix]
def bump(mid,width):return np.exp(-((d-mid)/width)**2)
cuff=bump(.354,.027)
offset=.014+.007*cuff+.004*np.sin(d*141+norm[:,2]*2.4)+.003*np.cos(d*91+norm[:,1]*3)
offset*=np.clip((d-.067)/.062,0,1)
coords+=norm*offset[:,None]
n2=normals(coords,armtris)+norm
n2/=np.linalg.norm(n2,axis=1,keepdims=True)
suv=np.stack([np.arctan2(norm[:,2],norm[:,0])*.065,d],axis=1)
j['nodes'][75]['children'].append(len(j['nodes']))
j['nodes'].append(dict(mesh=len(j['meshes']),name='Ranger.Sleeves',skin=0))
j['meshes'].append(dict(name='Sleeves',primitives=[primitive(coords,n2,suv,at(0,'JOINTS_0')[ix],at(0,'WEIGHTS_0')[ix],armtris,mesh(1)['material'])]))

p=at(0)
# Refine the suit and sculpt compression folds around the boot, hip and knee.
c=at(1).astype(float); t=acc(mesh(1)['indices']).reshape(-1,3)
edges,inv=np.unique(np.sort(t[:,[[0,1],[1,2],[2,0]]].reshape(-1,2),1),axis=0,return_inverse=True)
ab,bc,ca=(len(c)+inv.reshape(-1,3)).T
aa,bb,cc=t.T
tt=np.vstack([np.column_stack(q) for q in [(aa,ab,ca),(ab,bb,bc),(ca,bc,cc),(ab,bc,ca)]])
def split(m):return np.vstack([m,m[edges].mean(1)])
c=split(c);n=split(at(1,'NORMAL'));n/=np.linalg.norm(n,axis=1,keepdims=True)
x,y,z=c.T
fold=.003+.005*np.exp(-((y-.51)/.092)**2)+.004*np.exp(-((y-.215)/.075)**2)
amp=np.clip((1.-y)*6,0,1)*np.clip((y-.13)*12,0,1)
c+=n*((.004+fold*np.sin(92*y+22*z+np.sin(34*x)*2)*np.cos(21*x-11*z))*amp)[:,None]
jn,ww=weights(c,1,4)
jn[:len(at(1))]=at(1,'JOINTS_0');ww[:len(at(1))]=at(1,'WEIGHTS_0')
nn=n*.45+.55*normals(c,tt)
j['meshes'][1]['primitives'][0]=primitive(c,nn/np.linalg.norm(nn,axis=1,keepdims=True),split(at(1,'TEXCOORD_0')),jn,ww,tt,mesh(1)['material'])
assert np.max(np.linalg.norm(a[ci]-p[oi],axis=1))<1e-6
assert np.allclose(w.sum(axis=1),1)
assert np.allclose(ww.sum(axis=1),1)
from portrait_mesh import rebuild
rebuild(j,b,start,blob,at,acc,add,primitive,normals,mesh,sys.argv[2],sys.argv[3],sys.argv[4])
j['buffers'][0]['byteLength']=len(blob)
blob.extend(bytes(-len(blob)%4))
raw=json.dumps(j,separators=(',',':')).encode()
raw+=b' '*(-len(raw)%4)
(assets / 'Ranger.glb').write_bytes(struct.pack('<4sIII4s',b'glTF',2,28+len(raw)+len(blob),len(raw),b'JSON')+raw+struct.pack('<I4s',len(blob),b'BIN\0')+blob)
print('Rebuilt Ranger with',len(tri),'underlayer triangles and',len(tt),'suit triangles')
