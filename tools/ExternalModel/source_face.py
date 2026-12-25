"""Read source face bone targets and bake local motion into face vertex deltas."""
import json,sys,zlib
from pathlib import Path
import numpy as np
import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler

def xyz(x):
    return np.array([getattr(x,k) for k in 'xyz'])
def rot(q):
    x,y,z,w=q
    return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def euler(e):
    def axis(i):
        v=np.zeros(4)
        a=np.deg2rad(e[i])*.5
        v[i]=np.sin(a)
        v[3]=np.cos(a)
        return rot(v)
    return axis(1)@axis(0)@axis(2)
def vec(x):
    return np.array([x[c] for c in 'xyz'])
def bake(src,dest):
    env=UnityPy.load(str(src))
    paths={};bones={};anim={};targets=None;skin=None
    for ob in env.objects:
        if ob.type.name=='MonoBehaviour':
            t=ob.read_typetree()
            if '_eyeTarget' in t:targets=t
        if ob.type.name=='SkinnedMeshRenderer':
            renderer=ob.read()
            if renderer.m_Mesh.read().m_Name in ('M_Face','M_Head'):skin=renderer
        if ob.type.name=='AnimationClip':
            a=ob.read()
            if '_face00_' in a.m_Name:anim[a.m_Name.split('_face00_')[-1]]=a
    mesh=skin.m_Mesh.read()
    h=MeshHandler(mesh);h.process()
    pts=np.array(h.m_Vertices)
    for node in env.objects:
        if node.type.name!='Transform':continue
        tr=node.read()
        name=tr.m_GameObject.read().m_Name
        parent=tr.m_Father.read().m_GameObject.read().m_Name if tr.m_Father.path_id else ''
        r=tr.m_LocalRotation
        bones[name]=(parent,xyz(tr.m_LocalPosition),rot([r.x,r.y,r.z,r.w]),xyz(tr.m_LocalScale))
        path=''
        while tr:
            path=tr.m_GameObject.read().m_Name+('/'+path if path else '')
            paths[zlib.crc32(path.encode())]=name
            tr=tr.m_Father.read() if tr.m_Father.path_id else None
    names=[b.read().m_GameObject.read().m_Name for b in skin.m_Bones]
    bind=np.array([[[getattr(m,f'e{i}{j}') for j in range(4)] for i in range(4)] for m in mesh.m_BindPose])
    rest=dict(zip(names,np.linalg.inv(bind)))
    # Some source parents (notably Mouth_Root) are unweighted.
    for n in names:
        child=n
        while child in bones:
            parent,p,r,s=bones[child]
            if not parent or parent in rest:break
            local=np.eye(4);local[:3,:3]=r@np.diag(s);local[:3,3]=p
            rest[parent]=rest[child]@np.linalg.inv(local)
            child=parent
    def apply(changes):
        done={}
        def world(n):
            if n in done:return done[n]
            parent,_,_,_=bones[n]
            if parent not in rest:return rest[n]
            matrix=np.linalg.inv(rest[parent])@rest[n]
            if n in changes:
                p,r,s=changes[n]
                matrix[:3,3]=p
                matrix[:3,:3]=r@np.diag(s)
            done[n]=world(parent)@matrix
            return done[n]
        m=np.stack([world(n) for n in names])@bind
        blend=np.einsum('ij,ijkl->ikl',np.array(h.m_BoneWeights),m[np.array(h.m_BoneIndices)])
        return np.einsum('ijk,ik->ij',blend[:,:3,:3],pts)+blend[:,:3,3]-pts
    result={}
    if targets:
        for group,choices in [('_eyeTarget',{'close':2,'smile':5,'half':1}),('_mouthTarget',dict(zip('AIUEO',[23,17,16,39,31])))]:
            for label,index in choices.items():
                for side,g in enumerate(targets[group][index]['_faceGroupInfo']):
                    changes={}
                    for t in g['_trsArray']:
                        n=t['_path']
                        if n not in bones:continue
                        parent,p,r,s=bones[n]
                        changes[n]=(p+vec(t['_position']),r@euler(vec(t['_rotation'])),s+vec(t['_scale']) if t['_isValidScaleTransform'] else s)
                    result[(('eye_'+('r','l')[side]+'_') if group=='_eyeTarget' else '')+label]=apply(changes)
    else:
        for key,clip in anim.items():
            prefix,mode=key.split('_',1)
            if prefix=='mouth' and mode not in ('a','i','u','e','o','close'):continue
            if prefix!='mouth' and mode not in ('close','closeSmile','open','half'):continue
            c=clip.m_MuscleClip.m_Clip.data
            if c.m_DenseClip.m_CurveCount or c.m_StreamedClip.curveCount:raise ValueError('Nonconstant face clip')
            data=iter(c.m_ConstantClip.data)
            changes={}
            for b in clip.m_ClipBindingConstant.genericBindings:
                values=[next(data) for _ in range({1:3,2:4,3:3}[b.attribute])]
                if b.path not in paths:continue
                n=paths[b.path]
                change=changes.setdefault(n,list(bones[n][1:]))
                change[b.attribute-1]=rot(values) if b.attribute==2 else np.array(values)
            label=mode.upper() if prefix=='mouth' else 'eye_'+prefix[-1].lower()+'_'+('smile' if mode=='closeSmile' else mode)
            result[label]=apply(changes)
    print(src.name,len(pts),len(anim),[(k,np.round(x[:,1].min()*1000,1).item(),np.round(x[:,1].max()*1000,1).item()) for k,x in result.items() if k in ['A','eye_l_close','eye_l_open','CLOSE']])
    np.savez(dest,xyz=pts,uv=h.m_UV0,**result)
def extract_highlights(bundle,out,inputs=None):
    from PIL import Image
    for obj in UnityPy.load(str(bundle)).objects:
        if obj.type.name!='Material':continue
        slots={name:t.m_Texture for name,t in obj.read().m_SavedProperties.m_TexEnvs}
        if not all(k in slots for k in ['_High0Tex','_High1Tex','_MainTex']):continue
        if inputs is not None:
            parameters=dict(obj.read().m_SavedProperties.m_Colors)
            gains=[]
            for n in range(3):
                slots[f'_High{n}Tex'].read().image.save(inputs/f'Iris{n}.png')
                gains.append(str(parameters[f'_High{n}Param'].a))
            (inputs/'IrisGains.txt').write_text('\n'.join(gains))
        # The source contains grayscale intensity on opaque black. Convert
        # the two specular masks to coverage for the game's cutout pass.
        # High2 is a broad darkening term, not an extra white spot.
        layers=[np.asarray(slots[k].read().image.convert('L'),dtype=float)/255 for k in ['_High0Tex','_High1Tex']]
        alpha=1-(1-layers[0])*(1-layers[1])
        name=slots['_MainTex'].read().m_Name
        if not name.endswith('_eye0'):raise ValueError('Unknown iris atlas')
        texture=Image.new('RGBA',alpha.shape[::-1],'white')
        texture.putalpha(Image.fromarray(np.rint(alpha*255).astype('uint8')))
        texture.save(out/(name[:-1]+'hi.png'))
        return
    raise ValueError('No source eye highlight textures')
if __name__=='__main__':
    if sys.argv[1]=='--highlights':extract_highlights(Path(sys.argv[2]),Path(sys.argv[3]))
    else:bake(Path(sys.argv[1]),Path(sys.argv[2]))

