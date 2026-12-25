"""Build the shared SCSP clothing material separately from per-hair bundles."""
import os
from pathlib import Path
import shutil
import subprocess


def build(unity, project, output):
    project = project.resolve()
    for folder in ('Assets/Editor', 'Packages', 'ProjectSettings', 'tmp'):
        (project/folder).mkdir(parents=True, exist_ok=True)
    src = Path(__file__).parent/'Editor'
    shutil.copyfile(src/'ScspDress.shader', project/'Assets/ScspDress.shader')
    shutil.copyfile(src/'BuildScspDress.cs', project/'Assets/Editor/BuildScspDress.cs')
    (project/'ProjectSettings/ProjectVersion.txt').write_text('m_EditorVersion: 6000.0.77f1\n', 'ascii')
    (project/'Packages/manifest.json').write_text('{"dependencies":{"com.unity.modules.assetbundle":"1.0.0"}}', 'ascii')
    env = dict(os.environ, TEMP=str(project/'tmp'), TMP=str(project/'tmp'))
    subprocess.run([unity, '-batchmode', '-quit', '-projectPath', project,
                    '-executeMethod', 'BuildScspDress.Build', '-logFile', project/'dress.log'],
                   check=True, env=env, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    output.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(project/'Output/scspdress.bundle', output)


if __name__ == '__main__':
    import sys
    build(*map(Path, sys.argv[1:]))
