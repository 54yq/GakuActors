"""Read a fresh, single-model MMD 9.32 project or capture one on Windows."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import time


def tables(path):
    with path.open('rb') as f:
        def read(n):
            b = f.read(n)
            if len(b) != n:
                raise ValueError('truncated PMM')
            return b

        def label():
            return read(read(1)[0]).decode('cp932', 'replace')

        def names():
            count, = struct.unpack('<I', read(4))
            if count > 65536:
                raise ValueError('invalid table length')
            raw = [read(read(1)[0]) for _ in range(count)]
            return [s.decode('cp932', 'replace') for s in raw], [s.hex() for s in raw]

        header = read(56)
        if header[:24] != b'Polygon Movie maker 0002' or header[54:] != b'\x01\x00':
            raise ValueError('expected a fresh single-model PMM v2')
        model, english = label(), label()
        read(257)  # local source path and UI state
        bones, bone_bytes = names()
        morphs, morph_bytes = names()
        return dict(model=model, english=english, bones=bones, morphs=morphs,
                    raw={'bones': bone_bytes, 'morphs': morph_bytes})


def capture(exe, model, output):
    import ctypes as c
    import win32gui as g
    import win32process as wp

    target = output.with_suffix('.pmm')
    image = output.with_suffix('.bmp')
    if target.exists() or image.exists() or len(str(target)) >= 250:
        raise ValueError('use a fresh, short output prefix')
    proc = subprocess.Popen([str(exe)], cwd=exe.parent)

    def windows(kind):
        found = []
        def collect(h, _):
            if (wp.GetWindowThreadProcessId(h)[1] == proc.pid and
                    g.IsWindowVisible(h) and g.GetClassName(h) == kind):
                found.append(h)
        g.EnumWindows(collect, None)
        return found

    def wait(fn):
        for _ in range(200):
            value = fn()
            if value:
                return value
            if proc.poll() is not None:
                raise RuntimeError('MMD exited')
            time.sleep(.1)
        raise TimeoutError('check MMD dialog for ' + model.name)

    main = wait(lambda: windows('Polygon Movie Maker'))[0]
    time.sleep(.6)
    data = struct.pack('<IiiII', 20, 0, 0, 0, 1) + (str(model)+'\0\0').encode('utf-16le')
    kernel = c.windll.kernel32
    kernel.GlobalAlloc.restype = kernel.GlobalLock.restype = c.c_void_p
    handle = c.c_void_p(kernel.GlobalAlloc(66, len(data)))
    ptr = kernel.GlobalLock(handle)
    if not ptr:
        raise MemoryError()
    c.memmove(ptr, data, len(data))
    kernel.GlobalUnlock(handle)
    g.PostMessage(main, 0x233, handle.value, 0)  # WM_DROPFILES
    for _ in range(65):
        for dlg in windows('#32770'):
            if g.GetWindowText(dlg).lower().startswith(('model infomation','model information')):
                g.PostMessage(dlg, 273, 1, 0)
        time.sleep(.1)
        if not windows('#32770') and _ > 35:
            break
    if windows('#32770'):
        raise RuntimeError('unexpected model dialog')
    def controls(h):
        items = []
        g.EnumChildWindows(h, lambda w, _: items.append(w) if g.IsWindowVisible(w) else None, None)
        return items
    def save(command, path):
        g.PostMessage(main, 273, command, 0)
        dlg = wait(lambda: windows('#32770'))[0]
        edit = wait(lambda: [w for w in controls(dlg)
                             if g.GetClassName(w) == 'Edit' and g.GetDlgCtrlID(w) == 1001])[0]
        g.SendMessage(edit, 12, 0, str(path))
        g.PostMessage(dlg, 273, 1, 0)
        wait(lambda: path.exists() and not windows('#32770'))

    save(208, target)
    wait(lambda: str(target) in g.GetWindowText(main))
    save(276, image)  # native File > Render to picture, without editor overlays
    g.PostMessage(main, 16, 0, 0)
    proc.wait(timeout=12)
    return tables(target)


def compare(native, actor):
    report = {}
    for key in ('bones', 'morphs'):
        a, b = native[key], actor[key]
        differences = []
        shortened, recoded = [], []
        for i in range(max(len(a), len(b))):
            x = a[i] if i < len(a) else None
            y = b[i] if i < len(b) else None
            if x != y:
                # The MMD 9.32 PMM table stores legacy byte labels. Only
                # explain differences at the same index, never bind by prefix.
                if x and y:
                    raw = bytes.fromhex(native['raw'][key][i])
                    if len(raw) in (18, 19) and y.startswith(x):
                        shortened.append(i)
                        continue
                    encodings = []
                    for name, codec in ((y.replace('·', '・'), 'cp932'), (y, 'gbk')):
                        try:
                            encodings.append(name.encode(codec))
                        except UnicodeEncodeError:
                            pass
                    if any(s[:19] == raw for s in encodings):
                        recoded.append(i)
                        continue
                differences.append(dict(index=i, native=x, source=y))
        report[key] = dict(native=len(a), source=len(b), differences=differences,
                           shortened=shortened, legacyEncoding=recoded,
                           duplicateLabels=len(a)-len(set(a)))
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--mmd', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--actors', type=Path)
    args = parser.parse_args()
    if args.mmd:
        if not args.output or args.source.suffix.lower() != '.pmx':
            parser.error('capture requires a PMX and --output PREFIX')
        result = capture(args.mmd.resolve(strict=True), args.source.resolve(strict=True),
                         args.output.resolve())
    else:
        result = tables(args.source)
    if args.actors:
        result = compare(result, json.loads(args.actors.read_bytes()))
    print(json.dumps(result, ensure_ascii=True))
