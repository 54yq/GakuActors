"""Run native rig, facial replay and multiple pose checks before staging models."""
import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2] / 'tests'


def verify(models, rig, target, pose, frames, replay, output, source_parts=None):
    if not models or not frames or len({p.resolve() for p in frames}) != len(frames):
        raise ValueError('Supply models and distinct pose captures')
    output.mkdir(parents=True, exist_ok=False)
    def run(name, cmd):
        path = output / name
        with path.open('wb') as stream, (output/'errors.log').open('ab') as errors:
            subprocess.run(cmd, check=True, stdout=stream, stderr=errors,
                           creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        return path
    run('rig.log', [rig, target, '--replay', replay, *models])
    poses = [run(f'pose-{i}.jsonl', [pose, target, frame, *models])
             for i, frame in enumerate(frames)]
    evidence = ['--source-parts',source_parts] if source_parts and source_parts.is_file() and len(models)==1 else []
    checked = run('dynamics.json', [sys.executable, TESTS/'check_external_dynamics.py', *evidence, *poses])
    reports = json.loads(checked.read_text('utf-8'))
    if len(reports) != len(models) or any(r['poses'] != len(frames) for r in reports):
        raise ValueError('Incomplete pose report')
    def record(path):
        sha = hashlib.sha256()
        with path.open('rb') as src:
            for block in iter(lambda:src.read(1 << 20), b''):
                sha.update(block)
        return dict(path=str(path.resolve()), sha256=sha.hexdigest())
    manifest = dict(models=[record(x) for x in models], poses=[record(x) for x in frames],
                    rig=record(rig), pose=record(pose), target=record(target), replay=record(replay))
    (output/'passed.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2), 'utf-8')
    return reports


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('rig', 'target', 'pose', 'replay', 'output'):
        parser.add_argument('--'+key, required=True, type=Path)
    parser.add_argument('--frame', dest='frames', required=True, action='append', type=Path)
    parser.add_argument('models', nargs='+', type=Path)
    verify(**vars(parser.parse_args()))
