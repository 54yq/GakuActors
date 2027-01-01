"""Costume model inventory and explicit selection download. Embedded with the icon reader."""
import hashlib
import json
import os
import re
import tempfile
from pathlib import Path
from model_icon_cache import (AES, unpad, fields, latest_manifest, manifest_stamp,
                              atomic_write, download_bundle)

MODEL = re.compile(r'mdl_chr_([a-z0-9]+-[a-z0-9_-]+)_(body|hair|face)$')


def dependency_ids(value):
    if isinstance(value, int):
        yield value
        return
    n = bits = 0
    for byte in value:
        n |= (byte & 127) << bits
        if byte < 128:
            yield n
            n = bits = 0
        else:
            bits += 7
            if bits > 63:
                raise ValueError('依赖 ID 过长')
    if bits:
        raise ValueError('依赖 ID 不完整')


def inventory(game):
    path = latest_manifest(game)
    stamp = manifest_stamp(game, path)
    if not 17 <= path.stat().st_size <= 64 << 20:
        raise ValueError('资源清单大小异常')
    raw = path.read_bytes()
    data = unpad(AES.new(hashlib.md5(b'1nuv9td1bw1udefk').digest(), AES.MODE_CBC,
                         hashlib.md5(b'LvAUtf+tnz').digest()).decrypt(raw[1:]), 16)
    if raw[0] != 1 or hashlib.md5(data[16:]).digest() != data[:16]:
        raise ValueError('资源清单校验失败')
    rows, models, icons = {}, {}, set()
    for number, value in fields(data[16:]):
        if number != 2:
            continue
        pairs = list(fields(value))
        item = dict(pairs)
        if item.get(9) == 4:
            continue
        name = item[3].decode()
        i = item[1]
        if not isinstance(i, int) or i in rows:
            raise ValueError('资源编号无效')
        digest = item[10].decode()
        if not re.fullmatch('[0-9a-f]{32}', digest):
            raise ValueError('资源摘要无效')
        folder = ('A' + str(i)).encode().hex().upper()
        root = game / 'octo/v1/400'
        rows[i] = dict(name=name, size=item[4], md5=digest, object_name=item[11].decode(),
                       paths=[root / str(i % 10) / folder / digest, root / ('A' + digest)],
                       deps=[j for k, v in pairs if k == 8 for j in dependency_ids(v)])
        if MODEL.fullmatch(name):
            if name in models:
                raise ValueError('模型资源名称重复')
            models[name] = i
        if name.startswith('img_cos_'):
            icons.add(name)
    return stamp, rows, models, icons


def closure(rows, roots):
    pending = list(roots)
    seen = set()
    while pending:
        i = pending.pop()
        if i in seen:
            continue
        if i not in rows:
            raise ValueError('清单缺少依赖 ' + str(i))
        seen.add(i)
        pending.extend(rows[i]['deps'])
    return seen


def cached(row, verify=False):
    for path in row['paths']:
        if path.is_file() and path.stat().st_size == row['size']:
            if not verify:
                return True
            md = hashlib.md5()
            with path.open('rb') as f:
                for chunk in iter(lambda: f.read(1 << 20), b''):
                    md.update(chunk)
            if md.hexdigest() == row['md5']:
                return True
    return False


def prepare(game, stamp, rows, models, selected):
    if len(selected) > 3 or any(name not in models for name in selected):
        raise ValueError('仅能准备当前清单的身体、脸和头发模型')
    needed = closure(rows, [models[name] for name in selected])
    if len(needed) > 512 or sum(rows[i]['size'] for i in needed) > 512 << 20:
        raise ValueError('所选部件依赖过大')
    count = 0
    for i in sorted(needed):
        row = rows[i]
        if cached(row, True):
            continue
        path = row['paths'][0]
        if any(p.exists() for p in row['paths']):
            raise ValueError('缓存校验失败，请在游戏中修复 ' + row['name'])
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent, prefix='actors-') as scratch:
            part = Path(scratch) / 'bundle'
            download_bundle(dict(row, bundle=part), limit=256 << 20)
            if manifest_stamp(game) != stamp:
                raise ValueError('清单已变更，请重新读取目录')
            try:
                os.link(part, path)  # publish atomically, never replace a game file
                count += 1
            except FileExistsError:
                pass
            if not cached(row, True):
                raise ValueError('模型缓存校验失败 ' + row['name'])
    return count, len(needed)


def face_size(rows, models, name):
    import math
    import UnityPy
    from music_catalog import unmask_bundle
    UnityPy.config.FALLBACK_UNITY_VERSION = '6000.0.77f1'
    if name not in models or not name.endswith('_face'):
        raise ValueError('找不到脸部模型 ' + name)
    # Costume wrappers often reference a shared base face. Prefer a mesh
    # in the requested bundle and reject ambiguous fallback dependencies.
    root = models[name]
    deps = [i for i in closure(rows, [root]) if i != root
            and rows[i]['name'] in models and rows[i]['name'].endswith('_face')]
    if len(deps) > 32:
        raise ValueError('脸部依赖数量异常')
    sizes = []
    for i in [root] + deps:
        row = rows[i]
        if not 0 < row['size'] <= 128 << 20:
            raise ValueError('脸部资源大小异常')
        for path in row['paths']:
            if not path.is_file() or path.stat().st_size != row['size']:
                continue
            data = path.read_bytes()
            if hashlib.md5(data).hexdigest() == row['md5']:
                break
        else:
            raise ValueError('请先准备脸部模型及依赖 ' + row['name'])
        env = UnityPy.load(unmask_bundle(data, row['name']))
        for obj in env.objects:
            if obj.type.name != 'Mesh':
                continue
            mesh = obj.read()
            if mesh.m_Name != '_CombinedFaceMesh':
                continue
            # Rest mesh only. Width can include ears and earrings.
            v = mesh.m_LocalAABB.m_Extent
            if not (0 < v.y < 2 and 0 < v.z < 2):
                raise ValueError('脸部网格尺寸异常')
            sizes.append(math.sqrt(v.y * v.z))
        if i == root and sizes:
            break
    if len(sizes) != 1:
        raise ValueError('无法确认唯一脸部网格 ' + name)
    return sizes[0]


def measure_head(game, selection):
    body, face, original = selection
    stamp, rows, models, _ = inventory(game)
    if not MODEL.fullmatch(body) or not body.endswith('_body'):
        raise ValueError('无法确定身体模型')
    if not original:
        stem = body.removesuffix('_body')
        original = stem + '_face'
        if original not in models:
            original = stem.split('-', 1)[0] + '-base-0000_face'
    target = face_size(rows, models, original)
    current = target if original == face else face_size(rows, models, face)
    scale = round(1000 * target / current)
    if not 750 <= scale <= 1300:
        raise ValueError('测量结果超出安全范围，请手动调整')
    if manifest_stamp(game) != stamp:
        raise ValueError('资源清单已变更，请重新匹配')
    return dict(scale=scale, original=original)


def run(game, selected, progress=None):
    stamp, rows, models, icons = inventory(game)
    count, total = prepare(game, stamp, rows, models, selected)
    history = game / 'GakuLoader/Cache/gakuactors/model-versions.json'
    try:
        old = json.loads(history.read_text('utf8'))
        recent = set(old['recent']) if old['stamp'] == stamp else models.keys() - set(old['names'])
    except (OSError, KeyError, TypeError, ValueError):
        recent = set()
    ready, parts = {}, {}
    damaged = set()
    for pos, (name, i) in enumerate(models.items(), 1):
        if progress and (pos % 25 == 0 or pos == len(models)):
            progress(f'校验模型及依赖 {pos}/{len(models)}')
        ids = closure(rows, [i])
        for j in ids:
            if j not in ready:
                ready[j] = cached(rows[j], verify=bool(progress))
                if progress and not ready[j] and any(p.exists() for p in rows[j]['paths']):
                    damaged.add(j)
        parts[name] = dict(recent=name in recent, downloaded=all(ready[j] for j in ids))
    if manifest_stamp(game) != stamp:
        raise ValueError('资源清单变更，请重试')
    # Keep the model and costume indexes in one atomic snapshot. Availability
    # depends on mutable game files and is checked again on every launch.
    atomic_write(history, json.dumps(dict(stamp=stamp, names=sorted(models), recent=sorted(recent),
                                          costume_icons=sorted(icons))).encode())
    return dict(parts=parts, icons={x: True for x in icons}, count=count, total=total, stamp=stamp,
                ready=sum(v['downloaded'] for v in parts.values()), damaged=len(damaged))
