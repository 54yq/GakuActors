"""Stage SCSP outline and surface sidecars outside an installation. No model or card writes."""
import argparse
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scsp_materials as scsp
import wardrobe


def line_keys(source):
    """Match Scsp::Library::read and the SCM1/2 layout without loading pixels."""
    for suffix in ('.scsp2', '.scsp'):
        file = source.with_suffix(suffix)
        if not file.is_file():
            continue
        if file.resolve().parent != source.parent:
            raise ValueError('External control path')
        keys = set()
        budget = 32 * 1024**2
        with file.open('rb') as stream:
            def word():
                return struct.unpack('<H', stream.read(2))[0]
            magic, count = stream.read(4), word()
            if magic not in (b'SCM1', b'SCM2') or count > 512:
                raise ValueError('Invalid SCSP control file')
            for _ in range(count):
                flags, w, h, n = struct.unpack('<4H', stream.read(8))
                if (flags > (31 if magic == b'SCM2' else 15) or
                        not 1 <= w <= 1024 or not 1 <= h <= 1024 or not 1 <= n <= 128):
                    raise ValueError('Invalid SCSP plane')
                channel = scsp.channel(flags)
                for _ in range(n):
                    size = word()
                    if not 1 <= size <= 512:
                        raise ValueError('Invalid SCSP key')
                    key = stream.read(size).decode('utf8')
                    if (key, channel) in keys:
                        raise ValueError('Ambiguous SCSP control')
                    keys.add((key, channel))
                size = w*h*{3:3, 5:4, 6:4}.get(channel, 1)
                budget -= size
                stream.seek(size, 1)
            if budget < 0 or stream.tell() != file.stat().st_size:
                raise ValueError('Invalid SCSP data size')
        if keys:
            return {k for k, channel in keys if channel == 2}
    return set()


def legacy_matches(source, job, parts):
    # A pre-wardrobe card can have the same dress key as a later complete
    # outfit. Accept only its original head, hair and clothing, after checking
    # actual diffuse pixels (PNG encoding may differ).
    from PIL import Image
    if not all(parts.get(k) for k in wardrobe.REQUIRED) or not Path(parts['hair']).stem.endswith('_001_00000'):
        return False
    textures = list(source.parent.glob('*_col.png'))
    if not all(any(tag in p.stem.lower() for p in textures)
               for tag in ('_hair_', '_face_', 'dress_')):
        return False
    for file in textures:
        other = job/'media'/file.name
        if not other.is_file():
            return False
        with Image.open(file) as a, Image.open(other) as b:
            if a.size != b.size or a.convert('RGBA').tobytes() != b.convert('RGBA').tobytes():
                return False
    return True


def job_info(job):
    row = wardrobe.read(job/'model.json')['row']
    if row['game'].upper() != 'SCSP':
        raise ValueError('Not an SCSP source')
    parts = wardrobe.selection(job)
    return job, row['key'], parts, wardrobe.revision(job)


def cached_jobs(root):
    for job in sorted(root.glob('*')):
        if job.is_dir() and job.resolve().parent == root:
            try:
                yield job_info(job)
            except (OSError, ValueError, KeyError, TypeError):
                continue


def dependencies(providers):
    bundles = {}
    for slot, prefab, job in providers:
        if wardrobe.identify(prefab)[0] != slot:
            raise ValueError('Mismatched outfit slot')
        for key, path, digest in wardrobe.resources(job, prefab):
            if key in bundles and bundles[key][1] != digest:
                if key.endswith(('.shader', '/remote_monoscript.bundle')):
                    if slot != 'hair':
                        continue
                else:
                    raise ValueError('Conflicting outfit dependencies')
            bundles[key] = path, digest
    return [path for path, _ in sorted(bundles.values())]


def recover(row, card_id, source, cache):
    parts = row.get('outfit')
    revision = row.get('outfitRevision')
    key = row.get('jobKey') or card_id
    if parts and not all(parts.get(k) for k in wardrobe.REQUIRED):
        raise ValueError('Incomplete outfit')
    original = Path(row.get('originalSource') or '')
    if original.is_absolute() and not str(original).startswith('\\\\'):
        try:
            job, job_key, selected, digest = job_info(original.parent.parent)
            if job_key == key and (not revision or revision == digest):
                if parts and parts == selected:
                    return 'original', dependencies((k, v, job) for k, v in selected.items())
                if not parts and legacy_matches(source, job, selected):
                    return 'legacy', dependencies((k, selected[k], job) for k in wardrobe.REQUIRED)
        except (OSError, ValueError, KeyError, TypeError):
            pass
    matches = []
    for job, job_key, selected, digest in cache:
        if revision and revision != digest:
            continue
        if parts:
            if parts == selected:
                matches.append((job, selected))
        elif key == job_key and legacy_matches(source, job, selected):
            matches.append((job, {k:selected[k] for k in wardrobe.REQUIRED}))
    if len(matches) == 1:
        job, selected = matches[0]
        return 'wardrobe' if parts else 'legacy', dependencies((k, v, job) for k, v in selected.items())
    # A composed outfit need not have a single cached job. Use its exact
    # prefab IDs and reject multiple versions of any shared data dependency.
    if matches or revision or not parts or key != 'scsp_look_' + wardrobe.token(parts):
        raise ValueError('Missing or ambiguous source')
    providers = []
    for slot, prefab in parts.items():
        jobs = [job for job, _, selected, _ in cache if selected.get(slot) == prefab]
        if not jobs:
            raise ValueError('Missing outfit part ' + slot)
        providers.extend((slot, prefab, job) for job in jobs)
    return 'composed', dependencies(providers)


def stage(card, row, cache, output):
    models = (card.parent.parent/'ExternalModels').resolve()
    source = Path(row['source'])
    if (not source.is_absolute() or str(source).startswith('\\\\') or
            source.suffix.lower() != '.fbx' or not source.resolve().is_relative_to(models)):
        raise ValueError('Source outside ExternalModels')
    source = source.resolve(strict=True)
    if not source.is_file():
        raise ValueError('Missing source file')
    origin, inputs = recover(row, card.stem, source, cache)
    states, surfaces = {}, {}
    scsp.collect(None, outlines=states, outline_inputs=inputs, surfaces=surfaces)
    materials = scsp.outline_bindings(states, line_keys(source))
    coverage = scsp.dress_bindings(surfaces)
    if not materials and not coverage:
        raise ValueError('No verified outline or surface data')
    relative = source.relative_to(models).with_suffix('.outline.json')
    data = scsp.outline_bytes(materials, coverage)
    result = dict(origin=origin, file=relative.as_posix(), materials=len(materials),
                  surfaces=len(coverage),
                  lines=sum(m['line'] for m in materials.values()), omitted=len(states)-len(materials))
    if output is None:
        return dict(result, status='verified')
    target = output/relative
    if target.resolve() != target or target.is_symlink() or target.is_relative_to(card.parent.parent):
        raise ValueError('Unsafe output path')
    if target.is_file() and target.stat().st_size == len(data) and target.read_bytes() == data:
        return dict(result, status='unchanged')
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open('xb') as stream:
        stream.write(data)
    return dict(result, status='staged')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--library', type=Path, required=True, help='External card directory')
    parser.add_argument('--output', type=Path, help='Separate staging root mirroring ExternalModels')
    parser.add_argument('--card', action='append', help='Optional card ID, repeatable')
    args = parser.parse_args()
    library = args.library.resolve(strict=True)
    output = args.output.resolve() if args.output else None
    if not library.is_dir() or library.name.lower() != 'external':
        parser.error('Expected the External card directory')
    if output and (output.is_relative_to(library.parent) or library.parent.is_relative_to(output)):
        parser.error('Choose a separate staging root outside the installation')
    cache = list(cached_jobs(library.parent/'Wardrobe'))
    results = {}
    for card in sorted(library.glob('*.json')):
        if args.card and card.stem not in args.card:
            continue
        try:
            if card.resolve().parent != library or card.stat().st_size > 65536:
                raise ValueError('Invalid card')
            row = wardrobe.read(card)
            if row.get('game', '').upper() != 'SCSP':
                continue
            results[card.stem] = stage(card, row, cache, output)
        except Exception as exc:
            results[card.stem] = dict(status='skipped', reason=str(exc))
    for key in args.card or []:
        results.setdefault(key, dict(status='skipped', reason='No matching SCSP card'))
    print(json.dumps(results, ensure_ascii=False, indent=2))
    return int(any(r['status'] == 'skipped' for r in results.values()))


if __name__ == '__main__':
    sys.exit(main())
