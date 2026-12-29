"""Repack the project's CC0 MPFB source as a background character.
Keep the original skin and bind pose, omitting unused face targets and layers.
Offline dependencies: numpy, Node and npm install --no-save meshoptimizer@0.23.0
"""
import json
import subprocess
import numpy as np
from pathlib import Path
import struct

root=Path(__file__).resolve().parents[1]
with (root/'Assets/Player/mpfb.glb').open('rb') as f:
    f.seek(12)
    size,_=struct.unpack('<II',f.read(8))
    src=json.loads(f.read(size))
    size,_=struct.unpack('<II',f.read(8))
    data=f.read(size)
out={key:src[key] for key in ('asset','scenes','scene','nodes','skins','samplers') if key in src}
blob=bytearray()
views={}
def view(i):
    if i in views: return views[i]
    v=src['bufferViews'][i].copy()
    offset=v.get('byteOffset',0)
    v['byteOffset']=len(blob)
    blob.extend(data[offset:offset+v['byteLength']])
    blob.extend(bytes(-len(blob)%4))
    views[i]=len(out.setdefault('bufferViews',[]))
    out['bufferViews'].append(v)
    return views[i]
def add(key,item):
    entries=out.setdefault(key,[])
    entries.append(item)
    return len(entries)-1
def accessor(i):
    a=src['accessors'][i].copy()
    a['bufferView']=view(a['bufferView'])
    return add('accessors',a)
def simplify(primitive,ratio):
    # Collapse edges in bind space. Retain the same vertex subset across
    # every stream, including skin weights and seam-specific UVs.
    def array(i):
        a=src['accessors'][i]
        view=src['bufferViews'][a['bufferView']]
        assert 'byteStride' not in view
        dtype={5121:'u1',5123:'<u2',5126:'<f4'}[a['componentType']]
        n={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']]
        offset=view.get('byteOffset',0)+a.get('byteOffset',0)
        return np.frombuffer(data,dtype,a['count']*n,offset).reshape(-1,n)
    def write(i,values):
        a=src['accessors'][i].copy()
        a.pop('byteOffset',None)
        buf=values.tobytes()
        a['bufferView']=add('bufferViews',dict(buffer=0,byteOffset=len(blob),byteLength=len(buf),
            target=34963 if a['type']=='SCALAR' else 34962))
        blob.extend(buf)
        blob.extend(bytes(-len(blob)%4))
        a['count']=len(values)
        if 'min' in a:
            a.update(min=values.min(axis=0).tolist(),max=values.max(axis=0).tolist())
        return add('accessors',a)
    idx=primitive['indices']
    attrs=primitive['attributes']
    streams=[array(attrs[key]) for key in ('POSITION','NORMAL','TEXCOORD_0')]
    buf=b''.join(a.tobytes() for a in streams)+array(idx).astype('<u4').tobytes()
    result=subprocess.run(['node',str(root/'Tools/simplify_walker.cjs'),str(len(streams[0])),str(ratio)],
                          input=buf,stdout=subprocess.PIPE,check=True)
    subset,indices=np.unique(np.frombuffer(result.stdout,'<u4'),return_inverse=True)
    print(len(array(idx))//3,'->',indices.size//3,'triangles')
    return ({k:write(v,array(v)[subset]) for k,v in attrs.items() if k!='TANGENT'},
            write(idx,indices.astype('<u2')))

for sk in out['skins']:
    sk['inverseBindMatrices']=accessor(sk['inverseBindMatrices'])
for node in out['nodes']:
    if 'mesh' not in node: continue
    idx=node.pop('mesh')
    if idx not in (0,1,2,5):
        node.pop('skin',None)
        continue
    mesh=src['meshes'][idx]
    p=mesh['primitives'][0]
    m=src['materials'][p['material']]
    color=m['pbrMetallicRoughness']['baseColorTexture']['index']
    tex=src['textures'][color].copy()
    image=src['images'][tex['source']].copy()
    image['bufferView']=view(image['bufferView'])
    tex['source']=add('images',image)
    material=add('materials',dict(name=m['name'],pbrMetallicRoughness=dict(
        baseColorTexture=dict(index=add('textures',tex)),metallicFactor=0)))
    attrs,indices=simplify(p,{0:.22,1:.63,2:.15,5:.36}[idx])
    primitive=dict(attributes=attrs,indices=indices,material=material)
    node['mesh']=add('meshes',dict(name=mesh['name'],primitives=[primitive]))
out['buffers']=[dict(byteLength=len(blob))]
header=json.dumps(out,separators=(',',':')).encode()
header+=b' '*(-len(header)%4)
with (root/'Engine/assets/people/Walker.glb').open('wb') as f:
    f.write(struct.pack('<4sIII4s',b'glTF',2,28+len(header)+len(blob),len(header),b'JSON'))
    f.write(header)
    f.write(struct.pack('<I4s',len(blob),b'BIN\0'))
    f.write(blob)
