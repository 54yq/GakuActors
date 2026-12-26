"""Run as an MMDBridge 1.3 export script in the isolated MMD copy."""
import mmdbridge as mb
import json
import os
import struct
import traceback
def save_mesh():
    folder=os.path.join(mb.get_base_path(),'out')
    n=mb.get_frame_number()
    info=os.path.join(folder,str(n)+'.json')
    if not 0<=n<=9 or os.path.isfile(info):return
    try:
        draws=[]
        for j in range(mb.get_vertex_buffer_size()):
            nv=mb.get_vertex_size(j)
            nm=mb.get_material_size(j)
            if not 0<nv<=1000000 or not 0<nm<=1024:raise ValueError('Size limit')
            d=dict(buf=j,nv=nv,nm=nm,mats=[])
            draws.append(d)
            tag=os.path.join(folder,f'{n}-{j}')
            with open(tag+'.xyz','wb') as out:
                fmt=struct.Struct('<3f')
                for k in range(nv):out.write(fmt.pack(*mb.get_vertex(j,k)))
            with open(tag+'.idx','wb') as out:
                fmt=struct.Struct('<3i')
                for m in range(nm):
                    nf=mb.get_face_size(j,m)
                    if not 0<=nf<=1000000:raise ValueError('Face limit')
                    d['mats'].append(dict(faces=nf))
                    for k in range(nf):out.write(fmt.pack(*mb.get_face(j,m,k)))
        if draws:
            with open(info,'w',encoding='utf8') as out:json.dump(dict(n=n,draws=draws),out,allow_nan=False)
    except Exception:
        with open(os.path.join(folder,'failure.txt'),'w',encoding='utf8') as f:f.write(traceback.format_exc())
save_mesh()
