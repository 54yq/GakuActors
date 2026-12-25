"""Compare local exports from the installed editor pipeline and an extracted ZIP."""
import argparse
import hashlib
import json
from pathlib import Path
import UnityPy


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(path):
    return json.loads(path.read_text('utf-8-sig'))


def surface(path):
    env = UnityPy.load(path.read_bytes())
    result = {}
    for address, entry in env.container.items():
        material = entry.read()
        shader = material.m_Shader.read_typetree()
        shader.pop('m_AssetGUID', None)
        props = material.m_SavedProperties
        textures = {}
        for key, binding in props.m_TexEnvs:
            if not binding.m_Texture.path_id:
                continue
            tex = binding.m_Texture.read()
            textures[key] = (tex.m_Width, tex.m_Height, tex.m_MipCount, tex.m_ColorSpace,
                             tex.m_TextureFormat, sha(tex.get_image_data()), tex.m_TextureSettings,
                             binding.m_Scale, binding.m_Offset)
        result[address] = (shader, dict(props.m_Floats), dict(props.m_Colors), textures)
    return result


def compare(control, portable):
    rows = []
    for card in sorted((control/'External').glob('*.json')):
        first, second = read(card), read(portable/'External'/card.name)
        a, b = [Path(row['source']).parent for row in (first, second)]
        for row in (first, second):
            for key in ('source','portrait','full'):
                del row[key]
        if first != second:
            raise ValueError((card.name,'card settings differ'))
        if not b.resolve().is_relative_to(portable.resolve()):
            raise ValueError('Card points outside clean import')
        if {p.name for p in a.iterdir()} != {p.name for p in b.iterdir()}:
            raise ValueError((card.name,'file list differs'))
        for original in a.iterdir():
            new = b/original.name
            if original.suffix == '.hair':
                equal = surface(original) == surface(new)
            elif original.name == 'passed.json':
                equal = all(read(original)[k]['sha256']==read(new)[k]['sha256']
                            for k in ('pose','rig','target','replay'))
            else:
                equal = original.read_bytes() == new.read_bytes()
            if not equal:
                raise ValueError((card.name,original.name))
        dynamics, = read(b/'dynamics.json')
        rows.append(dict(model=card.stem,mode=second['importMode'],poses=dynamics['poses'],
                         seamMm=dynamics['armSeamMm'],game=second['game'],
                         fbx=sha(next(b.glob('*.fbx')).read_bytes()),
                         dynamics=sha((b/'dynamics.json').read_bytes()),
                         rig=sha((b/'rig.log').read_bytes())))
    expected = {'SCSP','MLTD','UMA','CGSS'}
    if {row['game'] for row in rows} != expected:
        raise ValueError('Missing profiles')
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('control',type=Path)
    parser.add_argument('portable',type=Path)
    print(json.dumps(compare(**vars(parser.parse_args())), indent=2))
