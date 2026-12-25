"""Replay local wardrobe requests and compare full-resolution incremental and cold frames."""
from pathlib import Path
import json
import struct
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import inline
import orbit


def check(library, requests):
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    before = set(work.glob('inline-*'))
    child = subprocess.Popen([sys.executable, '-I', '-B', HERE/'inline.py', library],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             creationflags=subprocess.CREATE_NO_WINDOW)
    front = [0, 0, 1, 0, 0, 0]
    view = [28.35, 13.5, 1.2, 4, -12, 0]

    def send(selection, camera):
        child.stdin.write(json.dumps(dict(selection=selection, view=camera)).encode()+b'\n')
        child.stdin.flush()
        size, = struct.unpack('<I', child.stdout.read(4))
        if size:
            raise ValueError(child.stdout.read(size).decode())
        data = child.stdout.read(inline.FRAME_BYTES)
        assert len(data) == inline.FRAME_BYTES
        return data

    try:
        for index, req in enumerate(requests):
            start = time.perf_counter()
            current = send(req, view)
            elapsed = time.perf_counter()-start
            assert send(None, front) != current
            assert send(None, view) == current
            with tempfile.TemporaryDirectory(dir=work) as tmp:
                folder = Path(tmp)
                # Full original assembly, with no section or preset cache.
                orbit.prepare(library, req, folder)
                command = ('1 '+' '.join(map(str, view))+'\n').encode()
                result = subprocess.run([HERE/'GakuActors.Preview.exe', folder, '--inline'],
                                        input=command, stdout=subprocess.PIPE, check=True,
                                        timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
                assert current == result.stdout, f'Cached selection {index} differs from full assembly'
            print(index, round(elapsed*1000), 'ms, identical', flush=True)
        try:
            send(dict(actor='invalid', parts={}), front)
        except ValueError:
            pass
        else:
            raise AssertionError('Invalid parts accepted')
        assert send(requests[-1], view) == current
    finally:
        child.stdin.close()
        assert child.wait(timeout=10) == 0
    assert not set(work.glob('inline-*'))-before


if __name__ == '__main__':
    check(Path(sys.argv[1]), [json.loads(Path(f).read_text('utf-8-sig')) for f in sys.argv[2:]])
