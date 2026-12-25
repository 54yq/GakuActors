"""Check pose replays using the same carrier and FBX order before and after fitting."""
import argparse
import json
import math
from pathlib import Path


def covered_hands(source):
    """Only a source with complete, unweighted digits and long weighted cuffs qualifies."""
    if not source or not source.is_file():
        return False
    import numpy as np
    body = json.loads(source.read_text('utf-8-sig'))['M_Body']
    names = {name:i for i,(name,_,_) in enumerate(body['b'])}
    weights = np.asarray(body['w'])
    indices = np.asarray(body['i'])
    points = np.asarray(body['v'])
    if len(names)!=len(body['b']) or len(weights)!=len(points) or weights.shape!=indices.shape:
        return False
    if not np.isfinite(weights).all() or (weights<0).any() or not np.isfinite(points).all():
        return False
    active = set(indices[weights>0].tolist())
    def x(name):
        return np.linalg.inv(body['b'][names[name]][2])[0,3]
    for side in ('L','R'):
        digits = [f'{finger}_{i:02}_{side}' for finger in ('Thumb','Index','Middle','Ring','Pinky') for i in (1,2,3)]
        wrist = 'Wrist_'+side
        if any(n not in names or names[n] in active for n in digits+[wrist]):
            return False
        sign = np.sign(x(wrist))
        tip = max(sign*x(n) for n in digits)
        if not tip>sign*x(wrist)>0:
            return False
        chain = {n for n,i in names.items() if 'Sleeve' in n and '_'+side+'_' in n and i in active}
        for name in chain:
            parent = body['b'][names[name]][1]
            if parent not in chain or sign*x(name)<=tip:
                continue
            driven = ((indices==names[name]) & (weights>0)).any(axis=1)
            if (sign*points[driven,0]>tip).any():
                break
        else:
            return False
    return True


def check(frames, source_parts=None):
    if not frames or not frames[0] or any(len(f)!=len(frames[0]) for f in frames):
        raise ValueError('No model samples')
    result = []
    fingers = {side+'Hand'+digit+str(index) for side in ('Left','Right')
               for digit in ('Thumb','Index','Middle','Ring','Pinky') for index in range(1,4)}
    joints = fingers | {side+name for side in ('Left','Right') for name in
                        ('Hand','Arm','ForeArm','Leg','Foot','UpLeg')}
    for i, poses in enumerate(zip(*frames)):
        tag = poses[0]['profile']
        covered = False
        if tag=='UMA' and len(frames[0])==1 and all(
                not any(p['active'].get(k,0)>0 for k in fingers) for p in poses):
            covered = covered_hands(source_parts)
        required = joints-fingers if covered else joints
        for pose in poses:
            if pose['profile'] != tag or pose['corners'] != poses[0]['corners']:
                raise ValueError(f'{i}: different model in replay')
            if pose['bad'] or not 0 <= pose['weightError'] <= .0001:
                raise ValueError(f'{i}: invalid skin')
            if not required.issubset(k for k,v in pose['active'].items() if v>0):
                raise ValueError(f'{i}: lost limb or finger')
            if not 0 <= pose['armSeam'][0] <= .0002:
                raise ValueError(f'{i}: coincident arm vertices separated')
            if pose['skirtAxis'][1]:
                raise ValueError(f'{i}: skirt enters 40 mm thigh axis probe')
            if not all(math.isfinite(x) for x in pose['regions'].values()):
                raise ValueError(f'{i}: nonfinite edge')
        def peak(key):
            return round(max(p['regions'].get(key,0) for p in poses)*1000,3)
        clearance = [p['skirtAxis'][2] for p in poses if p['skirtAxis'][0]]
        result.append(dict(index=i,profile=tag,poses=len(poses),
                           armSeamMm=round(max(p['armSeam'][0] for p in poses)*1000,4),
                           thighAxisMm=round(1000*min(clearance),2) if clearance else None,
                           peakEdgeGrowthMm={k:peak(k) for k in
                                             ('Arm','ForeArm','Hand','LegBody','LegPanel','Foot',
                                              'Hair','Cloth','Sleeve','Ribbon','Skirt')},
                           weightedDrivers=sorted(k for k in poses[0]['active'] if k.endswith('_S'))))
        if covered:
            result[-1]['handCoverage']='source-weighted-sleeves'
    return result


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('frames', nargs='+', type=Path)
    parser.add_argument('--source-parts', type=Path)
    args=parser.parse_args()
    paths=args.frames
    print(json.dumps(check([[json.loads(line) for line in path.read_text('utf-8-sig').splitlines()]
                            for path in paths],args.source_parts), indent=2))
