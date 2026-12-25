"""Private, demand-driven bridge between the Slint outfit editor and OpenGL."""
import gc
from collections import OrderedDict
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import orbit

FRAME_BYTES = 400*500*3


class Session:
    def __init__(self, library, directory):
        self.library = library
        self.directory = directory
        self.viewer = None
        self.assets = {}
        self.sources = None
        self.sections = OrderedDict()
        self.sequence = 0
        self.base = None
        self.last = None
        self.backend = None
        self.actual = None
        self.scale = 1.
        self.wear = OrderedDict()

    def assemble(self, req, scene):
        # The importer's dependency walker checks paths and hashes. Keep only
        # serialized sections, never Unity environments or decoded textures.
        import wardrobe
        import preview
        if self.sources is None:
            self.sources = wardrobe.inventory(self.library)[1]
        actor, parts = req['actor'], req['parts']
        if not all(parts.get(k) for k in wardrobe.REQUIRED):
            raise ValueError('请先补齐头部、服饰和发型')
        dependencies = {}
        with scene.open('wb') as stream:
            for slot, prefab in sorted(parts.items(), key=lambda pair: pair[1]):
                job = wardrobe.part_source(self.sources, actor, slot, prefab, req.get('cross', False))
                key = actor, prefab
                if key not in self.sections:
                    resources = list(wardrobe.resources(job, prefab))
                    self.sequence += 1
                    file = self.directory/f'part-{self.sequence}.bin'
                    paths = [p for _, p, _ in resources]
                    try:
                        with file.open('wb') as output:
                            preview.write_mesh(job, output, paths, self.sequence*256)
                    except Exception:
                        file.unlink(missing_ok=True)
                        raise
                    self.sections[key] = (file, {k:d for k, _, d in resources})
                file, hashes = self.sections[key]
                self.sections.move_to_end(key)
                for name, digest in hashes.items():
                    if dependencies.setdefault(name, digest) != digest:
                        raise ValueError('部件依赖版本冲突 '+name)
                with file.open('rb') as source:
                    shutil.copyfileobj(source, stream, 1024*1024)
                while sum(p.stat().st_size for p, _ in self.sections.values()) > 64*1024*1024:
                    self.sections.popitem(last=False)[1][0].unlink()
            stream.write(bytes(16))

    def fitted_groups(self, req):
        # Body, face and hair share neck fitting. Independent head attachments
        # can reuse their fitted buffers when a different donor changes.
        groups = {}
        if req['mask'] & 208:
            base = req['card'] if req['mask'] & 16 else req.get('face_card') or req['hair_card']
            groups[base] = req['mask'] & 208
        for i, name in enumerate(req.get('accessory_cards') or ['']*4):
            if req['mask'] & (1 << i):
                name = name or req['card']
                groups[name] = groups.get(name, 0) | (1 << i)
        offset = 0
        for card, mask in groups.items():
            key = (card, mask, req.get('face_card') if mask & 64 else '',
                   req.get('hair_card') if mask & 128 else '')
            if key not in self.wear:
                part = dict(req, card=card, mask=mask, accessory_cards=['']*4,
                            face_card=key[2], hair_card=key[3])
                with tempfile.TemporaryFile(dir=self.directory) as tmp:
                    orbit.write_wear(self.library, part, self.directory, tmp)
                    tmp.seek(0)
                    self.wear[key] = (tmp.read(), (self.directory/'wear.weights').read_bytes())
            meshes, weights = self.wear[key]
            self.wear.move_to_end(key)
            while sum(len(a)+len(b) for a,b in self.wear.values()) > 80*1024**2:
                self.wear.popitem(last=False)
            data = bytearray(meshes) if offset else meshes
            pos = count = 0
            while pos < len(data):
                kind, tex, a, b = struct.unpack_from('<IIII', data, pos)
                if kind not in (1, 2) or tex + offset >= 1000:
                    raise ValueError('配件预览数据异常')
                if offset:
                    struct.pack_into('<I', data, pos+4, tex+offset)
                count = max(count, tex)
                pos += 16 + (4*a*b if kind == 1 else 32*a)
            if pos != len(data):
                raise ValueError('配件预览数据不完整')
            offset += count
            yield data, weights

    def prepare(self, req):
        scene = self.directory/'scene.bin'
        scale_file = self.directory/'scale.bin'
        scale_file.unlink(missing_ok=True)
        if req.get('whole'):
            with scene.open('wb') as stream:
                orbit.write_wear(self.library, req, self.directory, stream)
                stream.write(bytes(16))
        elif 'native' in req:
            # Keep just the current preset's fitted skeleton and geometry.
            # Toggling a slot only requires extracting the selected FBX pieces.
            key = (req['game'], req['native'], req['mask'] & 208, req.get('dynamicScale'))
            base = self.directory/'body.bin'
            if key != self.base:
                self.base = None
                self.wear.clear()
                with base.open('wb') as target:
                    orbit.native(self.library, req, self.directory, target, self.assets)
                self.base = key
            with scene.open('wb') as stream:
                if req.get('dynamicScale'):
                    prefix = b''
                    for meshes, weights in self.fitted_groups(req):
                        stream.write(meshes)
                        prefix += weights
                    scale_file.write_bytes((self.directory/'pivot.bin').read_bytes()+prefix+
                                           (self.directory/'body.weights').read_bytes())
                elif req['mask']:
                    orbit.write_wear(self.library, req, self.directory, stream)
                with base.open('rb') as source:
                    shutil.copyfileobj(source, stream, 1024*1024)
        else:
            try:
                self.assemble(req, scene)
            except Exception:
                # Some packs only resolve their texture references when all
                # prefabs are opened together. Preserve full assembly there.
                with tempfile.TemporaryDirectory(dir=self.directory) as tmp:
                    orbit.prepare(self.library, req, Path(tmp))
                    (Path(tmp)/'scene.bin').replace(scene)
        if not self.viewer:
            gc.collect()

    def close(self):
        if self.viewer:
            child, self.viewer = self.viewer, None
            child.stdin.close()
            child.stdout.close()
            try:
                child.wait(timeout=3)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()

    def render(self, req, view, backend=None):
        if backend != self.backend:
            self.close()
            self.backend = backend
            self.actual = backend
        if req is not None:
            self.scale = 1.
            if backend and 'native' in req:
                self.scale = int(req['native'].get('headPermille') or 1000)/1000
                if not .75 <= self.scale <= 1.3:
                    raise ValueError('头部大小超出范围')
                req = dict(req, native=dict(req['native'], headPermille=1000), dynamicScale=True)
        changed = req is not None and (req != self.last or not self.viewer)
        if changed:
            self.prepare(req)
            self.last = req
        if self.last is None:
            raise ValueError('请选择完整搭配')
        yaw, pitch, zoom, x, y, head = view
        for attempt in range(2):
            if self.viewer is None:
                mode = '--inline-'+self.actual if self.actual else '--inline'
                self.viewer = subprocess.Popen([HERE/'GakuActors.Preview.exe', self.directory, mode],
                                               stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                               stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
                changed = True
            command = f'{int(changed)} {yaw} {pitch} {zoom} {x} {y} {int(head)}'
            if backend:
                command += f' {self.scale}'
            try:
                self.viewer.stdin.write(command.encode('ascii')+bytes([10]))
                self.viewer.stdin.flush()
                frame = self.viewer.stdout.read(FRAME_BYTES)
                if len(frame) == FRAME_BYTES:
                    return frame
            except BrokenPipeError:
                pass
            self.close()
            if self.actual != 'gpu':
                break
            self.actual = 'cpu'
        raise ValueError('3D 渲染失败，请检查显卡驱动或切换到示例')


def run(library, incoming, outgoing):
    sys.path.insert(0, str(library.parent/'Import/tools/ExternalModel'))
    work = library.parent/'ImportWork'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='inline-', dir=work) as tmp:
        session = Session(library, Path(tmp))
        try:
            for line in incoming:
                try:
                    request = json.loads(line)
                    backend = request.get('backend')
                    if backend not in (None, 'cpu', 'gpu'):
                        raise ValueError('未知渲染模式')
                    frame = session.render(request['selection'], request['view'], backend)
                except Exception as error:
                    session.close()
                    session.last = None
                    gc.collect()
                    text = str(error) if isinstance(error, ValueError) else '部件预览失败，请检查资源或切换到示例'
                    data = text[:180].encode('utf8')
                    outgoing.write(struct.pack('<I', len(data)) + data)
                else:
                    # Only the opt-in desktop protocol adds a renderer flag.
                    outgoing.write(struct.pack('<I', 0x80000000 if session.actual == 'cpu' else 0))
                    outgoing.write(frame)
                outgoing.flush()
        finally:
            session.close()


if __name__ == '__main__':
    # Tiny bind-pose matrices don't benefit from a BLAS thread pool. Keep
    # the limit local to this child and leave the importer's settings alone.
    for key in ('OPENBLAS_NUM_THREADS', 'OMP_NUM_THREADS', 'MKL_NUM_THREADS'):
        os.environ[key] = '1'
    run(Path(sys.argv[1]), sys.stdin.buffer, sys.stdout.buffer)
