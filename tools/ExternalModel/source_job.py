"""Export trusted local Unity model jobs to Actors FBX without Blender."""
import argparse
import json
import re
import shutil
import tempfile
from pathlib import Path

import numpy as np
import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler
from source_face import bake
from source_skin import resolve_skin


def clean(s):
    if not re.fullmatch(r'[\w .()+-]+', s) or s in ('.', '..'):
        raise ValueError('Invalid asset name ' + s)
    return s


def array(key, values):
    a = np.asarray(values).ravel()
    if not np.isfinite(a).all():
        raise ValueError(key)
    return f'{key}: *{len(a)} {{\n a: ' + ','.join(map(str,a.tolist())) + '\n}\n'


def channels(shapes):
    keys = {k.lower(): v for k,v in shapes.items()}
    for key, value in shapes.items():
        yield ('SourcePose_A' if key=='A' and 'eye_l_half' in keys else key), value
    if 'eye_l_half' in keys:
        blended = {6:.22,7:.27,10:.30,13:.70}
        partial = {i:np.zeros_like(keys['eye_l_half']) for i in blended}
        for side in 'lr':
            shut = keys['eye_'+side+'_close']
            half = keys['eye_'+side+'_half']
            valid = (np.linalg.norm(shut,axis=1)<.055)&(np.linalg.norm(half,axis=1)<.055)
            y = shut[valid,1]
            fraction = np.clip(half[valid,1]@y/max(y@y,1e-9),.05,.9)
            mid = shut*.5
            mid[valid] += (half-fraction*shut)[valid]*min(.5/fraction,.5/(1-fraction))
            yield 'mid_eye_'+side+'_close',mid
            for i,t in blended.items():
                partial[i] += shut*t
                partial[i][valid] += (half-fraction*shut)[valid]*min(t/fraction,(1-t)/(1-fraction))
        for i,value in partial.items():
            yield f'eye_{i:03}',value
    elif 'e_metoji_l' in keys and 'e_metoji_r' in keys:
        closed = keys['e_metoji_l']+keys['e_metoji_r']
        if 'eye_003' not in keys:
            yield 'eye_003',closed
        for i,t in [(6,.22),(7,.27),(10,.30),(13,.70)]:
            yield f'eye_{i:03}',closed*t
    for i, a, b in [(1,'sad','hati'),(2,'up','agari'),(3,'serious','v'),(4,'down','v'),(5,'sad','hati'),(6,'serious','v'),(7,'up','odoroki'),(9,'sad','hati'),
                    (13,'up','agari'),(14,'down','v')]:
        parts = [keys[k] for side in 'lr' for k in ('eyebrow_'+side+'_'+a,'b_'+b+'_'+side) if k in keys]
        if parts:
            yield f'brow_{i:03}',sum(parts)*.62
    for vowel, slots in {'a':[1,3,9,11,13,17,26,28,29], 'i':[2,5,6,14,16,31,33], 'e':[4,12,22]}.items():
        value = keys.get(vowel, keys.get('m_'+vowel))
        if value is not None:
            for i in slots:
                yield f'mouth_{i:03}', value
    for side, index in [('l',4),('r',5)]:
        blink = keys.get('eye_'+side+'_close',keys.get('e_metoji_'+side))
        if blink is not None:
            yield f'eye_{index:03}', blink
            yield f'eye_{index+7:03}', keys.get('eye_'+side+'_smile',blink)


def combined_head_hair(p, faces, shapes, base):
    """Separate hair from a combined face atlas without flooding facial skin."""
    bones = [i for i, (name, _, _) in enumerate(p['b']) if 'hair' in name.lower()]
    # A nominal 10% skin anchor can round above 0.1. Keep this threshold
    # for real locks and check the expression island before assigning a shader.
    seeds = (np.isin(p['i'], bones) & (np.asarray(p['w']) > .1)).any(1)
    hair = seeds.copy()
    triangles = np.concatenate(faces)
    while True:
        count = hair.sum()
        hair[triangles[hair[triangles].any(1)]] = True
        if hair.sum() == count:
            break

    # Even a stronger hair anchor should not give a whole face the hair
    # shader. Require three independent facial channels on the same island.
    channels = ('A', 'eye_l_smile', 'eye_r_smile')
    if not all(name in shapes for name in channels) or not hair.any():
        return hair
    votes = [np.max(np.abs(np.asarray(shapes[name]) @ base[:3, :3].T), axis=1) > .0002
             for name in channels]
    if not all((mask & hair).sum() >= 3 for mask in votes):
        return hair
    remaining = hair & votes[0]
    while remaining.any():
        island = np.zeros_like(hair)
        island[np.flatnonzero(remaining)[0]] = True
        while True:
            count = island.sum()
            island[triangles[island[triangles].any(1)]] = True
            if island.sum() == count:
                break
        remaining &= ~island
        if (seeds & island).sum() * 8 < island.sum() and all(
                (mask & island).sum() >= 3 for mask in votes):
            hair[island] = False
    return hair


class Writer:
    def __init__(self, stream):
        self.out = stream
        self.links = []
        self.count = 100
        self.bones = {}
        self.parents = {}
        self.stats = {}
        stream.write("""; FBX 7.4.0 project file
FBXHeaderExtension: {
 FBXVersion: 7400
 Creator: "Actors Unity source"
}
GlobalSettings: {
 Version: 1000
 Properties70: {
 P: "UpAxis", "int", "Integer", "",1
 P: "UpAxisSign", "int", "Integer", "",1
 P: "FrontAxis", "int", "Integer", "",2
 P: "FrontAxisSign", "int", "Integer", "",1
 P: "CoordAxis", "int", "Integer", "",0
 P: "CoordAxisSign", "int", "Integer", "",1
 P: "UnitScaleFactor", "double", "Number", "",100
 }
}
Objects: {
""")

    def obj(self, typ, name, kind, body='', parent=None):
        self.count += 1
        i = self.count
        self.out.write(f'{typ}: {i}, "{typ}::{clean(name)}", "{kind}" {{\n{body}\n}}\n')
        if parent is not None:
            self.link(i,parent)
        return i

    def link(self, i, j):
        self.links.append(f'C: "OO",{i},{j}\n')

    def finish(self):
        for name, i in self.bones.items():
            parent = self.parents[name]
            self.link(i,self.bones.get(parent,0))
        self.out.write('}\nConnections: {\n'+''.join(self.links)+'}\n')

    def part(self, name, p, base, textures, shapes):
        xyz = np.asarray(p['v']) @ base[:3,:3].T + base[:3,3]
        faces = p['f']
        if len(faces) != len(textures):
            raise ValueError((name,len(faces),textures))
        # Combined head atlases need a separate hair renderer. Flood only
        # connected triangles seeded by authored hair influences.
        hair_slots = set()
        if name == 'M_Head':
            hair = combined_head_hair(p, faces, shapes, base)
            if 0<hair.mean()<.85:
                split, labels = [], []
                for sub,tex in zip(faces,textures):
                    rows = np.asarray(sub)
                    for strand in (False,True):
                        group = rows[hair[rows[:,0]]==strand]
                        if len(group):
                            if strand:
                                hair_slots.add(len(split))
                            split.append(group)
                            labels.append(tex)
                faces,textures = split,labels
        idx = np.concatenate(faces).astype(int)[:,::-1].copy()
        # Unity normals are already split at the original material seams.
        # Rebuild from incident triangles only for data without valid normals.
        normal = np.zeros_like(xyz)
        a,b,c = xyz[idx].transpose(1,0,2)
        cross = np.cross(b-a,c-a)
        for col in idx.T:
            np.add.at(normal,col,cross)
        if p.get('normals') is not None:
            original = np.asarray(p['normals'])[:,:3] @ np.linalg.inv(base[:3,:3])
            good = np.linalg.norm(original,axis=1)>1e-7
            normal[good] = original[good]
        lengths = np.linalg.norm(normal,axis=1)
        missing = lengths<1e-10
        if missing.any():
            valid = np.flatnonzero(~missing)
            if not valid.size:
                raise ValueError('No surface normals '+name)
            for j in np.flatnonzero(missing):
                nearest = valid[np.argmin(np.sum((xyz[valid]-xyz[j])**2,axis=1))]
                normal[j] = normal[nearest]
        normal /= np.linalg.norm(normal,axis=1)[:,None]
        if name=='M_Head':
            # The combined head export has no custom shading normals.
            # Blend only facial skin, leaving disconnected locks and lids alone.
            x,z = xyz[:,0],xyz[:,2]
            skin = ~hair
            sign = 1 if normal[skin & (z>.025),2].sum()>=0 else -1
            front = sign*normal
            factor = .72*np.clip((z-.005)/.025,0,1)*np.clip((.085-abs(x))/.027,0,1)
            factor *= skin & (front[:,2]>=-.25)
            aim = np.column_stack((x*4.5,front[:,1]*.12,np.ones(len(xyz))))
            aim /= np.linalg.norm(aim,axis=1)[:,None]
            normal += factor[:,None]*(sign*aim-normal)
            normal /= np.linalg.norm(normal,axis=1)[:,None]
        idx[:,2] = -1-idx[:,2]
        uv = np.asarray(p['uv'])[:,:2]
        if name == 'M_Face' and len(faces)>1:
            uv[np.unique(faces[1]),0] *= .25
        model = self.obj('Model', name, 'Mesh', parent=0)
        data = array('Vertices',xyz)+array('PolygonVertexIndex',idx)
        data += 'LayerElementNormal: 0 {\n MappingInformationType: "ByVertice"\n ReferenceInformationType: "Direct"\n'+array('Normals',normal)+'}\n'
        data += 'LayerElementUV: 0 {\n MappingInformationType: "ByVertice"\n ReferenceInformationType: "Direct"\n'+array('UV',uv)+'}\n'
        data += 'LayerElementMaterial: 0 {\n MappingInformationType: "ByPolygon"\n ReferenceInformationType: "IndexToDirect"\n'+array('Materials',np.repeat(np.arange(len(faces)),list(map(len,faces))))+'}\n'
        geo = self.obj('Geometry',name,'Mesh',data,model)
        for slot,tex in enumerate(textures):
            label = 'ActorsHair_'+str(slot) if slot in hair_slots else tex
            mat = self.obj('Material',label,'','ShadingModel: "phong"',model)
            tid = self.obj('Texture',tex,'TextureVideoClip',f'FileName: "{tex}.png"\nRelativeFilename: "{tex}.png"')
            self.links.append(f'C: "OP",{tid},{mat},"DiffuseColor"\n')
        skin = self.obj('Deformer',name,'Skin',parent=geo)
        indices, weights = np.asarray(p['i']), np.asarray(p['w'])
        for j,(bone,parent,bind) in enumerate(p['b']):
            world = base @ np.linalg.inv(bind)
            if bone not in self.bones:
                self.bones[bone] = self.obj('Model',bone,'LimbNode')
                self.parents[bone] = parent
            rows,cols = np.where((indices==j)&(weights>0))
            cluster = self.obj('Deformer',bone,'Cluster',
                array('Indexes',rows)+array('Weights',weights[rows,cols])+
                array('Transform',np.linalg.inv(world).T)+array('TransformLink',world.T),skin)
            self.link(self.bones[bone],cluster)
        used = []
        if name=='teeth' and 'I' in shapes:
            for key in 'AIUEO':
                shapes.setdefault(key,np.zeros_like(xyz))
        if shapes:
            blend = self.obj('Deformer',name,'BlendShape',parent=geo)
            for key,delta in channels(shapes):
                rows = np.flatnonzero(np.any(delta!=0,axis=1))
                if not len(rows):
                    if key.lower() not in ('a','i','u','e','o','mouth_003'):
                        continue
                    rows = np.array([0])
                chan = self.obj('Deformer',key,'BlendShapeChannel',array('FullWeights',[100]),blend)
                self.obj('Geometry',key,'Shape',array('Indexes',rows)+array('Vertices',delta[rows]@base[:3,:3].T),chan)
                used.append(key)
        self.stats[name] = dict(vertices=len(xyz),triangles=len(idx),textures=textures,channels=used)


def unity_parent(tr, panel_ids):
    link = tr.m_Father
    if not link.path_id:
        return ''
    parent = link.read()
    direct = name = parent.m_GameObject.read().m_Name
    # MLTD can omit a middle skirt pivot from m_Bones while still skinning
    # both its parent panel and its child ribbons. Follow Transform links
    # within the same asset and panel. Bind matrices remain in world space.
    seen = set()
    while panel_ids and not link.file_id and name.casefold().startswith('skirt'):
        if link.path_id in panel_ids:
            return name
        if link.path_id in seen:
            raise ValueError('Cyclic skirt hierarchy')
        seen.add(link.path_id)
        link = parent.m_Father
        if not link.path_id or link.file_id:
            break
        parent = link.read()
        name = parent.m_GameObject.read().m_Name
    return direct


def unity_parts(job, writer, out, game):
    from scsp_materials import renderer_name, source_renderers
    inputs = sorted(p for p in (job/'source').iterdir() if p.is_file())
    if any(p.name.startswith('ch_') for p in inputs):
        inputs = [p for p in inputs if not p.name.startswith('ca_')]
    env = UnityPy.load(*map(str,inputs))
    for obj in source_renderers(env):
        skin = obj.read()
        mesh = skin.m_Mesh.read()
        name = mesh.m_Name.split('(')[0]
        mats = [m.read() for m in skin.m_Materials]
        if name.startswith('ca_') or mats[0].m_Name == 'Lit' or name in ('RoomShoes','face_close','mouth_hole','eye_hole_L','eye_hole_R','eyelashOP_L','eyelashOP_R'):
            continue
        # Untextured shadow proxies are not visible clothing surfaces.
        if name.casefold().endswith('_shadow') and all(
                not any(v.m_Texture.path_id for _,v in mat.m_SavedProperties.m_TexEnvs)
                for mat in mats):
            continue
        textures = []
        for mat in mats[:len(mesh.m_SubMeshes)]:
            slots = {k:v.m_Texture for k,v in mat.m_SavedProperties.m_TexEnvs if v.m_Texture.path_id}
            diffuse = slots.get('_MainTex') or slots.get('_BaseTex')
            if not diffuse:
                raise ValueError(f'网格 {name} 的材质 {mat.m_Name} 缺少主贴图（_MainTex / _BaseTex）')
            tex = diffuse.read()
            t = clean(tex.m_Name)
            if name.startswith('eyesclera_'):
                iris = slots['_IrisTex'].read().m_Name
                t = clean(iris.removesuffix('_col')+'_composite')
                textures.append(t)
                source = single(job/'media','*eye_composite.png')
                if source.stem not in (t,'eye_composite'):
                    raise ValueError('Mismatched eye material')
                shutil.copyfile(source,out/(t+'.png'))
                continue
            textures.append(t)
            if not (out/(t+'.png')).exists():
                tex.image.save(out/(t+'.png'))
        h = MeshHandler(mesh)
        h.process()
        bones = []
        panel_ids = {b.path_id for b in skin.m_Bones if not b.file_id} if game == 'MLTD' else set()
        for bone,m in zip(skin.m_Bones,mesh.m_BindPose):
            tr = bone.read()
            parent = unity_parent(tr, panel_ids)
            bones.append((tr.m_GameObject.read().m_Name,parent,[[getattr(m,f'e{i}{j}') for j in range(4)] for i in range(4)]))
        indices, weights = resolve_skin(h, len(bones), name)
        if game == 'SCSP':
            from source_skin import restore_scsp_arms
            restore_scsp_arms(bones, skin.m_Bones, writer.bones)
        shapes = {}
        for channel in mesh.m_Shapes.channels:
            frame = mesh.m_Shapes.shapes[channel.frameIndex+channel.frameCount-1]
            delta = np.zeros((len(h.m_Vertices),3))
            for v in mesh.m_Shapes.vertices[frame.firstVertex:frame.firstVertex+frame.vertexCount]:
                delta[v.index] = [v.vertex.x,v.vertex.y,v.vertex.z]
            shapes[channel.name.split('.')[-1]] = delta
        if name.startswith('eyesclera_'):
            move = np.zeros((len(h.m_Vertices),3))
            move[:,2] = -.045*np.ptp(np.asarray(h.m_Vertices)[:,0])
            for kind in ('close','smile'):
                shapes['eye_'+name[-1]+'_'+kind] = move
        p = dict(v=h.m_Vertices,normals=h.m_Normals,uv=h.m_UV0,b=bones,i=indices,w=weights,f=list(h.get_triangles()))
        label = renderer_name(name, mats[:len(mesh.m_SubMeshes)]) if game == 'SCSP' else name
        writer.part(label,p,np.eye(4),textures,shapes)


def single(folder, pattern):
    files = list(folder.glob(pattern))
    if len(files)!=1:
        raise ValueError((folder,pattern,len(files)))
    return files[0]


def extracted_parts(job, game, writer, out, face):
    parts = json.loads((job/'parts.json').read_text('utf-8-sig'))
    uma = game=='UMA'
    media = job/'media'
    anchor = np.linalg.inv(next(m for n,_,m in parts['M_Body']['b'] if n=='Neck'))
    if uma:
        from uma_parts import roles, batches
        meshes = roles(parts)
    else:
        meshes = {'M_Body':'M_Body', 'M_Head':'M_Head'}
    for name, role in meshes.items():
        p = parts[name]
        shapes = {}
        if name in ('M_Face','M_Head') and face:
            with tempfile.TemporaryDirectory(dir=out) as work:
                dest = Path(work)/'clips.npz'
                bake(face,dest)
                with np.load(dest) as bank:
                    np.testing.assert_allclose(bank['xyz'],p['v'],atol=1e-6)
                    np.testing.assert_allclose(bank['uv'],p['uv'],atol=1e-6)
                    shapes = {k:bank[k] for k in bank.files if k not in ('xyz','uv')}
            for vowel in 'AIUEO':
                delta = shapes[vowel]
                delta[np.linalg.norm(delta,axis=1)>.055] = [0,0,-.09 if uma else -.025]
        if name in ('M_Head','M_Mayu'):
            bones = [i for i,(bone,_,_) in enumerate(p['b']) if bone.lower().startswith('eyebrow_')]
            weights = (np.isin(p['i'],bones)*np.asarray(p['w'])).sum(1)
            if np.any(weights>0):
                x = np.abs(np.asarray(p['v'])[:,0])
                active = x[weights>0]
                t = (x-active.min())/max(.001,np.ptp(active))
                for i,a,b in [(1,3,-2),(2,2,2),(3,-3,2),(4,-2,2),(5,3,-2),(6,-3,2),(7,4,4),(9,3,-2),(13,4,4),(14,-3,-3)]:
                    delta = np.zeros_like(np.asarray(p['v'],float))
                    delta[:,1] = weights*.001*(a+(b-a)*t)
                    shapes[f'brow_{i:03}'] = delta
        if uma:
            patterns = {'M_Body':['bdy*_diff'],'M_Face':['chr*_face_diff','chr*_eye0'],'M_Tail':['tail*_diff'],
                        'M_Mayu':['chr*_face_diff'],'M_Hair':['chr*_hair_diff']}[role]
            paths = [single(media,'tex_'+key+'.png') for key in patterns]
            p = dict(p, f=batches(p, role))
            if len(paths)==1:
                paths *= len(p['f'])
        else:
            paths = []
            for m in p['m']:
                path = media/(clean(m).replace('mt_','tx_').replace('_mayu','')+'.png')
                if not path.exists():
                    path = single(media,'tx_body*_hq.png' if name=='M_Body' else 'tx_chr*_[0-9]_hq.png')
                paths.append(path)
        for path in paths:
            shutil.copyfile(path,out/path.name)
            if path.stem.endswith('_diff'):
                shade = path.with_name(path.stem[:-5]+'_shad_c.png')
                if shade.is_file():
                    shutil.copyfile(shade,out/(path.stem+'.shade.png'))
        base = np.eye(4) if role=='M_Body' else anchor
        if name=='M_Tail':
            base = np.linalg.inv(next(m for n,_,m in parts['M_Body']['b'] if n=='Hip'))
        writer.part(name,p,base,[x.stem for x in paths],shapes)


def convert(job, out, game, face=None):
    if game not in ('CGSS','UMA','MLTD','SCSP'):
        raise ValueError(game)
    out.mkdir(parents=True,exist_ok=False)
    # Publish only a complete file. Leave failed jobs isolated for diagnosis.
    draft = out/(game+'.fbx.partial')
    with draft.open('x',encoding='utf8') as f:
        writer = Writer(f)
        if game in ('MLTD','SCSP'):
            unity_parts(job,writer,out,game)
        else:
            if not face and (job/'source-unity').is_dir():
                face = single(job/'source-unity','pfb_chr*' if game=='UMA' else '3d_chara_head*')
            extracted_parts(job,game,writer,out,face)
        if not any('mouth_003' in p['channels'] for p in writer.stats.values()):
            raise ValueError('Missing source vowels. Supply the matching readable head bundle.')
        if not writer.stats:
            raise ValueError('No renderers')
        writer.finish()
    for t in out.glob('*_eyel.png'):
        highlight = job/'media'/(t.stem[:-1]+'h.png')
        if highlight.is_file():
            shutil.copyfile(highlight,out/highlight.name)
    (out/'source-report.json').write_text(json.dumps(writer.stats,indent=2),encoding='utf8')
    draft.rename(out/(game+'.fbx'))


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game',choices=['MLTD','SCSP','CGSS','UMA'])
    parser.add_argument('job',type=Path)
    parser.add_argument('out',type=Path)
    parser.add_argument('--face',type=Path)
    args = parser.parse_args()
    convert(args.job,args.out,args.game,args.face)
