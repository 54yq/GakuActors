"""On-demand preview of a selection. Only the viewer survives preparation."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def write_wear(library, req, out, stream):
    card = req['card']
    if not card or Path(card).name != card or ':' in card:
        raise ValueError('请重新选择配饰卡片')
    tool = HERE/'GakuActors.Fit.exe'
    if ('native' in req and tool.is_file()) or req['mask'] & 192:
        if not tool.is_file() and any(req.get('accessory_cards', [])):
            raise ValueError('缺少配件拟合组件')
        if not tool.is_file():
            tool = library.parent/'GakuActors.Convert.exe'
        choice = dict(face=req.get('face_card',''), hair=req.get('hair_card',''),
                      scale=int(req['native'].get('headPermille') or 1000)/1000)
        choice['accessory_cards'] = req.get('accessory_cards') or ['']*4
        choice['dynamicScale'] = req.get('dynamicScale', False)
        (out/'head-choice.json').write_text(json.dumps(choice), encoding='utf8')
    elif not (req['mask'] & 16 and tool.is_file()):
        tool = library.parent/'GakuActors.Convert.exe'
    proc = subprocess.run([tool, '--preview-wear',
                           library/(card+'.json'), (library.parent/'ExternalReference.json' if req.get('whole') else out/'fit.json'),
                           str(int(req['mask']))],
                          stdout=stream, stderr=subprocess.DEVNULL,
                          creationflags=subprocess.CREATE_NO_WINDOW, timeout=50)
    if proc.returncode or not stream.tell():
        raise ValueError('配饰无法适配，请确认来源 FBX 和转换器版本')

    if req['mask'] & 16:
        import neck_fit
        try:
            neck_fit.remember(library.parent/'NeckFit'/'Results', req, out)
        except (OSError, ValueError, KeyError):
            pass


def native(library, req, out, stream, cache=None):
    import numpy as np
    import UnityPy
    from UnityPy.helpers.MeshHelper import MeshHandler
    from model_parts import inventory, cached
    from music_catalog import unmask_bundle

    UnityPy.config.FALLBACK_UNITY_VERSION = '6000.0.77f1'
    game = Path(req['game'])
    if cache is None or cache.get('game') != game:
        _, rows, models, _ = inventory(game)
        assets = {k: rows[v] for k, v in models.items() if k.startswith('mdl_chr_')}
        items_iter = rows.items() if isinstance(rows, dict) else enumerate(rows)
        dep_rows = {i: r for i, r in items_iter if r['name'].startswith('mdl_chr_')}
        if cache is not None:
            cache.update(game=game, assets=assets, dep_rows=dep_rows)
        del rows, models
    else:
        assets = cache['assets']
        dep_rows = cache['dep_rows']
    preset = req['native']
    body = preset.get('body', '')
    head = preset.get('head', '').removeprefix('costume_head_') or body

    def asset(part, code):
        explicit = preset.get(part+'Asset')
        if explicit:
            return explicit
        key = f'mdl_chr_{code}_{part}'
        if part != 'body' and key not in assets and code:
            return 'mdl_chr_'+code.split('-')[0]+'-base-0000_'+part
        return key

    def load(key):
        if key not in assets or not cached(assets[key], True):
            raise ValueError('本机未缓存原生部件 '+key+'，请先在游戏中加载该造型')
        env = UnityPy.Environment()
        seen = set()
        queue = [assets[key]]
        primary_files = None
        missing_dep = None
        while queue:
            row = queue.pop(0)
            name = row['name']
            if name in seen:
                continue
            seen.add(name)
            path = next((p for p in row['paths'] if p.is_file()), None)
            if not path:
                if name != key and missing_dep is None:
                    missing_dep = name
                continue
            before = set(env.files.keys())
            env.load_file(unmask_bundle(path.read_bytes(), name), name=name)
            if primary_files is None:
                primary_files = set()
                for fname in set(env.files.keys()) - before:
                    fobj = env.files[fname]
                    if hasattr(fobj, 'files'):
                        primary_files.update(fobj.files.keys())
                    primary_files.add(fname)
            for dep_idx in row.get('deps', []):
                dep = dep_rows.get(dep_idx)
                if dep and dep['name'] not in seen:
                    queue.append(dep)
        local_mats = {}
        for obj in env.objects:
            if obj.assets_file.name in primary_files and obj.type.name == 'Material':
                m = obj.read()
                local_mats[m.m_Name] = m
        items = []
        for obj in env.objects:
            if obj.assets_file.name not in primary_files:
                continue
            if obj.type.name == 'SkinnedMeshRenderer':
                skin = obj.read()
                items.append((skin, skin.m_Mesh.read()))
            elif obj.type.name == 'MeshRenderer' and key.endswith('_face'):
                skin = obj.read()
                filt = next((c.component for c in skin.m_GameObject.read().m_Component
                             if c.component.type.name == 'MeshFilter'), None)
                if filt:
                    ref = filt.read().m_Mesh
                    mesh = ref.read() if ref.path_id else next(
                        (o.read() for o in env.objects if o.type.name == 'Mesh'
                         and o.read().m_Name == '_CombinedFaceMesh'), None)
                    if mesh is None:
                        mesh = next((o.read() for o in env.objects if o.type.name == 'Mesh'), None)
                    if mesh is not None:
                        items.append((skin, mesh))
        if not items:
            if missing_dep:
                raise ValueError('本机未缓存原生部件依赖 '+missing_dep+'，请先在游戏中加载该造型')
            raise ValueError('缺少预览网格 '+key)
        return items, local_mats

    def bindings(items):
        for skin, mesh in items:
            for bone, mat in zip(getattr(skin, 'm_Bones', []), mesh.m_BindPose):
                if bone.path_id:
                    name = bone.read().m_GameObject.read().m_Name
                    yield name, np.array([[getattr(mat, f'e{i}{j}') for j in range(4)] for i in range(4)])

    def pivot(matrices):
        for name in ('Head', 'Head_Hair'):
            if name in matrices:
                return np.linalg.inv(matrices[name])[:3, 3]
        raise ValueError('原生部件没有头部绑定，无法定位配饰')

    bk, fk, hk = asset('body', body), asset('face', head), asset('hair', head)
    (torso, torso_mats), (face, face_mats), (hair, hair_mats) = load(bk), load(fk), load(hk)
    bones = dict(bindings(torso))
    anchor = pivot(bones)
    hair_anchor = pivot(dict(bindings(hair)))
    actor = lambda key: key.split('-')[0]
    if actor(fk) == actor(bk):
        face_anchor = anchor
    elif actor(fk) == actor(hk):
        face_anchor = hair_anchor
    else:
        face_anchor = pivot(dict(bindings(load(actor(fk)+'-base-0000_hair')[0])))
    scale = int(preset.get('headPermille') or 1000)/1000
    mask = int(req['mask'])
    if mask & 208:
        import neck_fit
        try:
            rows = neck_fit.extract(face, face_anchor)
        except Exception:
            # Optional Unity mesh data must never block the normal preview.
            rows = []
        (out/'neck.json').write_text(json.dumps({'face':fk,'scale':scale,'ring':rows}), encoding='utf8')
        try:
            neck_fit.save(library.parent/'NeckFit', fk, rows)
        except OSError:
            pass
    if mask or cache is not None:
        target = json.loads((library.parent/'ExternalReference.json').read_text('utf8'))
        for name, mat in bones.items():
            if name in target:
                target[name] = mat.T.flatten().tolist()
        (out/'fit.json').write_text(json.dumps(target), encoding='utf8')
    if mask and cache is None:
        write_wear(library, req, out, stream)

    dynamic = req.get('dynamicScale', False)
    if dynamic:
        (out/'pivot.bin').write_bytes(np.asarray(anchor, dtype='<f4').tobytes())
        weights = bytearray()
    textures = {}
    for items, origin, local_mats in ((torso, None, torso_mats), (face, face_anchor, face_mats), (hair, hair_anchor, hair_mats)):
        if (items is face and mask & 64) or (items is hair and mask & 128):
            continue
        if origin is None and mask & 16:
            # Bind poses still come from this torso, but its triangles are
            # replaced wholesale by the same fitted FBX sections as in-game.
            continue
        before = stream.tell()
        for skin, mesh in items:
            handler = MeshHandler(mesh)
            handler.process()
            pos = np.asarray(handler.m_Vertices)[:, :3]
            if dynamic:
                influence = np.full(len(pos), float(origin is not None), dtype='<f4')
            if origin is not None:
                pos = anchor+(pos-origin)*scale
            elif (dynamic or scale != 1) and handler.m_BoneIndices is not None and handler.m_BoneWeights is not None:
                # The native neck follows the actual Head skin influence.
                heads = [i for i, bone in enumerate(skin.m_Bones)
                         if bone.path_id and bone.read().m_GameObject.read().m_Name == 'Head']
                if heads:
                    influence = np.sum(np.isin(handler.m_BoneIndices, heads) *
                                       np.asarray(handler.m_BoneWeights), axis=1)
                    pos = pos + (pos-anchor) * ((scale-1)*influence[:,None])
            uv = np.asarray(handler.m_UV0)[:, :2]
            data = np.column_stack((pos, np.zeros_like(pos), uv)).astype('<f4')
            for triangles, ptr in zip(handler.get_triangles(), skin.m_Materials):
                if not len(triangles) or not ptr.path_id:
                    continue
                try:
                    mat = ptr.read()
                except Exception:
                    continue
                if ptr.file_id != 0 and mat.m_Name in local_mats:
                    mat = local_mats[mat.m_Name]
                if mat.m_Name == 'm_ehl':
                    continue
                ref = next((t.m_Texture for k, t in mat.m_SavedProperties.m_TexEnvs
                            if k == '_BaseMap' and t.m_Texture.path_id), None)
                if not ref:
                    continue
                tkey = (id(items), getattr(mat.assets_file, 'name', ''), ref.file_id, ref.path_id)
                if tkey not in textures:
                    tex = ref.read().image.convert('RGBA')
                    if mat.m_Name in ('m_hir', 'm_bdy', 'm_eye'):
                        tex.putalpha(255)
                    tex.thumbnail((1024, 1024))
                    textures[tkey] = 1000+len(textures)
                    stream.write(struct.pack('<IIII', 1, textures[tkey], *tex.size))
                    stream.write(tex.tobytes('raw', 'BGRA'))
                ids = np.asarray(triangles, dtype=np.int32).reshape(-1)
                if ids.min() < 0 or ids.max() >= len(data):
                    raise ValueError('原生网格索引越界')
                stream.write(struct.pack('<IIII', 2, textures[tkey], len(ids), 0))
                stream.write(data[ids].tobytes())
                if dynamic:
                    weights.extend(np.asarray(influence[ids], dtype='<f4').tobytes())
        if stream.tell() == before:
            raise ValueError('原生部件缺少可用的贴图')
    if dynamic:
        (out/'body.weights').write_bytes(weights)
    stream.write(bytes(16))


def prepare(library, req, out):
    with (out/'scene.bin').open('xb') as stream:
        if req.get('whole'):
            write_wear(library, req, out, stream)
            stream.write(bytes(16))
        elif 'native' in req:
            native(library, req, out, stream)
        else:
            sys.path.insert(0, str(library.parent/'Import/tools/ExternalModel'))
            import wardrobe
            import preview
            wardrobe.assemble(library, req['actor'], req['parts'], out/'job', req.get('cross', False))
            preview.write_mesh(out/'job', stream)


def open_preview(library, req):
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='orbit-', dir=work) as tmp:
        prepare(library, req, Path(tmp))
        viewer = subprocess.Popen([HERE/'GakuActors.Preview.exe', tmp, '--orbit'],
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  creationflags=subprocess.CREATE_NO_WINDOW)
        with viewer.stdout as pipe:
            if pipe.readline().strip() != b'READY':
                raise ValueError('无法打开 3D 窗口，请检查显卡驱动或改用静态预览')


if __name__ == '__main__':
    try:
        open_preview(Path(sys.argv[1]), json.loads(sys.argv[2]))
    except Exception as exc:
        msg = str(exc) if isinstance(exc, ValueError) else '预览失败，请检查本地资源和预览组件'
        print(json.dumps({'error': msg}))
        sys.exit(1)
