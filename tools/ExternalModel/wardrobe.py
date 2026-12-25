"""SCSP prefab inventory and isolated assembly for the direct importer."""
from pathlib import Path
import hashlib
import json
import re
import shutil
import tempfile

LABEL = {'head':'头部', 'dress':'服饰', 'hair':'发型', 'headwear':'发饰',
         'glasses':'眼镜', 'earring':'耳饰', 'acce9':'妆容', 'eye_l':'左眼', 'eye_r':'右眼'}
REQUIRED = ('head', 'dress', 'hair')


def read(path):
    return json.loads(path.read_text('utf-8-sig'))


def identify(prefab):
    stem = Path(prefab).stem.lower()
    if not re.fullmatch(r'm_(head|hair|dress|acce)_[a-z0-9_]+', stem):
        raise ValueError('无法识别部件 '+stem)
    _, kind, value = stem.split('_', 2)
    if kind == 'acce':
        slot = {'0':'headwear','1':'glasses','2':'earring'}.get(value[0], 'acce'+value[0])
        actor = value.split('_')[-1]
        if value.startswith('8') and value.split('_')[-2] in ('l1','r1'):
            slot = 'eye_'+value.split('_')[-2][0]
    elif kind == 'dress':
        slot = kind
        match = re.match(r'\d+', value.partition('_')[2])
        actor = match[0] if match else ''
    else:
        slot, actor = kind, value.split('_')[0]
    return slot, actor


def selection(job):
    manifest = job/'manifest.json'
    if not manifest.is_file():
        return {}
    data = read(manifest)
    plan = data.get('selected_ids') or read(job/'model.json').get('selection', {}).get('plan', [])
    if not plan:
        plan = [e['id'] for e in data.get('entries',[]) if e.get('type') == 'prefab']
    parts = {}
    for prefab in plan:
        if not re.match(r'm_(head|hair|dress|acce)_', Path(prefab).name, re.I):
            continue
        slot, actor = identify(prefab)
        if slot in parts and parts[slot] != prefab:
            raise ValueError('同一栏有多个部件，请分开导入')
        parts[slot] = prefab
    actors = {identify(p)[1] for p in parts.values()} - {''}
    if len(actors) > 1:
        raise ValueError('部件属于不同人物，无法组合')
    return parts


def token(parts):
    return hashlib.sha256(json.dumps(parts, sort_keys=True).encode()).hexdigest()[:20]


def revision(job):
    # Same content identity as GakuResource model_sync.fingerprint.
    entries = read(job/'manifest.json')['entries']
    data = sorted((e['id'],e['file'],e['size']) for e in entries
                  if not e['id'].endswith(('.shader','/remote_monoscript.bundle')))
    return hashlib.sha256(json.dumps(data,separators=(',',':')).encode()).hexdigest()


def card_revision(row, library, parts):
    if row.get('outfitRevision'):
        return row['outfitRevision']
    original = Path(row.get('originalSource') or '')
    jobs = [library.parent/'Wardrobe'/token(parts)]
    if original.is_absolute() and not str(original).startswith('\\\\'):
        jobs.insert(0,original.parent.parent)
    for job in jobs:
        try:
            if selection(job)==parts:
                return revision(job)
        except (OSError,ValueError,KeyError,TypeError):
            continue
    return None


def matches_legacy(card_id, row, parts, job, root):
    """Pre-manifest cards have no accessory list. Only reuse verified default looks."""
    if set(parts) != set(REQUIRED) or card_id != 'scsp_'+Path(parts['dress']).stem:
        return False
    if not Path(parts['hair']).stem.endswith('_001_00000'):
        return False
    source = Path(row.get('source',''))
    if not source.is_absolute() or str(source).startswith('\\\\'):
        return False
    colors = list((job/'media').glob('*_hair_*_col.png'))
    if len(colors) != 1 or not (source.parent/colors[0].name).is_file():
        return False
    live = source.with_suffix('.live')
    if not live.is_file():
        return False
    from live_hair import pack
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        expected = Path(tmp)/'expected.live'
        pack('SCSP', job/'media', expected, bundles=job/'source')
        return expected.read_bytes() == live.read_bytes()


def title(slot, prefab):
    if not prefab:
        return '不佩戴'
    value = Path(prefab).stem.split('_', 2)[2]
    return value if slot != 'hair' else '发型 '+value.split('_', 1)[-1]


def description(parts):
    return ' · '.join(title(k, parts[k]) for k in ('dress','hair') if k in parts) + ''.join(
        ' · '+LABEL.get(k,'配饰')+' '+title(k, parts[k]) for k in sorted(parts) if k not in REQUIRED)


def cache_valid(job, parts, digest):
    try:
        if selection(job)!=parts or revision(job)!=digest:
            return False
        for prefab in parts.values():
            list(resources(job,prefab))
        return all(any((job/'media').glob(pattern)) for pattern in
                   ('*eye_composite.png','*_eye_high.png','*_hair_*_col.png','*_hair_*_Rnoise.png','Hair_RingMask.png'))
    except (ValueError,TypeError,KeyError,OSError):
        return False


def store(library, job, parts, digest=None):
    """Cache source data, never scripts, so a removed download doesn't break outfits."""
    root = library.parent/'Wardrobe'
    root.mkdir(parents=True, exist_ok=True)
    key = token(parts)
    target = root/key
    if digest and target.is_dir() and not cache_valid(target,parts,digest):
        target=root/(key+'-'+digest[:16])
        if target.is_dir() and not cache_valid(target,parts,digest):
            raise ValueError('已有版本缓存不完整，请检查 '+str(target))
    for prefab in parts.values():
        # Validate every transitive dependency before publishing the inventory.
        list(resources(job, prefab))
    if target.is_dir():
        return target
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        draft = Path(tmp)/'job'
        for folder, pattern in [('media','*.png'), ('source','*.bundle')]:
            (draft/folder).mkdir(parents=True)
            for path in (job/folder).glob(pattern):
                if path.resolve().parent != job.resolve()/folder:
                    raise ValueError('部件路径越界')
                shutil.copyfile(path, draft/folder/path.name)
        for file in ('model.json','manifest.json'):
            shutil.copyfile(job/file, draft/file)
        draft.rename(target)
    return target


def provider(library):
    path = Path((library.parent/'Import/outfit-provider.txt').read_text('utf-8-sig').strip())
    if not path.is_absolute() or str(path).startswith('\\\\'):
        raise ValueError('请配置本机资源下载器')
    return path


def catalog(library):
    root = provider(library)/'data/catalogs'
    pointer = root/'active-models.txt'
    if not pointer.exists():
        return root
    name = pointer.read_text('ascii').strip()
    if not re.fullmatch(r'scsp-[a-zA-Z0-9-]+', name):
        raise ValueError('模型清单路径无效')
    return root/name


def outfits(library):
    try:
        return read(catalog(library)/'scsp-outfits.json')
    except (OSError, ValueError):
        return {}


def inventory(library):
    plans = {frozenset(r['plan']):r.get('revision') for r in outfits(library).values()}
    preferred = {}
    groups = {}
    sources = {}
    presets = {}
    root = library.parent/'Wardrobe'
    jobs = [(p, '') for p in sorted(root.glob('*')) if p.is_dir()]
    for card in sorted(library.glob('*.json')):
        try:
            if card.stat().st_size > 65536:
                continue
            row = read(card)
            if row.get('wardrobeRuntime'):
                continue
            if row.get('game','').upper() != 'SCSP':
                continue
            if isinstance(row.get('outfit'),dict) and all(row['outfit'].get(k) for k in REQUIRED):
                presets[card.stem] = (row['outfit'], row['costume'])
                key=frozenset(row['outfit'].values())
                if row.get('outfitRevision') and row['outfitRevision']==plans.get(key):
                    preferred[key]=card.stem
            elif row.get('originalSource'):
                original = Path(row['originalSource'])
                if original.is_absolute() and not str(original).startswith('\\\\'):
                    jobs.append((original.parent.parent, card.stem))
        except (OSError, ValueError, KeyError, AttributeError):
            continue
    pending = []
    for job, card in jobs:
        try:
            parts = selection(job)
            if not parts or not (job/'source').is_dir():
                continue
            row = read(job/'model.json')['row']
            actor = next((identify(v)[1] for v in parts.values() if identify(v)[1]), '')
            if not actor:
                pending.append((job, parts, row['name']))
                continue
            group = groups.setdefault(actor, dict(name=row['name'], options={}, presets=[]))
            digest=plans.get(frozenset(parts.values()))
            current=bool(digest and job.name==token(parts)+'-'+digest[:16])
            for slot, prefab in parts.items():
                if current:
                    sources[actor,prefab]=job
                else:
                    sources.setdefault((actor, prefab), job)
                group['options'].setdefault(slot, {})[prefab] = title(slot, prefab)
            if all(k in parts for k in REQUIRED):
                info = read(job/'model.json').get('selection',{})
                label = ('套装 '+str(info['set_id'])+' · ' if info.get('set_id') else '') + description(parts)
                if info.get('missing'):
                    label = '部分缺失 · '+label
                presets[card or token(parts)] = (parts, label)
        except (OSError, ValueError, KeyError, IndexError, TypeError):
            continue
    for job, parts, name in pending:
        matches = [k for k,g in groups.items() if g['name'] == name]
        actor = matches[0] if len(matches) == 1 else 'name:'+name
        group = groups.setdefault(actor, dict(name=name, options={}, presets=[]))
        for slot,prefab in parts.items():
            sources.setdefault((actor,prefab),job)
            group['options'].setdefault(slot,{})[prefab] = title(slot,prefab)
    for key,(parts,label) in presets.items():
        actor = identify(parts['head'])[1]
        group = groups.get(actor)
        if group and all(x in group['options'].get(k,{}) for k,x in parts.items()):
            existing = next((p for p in group['presets'] if p['parts']==parts), None)
            if existing is None:
                group['presets'].append(dict(id=key, label=label, parts=parts,
                    official=frozenset(parts.values()) in plans))
            else:
                if '套装 ' in label:
                    existing['label'] = label
                if key.startswith('scsp_'):
                    existing['id'] = key
    for actor, group in groups.items():
        for preset in group['presets']:
            preset['id']=preferred.get(frozenset(preset['parts'].values()),preset['id'])
        group['actor'] = actor
        slots = group.pop('options')
        order = list(REQUIRED) + sorted(set(slots)-set(REQUIRED))
        group['slots'] = [dict(key=k, name=LABEL.get(k,'配饰 '+k[4:]),
            choices=[dict(id=x, label=y) for x,y in
                     (list(sorted(slots.get(k,{}).items())) if k in REQUIRED else
                      [('', '不佩戴')]+list(sorted(slots[k].items())))]) for k in order]
    return groups, sources


def resources(job, prefab):
    manifest = read(job/'manifest.json')
    entries = {x['id']:x for x in manifest['entries']}
    files = {x['file']:x for x in manifest['outputs']}
    todo, seen = [prefab], set()
    while todo:
        key = todo.pop()
        if key in seen:
            continue
        seen.add(key)
        entry = entries[key]
        output = files[entry['file']]
        path = (job/output['output']).resolve()
        if path.parent != job.resolve()/'source' or path.suffix.lower() != '.bundle':
            raise ValueError('部件资源路径无效')
        if hashlib.sha256(path.read_bytes()).hexdigest() != output['sha256']:
            raise ValueError('部件源文件不完整 '+key)
        yield key, path, output['sha256']
        todo.extend(dep if dep in entries else 'root/assetbundles/'+dep for dep in entry['dependencies'])


def part_source(sources, actor, slot, prefab, cross=False):
    if identify(prefab)[0] == slot:
        if (actor, prefab) in sources:
            return sources[actor, prefab]
        if cross is True:
            for (_, asset), job in sources.items():
                if asset == prefab:
                    return job
    raise ValueError('部件与人物或栏位不匹配')


def assemble(library, actor, parts, dest, cross=False):
    groups, sources = inventory(library)
    group = groups[actor]
    if not all(parts.get(k) for k in REQUIRED):
        raise ValueError('请先补齐头部、服饰和发型')
    bundles = {}
    media = dest/'media'
    media.mkdir(parents=True)
    (dest/'source').mkdir()
    for slot, prefab in parts.items():
        job = part_source(sources, actor, slot, prefab, cross)
        for key,path,digest in resources(job, prefab):
            if key in bundles and bundles[key][1] != digest:
                # The importer does not execute engine scripts or Unity shaders.
                # Prefer the hair provider for shared engine-only dependencies.
                if key.endswith(('.shader','/remote_monoscript.bundle')):
                    if slot=='hair':
                        bundles[key]=path,digest
                    continue
                raise ValueError('部件依赖版本冲突 '+key)
            bundles[key] = path,digest
        patterns = {'head':['*eye_composite.png','*_eye_high.png'],
                    'hair':['*_hair_*_col.png','*_hair_*_Rnoise.png','Hair_RingMask.png'],
                    'dress':['preview.png']}.get(slot, [])
        for pattern in patterns:
            matches = list((job/'media').glob(pattern))
            if len(matches) != 1:
                raise ValueError('部件缺少唯一贴图 '+pattern)
            shutil.copyfile(matches[0], media/matches[0].name)
    # Match the downloader's renderer order, independent of the order of UI clicks.
    def order(key):
        name = Path(key).name.lower()
        for i, prefix in enumerate(('m_acce_', 'm_dress_', 'm_head_', 'm_hair_')):
            if name.startswith(prefix) and name.endswith('.prefab'):
                return i, key
        return 4, key
    for i,key in enumerate(sorted(bundles, key=order)):
        path = bundles[key][0]
        shutil.copyfile(path, dest/'source'/f'{i:05}.bundle')
    row = dict(game='scsp', name=group['name'], key='scsp_look_'+token(parts), dress=description(parts))
    (dest/'model.json').write_text(json.dumps(dict(row=row)), 'utf8')
