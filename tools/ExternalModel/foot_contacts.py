"""Compare external soles with a carrier skinned by the same captured matrices."""
import argparse
import json
from pathlib import Path
import numpy as np
from audit_live import load, skin, timeline, vertex


def sole(points, names, side):
    mask = np.array([name in (side+'Foot', side+'ToeBase') for name in names])
    weight = (mask[points['i']]*points['w']).sum(1)
    selected = np.unique(points[weight>.70])
    if not len(selected):
        raise ValueError('Missing '+side+' shoe geometry')
    return selected


def tracks(points, matrices):
    # Reduce in chunks to avoid materialising every corner of every frame.
    height = np.full(len(matrices), np.inf)
    for i in range(0,len(points),180):
        positions = skin(matrices,points[i:i+180])
        height = np.minimum(height,positions[:,:,1].min(1))
    low = points['p'][:,1] < points['p'][:,1].min()+.012
    centre = skin(matrices,points[low])[:,:,[0,2]].mean(1)
    return height,centre


def compare(native, external, matrices, seconds):
    y, centre = tracks(native,matrices)
    ey, ec = tracks(external,matrices)
    # This is a relative test. World floor geometry and intended choreography
    # cannot be recovered from the skin alone.
    support = y<=np.percentile(y,5)+.008
    steady = support[1:] & support[:-1] & (np.diff(seconds)>.015)
    steady &= np.linalg.norm(np.diff(centre,axis=0),axis=1)<.002
    step = np.linalg.norm(np.diff(ec-centre,axis=0),axis=1)
    difference = (ey-y)[support]*1000
    if not np.isfinite(difference).all() or not np.isfinite(step).all():
        raise ValueError('Nonfinite sole track')
    return dict(samples=int(support.sum()),stationarySamples=int(steady.sum()),
                restMm=round(float(external['p'][:,1].min())*1000,3),
                heightMm=np.round(np.percentile(difference,[5,50,95]),3).tolist(),
                soleStepP95mm=round(float(np.percentile(step[steady],95))*1000,3) if steady.any() else None)


def check(folder, reference):
    names,bind,parts = load(folder)
    external = np.concatenate([v for part,v in parts if not part['native']])
    with np.load(reference,allow_pickle=False) as bank:
        native = bank['vertices']
        if native.dtype!=vertex or native.ndim!=1:
            raise ValueError('Expected audit_live.vertex carrier geometry')
        native['i'] = np.array([names.index(k) for k in bank['names']])[native['i']]
    frames,t,stats = timeline(folder,len(names))
    if not stats['complete']:
        raise ValueError('Incomplete performance')
    stride = 6
    matrices = frames['m'][::stride].transpose(0,1,3,2)@bind
    result = {side:compare(sole(native,names,side),sole(external,names,side),
                           matrices,t[::stride]) for side in ('Left','Right')}
    (folder/'feet.json').write_text(json.dumps(result,indent=2),'utf8')
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference',type=Path)
    parser.add_argument('folders',nargs='+',type=Path)
    args = parser.parse_args()
    for folder in args.folders:
        print(folder.name,check(folder,args.reference),flush=True)
