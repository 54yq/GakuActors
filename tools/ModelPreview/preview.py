"""Read only the selected SCSP source sections. No Unity editor or FBX export."""
import base64
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def write_mesh(job, stream, paths=None, texture_base=0):
    import numpy as np
    import UnityPy
    from PIL import Image
    from UnityPy.helpers.MeshHelper import MeshHandler

    if paths is None:
        paths = sorted((job / 'source').glob('*.bundle'))
    env = UnityPy.load(*(f.read_bytes() for f in paths))
    skip = {'RoomShoes','face_close','mouth_hole','eye_hole_L','eye_hole_R','eyelashOP_L','eyelashOP_R'}
    textures = {}
    sections = 0
    corners = 0
    for obj in env.objects:
        if obj.type.name != 'SkinnedMeshRenderer':
            continue
        skin = obj.read()
        mesh = skin.m_Mesh.read()
        name = mesh.m_Name.partition('(')[0]
        if name in skip or name.startswith('ca_') or name.lower().endswith('_shadow'):
            continue
        handler = MeshHandler(mesh)
        handler.process()
        pos = np.asarray(handler.m_Vertices, dtype='<f4')
        uv = np.asarray(handler.m_UV0, dtype='<f4')
        normals = np.asarray(handler.m_Normals, dtype='<f4')
        if normals.ndim != 2 or len(normals) != len(pos):
            normals = np.zeros_like(pos)
            normals[:,2] = 1
        vertices = np.column_stack((pos[:,:3],normals[:,:3],uv[:,:2])).astype('<f4')
        # SCSP source meshes already face positive Z in the card renderer.
        for index, triangles in enumerate(handler.get_triangles()):
            if not len(triangles):
                continue
            mat = skin.m_Materials[index].read()
            if mat.m_Name == 'Lit':
                continue
            slots = {k:v.m_Texture for k,v in mat.m_SavedProperties.m_TexEnvs if v.m_Texture.path_id}
            ref = slots.get('_MainTex') or slots.get('_BaseTex')
            if not ref:
                raise ValueError('缺少贴图 '+name)
            iris = name.startswith('eyesclera_')
            key = 'eye' if iris else (ref.deref().assets_file.name,ref.path_id)
            if key not in textures:
                tex = Image.open(next((job/'media').glob('*eye_composite.png'))) if iris else ref.read().image
                tex.thumbnail((1024,1024), Image.Resampling.BILINEAR)
                tex = tex.convert('RGBA')
                textures[key] = texture_base+len(textures)+1
                stream.write(struct.pack('<IIII',1,textures[key],*tex.size))
                stream.write(tex.tobytes('raw','BGRA'))
            ids = np.asarray(triangles,dtype=np.int32).reshape(-1)
            corners += len(ids)
            if corners > 1500000 or ids.min()<0 or ids.max()>=len(pos):
                raise ValueError('预览网格越界')
            stream.write(struct.pack('<IIII',2,textures[key],len(ids),0))
            stream.write(vertices[ids].tobytes())
            sections += 1
    if not sections:
        raise ValueError('没有可见网格')
    if not texture_base:
        stream.write(bytes(16))
    return sections, corners


def render(library, req):
    sys.path.insert(0,str(library.parent/'Import/tools/ExternalModel'))
    import wardrobe
    renderer = Path(__file__).with_name('GakuActors.Preview.exe')
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='actors-render-',dir=work) as tmp:
        out = Path(tmp)
        job = out/'job'
        wardrobe.assemble(library, req['actor'], req['parts'], job, req.get('cross', False))
        with (out/'scene.bin').open('xb') as f:
            parts, corners = write_mesh(job,f)
        subprocess.run([renderer,out],check=True,timeout=40,creationflags=subprocess.CREATE_NO_WINDOW)
        return dict(parts=parts,corners=corners,frames=[
            base64.b64encode((out/f'{i}.png').read_bytes()).decode('ascii') for i in range(16)])


if __name__ == '__main__':
    try:
        print(json.dumps(render(Path(sys.argv[1]),json.loads(sys.argv[2]))))
    except Exception as exc:
        msg = str(exc) if isinstance(exc,ValueError) else '预览未完成，请检查部件资源与组件版本'
        print(json.dumps({'error':msg}))
        sys.exit(1)
