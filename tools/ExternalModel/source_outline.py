"""Copy explicit material outline controls from readable, matching source jobs."""
from pathlib import Path
import re
import sys

from scsp_materials import outline_bindings, outline_bytes


def material_state(game, props):
    # Preserve source units. CGSS _outlineParam and _outlineZOffset are not
    # scalar widths. Its _OutlineTex can point straight back to the diffuse.
    name = '_Outline' if game == 'MLTD' else '_OutlineWidth'
    widths = [v for k, v in props.m_Floats if k == name]
    tints = [v for k, v in props.m_Colors if k == '_OutlineColor']
    if len(widths) != 1 or len(tints) != 1:
        return None
    if any('outline' in k.lower() and v.m_Texture.path_id for k, v in props.m_TexEnvs):
        return None  # Never replace an authored texture with a constant.
    tint = tints[0]
    rgba = (tint.r, tint.g, tint.b, tint.a)
    if not all(type(x) in (int, float) and 0 <= x <= 1 for x in (widths[0], *rgba)):
        return None
    return widths[0], rgba, False


def same_diffuse(texture, path):
    from PIL import Image
    if not path.is_file() or path.is_symlink():
        return False
    with Image.open(path) as png:
        if png.size != (texture.m_Width, texture.m_Height) or png.width * png.height > 4096**2:
            return False
        return png.convert('RGBA').tobytes() == texture.image.convert('RGBA').tobytes()


def _objects(files):
    import UnityPy

    class Bundles(UnityPy.Environment):
        # A missing material must not trigger a search of the working directory.
        def find_file(self, name, is_dependency=True):
            return self.get_cab(name)

    env = Bundles(path='')
    for path in files:
        env.load_file(path.read_bytes(), name=path.name)
    return env.objects


def collect(inputs, src, game):
    """Match renderer and diffuse together. Also usable to check a legacy FBX."""
    src = Path(src)
    if game not in ('CGSS', 'MLTD', 'UMA') or src.suffix.lower() != '.fbx' or not src.is_file():
        return {}
    files = sorted(Path(p) for p in inputs if Path(p).is_file() and not Path(p).is_symlink())
    if game == 'MLTD' and any(p.name.startswith('ch_') for p in files):
        files = [p for p in files if not p.name.startswith('ca_')]
    if not files:
        return {}
    states, matches, incomplete = {}, {}, set()
    for obj in _objects(files):
        if obj.type.name != 'SkinnedMeshRenderer':
            continue
        renderer = obj.read()
        mesh = renderer.m_Mesh.read()
        name = mesh.m_Name.split('(')[0].lower()
        if not re.fullmatch(r'[a-z0-9_. -]+', name) or name.startswith('ca_'):
            continue
        if game == 'UMA' and name not in ('m_face', 'm_body', 'm_hair', 'm_tail') and not re.fullmatch(
                r'm_(body|hair)_(prop|alpha)[0-9]+', name):
            continue
        for pointer in renderer.m_Materials[:len(mesh.m_SubMeshes)]:
            try:
                props = pointer.read().m_SavedProperties
                slots = {k: v.m_Texture for k, v in props.m_TexEnvs if v.m_Texture.path_id}
                diffuse = slots.get('_MainTex') or slots.get('_BaseTex')
                if not diffuse:
                    continue
                texture = diffuse.read()
            except (AttributeError, FileNotFoundError, KeyError, ValueError):
                # Some jobs contain only the prefab and the eye material.
                incomplete.add(name)
                continue
            stem = texture.m_Name
            if not re.fullmatch(r'[A-Za-z0-9_. -]+', stem) or len(name) + len(stem) >= 512:
                continue
            key = name + '/' + stem.lower()
            state = material_state(game, props)
            if state is not None:
                ref = (id(texture.object_reader.assets_file), texture.object_reader.path_id)
                if ref not in matches:
                    matches[ref] = same_diffuse(texture, src.parent / (stem + '.png'))
                if not matches[ref]:
                    state = None
            states.setdefault(key, set()).add(state)
    return {key: value for key, value in outline_bindings(states, set()).items()
            if key.split('/')[0] not in incomplete}


def pack(job, src, game):
    """Write only alongside a newly staged FBX, never in the source job."""
    if game not in ('MLTD', 'CGSS', 'UMA'):
        return 0
    directory = Path(job) / ('source' if game == 'MLTD' else 'source-unity')
    # Metadata is optional. UnityPy and its codecs can raise format-specific
    # errors when a dependency isn't a readable bundle. Keep staged geometry.
    try:
        materials = collect(directory.glob('*'), src, game)
        if not materials:
            return 0
        data = outline_bytes(materials)
    except Exception as exc:
        print(f'{game} outline metadata skipped ({type(exc).__name__})', file=sys.stderr)
        return 0
    with Path(src).with_suffix('.outline.json').open('xb') as out:
        out.write(data)
    return len(materials)
