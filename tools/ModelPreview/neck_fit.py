"""Native face opening in Head bind coordinates. No original textures are cached."""
import json
import os
from pathlib import Path
import re
import tempfile

def extract(items, anchor):
    import numpy as np
    from UnityPy.helpers.MeshHelper import MeshHandler
    found = []
    for skin, mesh in items:
        h = MeshHandler(mesh)
        h.process()
        p = np.asarray(h.m_Vertices)[:, :3] - anchor
        n = np.asarray(h.m_Normals)[:, :3]
        uv = np.asarray(h.m_UV0)[:, :2]
        edges = {}
        samples = {}
        for tris, ref in zip(h.get_triangles(), skin.m_Materials):
            if not ref.path_id or ref.file_id:
                continue
            mat = ref.read()
            if not mat.m_Name.startswith('m_fce'):
                continue
            idx = np.asarray(tris, dtype=int).reshape(-1, 3)
            idx = idx[np.min(p[idx, 1], axis=1) < .034]
            if not len(idx):
                continue
            tex = next((v.m_Texture for k, v in mat.m_SavedProperties.m_TexEnvs
                        if k == '_BaseMap' and v.m_Texture.path_id), None)
            try:
                image = tex.read().image.convert('RGB') if tex else None
            except Exception:
                image = None
            keys = np.rint(p*100000).astype(int)
            for tri in idx:
                for i, j in zip(tri, (tri[1],tri[2],tri[0])):
                    a,b = tuple(keys[i]),tuple(keys[j])
                    if a == b:
                        continue
                    edge = tuple(sorted((a,b)))
                    edges[edge] = edges.get(edge,0)+1
                    samples[a] = i,image
        adj = {}
        for (a,b),count in edges.items():
            if count == 1:
                adj.setdefault(a,[]).append(b)
                adj.setdefault(b,[]).append(a)
        todo = set(adj)
        while todo:
            first = min(todo)
            stack = [first]
            comp = set()
            while stack:
                v = stack.pop()
                if v not in comp:
                    comp.add(v)
                    stack.extend(adj[v])
            todo -= comp
            if not 8 <= len(comp) <= 96 or any(len(adj[k]) != 2 for k in comp):
                continue
            loop = [first,adj[first][0]]
            while len(loop)<len(comp):
                loop.append(next(v for v in adj[loop[-1]] if v!=loop[-2]))
            pts = p[[samples[k][0] for k in loop]]
            lo,hi = pts.min(0),pts.max(0)
            if not (lo[0]<-.012 and hi[0]>.012 and lo[2]<-.009 and hi[2]>.009
                    and lo[1]>-.06 and hi[1]<.028 and np.abs(pts).max()<.081):
                continue
            rows = []
            for k in loop:
                i,img = samples[k]
                color = [0,0,0]
                if img:
                    x,y = np.clip(uv[i],0,1)
                    color = list(img.getpixel((round(x*(img.width-1)),round((1-y)*(img.height-1)))))
                rows.append([*p[i].tolist(),*n[i].tolist(),*color])
            found.append(rows)
    return found[0] if len(found)==1 else []

def save(folder, face, rows):
    if not rows or not re.fullmatch(r'mdl_chr_[A-Za-z0-9_-]+_face',face):
        return
    write(folder,face,rows)

def write(folder,face,rows):
    folder = Path(folder)
    path = folder/(face+'.json')
    data = json.dumps(rows,allow_nan=False,separators=(',',':')).encode()
    folder.mkdir(exist_ok=True, parents=True)
    if path.exists() and path.stat().st_size==len(data) and path.read_bytes()==data:
        return
    with tempfile.NamedTemporaryFile(dir=folder,delete=False) as f:
        f.write(data)
    try:
        os.replace(f.name,path)
    finally:
        Path(f.name).unlink(missing_ok=True)


def remember(folder, req, out):
    """Save measurements for this precise combination, never reuse stale weights."""
    import hashlib
    result = json.loads((out/'neck-result.json').read_text('utf8'))
    key = dict(card=req['card'], mask=req['mask'], native=req['native'])
    if req['mask'] & 192:
        key.update(face=req.get('face_card'),hair=req.get('hair_card'))
    name = hashlib.sha256(json.dumps(key, sort_keys=True).encode()).hexdigest()
    write(folder, name, dict(selection=key, result=result))
