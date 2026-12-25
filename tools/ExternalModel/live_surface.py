"""Prepare an isolated Unity project from the four extracted model directories."""
from pathlib import Path
import argparse
import shutil
from live_hair import extract_scsp

def prepare(root, bundles, project):
    src=Path(__file__).parent/'Editor'
    inputs=project/'Inputs'
    editor=project/'Assets'/'Editor'
    inputs.mkdir(parents=True,exist_ok=True)
    editor.mkdir(parents=True,exist_ok=True)
    for name in ('LiveHair.shader','LiveEye.shader'):
        shutil.copyfile(src/name, editor.parent/name)
    shutil.copyfile(src/'BuildLiveHair.cs',editor/'BuildLiveHair.cs')
    def single(pattern):
        file,=[p for p in root.glob(pattern) if '_obj_' not in p.name]
        return file
    files={'SCSP':'SCSP/Hair_RingMask.png','Noise':'SCSP/*_hair_*_Rnoise.png',
           'MLTD':'MLTD/*_hairh.png','UMA':'UMA/*_hair_ctrl.png',
           'CGSS':'CGSS/tx_chr*_spec.png','EyeHigh':'SCSP/*_eye_high.png'}
    if (root/'SCSP').is_dir():
        extract_scsp(bundles,inputs,single('SCSP/*_hair_*_col.png'),single(files['EyeHigh']))
    for name,pattern in files.items():
        if not (root/pattern.split('/')[0]).is_dir():
            continue
        shutil.copyfile(single(pattern),inputs/(name+'.png'))
    packages=project/'Packages'
    packages.mkdir(exist_ok=True)
    manifest=packages/'manifest.json'
    if not manifest.exists():
        manifest.write_text('{"dependencies":{"com.unity.modules.assetbundle":"1.0.0","com.unity.modules.imageconversion":"1.0.0"}}')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ('root','bundles','project'):
        parser.add_argument(arg,type=Path)
    prepare(**vars(parser.parse_args()))
