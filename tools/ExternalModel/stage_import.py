"""Assemble a local import kit. Keep editor paths and captured poses out of releases."""
import argparse
import json
from pathlib import Path
import shutil


def stage(args):
    here = Path(__file__).resolve().parent
    root = args.bin/'Import'
    from build_scsp_dress import build
    import tempfile
    with tempfile.TemporaryDirectory(dir=args.bin.resolve()) as project:
        build(args.unity.resolve(), Path(project), root/'scspdress.bundle')
    scripts = root/'tools'/'ExternalModel'
    (scripts/'Editor').mkdir(parents=True)
    (root/'tests').mkdir()
    for name in ('external_pose.exe', 'external_rig.exe'):
        shutil.copyfile(args.bin/name, root/name)
    for name in ('import_job.py','scsp_materials.py','source_outline.py','wardrobe.py','facewear.py','convert_cast.py','live_surface.py','live_hair.py',
                 'check_surface.py','stage_cast.py','verify_cast.py','source_face.py',
                 'live_profiles.json','limb_fit.py','jaw_ribbons.py','source_job.py',
                 'source_skin.py','uma_parts.py','source_requirements.py'):
        shutil.copyfile(here/name, scripts/name)
    for name in ('LiveHair.shader','LiveEye.shader','BuildLiveHair.cs'):
        shutil.copyfile(here/'Editor'/name,scripts/'Editor'/name)
    shutil.copyfile(here.parents[1]/'tests/check_external_dynamics.py',root/'tests/check_external_dynamics.py')
    for name in ('target','replay'):
        shutil.copyfile(getattr(args,name),root/(name+'.json'))
    if len(set(p.resolve() for p in args.frame))<2:
        raise ValueError('Two different poses are required')
    for i,frame in enumerate(args.frame):
        shutil.copyfile(frame,root/f'pose-{i}.jsonl')
    settings = {name:str(getattr(args,name).resolve(strict=True)) for name in ('unity',)}
    (root/'settings.json').write_text(json.dumps(settings),'utf-8')


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('bin','unity','target','replay'):
        parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--frame',type=Path,action='append',required=True)
    stage(parser.parse_args())
