"""Register the Infinite-Realities head (three.js GLB) to the Ranger rig."""
import json
from pathlib import Path
import struct
import numpy as np
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter, map_coordinates

def transfer(points, path):
    raw=Path(path).read_bytes()
    end=20+struct.unpack_from('<I',raw,12)[0]
    doc=json.loads(raw[20:end])
    def read(index,dtype):
        a=doc['accessors'][index]
        view=doc['bufferViews'][a['bufferView']]
        off=end+8+view.get('byteOffset',0)+a.get('byteOffset',0)
        return np.frombuffer(raw,dtype,offset=off,count=a['count']*(3 if dtype=='<f' else 1)).reshape(-1,3)
    mesh=doc['meshes'][0]['primitives'][0]
    scan=read(mesh['attributes']['POSITION'],'<f').astype(float)
    assert scan.shape==(9279,3)
    # Orthographic depth raster. Retain the outermost layer at the nostrils.
    depth=np.zeros((900,800))
    scan[:,:2]=scan[:,:2]*200+[400,160]
    for tri in scan[read(mesh['indices'],'<u2')]:
        if tri[:,2].max()<1: continue
        x0,y0=np.maximum(0,np.floor(tri[:,:2].min(0)).astype(int))
        x1,y1=np.minimum([800,900],np.ceil(tri[:,:2].max(0)).astype(int)+1)
        if x1<=x0 or y1<=y0: continue
        (x,y,z),a,b=tri[0],tri[1]-tri[0],tri[2]-tri[0]
        det=a[0]*b[1]-a[1]*b[0]
        if abs(det)<1e-8: continue
        j,i=np.ogrid[y0:y1,x0:x1]
        u=((i-x)*b[1]-(j-y)*b[0])/det
        v=((j-y)*a[0]-(i-x)*a[1])/det
        block=depth[y0:y1,x0:x1]
        np.maximum(block,z+a[2]*u+b[2]*v,out=block,where=(u>=0)&(v>=0)&(u+v<=1))
    # Piecewise scale between chin, mouth, subnasale, tip, eyes and forehead.
    x,y,z=points.T
    sy=PchipInterpolator([1.54,1.579,1.603,1.615,1.651,1.706],
                         [-.25,.36,.83,1.10,1.83,2.95])(y.clip(1.54,1.72))
    sx=x/.048-.064
    sample=map_coordinates(gaussian_filter(depth,4),[sy*200+160,sx*200+400],order=1)
    target=.144+.048*(sample-2.)+.007*(sy-1.6)
    def ramp(v):
        t=v.clip(0,1)
        return t*t*(3-2*t)
    mask=ramp((.069-abs(x))/.024)*ramp((z-.098)/.033)*ramp((1.721-y)/.024)*ramp((y-1.547)/.025)
    for cx,cy,w,h in [(.033,1.651,.023,.011),(0,1.579,.031,.009),(.009,1.605,.009,.005)]:
        mask*=ramp((np.hypot((abs(x)-cx)/w,(y-cy)/h)-.88)/.67)
    mask*=ramp((sample-1.18)/.35)
    mask*=.25+.75*ramp((np.hypot(x/.015,(y-1.613)/.012)-.92)/.72)
    delta=mask*.008*np.tanh((target-z)/.009)
    assert np.isfinite(delta).all() and np.count_nonzero(abs(delta)>.001)>300

    # Smooth the displacement field in millimetres across mask boundaries.
    # Do not blur the actual eyelids, lips or original skin topology.
    keep=(z>.09)&(abs(x)<.08)&(y>1.53)&(y<1.735)
    coords=np.array([(y[keep]-1.53)*1000,(x[keep]+.08)*1000])
    def splat(values):
        grid=np.zeros((207,162))
        np.add.at(grid,tuple(np.rint(coords).astype(int)),values)
        return gaussian_filter(grid,4.6)
    field=splat(delta[keep])/np.maximum(splat(1.),1e-8)
    # Eyebrow cards have independent morphs and must stay above the skin.
    brow=ramp((abs(y-1.668)-.006)/.012)*.98+.02
    shift=.58*map_coordinates(field,coords,order=1)*ramp(mask[keep]*2.2)*brow[keep]
    points[keep,2]+=shift
    print('Scan fit, vertices moved > 1mm:',np.count_nonzero(abs(shift)>.001))
