"""Fill developer-built, empty Windows material bundles without an editor."""
from pathlib import Path
import uuid

import numpy as np
from PIL import Image
import UnityPy
from UnityPy.streams import EndianBinaryReader


def mip_chain(image):
    # Player ARGB32 is stored bottom-up. Unity truncates each axis separately.
    rgba = np.asarray(image.convert('RGBA'))
    pixels = rgba[::-1, :, [3, 0, 1, 2]].astype(np.uint16)
    levels = []
    while True:
        levels.append(pixels.astype('uint8').tobytes())
        if pixels.shape[:2] == (1, 1):
            return levels
        for axis in (1, 0):
            n = pixels.shape[axis]
            if n > 1:
                if n % 2:
                    raise ValueError('无法保证非二次幂贴图的缩小效果，请使用原始贴图')
                pixels = (pixels.take(range(0,n,2),axis) + pixels.take(range(1,n,2),axis)) // 2


def fill(project, game, templates):
    inputs = project/'Inputs'
    name = game.lower()+'.hair'
    atlas = game == 'UMA' and (inputs/'IrisGains.txt').exists()
    template = 'uma-no-eye.hair' if game == 'UMA' and not atlas else name
    bundle = UnityPy.load((templates/template).read_bytes()).file
    cab, = [key for key in bundle.files if key.startswith('CAB-') and '.' not in key]
    identity = uuid.uuid4().hex
    # Distinct internal paths and bundle names allow several actors of one profile.
    fresh = 'CAB-'+identity
    for obj in list(bundle.get_objects()):
        kind = obj.type.name
        if kind == 'Texture2D':
            tex = obj.read()
            if tex.m_TextureFormat != 5 or tex.m_StreamData.size:
                raise ValueError('Unexpected template texture')
            with Image.open(inputs/(tex.m_Name+'.png')) as image:
                tex.m_Width, tex.m_Height = image.size
                levels = mip_chain(image)
            tex.image_data = b''.join(levels)
            tex.m_CompleteImageSize = len(tex.image_data)
            tex.m_MipCount = len(levels)
            tex.save()
        elif kind == 'Cubemap':
            cube = obj.read()
            stream = cube.m_StreamData
            data = (inputs/'ring.dxt').read_bytes()
            key = cab+'.resS'
            if stream.offset or stream.size != len(data) or len(bundle.files[key].bytes) != len(data):
                raise ValueError('Invalid SCSP reflection stream')
            resource = EndianBinaryReader(data)
            resource.flags = bundle.files[key].flags
            bundle.files[key] = resource
            stream.path = stream.path.replace(cab,fresh)
            cube.save()
        elif kind == 'AssetBundle':
            asset = obj.read()
            asset.m_Name = asset.m_AssetBundleName = identity+'_'+name
            asset.save()
        elif kind == 'Material':
            mat = obj.read()
            props = mat.m_SavedProperties
            if mat.m_Name == 'LiveEye':
                value = float((inputs/'Influence.txt').read_text())
                props.m_Floats = [(k,value if k=='_Influence' else v) for k,v in props.m_Floats]
            elif mat.m_Name == 'UmaIris':
                gains = dict(props.m_Colors)['_Gains']
                gains.r,gains.g,gains.b = map(float,(inputs/'IrisGains.txt').read_text().splitlines())
            else:
                continue
            mat.save()
    bundle.files = {k.replace(cab,fresh):v for k,v in bundle.files.items()}
    output = project/'HairBundles'
    output.mkdir(exist_ok=True)
    (output/name).write_bytes(bundle.save(packer='lz4'))
