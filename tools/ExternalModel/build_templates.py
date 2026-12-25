"""Build blank player material templates on the development machine only."""
from pathlib import Path
import argparse
import shutil
import subprocess
from PIL import Image


def build(editor, project, atlas=True):
    inputs = project/'Inputs'
    inputs.mkdir(parents=True)
    for name in ('SCSP','MLTD','UMA','CGSS','Noise','EyeHigh','Iris0','Iris1','Iris2'):
        Image.new('RGBA',(8,8)).save(inputs/(name+'.png'))
    (inputs/'Influence.txt').write_text('0')
    if atlas:
        (inputs/'IrisGains.txt').write_text('0\n0\n0')
    (inputs/'ring.dxt').write_bytes(bytes(6*sum(max(1,32>>level)**2*8 for level in range(8))))
    src=Path(__file__).parent/'Editor'
    (project/'Assets/Editor').mkdir(parents=True)
    for name in ('LiveHair.shader','LiveEye.shader'):
        shutil.copyfile(src/name, project/'Assets'/name)
    shutil.copyfile(src/'BuildLiveHair.cs',project/'Assets/Editor/BuildLiveHair.cs')
    (project/'Packages').mkdir()
    (project/'Packages/manifest.json').write_text('{"dependencies":{"com.unity.modules.assetbundle":"1.0.0","com.unity.modules.imageconversion":"1.0.0"}}')
    (project/'ProjectSettings').mkdir()
    (project/'ProjectSettings/ProjectVersion.txt').write_text('m_EditorVersion: 6000.0.77f1\n')
    subprocess.run([editor,'-batchmode','-nographics','-quit','-projectPath',project,
                    '-executeMethod','BuildLiveHair.Build','-logFile',project/'build.log'],check=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('editor',type=Path)
    parser.add_argument('project',type=Path)
    args=parser.parse_args()
    project = args.project.resolve()
    build(args.editor,project)
    second = project.with_name(project.name+'-no-eye')
    build(args.editor,second,False)
    shutil.copyfile(second/'HairBundles/uma.hair',project/'HairBundles/uma-no-eye.hair')
