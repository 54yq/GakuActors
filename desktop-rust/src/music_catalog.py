"""Read a local Octo manifest and locate cached game music.

Manifest format and key derivation: kishidanatsumi/gkmasToolkit,
ManifestDecryptor.py and octodb.proto (see README.md).
Requires PyCryptodome. Export uses UnityPy for Live audio or vgmstream for AWB.
"""
import argparse
import hashlib
import json
import struct
import subprocess
import tempfile
import shutil
import sys
import os
import re
from pathlib import Path

if '__file__' in globals():
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'GakuActors.Desktop.deps'))
from Crypto.Cipher import AES
from Crypto.Util.Padding import unpad


def fields(buf):
    pos = 0
    def varint(pos):
        value = shift = 0
        while True:
            if pos >= len(buf) or shift > 63:
                raise ValueError('invalid protobuf varint')
            byte = buf[pos]
            pos += 1
            value |= (byte & 127) << shift
            if byte < 128:
                return value, pos
            shift += 7
    while pos < len(buf):
        tag, pos = varint(pos)
        number, wire = tag >> 3, tag & 7
        if not number:
            raise ValueError('invalid protobuf field')
        if wire == 0:
            value, pos = varint(pos)
        elif wire == 2:
            length, pos = varint(pos)
            if length > len(buf) - pos:
                raise ValueError('truncated protobuf field')
            value = buf[pos:pos + length]
            pos += length
        elif wire in (1, 5):
            size = 8 if wire == 1 else 4
            value = buf[pos:pos + size]
            if len(value) != size:
                raise ValueError('truncated protobuf field')
            pos += size
        else:
            raise ValueError('unsupported protobuf wire type')
        yield number, value


def read_catalog(manifest, cache):
    data = manifest.read_bytes()
    if len(data) < 17 or data[0] != 1:
        raise ValueError('unrecognized manifest header')
    key = hashlib.md5(b'1nuv9td1bw1udefk').digest()
    iv = hashlib.md5(b'LvAUtf+tnz').digest()
    data = unpad(AES.new(key, AES.MODE_CBC, iv).decrypt(data[1:]), 16)
    if data[:16] != hashlib.md5(data[16:]).digest():
        raise ValueError('manifest checksum mismatch')
    revision = None
    result = []
    for number, value in fields(data[16:]):
        if number == 1:
            revision = value
        if number not in (2, 4):
            continue
        item = dict(fields(value))
        name = item.get(3, b'').decode('utf-8')
        is_live = number == 2 and name.startswith('sud_music_live_')
        is_bgm = name.startswith(('sud_bgm_', 'sud_music_general_bgm_'))
        is_general = number == 4 and (name.startswith('sud_music') or is_bgm) and name.endswith(('.awb', '.acb', '.mp3'))
        if not is_live and not is_general:
            continue
        resource_id = item[1]
        digest = item[10].decode('ascii')
        if len(digest) != 32 or any(c not in '0123456789abcdef' for c in digest):
            raise ValueError('invalid resource hash')
        folder = (('A' if is_live else 'R') + str(resource_id)).encode('ascii').hex().upper()
        suffix = '.mp3' if name.endswith('.mp3') else ''
        path = cache / str(resource_id % 10) / folder / (digest + suffix)
        flat = cache / ('A' + digest + suffix)
        own_path = cache.parents[2] / 'GakuLoader' / 'Cache' / 'gakuactors' / 'music' / digest
        chosen = next((p for p in (path, flat) if p.is_file()), own_path)
        obj = item.get(11, b'').decode('ascii')
        result.append({'id': resource_id, 'name': name, 'size': item.get(4),
                       'md5': digest, 'object_name': obj, 'path': str(chosen),
                       'game_path': str(path),
                       'game_flat_path': str(flat),
                       'cached': chosen.is_file(),
                       'kind': 'live' if is_live else 'bgm' if is_bgm else 'general'})
    locations = {}
    for item in result:
        locations.setdefault(item['md5'], set()).add(item['game_path'])
    for item in result:
        peers = sorted(locations[item['md5']] - {item['game_path']})
        if peers:
            item['game_peer_paths'] = peers
            if item['path'] not in (item['game_path'], item['game_flat_path']):
                existing = next((p for p in peers if Path(p).is_file()), None)
                if existing:
                    item.update(path=existing, cached=True)
    return revision, result


UNIT_PERFORMERS = {
    '001': ('Re;IRIS', ('hski', 'ttmr', 'fktn')),
    '002': ('Begrazia', ('hume', 'hmsz', 'jsna')),
    '003': ('', ('kcna', 'shro')),
    '004': ('', ('amao', 'hrnm')),
    '005': ('', ('kllj', 'ssmk')),
    '006': ('乖轟', ('atbm', 'amao')),
}

UNIT_MEMBER_NAMES = {
    'hski': '花海咲季', 'ttmr': '月村手毬', 'fktn': '藤田ことね',
    'hume': '花海佑芽', 'hmsz': '秦谷美鈴', 'jsna': '十王星南',
    'kcna': '倉本千奈', 'shro': '篠澤広', 'amao': '有村麻央',
    'hrnm': '姫崎莉波', 'kllj': '葛城リーリヤ', 'ssmk': '紫雲清夏',
    'atbm': '雨夜燕',
}

ALL_PERFORMERS = {
    'all': '全员曲', 'studentcouncil': '学生会',
    'teama': 'A 组', 'teamb': 'B 组', 'teamc': 'C 组',
}

CHARACTER_TITLE_FALLBACKS = {'music-char-hkne-001': 'メタモルフォーゼ'}


def without_instrumental(title):
    return re.sub(r'\s*\[Instrumental\]$', '', title)


def bgm_title(name, titles, unit_titles, performers):
    code = name.removesuffix('.awb').removesuffix('.acb')
    code = re.sub(r'^sud_(?:music_general_)?bgm_', '', code)
    match = re.fullmatch(r'(?:adv_inst|general_inst-chorus)-([a-z0-9]+)-(\d{3})(.*)', code)
    if match:
        owner, number, arrangement = match.groups()
        unit_number = {'reiris': '001', 'begrazia': '002'}.get(owner)
        if owner == 'unit':
            unit_number = number
        song = (
            unit_titles.get(unit_number, '') if unit_number else
            without_instrumental(titles.get(f'music-all-{number}-inst', '')) if owner == 'all' else
            titles.get(f'music-char-{owner}-{number}', '')
        )
        if song:
            return f'{song} · BGM{arrangement}'
    context, separator, detail = code.partition('_')
    context_name = {'adv': '剧情', 'produce': '培育', 'general': '通用', 'contest': '竞赛'}.get(context)
    if context_name and separator:
        owner, hyphen, number = detail.partition('-')
        performer = performers.get(owner) or UNIT_MEMBER_NAMES.get(owner)
        if hyphen and performer:
            detail = f'{performer} {number}'
        return f'{context_name} BGM · {detail}'
    return f'BGM · {code}'


def add_titles(entries, game):
    path = game / 'gakumas-local' / 'local-files' / 'masterTrans' / 'Music.json'
    try:
        values = json.loads(path.read_text(encoding='utf-8'))['data']
        titles = {row['id']: row.get('title', '') for row in values if isinstance(row, dict) and 'id' in row}
    except (OSError, ValueError, KeyError, TypeError):
        titles = {}
    try:
        characters = json.loads((game / 'gakumas-local' / 'local-files' / 'masterTrans' / 'Character.json').read_text(encoding='utf-8'))['data']
        performers = {row['id']: row.get('lastName', '') + row.get('firstName', '') for row in characters if isinstance(row, dict) and 'id' in row}
    except (OSError, ValueError, KeyError, TypeError):
        performers = {}
    stage_titles = {}
    try:
        stages = json.loads((game / 'GakuLoader/plugins/GakuStage/UI/native_live_stages.json').read_text(encoding='utf-8-sig'))
        for stage in stages['stages']:
            if isinstance(stage, dict) and isinstance(stage.get('musicTitle'), str):
                stage_titles[stage.get('timelineAssetKey')] = stage['musicTitle']
    except (OSError, ValueError, KeyError, TypeError):
        pass
    # The Live resource uses "unit" in place of the lineup code used by the AWB.
    unit_titles = {'006': 'アンバランス'}
    for music_id, title in titles.items():
        unit = re.fullmatch(r'music-unit-[a-z0-9]+-(\d{3})', music_id)
        if unit and title:
            unit_titles[unit[1]] = title
    for item in entries:
        if item['kind'] == 'bgm':
            item['title'] = bgm_title(item['name'], titles, unit_titles, performers)
            item['performer'] = ''
            continue
        performer = ''
        fallback_performer = ''
        unit_performer = None
        match = re.match(r'^sud_music_(?:live|general)_([a-z0-9]+)-(\d{3})-([a-z0-9]+)(?:_|-|\.)', item['name'])
        title = ''
        if match:
            category, number, performer = match.groups()
            if category == 'all':
                title = (titles.get(f'music-all-{performer}-{number}', '') or
                         titles.get(f'music-all-{number}-{performer}', ''))
                if not title:
                    title = without_instrumental(titles.get(f'music-all-{number}-inst', ''))
                fallback_performer = ALL_PERFORMERS.get(performer, '')
            elif category == 'unit':
                title = titles.get(f'music-unit-{performer}-{number}', '') or unit_titles.get(number, '')
                unit_performer = UNIT_PERFORMERS.get(number)
            elif category == performer:
                music_id = f'music-char-{category}-{number}'
                title = titles.get(music_id) or CHARACTER_TITLE_FALLBACKS.get(music_id, '')
            title = title or stage_titles.get(f'tln_live_{category}-{number}', '')
        item['title'] = title
        item['performer'] = performers.get(performer) or UNIT_MEMBER_NAMES.get(performer, fallback_performer)
        if fallback_performer:
            item['performer_is_group'] = True
        if unit_performer:
            unit_name, member_ids = unit_performer
            members = [performers.get(member) or UNIT_MEMBER_NAMES[member] for member in member_ids]
            item['performer'] = unit_name or '、'.join(members)
            item['performer_members'] = members
            item['performer_is_group'] = True


def hca_streams(path, data=None):
    """Return bounded stream slices from an AFS2 archive, without modifying it."""
    if data is None:
        data = path.read_bytes()
    if data[:4] != b'AFS2' or len(data) < 16:
        raise ValueError('not an AFS2 archive')
    offset_size, id_size = data[5], data[6]
    count, alignment = struct.unpack_from('<IH', data, 8)
    if offset_size not in (2, 4, 8) or id_size not in (2, 4) or not count or count > 4096 or not alignment:
        raise ValueError('unsupported AFS2 header')
    start = 16 + count * id_size
    end = start + (count + 1) * offset_size
    if end > len(data):
        raise ValueError('truncated AFS2 table')
    offsets = [int.from_bytes(data[start+i*offset_size:start+(i+1)*offset_size], 'little') for i in range(count+1)]
    streams = []
    for index in range(count):
        begin = (offsets[index] + alignment - 1) // alignment * alignment
        finish = offsets[index+1]
        if begin < end or finish > len(data) or begin >= finish:
            raise ValueError('invalid AFS2 offsets')
        stream = data[begin:finish]
        if stream[:4] != b'HCA\0':
            raise ValueError('stream is not an unmasked HCA file')
        streams.append(stream)
    return streams


def unmask_bundle(data, name):
    """Undo the name-derived mask on the first 256 bytes (gkmasToolkit)."""
    if data.startswith(b'UnityFS'):
        return data
    raw = name.encode('ascii')
    if not raw or len(data) < 256:
        raise ValueError('invalid Unity asset bundle')
    mask = bytearray(len(raw) * 2)
    for i, byte in enumerate(raw):
        mask[i * 2] = byte
        mask[-1 - i * 2] = (~byte) & 255
    seed = 0x9b
    for byte in mask:
        seed = (((seed & 1) << 7) | (seed >> 1)) ^ byte
    mask = bytes(x ^ seed for x in mask)
    result = bytearray(data)
    for i in range(256):
        result[i] ^= mask[i % len(mask)]
    if not result.startswith(b'UnityFS'):
        raise ValueError('asset bundle header did not decode')
    return bytes(result)


def unity_audio(data, name):
    try:
        import UnityPy
    except ImportError as exc:
        raise ValueError('UnityPy is required to export Live audio') from exc
    UnityPy.config.FALLBACK_UNITY_VERSION = '6000.0.77f1'
    env = UnityPy.load(unmask_bundle(data, name))
    samples = []
    for obj in env.objects:
        if obj.type.name == 'AudioClip':
            samples.extend(obj.read().samples.values())
    if len(samples) != 1:
        raise ValueError('expected exactly one audio sample in the Live bundle')
    if samples[0][:4] != b'RIFF' or samples[0][8:12] != b'WAVE':
        raise ValueError('Live audio decoder did not produce a WAV file')
    return samples[0]


def verify_registered(item, path=None):
    path = Path(path or item['game_path'])
    if not path.is_file():
        raise FileNotFoundError(f"游戏原始缓存尚未落盘：{item['name']}")
    sidecar = path.with_name('.meta')
    if not sidecar.is_file() or sidecar.stat().st_size != 8:
        raise FileNotFoundError(f"游戏缓存元数据尚未落盘：{item['name']}")
    with path.open('rb') as stream:
        checksum = hashlib.file_digest(stream, 'md5').hexdigest()
    if path.stat().st_size != item['size'] or checksum != item['md5']:
        raise ValueError(f"游戏缓存与清单不一致：{item['name']}")

def require_game_closed():
    """Fail closed if Windows cannot determine whether the game is running."""
    import ctypes
    from ctypes import wintypes

    class ProcessEntry(ctypes.Structure):
        _fields_ = [
            ('size', wintypes.DWORD), ('usage', wintypes.DWORD), ('pid', wintypes.DWORD),
            ('heap', ctypes.c_size_t), ('module', wintypes.DWORD), ('threads', wintypes.DWORD),
            ('parent', wintypes.DWORD), ('priority', wintypes.LONG), ('flags', wintypes.DWORD),
            ('exe', wintypes.WCHAR * 260),
        ]

    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateToolhelp32Snapshot.argtypes = (wintypes.DWORD, wintypes.DWORD)
    kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    for method in (kernel.Process32FirstW, kernel.Process32NextW):
        method.argtypes = (wintypes.HANDLE, ctypes.POINTER(ProcessEntry))
        method.restype = wintypes.BOOL
    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
    if snapshot in (None, ctypes.c_void_p(-1).value):
        raise OSError('无法确认游戏状态，离线下载未写入游戏缓存')
    entry = ProcessEntry()
    entry.size = ctypes.sizeof(entry)
    try:
        if not kernel.Process32FirstW(snapshot, ctypes.byref(entry)):
            raise OSError('无法读取游戏进程，离线下载未写入游戏缓存')
        while True:
            if entry.exe.lower() == 'gakumas.exe':
                raise RuntimeError('OCTO_GAME_STARTED: 游戏已启动，改用游戏原生下载')
            if not kernel.Process32NextW(snapshot, ctypes.byref(entry)):
                if ctypes.get_last_error() != 18:  # ERROR_NO_MORE_FILES
                    raise OSError('无法确认游戏进程列表完整')
                return
    finally:
        kernel.CloseHandle(snapshot)


def download_offline(item, cache, ensure_current):
    """Publish a verified official resource in its observed Octo cache layout."""
    import time
    import urllib.request

    require_game_closed()
    path = Path(item['game_path'])
    if not path.resolve().is_relative_to(cache.resolve()) or not cache.resolve().is_relative_to(cache.parents[2].resolve()):
        raise ValueError('游戏缓存目录指向预期位置之外')
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,256}', item['object_name']):
        raise ValueError('清单的音频下载地址无效')
    path.parent.mkdir(parents=True, exist_ok=True)
    sidecar = path.with_name('.meta')

    def publish(source, target):
        try:
            os.rename(source, target)  # Windows rejects an existing destination.
        except FileExistsError:
            pass

    with tempfile.TemporaryDirectory(prefix='.actors-audio-', dir=path.parent) as temporary:
        folder = Path(temporary)
        if not path.is_file():
            url = 'https://object.asset.game-gakuen-idolmaster.jp/' + item['object_name']
            request = urllib.request.Request(url, headers={'User-Agent': 'GakumasResourceDownloader/0.1'})
            download = folder / 'resource'
            with urllib.request.urlopen(request, timeout=35) as response, download.open('xb') as out:
                checksum = hashlib.md5()
                length = 0
                while block := response.read(262144):
                    length += len(block)
                    if length > item['size']:
                        raise ValueError('音频下载超过清单声明的大小')
                    checksum.update(block)
                    out.write(block)
            if length != item['size'] or checksum.hexdigest() != item['md5']:
                raise ValueError('下载文件的大小或 MD5 与清单不一致')
            ensure_current()
            require_game_closed()
            publish(download, path)
        with path.open('rb') as stream:
            if path.stat().st_size != item['size'] or hashlib.file_digest(stream, 'md5').hexdigest() != item['md5']:
                raise ValueError('现有游戏缓存与清单不一致，请启动游戏更新这份资源')
        if not sidecar.exists():
            ensure_current()
            require_game_closed()
            # .NET DateTime.ToBinary for a local-kind value, as observed in game Octo .meta files.
            ticks = 621355968000000000 + time.time_ns() // 100
            stamp = folder / 'meta'
            stamp.write_bytes(((1 << 63) | ticks).to_bytes(8, 'little'))
            publish(stamp, sidecar)
    verify_registered(item)


def export_audio(item, output, track_number, decoder):
    if output.exists():
        raise FileExistsError(output)
    if not item['cached']:
        raise FileNotFoundError('原始音频尚未缓存，请通过游戏原生下载')
    source_path = Path(item['path'])
    with source_path.open('rb') as source:
        digest = hashlib.md5()
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(chunk)
    if digest.hexdigest() != item['md5']:
        raise ValueError('cached AWB does not match the manifest hash')
    if item['kind'] == 'live':
        if track_number not in (None, 1):
            raise ValueError('该 Live 音源只有一条音轨。')
        wav = unity_audio(source_path.read_bytes(), item['name'])
        with output.open('xb') as out:
            out.write(wav)
        return
    streams = hca_streams(source_path)
    if track_number is None and len(streams) > 1:
        raise ValueError(f'原始资源已就绪，共 {len(streams)} 条音轨。请先选择音轨。')
    track = track_number or 1
    if track > len(streams):
        raise ValueError(f'音轨 {track} 不存在，该资源共有 {len(streams)} 条音轨。')
    if not decoder.is_file():
        raise ValueError('缺少随包的 GakuActors.Vgmstream/vgmstream-cli.exe，请完整解压桌面包。')
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / 'audio.hca'
        dst = Path(tmp) / 'audio.wav'
        src.write_bytes(streams[track - 1])
        # vgmstream's Windows WAV writer cannot open every Unicode path.
        # Use the temporary directory as its working directory and give it ASCII names.
        subprocess.run([str(decoder.resolve()), '-o', dst.name, src.name], cwd=tmp,
                       check=True, stdout=sys.stderr)
        with dst.open('rb') as inp, output.open('xb') as out:
            shutil.copyfileobj(inp, out)


def valid_wav(path):
    try:
        with path.open('rb') as stream:
            header = stream.read(12)
            return (len(header) == 12 and header[:4] == b'RIFF' and header[8:] == b'WAVE'
                    and os.fstat(stream.fileno()).st_size >= int.from_bytes(header[4:8], 'little') + 8)
    except OSError:
        return False


def compiled_filename(item, track):
    def part(value, fallback, limit):
        safe = re.sub(r'[<>:"/\\|?*\x00-\x1f]', '_', value[:limit]).strip().rstrip('. ')
        return safe or fallback

    performer = part(item.get('performer', ''), '无演唱' if item['kind'] == 'bgm' else '未标注演唱者', 30)
    title = part(item.get('title', ''), item['name'].removesuffix('.awb'), 48)
    name = item['name']
    version = ('Live' if item['kind'] == 'live' else 'BGM' if item['kind'] == 'bgm'
               else '伴奏版' if name.endswith('-inst.awb') else '游戏版')
    suffix = f'-track-{track}' if track and track > 1 else ''
    if version == 'Live':
        version = f'Live {name.rsplit("_", 1)[-1]}'
    track_label = f' · 音轨 {track}' if suffix else ''
    return f"{performer} - {title} ({version}{track_label}) [{item['md5']}{suffix}].wav"


def refresh_compiled(game, manifests, entries, decoder):
    """Replace WAVs only when a recorded catalog identifies the old resource."""
    preview = game / 'GakuLoader/Cache/gakuactors/music-preview-v1'
    current = {item['name']: item for item in entries}
    active = {item['md5'] for item in entries}
    stale = {}
    for path in preview.glob('*.wav'):
        match = re.fullmatch(r'([0-9a-f]{32})(?:-track-([0-9]{1,4}))?', path.stem.rsplit(' [', 1)[-1].removesuffix(']'))
        if match and match[1] not in active and valid_wav(path):
            track = int(match[2] or 1)
            if 1 <= track <= 4096:
                stale.setdefault(match[1], []).append((track, path))
    cache = game / 'octo/v1/400'
    owners = {}
    index = preview / 'source-hashes.json'
    try:
        previous = json.loads(index.read_text(encoding='utf-8'))
        for digest in stale.keys() & previous.keys():
            owners[digest] = set(previous[digest])
    except (OSError, ValueError, AttributeError, TypeError):
        pass
    if stale:
        for manifest in manifests[1:]:
            try:
                _, historical = read_catalog(manifest, cache)
            except (OSError, ValueError):
                continue
            for item in historical:
                if item['md5'] in stale:
                    owners.setdefault(item['md5'], set()).add(item['name'])
    latest = manifests[0]
    stamp = latest.stat().st_mtime_ns
    for digest, tracks in stale.items():
        names = owners.get(digest, ())
        for name in names:
            if name not in current:
                break
            item = current[name]
            try:
                for track, _ in tracks:
                    suffix = f'-track-{track}' if track > 1 else ''
                    target = preview / compiled_filename(item, track)
                    if valid_wav(target) or valid_wav(preview / (item['md5'] + suffix + '.wav')):
                        continue
                    with tempfile.TemporaryDirectory(dir=preview) as temp:
                        wave = Path(temp) / 'updated.wav'
                        export_audio(item, wave, track, decoder)
                        if not valid_wav(wave):
                            raise ValueError('新版 WAV 校验失败')
                        if latest.stat().st_mtime_ns != stamp or local_manifests(game)[:1] != [latest]:
                            raise ValueError('游戏清单正在更新，请刷新乐库后重试')
                        os.replace(wave, target)
                item['compiled_updated'] = True
            except Exception as exc:
                item['cache_update_error'] = str(exc)
                if isinstance(exc, FileNotFoundError) and not item['cached']:
                    item['cache_update_needs_download'] = True
                break
        else:
            if names and latest.stat().st_mtime_ns == stamp and local_manifests(game)[:1] == [latest]:
                for _, path in tracks:
                    try:
                        path.unlink(missing_ok=True)
                    except OSError as exc:
                        item['cache_update_error'] = str(exc)
    if latest.stat().st_mtime_ns == stamp and local_manifests(game)[:1] == [latest]:
        sources = {digest: names for digest, names in owners.items()
                   if any(path.is_file() for _, path in stale[digest])}
        for item in entries:
            sources.setdefault(item['md5'], set()).add(item['name'])
        try:
            preview.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=preview) as temp:
                path = Path(temp) / 'source-hashes.json'
                path.write_text(json.dumps({k: sorted(v) for k, v in sources.items()}, sort_keys=True),
                                encoding='utf-8')
                os.replace(path, index)
        except OSError as exc:
            if entries:
                entries[0].setdefault('cache_update_error', str(exc))


def local_manifests(game):
    candidates = (game / 'octo/pdb/400').glob('*/octocacheevai')
    return sorted((p for p in candidates if p.parent.name.isdecimal()),
                  key=lambda p: int(p.parent.name), reverse=True)


def preview_bytes(song, game, mp3, track):
    """Use the scanned manifest entry. Only verified source bytes reach the decoder."""
    if mp3:
        item = dict(name=song['player_mp3_name'], md5=song['player_mp3_md5'],
                    size=song['player_mp3_size'])
        for path in map(Path, song['player_mp3_paths']):
            try:
                verify_registered(item, path)
            except (OSError, ValueError):
                continue
            return path.read_bytes()
        return None
    digest = song['md5']
    paths = [song['game_path'], song['game_flat_path'], *song.get('game_peer_paths', ()),
             game / 'GakuLoader/Cache/gakuactors/music' / digest]
    path = next((p for p in map(Path, paths) if p.is_file()), None)
    if path is None:
        return None
    data = path.read_bytes()
    if hashlib.md5(data).hexdigest() != digest:
        raise ValueError('音频缓存校验失败，请刷新乐库。')
    if song['kind'] == 'live':
        return unity_audio(data, song['name'])
    streams = hca_streams(path, data)
    if not track and len(streams) > 1:
        raise ValueError(f'共有 {len(streams)} 条音轨，请先选择音轨。')
    if track > len(streams):
        raise ValueError('该音轨不存在，请重新选择。')
    return streams[(track or 1) - 1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', type=Path, required=True, help='game root directory')
    parser.add_argument('--manifest', type=Path, help='specific octocacheevai; default: newest numeric version')
    parser.add_argument('--json', type=Path, help='write an inventory to this path')
    parser.add_argument('--preview', help='scanned song for in-memory playback')
    parser.add_argument('--mp3', action='store_true')
    parser.add_argument('--filter', default='', help='case-insensitive substring in resource name')
    parser.add_argument('--export', help='exact AWB name to decode to PCM WAV')
    parser.add_argument('--download-offline', help='download an exact audio resource when the game is closed')
    parser.add_argument('--verify-native', help='verify an audio resource and its native Octo cache metadata')
    parser.add_argument('--mp3-path', help='find a verified cached MP3')
    parser.add_argument('--source-status', help='check for an exact audio source before export')
    parser.add_argument('--output', type=Path, help='WAV output path; must not already exist')
    parser.add_argument('--track', type=int, help='one-based AWB track number')
    parser.add_argument('--decoder', type=Path, help='path to the packaged vgmstream executable')
    parser.add_argument('--expect-md5', help='expected catalog hash for the requested export')
    parser.add_argument('--refresh-compiled', action='store_true', help='update compiled WAVs from the latest local manifest')
    args = parser.parse_args()
    if args.preview:
        song = json.loads(args.preview)
        audio = preview_bytes(song, args.game, args.mp3, args.track)
        if audio is None:
            sys.exit(3)
        sys.stdout.buffer.write(audio)
        return
    if bool(args.export) != bool(args.output):
        parser.error('--export and --output must be used together')
    if args.track is not None and (not args.export or args.track < 1):
        parser.error('--track requires --export and a positive track number')
    manifests = local_manifests(args.game)
    if not args.manifest and not manifests:
        raise FileNotFoundError('no local manifest found')
    manifest = args.manifest or manifests[0]
    decoder = args.decoder or args.game / 'GakuActors/GakuActors.Vgmstream/vgmstream-cli.exe'
    revision, entries = read_catalog(manifest, args.game / 'octo' / 'v1' / '400')
    add_titles(entries, args.game)
    by_name = {item['name']: item for item in entries}
    if args.download_offline:
        name = args.download_offline
        item = by_name.get(name)
        if not item or not (name.endswith(('.awb', '.mp3')) or item['kind'] == 'live'):
            raise ValueError('所选音频不在当前游戏清单中')
        stamp = manifest.stat().st_mtime_ns
        def ensure_current():
            if manifest.stat().st_mtime_ns != stamp or local_manifests(args.game)[:1] != [manifest]:
                raise ValueError('游戏清单已更新，请刷新乐库后重试')
        cache = args.game / 'octo/v1/400'
        acb = by_name.get(name[:-4] + '.acb') if name.endswith('.awb') else None
        if acb:
            download_offline(acb, cache, ensure_current)
        download_offline(item, cache, ensure_current)
        return
    if args.mp3_path:
        item = by_name.get(args.mp3_path)
        if not item or not item['name'].endswith('.mp3'):
            raise ValueError('游戏清单没有这个 MP3 音源')
        if args.expect_md5 and args.expect_md5 != item['md5']:
            raise ValueError('游戏资源已更新，请刷新乐库后重试。')
        paths = [item['game_path'], item['game_flat_path'], *item.get('game_peer_paths', ())]
        for path in paths:
            try:
                verify_registered(item, path)
            except (OSError, ValueError):
                continue
            print(path)
            break
        return
    if args.verify_native or args.source_status:
        name = args.verify_native or args.source_status
        item = by_name.get(name)
        if not item or not (name.endswith(('.awb', '.mp3')) or item['kind'] == 'live'):
            raise ValueError('the selected audio is not in the manifest')
        if args.expect_md5 and args.expect_md5 != item['md5']:
            raise ValueError('游戏资源已更新，请刷新乐库后重试。')
        if args.verify_native:
            verify_registered(item)
            acb = by_name.get(name[:-4] + '.acb') if name.endswith('.awb') else None
            if acb:
                verify_registered(acb)
        else:
            print('available' if item['cached'] else 'missing')
        return
    awbs = [item for item in entries if item['name'].endswith('.awb') or item['kind'] == 'live']
    if args.refresh_compiled and not args.manifest:
        refresh_compiled(args.game, manifests, entries, decoder)
    awbs.sort(key=lambda item: item['name'])
    for item in awbs:
        acb = by_name.get(item['name'][:-4] + '.acb') if item['kind'] != 'live' else None
        item['acb_path'] = acb['path'] if acb else None
        item['acb_cached'] = bool(acb and acb['cached'])
        item['acb_game_path'] = acb['game_path'] if acb else None
        item['acb_size'] = acb['size'] if acb else None
        mp3 = by_name.get(item['name'][:-4] + '.mp3') if item['name'].endswith('.awb') else None
        if mp3:
            item['player_mp3_paths'] = [mp3['game_path'], mp3['game_flat_path'], *mp3.get('game_peer_paths', ())]
            item['player_mp3_size'] = mp3['size']
            item['player_mp3_name'] = mp3['name']
            item['player_mp3_md5'] = mp3['md5']
    if args.json:
        payload = json.dumps({'manifest': str(manifest), 'revision': revision, 'songs': awbs}, ensure_ascii=False)
        if str(args.json) == '-':
            print(payload)
            return
        args.json.write_text(payload, encoding='utf-8')
    available = [item for item in awbs if item['cached'] and item['acb_cached']]
    print('manifest:', manifest, 'revision:', revision)
    print('music resources:', len(entries), 'cached pairs:', len(available))
    for item in available:
        if args.filter.lower() in item['name'].lower():
            print(item['name'], item['path'])
    if args.export:
        item = by_name.get(args.export)
        if not item or not (item['name'].endswith('.awb') or item['kind'] == 'live'):
            raise ValueError('the selected audio is not in the manifest')
        if args.expect_md5 and args.expect_md5 != item['md5']:
            raise ValueError('游戏资源已更新，请刷新乐库后重试。')
        export_audio(item, args.output, args.track, decoder)
        print('compiled-name:', compiled_filename(item, args.track))
        print('exported:', args.output)


if __name__ == '__main__':
    main()
