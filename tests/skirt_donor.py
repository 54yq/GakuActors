"""Read-only geometric shortlist. Input maps case IDs to skirt_surface JSON.
Usage: python skirt_donor.py NativeSkirt points.json [game_root]
No runtime activation. Distances in Unity model units, assuming comparable scale.
"""
import json
from pathlib import Path
import struct
import sys
import numpy as np


def origin(bind):
    return np.linalg.inv(np.array(bind).reshape(4, 4).T)[:3, 3]


def profile(points, hips):
    # Avoid giving duplicate backfaces and material splits extra votes.
    x, y, z = (np.unique(np.round(points, 5), axis=0) - origin(hips)).T
    r = np.hypot(x, z)
    lo, hi = np.quantile(y, [.03, .97])
    if hi - lo < .04 or len(y) < 60:
        return None
    t = (y - lo) / (hi - lo)
    values = [-lo, hi]
    for start in (0, .33, .66):
        band = (t >= start) & (t <= start + .34)
        if band.sum() < 8:
            return None
        values.extend(np.quantile(r[band], [.5, .9]))
    values.extend(np.quantile(z, [.03, .97]))
    values.append(np.quantile(abs(x), .95))
    v = np.array(values)
    if not np.isfinite(v).all():
        raise ValueError("bad surface")
    return v


def read_skin(path):
    with path.open('rb') as f:
        count, size, n = struct.unpack('<III', f.read(12))
        if not 0 < n <= count or size > 1048576:
            raise ValueError(path)
        rows = json.loads(f.read(size))
        a = np.frombuffer(f.read(), dtype='<3f4,4f4,4u2')
    if len(a) != n or not np.allclose(a['f1'].sum(axis=1), 1, atol=.005):
        raise ValueError(path)
    return a['f0'].astype(float), {name: b for _, name, b in rows}, a, rows


def distances(v, library):
    # Emphasize hem drop and width. No costume/character ID features.
    return np.sqrt(np.average((library-v)**2, axis=1, weights=[4, 1, 2, 2, 1, 1, 1, 1, 1, 1, 2]))


def run(root, surfaces):
    keys, vectors, probes = [], [], []
    excluded = {}
    for p in sorted(root.glob('*/*.skin')):
        points, bones, _, _ = read_skin(p)
        if 'Hips' not in bones:
            excluded[p.stem] = 'no hip anchor'
            continue
        v = profile(points, bones['Hips'])
        if v is None:
            excluded[p.stem] = 'sparse'
            continue
        keys.append(p)
        vectors.append(v)
        probes.append(profile(points[::2], bones['Hips']))
    lib = np.array(vectors)
    # Resampling sanity test and separate nearest other-body baseline.
    loo, resampled = [], []
    body = np.array([p.stem.rsplit('_', 1)[0] for p in keys])
    for i, probe in enumerate(probes):
        loo.append(min(distances(lib[i], lib)[body != body[i]]))
        if probe is not None:
            d = distances(probe, lib)
            resampled.append(int((d < d[i]).sum()) + 1)
    out = dict(usable=len(keys), excluded=excluded, probes=len(resampled),
               top3=sum(rank <= 3 for rank in resampled),
               otherBody=np.quantile(loo, [.5, .9, .95, 1]).tolist(), cases={})
    for name, q in surfaces.items():
        v = profile(q['points'], q['Hips']) if len(q['points']) >= 60 else None
        if v is None:
            out['cases'][name] = None
            continue
        d = distances(v, lib)
        picks = []
        seen = set()
        for i in np.argsort(d, kind='stable'):
            if body[i] in seen:
                continue
            seen.add(body[i])
            picks.append(dict(path=keys[i].relative_to(root).as_posix(), distance=float(d[i]),
                              delta=(lib[i]-v).tolist()))
            if len(picks) == 3:
                break
        out['cases'][name] = dict(shape=v.tolist(), picks=picks)
    return out


def inspect_bundle(env, path):
    # Keep object IDs local to this serialized file. Chain entries point at
    # components, while Quartz references can point directly at GameObjects.
    renderer = int(path.stem.rsplit('_', 1)[1])
    obj = next(o for o in env.objects if o.path_id == renderer and o.type.name == 'SkinnedMeshRenderer')
    objects = obj.assets_file.objects
    go = {i: o.read().m_Name for i, o in objects.items() if o.type.name == 'GameObject'}
    components = {i: o.read_typetree() for i, o in objects.items() if o.type.name == 'MonoBehaviour'}
    trans = {i: o.read_typetree() for i, o in objects.items() if o.type.name == 'Transform'}

    def ref(t):
        return t['m_PathID'] if not t['m_FileID'] else None

    def owner(i):
        return ref((components.get(i) or trans[i])['m_GameObject']) if i in components or i in trans else i

    def name(i):
        return go.get(owner(i), '?')

    def script(c):
        return objects[ref(c['m_Script'])].read().m_ClassName

    sm = obj.read()
    mesh = sm.m_Mesh.read()
    ids = [b.path_id for b in sm.m_Bones]
    _, binds, _, _ = read_skin(path)
    skin = {n for n in binds if n.endswith('_S')}
    actual = {name(i): [getattr(b, f'e{r}{c}') for c in range(4) for r in range(4)]
              for i, b in zip(ids, mesh.m_BindPose)}
    valid = (len(ids) == len(mesh.m_BindPose) == len(actual) and
             path.parent.name == f'{mesh.m_VertexData.m_VertexCount}-{len(ids)}' and
             all(n in actual and np.max(np.abs(np.subtract(actual[n], b))) < 1e-5
                 for n, b in binds.items()))
    dyn = {i: c for i, c in components.items() if 'dynamicCollider' in c and c['m_Enabled']
           and 'Skirt' in name(i)}
    ancestors = {}
    for i in ids:
        if name(i) not in skin:
            continue
        seq = []
        while i in trans and i not in seq:
            seq.append(i)
            i = ref(trans[i]['m_Father'])
        ancestors[name(seq[0])] = [owner(t) for t in seq]
    parents = set().union(*ancestors.values())
    quartz = {i: c for i, c in components.items() if owner(i) in parents and c['m_Enabled']
              and 'Skirt' in script(c) and 'setting' in c}
    chains, roots, missing = [], set(), []
    for i, c in components.items():
        if not c['m_Enabled'] or 'rootBones' not in c:
            continue
        entries = [ref(t) for t in c['rootBones']]
        if not dyn.keys() & set(entries):
            continue
        roots.update(owner(t) for t in entries if t in dyn)
        layers = c['chains']['layers']
        chains.append([name(i), len(entries), len(layers), sum(bool(t['active']) for t in layers)])
        missing.extend(name(t) for t in entries + [ref(b) for a in layers for b in a['bones']]
                       if t != 0 and t not in dyn)
    mask = 0
    for c in dyn.values():
        mask |= c['dynamicCollider']['collisionMask']
    static = [name(i) for i, c in components.items() if c['m_Enabled'] and 'staticCollider' in c
              and c['staticCollider']['collisionMask'] & mask]
    refs = [name(ref(t)) for t in ([c['setting']['referenceBone'] for c in quartz.values()]
            + [c['referenceLimitInfo']['bone'] for c in dyn.values()]) if ref(t) != 0]
    drivers = {owner(i) for i in dyn}
    uncovered = sorted(n for n in skin if n not in ancestors or ancestors[n][0] not in drivers
                       or not roots.intersection(ancestors[n]))
    by_name = {n: next((name(i) for i in seq if i in roots), None) for n, seq in ancestors.items()}
    return dict(rootBinds=by_name if all(n in binds for n in by_name.values()) else None, bind=valid,
                weighted=len(skin), dynamic=len(dyn), quartz=len(quartz),
                chains=chains, refs=sorted(set(refs)), mask=mask, static=sorted(set(static)),
                uncovered=uncovered, foreign=missing,
                scripts=sorted({script(c) for c in [*dyn.values(), *quartz.values()]}))


def audit(root, game, result):
    import gc
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/ExternalModel'))
    import cache_native_skirt as cache
    _, resources, index, _ = cache.model_parts.inventory(game)
    checks = {}
    for path in sorted({p['path'] for v in result['cases'].values() if v for p in v['picks']}):
        key = Path(path).stem.rsplit('_', 1)[0]
        src = next((p for p in resources[index[key]]['paths'] if p.exists()), None)
        if src is None:
            checks[path] = None
            continue
        env = cache.UnityPy.load(cache.unmask_bundle(src.read_bytes(), key))
        checks[path] = inspect_bundle(env, root / path)
        del env
        gc.collect()
    result['bundles'] = checks




def limit_delta(p, fixed, u, v, base, x, shared):
    # Project only the additional displacement. The fixed side never receives
    # corrections. Include short nonzero edges even below the reporting cutoff.
    n = len(p)
    frozen = np.arange(n+len(fixed)) >= n
    frozen[shared] = True
    trial = np.vstack((x, fixed))
    trial[shared] = p[shared]
    for _ in range(32):
        e = trial[v] - trial[u]
        length = np.linalg.norm(e, axis=1)
        bad = length > 2.45*base
        if not bad.any():
            break
        a, b = u[bad], v[bad]
        count = (~frozen[a]).astype(int) + (~frozen[b]).astype(int)
        shift = e[bad]*((1-2.4*base[bad]/length[bad])/np.maximum(1, count))[:, None]
        correction = np.zeros_like(trial)
        np.add.at(correction, a, shift)
        np.add.at(correction, b, -shift)
        degree = np.bincount(np.r_[a, b], minlength=len(trial))
        trial[~frozen] += correction[~frozen]/np.maximum(1, degree[~frozen, None])
    if not np.array_equal(trial[n:], fixed):
        raise ValueError("boundary changed")
    if np.any(np.linalg.norm(trial[v]-trial[u], axis=1) > 2.5*base):
        return p, True
    return trial[:n], False



def stress(path, q, roots):
    # Diagnostic only: nearest sample, with no seam blending or collision
    # correction. Rotate every chain about its own root in model space.
    points, binds, a, rows = read_skin(path)
    names = {i: n for i, n, _ in rows}
    p = np.array(q['points'])
    shift = origin(q['Hips']) - origin(binds['Hips'])
    points += shift
    nearest = np.concatenate([np.argmin(np.sum((chunk[:, None]-points)**2, axis=2), axis=1)
                              for chunk in np.array_split(p, 1+len(p)//96)])
    ids = a['f2'][nearest]
    weights = a['f1'][nearest].astype(float)
    weights /= weights.sum(axis=1, keepdims=True)
    fixed = np.array(q['fixed']).reshape(-1, 3)
    u, v = np.array(q['edges'], dtype=int).T

    def lengths(x):
        all_points = np.vstack((x, fixed))
        return np.linalg.norm(all_points[u]-all_points[v], axis=1)

    base = lengths(p)
    keep = base > .001
    result = dict(p95=float(np.quantile(np.linalg.norm(p-points[nearest], axis=1), .95)),
                  stretch=1., guarded=1., fallback=0, moved=0., retention=[])
    h = np.column_stack([p, np.ones(len(p))])
    translate = np.eye(4)
    translate[:3, 3] = shift
    for degrees in (0, -10, 10):
        r = np.deg2rad(degrees)
        rot = np.eye(3)
        rot[1:, 1:] = [[np.cos(r), -np.sin(r)], [np.sin(r), np.cos(r)]]
        x = np.zeros_like(p)
        for i, name in names.items():
            b = np.array(binds[name]).reshape(4, 4).T
            rest = translate @ np.linalg.inv(b)
            pose = rest.copy()
            if name in roots:
                pivot = origin(binds[roots[name]]) + shift
                pose[:3, :3] = rot @ rest[:3, :3]
                pose[:3, 3] = pivot + rot @ (rest[:3, 3]-pivot)
            w = np.sum(weights*(ids == i), axis=1)
            x += (h @ (pose @ np.linalg.inv(rest)).T)[:, :3]*w[:, None]
        delta = np.linalg.norm(x-p, axis=1)
        if degrees == 0:
            result['rest'] = float(delta.max())
            if not result['rest'] < 1e-7:
                raise ValueError("rest mismatch")
        result['stretch'] = max(result['stretch'], float((lengths(x)[keep]/base[keep]).max()))
        result['moved'] = max(result['moved'], float(delta.max()))
        if degrees:
            guarded, fallback = limit_delta(p, fixed, u, v, base, x, q['shared'])
            result['fallback'] += int(fallback)
            result['guarded'] = max(result['guarded'], float((lengths(guarded)[keep]/base[keep]).max()))
            result['retention'].append(float(np.linalg.norm(guarded-p)/max(np.linalg.norm(x-p), 1e-12)))
    return result


def compare(root, data, surfaces):
    for key, case in data['cases'].items():
        if not case:
            continue
        for p in case['picks']:
            b = data['bundles'][p['path']]
            if (not b or not b['bind'] or b['uncovered'] or b['foreign'] or '?' in b['refs']
                    or not b['static'] or not b['quartz'] or not b['rootBinds']):
                continue
            p['stress'] = stress(root/p['path'], surfaces[key], b['rootBinds'])



if __name__ == '__main__':
    root = Path(sys.argv[1])
    surfaces = json.loads(Path(sys.argv[2]).read_bytes())
    data = run(root, surfaces)
    if len(sys.argv) > 3:
        audit(root, Path(sys.argv[3]), data)
        compare(root, data, surfaces)
    print(json.dumps(data, indent=2))
