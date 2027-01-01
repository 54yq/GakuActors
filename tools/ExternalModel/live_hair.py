"""Pack source inputs, never light the texture. Run against an extracted character directory."""
from pathlib import Path
import argparse, csv, struct, tempfile, json, math, re
from PIL import Image

def transform_offset(node, offset):
    import numpy as np
    point = np.array([offset[k] for k in 'xyz'])
    seen = {}
    while True:
        if id(node) in seen or len(seen) >= 128:
            raise ValueError('Invalid reflection transform hierarchy')
        seen[id(node)] = node
        scale, rot, pos = node.m_LocalScale, node.m_LocalRotation, node.m_LocalPosition
        point = point * [scale.x, scale.y, scale.z]
        q = np.array([rot.x, rot.y, rot.z])
        point += 2 * np.cross(q, np.cross(q, point) + rot.w * point)
        point += [pos.x, pos.y, pos.z]
        if not node.m_Father.path_id:
            return tuple(map(float, point))
        node = node.m_Father.read()


def hair_slot(name):
    if name.casefold().startswith('hairdetail_'):
        return 'backHair'
    # Keep the three GLH1 tables. Only numbered segments of known hair
    # families qualify, never hair ornaments or arbitrary suffixes.
    base = re.sub(r'[_-]?[0-9]+$', '', name.casefold())
    return {'fronthair': 'frontHair', 'sidehair': 'sideHair',
            'backhair': 'backHair', 'backlonghair': 'backHair',
            'hairnape': 'backHair', 'innerhair': 'backHair', 'backhead': 'backHair',
            'pony': 'backHair', 'frontside': 'sideHair'}.get(base)


def controller_center(bundles, mesh_ids, radius):
    import UnityPy
    paths = sorted(p for p in bundles.iterdir() if p.suffix.lower() in ('.unity3d','.bundle'))
    env = UnityPy.load(*map(str, paths))
    owners = {obj.assets_file.name for obj in env.objects
              if obj.type.name == 'SkinnedMeshRenderer' and obj.read().m_Mesh.path_id in mesh_ids}
    matches = []
    for obj in env.objects:
        if obj.type.name != 'MonoBehaviour' or obj.assets_file.name not in owners:
            continue
        script = obj.read().m_Script
        if not script.path_id or script.read().m_ClassName != 'AngelRingController':
            continue
        data = obj.read_typetree()
        ref = data['baseObject']
        if (not data['m_Enabled'] or ref['m_FileID'] != 0 or
                not math.isclose(data['sphereRadius'], radius, rel_tol=1e-5)):
            continue
        base = obj.assets_file.objects[ref['m_PathID']].read()
        matches.append(transform_offset(base.m_Component[0].component.read(), data['offset']))
    if len(matches) != 1:
        raise ValueError('Expected one matching hair reflection controller')
    return matches[0]


def reflection_center(center, radius, meshes, read_controller):
    if not (math.isfinite(radius) and radius > 0 and all(map(math.isfinite, center))):
        raise ValueError('Invalid reflection sphere')
    # Only consult the original controller when the entire sphere is
    # more than a radius above the hair. Preserve normal material values.
    top = max(row[5] for key in ('frontHair', 'backHair') for row in meshes[key])
    if center[1] <= top + 2 * radius:
        return center
    resolved = read_controller()
    if not all(map(math.isfinite, resolved)) or resolved[1] > top + 2 * radius:
        raise ValueError('Invalid reflection controller center')
    return resolved


def asset_key(obj):
    # Unity path IDs are local to one serialized file.
    return obj.assets_file, obj.path_id


def reflection_meshes(env, meshes, ring_materials):
    """Match the fitted FBX renderers, including real strands attached to accessories."""
    from scsp_materials import hair_container, source_renderers
    prefabs = {ref.assetsfile for path, ref in env.container.items()
               if path.casefold().endswith('.prefab')}
    hair = {ref.assetsfile for path, ref in env.container.items() if hair_container(path, 'prefab')}
    primary, extra = {}, set()
    if hair:
        for obj in source_renderers(env):
            if obj.assets_file not in prefabs:
                continue
            skin = obj.read()
            if not skin.m_Mesh.path_id:
                continue
            key = asset_key(skin.m_Mesh.deref())
            if key not in meshes:
                continue
            refs = skin.m_Materials[:len(meshes[key].m_SubMeshes)]
            bound = {asset_key(ref.deref()) for ref in refs if ref.path_id}
            if obj.assets_file in hair:
                primary.setdefault(key, set()).update(bound)
            elif bound and bound <= ring_materials and all(ref.path_id for ref in refs):
                extra.add(key)

    # Keep the single-hairstyle guard for base meshes. A second prefab may
    # contribute its own backHair with the same name but different UVs.
    segments = set()
    for key, mesh in meshes.items():
        if hair and key not in primary:
            continue
        segment = mesh.m_Name.split('(')[0].casefold()
        slot = hair_slot(segment)
        if not slot and primary.get(key, set()) & ring_materials:
            slot = 'backHair'  # HairDetail_ in the exported FBX
        if not slot:
            continue
        if segment in segments:
            raise ValueError('Use a single hairstyle per bundle directory')
        segments.add(segment)
        yield slot, mesh, True
    if primary:
        for key, mesh in meshes.items():
            if key in extra and key not in primary:
                yield hair_slot(mesh.m_Name.split('(')[0]) or 'backHair', mesh, False


def extract_scsp(bundles, dest, color, highlight=None):
    import UnityPy
    from UnityPy.helpers.MeshHelper import MeshHandler
    meshes,materials,cubes,colors={},{},{},set()
    eyes,high_ids={},set()
    front_ids = set()
    candidates_by_mesh, ring_materials = {}, {}
    paths = sorted(p for p in bundles.iterdir() if p.suffix.lower() in ('.unity3d','.bundle'))
    env = UnityPy.load(*map(str, paths))
    for obj in env.objects:
        if obj.type.name=='Material':
            mat=obj.read()
            if highlight and mat.m_Name in ('M_eye_L','M_eye_R'):
                refs={k:v.m_Texture.path_id for k,v in mat.m_SavedProperties.m_TexEnvs}
                eyes.setdefault(refs['_HighLightTex'],{})[mat.m_Name]=dict(mat.m_SavedProperties.m_Floats)['_HighlightLightInfluence']
            refs={k:v.m_Texture.path_id for k,v in mat.m_SavedProperties.m_TexEnvs}
            diffuse = refs.get('_MainTex') or refs.get('_BaseTex')
            if diffuse and refs.get('_AngelRingTex'):
                if mat.m_Name.casefold().startswith('m_hair_'):
                    ring_materials[asset_key(obj)] = diffuse
                materials.setdefault(diffuse, []).append((refs['_AngelRingTex'],obj.read_typetree()))
        elif obj.type.name=='Texture2D':
            name=obj.read().m_Name.casefold()
            if name==color.stem.casefold():
                colors.add(obj.path_id)
            if highlight and name==highlight.stem.casefold():
                high_ids.add(obj.path_id)
        elif obj.type.name=='Cubemap':
            cube=obj.read()
            if cube.m_Width==128 and cube.m_MipCount==8 and cube.m_TextureFormat==10:
                cubes[obj.path_id]=bytes(cube.get_image_data())
        elif obj.type.name=='Mesh':
            mesh=obj.read()
            if len(mesh.m_VertexData.m_Channels)<3 or mesh.m_VertexData.m_Channels[2].dimension!=4:
                continue
            candidates_by_mesh[asset_key(obj)] = mesh
    # Wait for the active colour and all external references before deciding
    # which renderers share this hairstyle's reflection tables.
    active = {key for key, diffuse in ring_materials.items() if diffuse in colors}
    for name, mesh, primary in reflection_meshes(env, candidates_by_mesh, active):
        if primary and name == 'frontHair':
            front_ids.add(mesh.object_reader.path_id)
        h=MeshHandler(mesh)
        h.process()
        # Only a genuinely absent TEXCOORD1 uses the zero vector.
        # Reject incomplete streams rather than copying albedo UVs.
        if h.m_UV1 is None and mesh.m_VertexData.m_Channels[5].dimension==0:
            h.m_UV1=[(0.,0.)]*len(h.m_Vertices)
        if not len(h.m_UV0)==len(h.m_UV1)==len(h.m_Vertices): raise ValueError(mesh.m_Name)
        rows = meshes.setdefault(name, [])
        if len(rows) + len(h.m_Vertices) > 60000:
            raise ValueError('Hair source too large')
        rows.extend(list(a[:2])+list(b[:2])+list(c[:3]) for a,b,c in
                    zip(h.m_UV0,h.m_UV1,h.m_Vertices))
    candidates = [pair for key in colors.intersection(materials) for pair in materials[key]]
    if not candidates:
        raise ValueError(f'发型贴图 {color.stem} 没有对应的反光材质')
    def signature(pair):
        props = pair[1]['m_SavedProperties']
        floats = dict(props['m_Floats'])
        return (pair[0], *(floats[k] for k in ('_Radius','_AngelRingNoiseScale','_AngelRingNoiseOffset')),
                dict(props['m_Colors'])['_CenterPos'])
    ring,material = candidates[0]
    if any(signature(pair) != signature(candidates[0]) for pair in candidates[1:]):
        raise ValueError(f'发型贴图 {color.stem} 对应多个不同的反光材质')
    (dest/'ring.dxt').write_bytes(cubes[ring])
    if highlight:
        key,=high_ids.intersection(eyes)
        if len(eyes[key])!=2 or len(set(eyes[key].values()))!=1:
            raise ValueError("Expected matching source eye highlight coefficients")
        (dest/'Influence.txt').write_text(str(eyes[key]['M_eye_L']),encoding='ascii')
    if not meshes.get('frontHair') or not meshes.get('backHair'):
        raise ValueError('Missing primary SCSP hair mesh')
    props = material['m_SavedProperties']
    center = dict(props['m_Colors'])['_CenterPos']
    radius = dict(props['m_Floats'])['_Radius']
    xyz = reflection_center(tuple(center[c] for c in 'rgb'), radius, meshes,
                            lambda: controller_center(bundles, front_ids, radius))
    center.update(zip('rgb', xyz))
    (dest/'hair.json').write_text(json.dumps(material,default=str),encoding='utf-8')
    # GLH1 has three fixed slots. Short hairstyles can omit the side mesh.
    meshes.setdefault('sideHair',[])
    for name,rows in meshes.items():
        with (dest/(name+'.csv')).open('w',newline='') as f:
            csv.writer(f).writerows(rows)

def pack(game, source, output, extra=None, bundles=None):
    def plane(file, channel):
        with Image.open(file) as im:
            return im.convert('RGBA').getchannel(channel).resize((256,256)).transpose(
                Image.Transpose.FLIP_TOP_BOTTOM).tobytes()
    def single(pattern):
        files=list(source.glob(pattern))
        if len(files)!=1:
            raise ValueError(f'Expected one {pattern} in {source}')
        return files[0]
    if game=='SCSP' and bundles:
        with tempfile.TemporaryDirectory(dir=output.parent) as directory:
            extract_scsp(bundles,Path(directory),single('*_hair_*_col.png'))
            return pack(game,source,output,Path(directory))
    data=bytearray(b'GLH1'+game.encode('ascii').ljust(4,b' '))
    if game=='SCSP':
        if not extra:
            raise ValueError('SCSP requires the original material, cubemap and mesh UVs')
        material=json.loads((extra/'hair.json').read_text('utf-8'))['m_SavedProperties']
        floats=dict(material['m_Floats'])
        colors=dict(material['m_Colors'])
        center=colors['_CenterPos']
        data.extend(struct.pack('<6f',floats['_Radius'],floats['_AngelRingNoiseScale'],
            floats['_AngelRingNoiseOffset'],*(center[c] for c in 'rgb')))
        raw=(extra/'ring.dxt').read_bytes()
        if len(raw)!=6*10936:
            raise ValueError('Expected six original 128x128 DXT1 faces, eight mip levels')
        for face in range(6):
            buf=raw[face*10936:][:8192]
            data.extend(Image.frombytes('RGBA',(128,128),buf,'bcn',(1,)).getchannel('R').tobytes())
        data.extend(plane(single('*_hair_*_Rnoise.png'),'R'))
        data.extend(plane(single('Hair_RingMask.png'),'A'))
        for name in ('frontHair','sideHair','backHair'):
            with (extra/(name+'.csv')).open() as stream:
                rows=list(csv.reader(stream))
            data.extend(struct.pack('<I',len(rows)))
            for row in rows:
                data.extend(struct.pack('<7f',*map(float,row)))
    else:
        pattern,ch={'MLTD':('*_hairh.png','A'),'CGSS':('tx_chr*_spec.png','G'),
                    'UMA':('*_hair_ctrl.png','B')}[game]
        if game=='CGSS':
            files=[p for p in source.glob(pattern) if '_obj_' not in p.name]
            if len(files)!=1:
                raise ValueError('Expected a unique character specular map')
            file=files[0]
        else:
            file=single(pattern)
        data.extend(plane(file,ch))
    with output.open('xb') as dst:
        dst.write(data)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('game',choices=('SCSP','MLTD','CGSS','UMA'))
    p.add_argument('source',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--extra',type=Path)
    p.add_argument('--bundles',type=Path)
    pack(**vars(p.parse_args()))


