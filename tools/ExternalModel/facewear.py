"""SCSP static face material overrides, separate from skinned face_ship meshes."""
from pathlib import Path
import json
import re
import sys
import tempfile

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import wardrobe


def material(job, actor, prefab):
    import UnityPy
    # Shared dependencies may carry a second makeup variant for this head.
    number = Path(prefab).stem.split('_')[2][1:]
    expected = f'm_face_{number}_{actor}'
    env = UnityPy.Environment()
    files = ([path for _, path, _ in wardrobe.resources(job, prefab)]
             if (job/'manifest.json').is_file() else sorted((job/'source').glob('*.bundle')))
    # UnityPy can retain a stream until its dependency graph is collected.
    # The wardrobe removes its assembly directory as soon as publish returns.
    for path in files:
        env.load_file(path.read_bytes(), name=path.name)
    matches = {}
    for obj in env.objects:
        if obj.type.name != 'MeshRenderer':
            continue
        renderer = obj.read()
        if not renderer.m_Enabled or renderer.m_GameObject.read().m_Name.lower() != 'm_face':
            continue
        for ref in renderer.m_Materials:
            mat = ref.read()
            if mat.m_Name.lower() != expected:
                continue
            for slot, value in mat.m_SavedProperties.m_TexEnvs:
                if slot not in ('_BaseTex', '_MainTex') or not value.m_Texture.path_id:
                    continue
                tex = value.m_Texture.read()
                if re.fullmatch(re.escape(actor)+r'_face_(?!00_)\w+_col', tex.m_Name, re.I):
                    matches[tex.m_Name] = tex
    if len(matches) > 1:
        raise ValueError('存在多个面饰材质，无法确定所选贴图')
    if matches:
        tex, = matches.values()
        return tex.m_Name, tex.image.convert('RGBA')


def decal(base, decorated):
    # Only the face UV island belongs on a separate head. The upper atlas
    # contains colour swatches, ear details and oral surfaces.
    from PIL import ImageChops, ImageFilter
    if base.size != decorated.size:
        raise ValueError('面饰与原脸贴图尺寸不一致')
    r, g, b = ImageChops.difference(base.convert('RGB'), decorated.convert('RGB')).split()
    mask = ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda x: 255 if x > 12 else 0)
    mask = mask.filter(ImageFilter.MedianFilter(3)).filter(ImageFilter.MaxFilter(3))
    w, h = mask.size
    mask.paste(0, (0, 0, w, h//2))
    if not mask.getbbox():
        return None
    layer = decorated.copy()
    layer.putalpha(mask)
    return layer


def prepare(job, source, parts):
    if not parts or not parts.get('acce9'):
        return False
    from PIL import Image
    actor = wardrobe.identify(parts['head'])[1]
    if not actor.isdigit() or wardrobe.identify(parts['acce9']) != ('acce9', actor):
        raise ValueError('面饰与角色不匹配')
    folder = source.with_suffix('.facewear')
    name = actor+'_face_00_col.png'
    if folder.exists():
        meta = wardrobe.read(folder/'manifest.json')
        if (meta['prefab'] != parts['acce9'] or not (folder/name).is_file() or
                (meta.get('layer') and not (folder/'acce_9_face_cutout.png').is_file())):
            raise ValueError('面饰缓存与角色卡不匹配')
        return True
    override = material(job, actor, parts['acce9'])
    if not override:
        return False  # Ordinary independent face_ship.
    label, decorated = override
    with Image.open(source.parent/name) as base:
        layer = decal(base, decorated)
    with tempfile.TemporaryDirectory(dir=source.parent) as tmp:
        draft = Path(tmp)/'facewear'
        draft.mkdir()
        decorated.save(draft/name)
        if layer is not None:
            layer.save(draft/'acce_9_face_cutout.png')
        (draft/'manifest.json').write_text(json.dumps(dict(
            prefab=parts['acce9'], texture=label, layer=layer is not None)), 'utf8')
        draft.rename(folder)
    return True


def upgrade(library):
    """Add missing sidecars only to managed imports. Never rewrite cards or FBX."""
    _, sources = wardrobe.inventory(library)
    models = (library.parent/'ExternalModels').resolve()
    result = {}
    for card in sorted(library.glob('*.json')):
        try:
            if card.stat().st_size > 65536:
                continue
            row = wardrobe.read(card)
            if row.get('game') != 'SCSP' or row.get('importMode') != 'direct':
                continue
            parts = row.get('outfit')
            original = Path(row.get('originalSource') or '')
            local = original.is_absolute() and not str(original).startswith('\\\\')
            if parts is None and local:
                parts = wardrobe.selection(original.parent.parent)
            parts = parts or {}
            if not parts.get('acce9'):
                continue
            source = Path(row['source'])
            if (not source.is_absolute() or str(source).startswith('\\\\') or
                    source.name != 'SCSP.fbx' or source.resolve().parent.parent != models or
                    not source.is_file()):
                raise ValueError('不是本地托管的 SCSP 模型')
            actor = wardrobe.identify(parts['head'])[1]
            job = sources.get((actor, parts['acce9']))
            if not job and local:
                job = original.parent.parent
            if not job or wardrobe.selection(job).get('acce9') != parts['acce9']:
                raise ValueError('缺少匹配的面饰源资源')
            list(wardrobe.resources(job, parts['acce9']))
            result[card.stem] = 'material' if prepare(job, source, parts) else 'mesh'
        except (ValueError, OSError, KeyError, TypeError, AttributeError) as exc:
            result[card.stem] = {'error': str(exc)}
    return result


if __name__ == '__main__':
    report = upgrade(Path(sys.argv[1]).resolve())
    print(json.dumps(report, ensure_ascii=False))
    if any(isinstance(v, dict) for v in report.values()):
        sys.exit(1)
