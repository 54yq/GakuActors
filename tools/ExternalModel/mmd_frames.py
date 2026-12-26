"""Capture a small deterministic VMD suite in a private MMD test installation."""
from pathlib import Path
import argparse
import json
import math
import struct
import subprocess
import hashlib
import time
import ctypes as c

# Each key is explicit. No Bezier evaluation or time resampling is required.
def sequence(source):
    result = []
    for n in range(9):
        a = [0, 1, 0, 0, 0, 0, 0, 1, 0][n]
        b = [0, 0, 1, 0, 0, 0, 0, 1, 0][n]
        t = [0, 0, 0, 1, 0, 0, 0, 1, 0][n]
        bones = {}
        for role, axis, angle in [('Head', 1, 15*a), ('LeftArm', 2, 25*b),
                                  ('RightForeArm', 1, 32*t)]:
            if source['roles'].count(role) != 1:
                raise ValueError('missing or ambiguous '+role)
            idx = source['roles'].index(role)
            q = [0., 0., 0., math.cos(math.radians(angle/2))]
            q[axis] = math.sin(math.radians(angle/2))
            bones[str(idx)] = q
        morphs = {}
        for key, values in [('まばたき', [0,0,0,0,1,0,.5,.35,0]),
                            ('あ', [0,0,0,0,0,1,.5,.7,0])]:
            if source['morphs'].count(key) == 1:
                morphs[str(source['morphs'].index(key))] = values[n]
        result.append(dict(frame=n, bones=bones, morphs=morphs))
    return result


def vmd(source, frames):
    def label(s):
        b = s.encode('cp932')
        if not 0 < len(b) <= 15:
            raise ValueError('VMD label cannot be represented: '+s)
        return b
    buf = bytearray(struct.pack('<30s20s', b'Vocaloid Motion Data 0002', b''))
    for key in ('bones', 'morphs'):
        buf.extend(struct.pack('<I', sum(len(r[key]) for r in frames)))
        for row in frames:
            for i, value in row[key].items():
                buf.extend(struct.pack('<15sI', label(source[key][int(i)]), row['frame']))
                if key == 'bones':
                    buf.extend(struct.pack('<3f4f', 0, 0, 0, *value))
                    buf.extend(bytes(([20]*8+[107]*8)*4))
                else:
                    buf.extend(struct.pack('<f', value))
    return buf + bytes(16)


def capture(root, model, out, source, draw=False):
    import win32gui as g
    import win32process as wp
    exe = root/'MikuMikuDance.exe'
    spool = root/'Frames'
    req, sample = spool/'request', spool/'sample.txt'
    provider = root/'Data/DxOpenNI.dll'
    verification = spool/'provider.sha256'
    if draw:
        export = root/'out'
        script = root/'mmdbridge_scripts'/'pmx_mesh.py'
        if (not export.is_dir() or export.is_symlink() or any(export.iterdir())
                or not script.is_file() or not (root/'d3d9.dll').is_file()
                or script.read_bytes().splitlines() != Path(__file__).with_name('pmx_mesh.py').read_bytes().splitlines()):
            raise ValueError('Expected isolated MMDBridge 1.3 installation with matching script and empty out')
    elif (not verification.is_file() or not provider.is_file() or
            hashlib.sha256(provider.read_bytes()).hexdigest() != verification.read_text('utf8').strip().lower()
            or sample.exists() or req.exists()):
        raise ValueError('expected isolated test installation and empty capture queue')
    frames = sequence(source)
    out.mkdir()
    (out/'model.json').write_text(json.dumps(dict(file=model.name,
        sha256=hashlib.sha256(model.read_bytes()).hexdigest())), encoding='utf8')
    (out/'keys.json').write_text(json.dumps(frames), encoding='utf8')
    motion = out/'keys.vmd'
    motion.write_bytes(vmd(source, frames))
    proc = subprocess.Popen([str(exe)], cwd=root)
    print('MMD', proc.pid, flush=True)

    def windows(kind):
        a = []
        def visit(w, _):
            if (wp.GetWindowThreadProcessId(w)[1] == proc.pid and
                    g.IsWindowVisible(w) and g.GetClassName(w) == kind):
                a.append(w)
        g.EnumWindows(visit, None)
        return a

    def wait(fn):
        for _ in range(240):
            if proc.poll() is not None:
                raise RuntimeError('MMD exited')
            v = fn()
            if v:
                return v
            time.sleep(.06)
        raise TimeoutError([(w, g.GetWindowText(w)) for w in windows('#32770')])

    def children(w):
        a = []
        g.EnumChildWindows(w, lambda item, _: a.append(item) if g.IsWindowVisible(item) else None, None)
        return a

    def command(code):
        g.PostMessage(main, 273, code, 0)
        time.sleep(.12)

    def drop(path):
        data = struct.pack('<IiiII', 20, 0, 0, 0, 1)+(str(path)+'\0\0').encode('utf-16le')
        k = c.windll.kernel32
        k.GlobalAlloc.restype = k.GlobalLock.restype = c.c_void_p
        handle = c.c_void_p(k.GlobalAlloc(66, len(data)))
        ptr = k.GlobalLock(handle)
        if not ptr:
            raise MemoryError()
        c.memmove(ptr, data, len(data))
        k.GlobalUnlock(handle)
        g.PostMessage(main, 0x233, handle.value, 0)
        for _ in range(35):
            for w in windows('#32770'):
                title = g.GetWindowText(w)
                if title.lower().startswith(('model info', 'motion data', 'load motion')):
                    g.PostMessage(w, 273, 1, 0)
            time.sleep(.1)

    def save(code, path):
        command(code)
        dialog = wait(lambda: windows('#32770'))[0]
        edit = wait(lambda: [w for w in children(dialog)
                             if g.GetClassName(w)=='Edit' and g.GetDlgCtrlID(w)==1001])[0]
        g.SendMessage(edit, 12, 0, str(path))
        g.PostMessage(dialog, 273, 1, 0)
        wait(lambda: path.exists() and not windows('#32770'))

    main = wait(lambda: windows('Polygon Movie Maker'))[0]
    time.sleep(1)
    drop(model)
    command(272)  # no physics
    drop(motion)
    save(208, out/'reference.pmm')
    errors = []
    if draw:
        # 9.32 renders the pending mesh before evaluating the next sample.
        # Export a guard frame and verify the phase using independent data.
        command(223)
        dialog = wait(lambda: windows('#32770'))[0]
        edit = wait(lambda: [w for w in children(dialog)
                             if g.GetClassName(w) == 'Edit' and g.GetDlgCtrlID(w) == 1001])[0]
        g.SendMessage(edit, 12, 0, str(out/'capture.avi'))
        g.PostMessage(dialog, 273, 1, 0)
        avi = wait(lambda: [w for w in windows('#32770') if g.GetWindowText(w) == 'AVI-out'])[0]
        for field, num in ((609, 0), (610, 9), (611, 30)):
            g.SendMessage(g.GetDlgItem(avi, field), 12, 0, str(num))
        wave = g.GetDlgItem(avi, 614)
        if g.SendMessage(wave, 240, 0, 0):
            g.SendMessage(wave, 241, 0, 0)
        g.PostMessage(avi, 273, 1, 0)
        for _ in range(1900):
            if (export/'9.json').exists() or (export/'failure.txt').exists():
                break
            if proc.poll() is not None:
                raise RuntimeError('MMD exited during export')
            time.sleep(.12)
        else:
            raise TimeoutError('MMDBridge output missing')
        time.sleep(1.0)
        wait(lambda: not windows('#32770'))
        for n in range(10):
            for name in (f'{n}.json', f'{n}-0.xyz', f'{n}-0.idx'):
                if (export/name).is_file():
                    (export/name).rename(out/name)
                else:
                    errors.append(name)
    else:
        command(291)  # test provider never reports tracking
        for row in frames:
            n = row['frame']
            if n:
                g.SendMessage(g.GetDlgItem(main, 419), 245, 0, 0)
            time.sleep(.35)
            req.touch(exist_ok=False)
            wait(lambda: sample.exists() and not req.exists())
            path = out/f'{n}.txt'
            sample.rename(path)
            lines = path.read_text().splitlines()
            sec, count, nm, ns = lines[0].split()
            weights = list(map(float, lines[1+int(count)].split()))
            if (abs(float(sec)*30-n) > .001 or
                    [int(count), int(nm), int(ns)] != [len(source[k]) for k in ('bones','morphs','materials')] or
                    any(abs(weights[int(i)]-v) > .0001 for i,v in row['morphs'].items())):
                errors.append(n)
            print(n, sec, count, nm, ns, [weights[int(i)] for i in row['morphs']], flush=True)
            save(276, out/f'{n}.bmp')
        command(291)
    g.PostMessage(main, 16, 0, 0)
    time.sleep(.6)
    for w in windows('#32770'):
        if g.GetWindowText(w)=='quit':
            g.PostMessage(w, 273, 1, 0)
    proc.wait(timeout=10)
    if errors:
        raise ValueError(f'unmatched frames {errors}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('root', 'model', 'out', 'source'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--draw', action='store_true', help='Read MMDBridge drawing buffers in a separate copy')
    args = parser.parse_args()
    capture(args.root.resolve(), args.model.resolve(strict=True), args.out.resolve(),
            json.loads(args.source.read_bytes()), args.draw)
