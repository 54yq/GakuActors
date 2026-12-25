"""Read back the Windows player bundles without starting a game or Unity."""
import argparse
import hashlib
from pathlib import Path
from PIL import Image
import UnityPy


def require(ok, message):
    if not ok:
        raise ValueError(message)


def check(project):
    inputs=project/'Inputs'
    require(any((inputs/(p+'.png')).exists() for p in ('SCSP','MLTD','CGSS','UMA')), 'Missing source inputs')
    for mode,profile in enumerate(('SCSP','MLTD','CGSS','UMA')):
        if not (inputs/(profile+'.png')).is_file():
            continue
        path=project/'HairBundles'/(profile.lower()+'.hair')
        env=UnityPy.load(path.read_bytes())
        names={'livehair':'GakuActors/LiveHair'}
        atlas=profile=='UMA' and (inputs/'IrisGains.txt').is_file()
        if profile=='SCSP' or atlas:
            names['liveeye']='GakuActors/LiveEye'
        require(set(env.container)==set(names),f'{profile} address list')
        for key,shader in names.items():
            mat=env.container[key].read()
            blob=mat.m_Shader.read_typetree()
            require(blob['m_ParsedForm']['m_Name']==shader and 4 in blob['platforms']
                    and blob['compressedBlob'],f'{key} missing Windows shader')
            floats=dict(mat.m_SavedProperties.m_Floats)
            textures=dict(mat.m_SavedProperties.m_TexEnvs)
            if key=='liveeye' and atlas:
                gains=dict(mat.m_SavedProperties.m_Colors)['_Gains']
                require([gains.r,gains.g,gains.b]==list(map(float,(inputs/'IrisGains.txt').read_text().splitlines())), 'Iris gains')
                require(floats['_Test']==3 and floats['_Atlas']==1,'Iris stencil')
                maps={'_Highlight':'Iris0','_High1':'Iris1','_High2':'Iris2'}
            elif key=='liveeye':
                expected=float((inputs/'Influence.txt').read_text())
                require(abs(floats['_Influence']-expected)<1.e-6,'Eye light coefficient')
                maps={'_Highlight':'EyeHigh'}
            else:
                require(floats['_Mode']==mode,f'{profile} mode')
                require(floats['_ReflectionBlend']==(1 if profile=='SCSP' else 2),f'{profile} blend')
                maps={'_Area':profile}
                if profile=='SCSP':
                    maps['_Strands']='Noise'
                    cube=textures['_SourceRing'].m_Texture.read()
                    require(cube.m_ColorSpace==1 and textures['_Strands'].m_Texture.read().m_ColorSpace==1,
                            'SCSP source ring and noise must use sRGB sampling')
                    require(cube.m_MipCount==8 and bytes(cube.get_image_data())==(inputs/'ring.dxt').read_bytes(),
                            'Source cubemap mismatch')
            for slot,file in maps.items():
                tex=textures[slot].m_Texture.read()
                with Image.open(inputs/(file+'.png')) as src:
                    require(tex.image.size==src.size and tex.image.convert('RGBA').tobytes()==src.convert('RGBA').tobytes(),
                            f'{profile} {slot} texture mismatch')
                require(tex.m_MipCount>1,f'{profile} {slot} mipmaps missing')
        print(profile,sorted(names),hashlib.sha256(path.read_bytes()).hexdigest())


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project',type=Path)
    check(parser.parse_args().project)
