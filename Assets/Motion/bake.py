import numpy as np, struct,json,sys
from scipy.spatial.transform import Rotation
def read(path):
 b=open(path,'rb').read()
 size=struct.unpack_from('<I',b,12)[0]
 j=json.loads(b[20:20+size])
 def acc(n):
  a=j['accessors'][n]
  v=j['bufferViews'][a['bufferView']]
  return np.frombuffer(b,dtype='<f',offset=28+size+v.get('byteOffset',0)+a.get('byteOffset',0),count=a['count']*dict(VEC3=3,VEC4=4)[a['type']]).reshape(a['count'],-1)
 anim=j['animations'][0]
 tr={}
 for ch in anim['channels']:
  t=ch['target']
  tr[t['node'],t['path']]=acc(anim['samplers'][ch['sampler']]['output'])
 pos={}
 def visit(i,p,r):
  n=j['nodes'][i]
  p=p+r.apply(tr.get((i,'translation'),n.get('translation',[0,0,0])))
  pos[n['name']]=p
  if (i,'rotation') in tr:r=r*Rotation.from_quat(tr[i,'rotation'])
  for c in n.get('children',[]):visit(c,p,r)
 visit(0,0,Rotation.identity())
 return pos
for file in sys.argv[1:]:
 p=read(file)
 root=p['root']
 z=root[-1]-root[3];z[1]=0;z/=np.linalg.norm(z)
 x=np.cross([0,1,0],z)
 def local(a,b):return (p[a]-p[b])@np.stack((x,[0,1,0],z)).T
 walking='walk' in file
 start,end=(13,66) if walking else (4,49)
 def pitch(v): return np.rad2deg(np.arctan2(-v[:,2],-v[:,1]))
 def yaw(v): return np.rad2deg(np.arctan2(-v[:,2],v[:,0]))
 hip=local('lfemur','rfemur')
 data=[yaw(hip),np.degrees(np.arctan2(hip[:,1],hip[:,0])),yaw(local('lhumerus','rhumerus')),pitch(-local('lowerneck','root'))]
 for side in 'lr':
  def limb(a,b):return local(side+a,side+b)
  thigh=pitch(limb('tibia','femur'))
  shin=pitch(limb('foot','tibia'))
  arm=pitch(limb('radius','humerus'))
  fore=limb('wrist','radius')
  upper=limb('radius','humerus')
  bend=np.rad2deg(np.arccos(np.clip(np.sum(fore*upper,1)/np.linalg.norm(fore,axis=1)/np.linalg.norm(upper,axis=1),-1,1)))
  toe=limb('toes','foot')
  foot=np.degrees(np.arctan2(-toe[:,1],toe[:,2]))
  data.extend([thigh,shin-thigh,foot,arm,bend])
 shoulders=local('lhumerus','rhumerus')
 data.extend([np.degrees(np.arctan2(shoulders[:,1],shoulders[:,0])),pitch(-local('head','upperneck'))])
 for side in 'lr':
  arm=limb('radius','humerus')
  data.append(np.degrees(np.arcsin(np.clip(arm[:,0]/np.linalg.norm(arm,axis=1),-1,1))))
 a=np.array(data).T[start:end+1].copy()
 print(a[::9,:9].round(1))
 print('distance',np.linalg.norm(root[end]-root[start]))
 # Match the end poses over a short seam, remove heading bias.
 edge=np.linspace(-1,1,len(a))[:,None]
 a-=edge**5*(a[-1]-a[0])*.5
 a[:,:3]-=a[:-1,:3].mean(axis=0)
 a[:,[6,11]]-=16
 a[:,[7,12]]-=a[:-1,[7,12]].mean(axis=0)
 a[:,14:]-=a[:-1,14:].mean(axis=0)
 # Align the run to left heel strike, after closing the loop.
 a=np.roll(a[:-1],0 if walking else -35,axis=0)
 assert np.isfinite(a).all() and np.abs(a).max()<175
 np.savetxt('Walk.inc' if 'walk' in file else 'Run.inc',a,fmt='%.5ff',delimiter=',',newline=',\n')
