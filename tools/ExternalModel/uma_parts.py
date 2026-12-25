"""UMA source mesh roles and validation shared by import and staging."""
from pathlib import Path
import json
import re


def roles(parts):
    # Cheek is a facial effect overlay. Do not turn it into permanent geometry.
    result = {}
    for name in ('M_Body', 'M_Face', 'M_Mayu', 'M_Hair', 'M_Tail'):
        if name in parts:
            result[name] = name
        elif name not in ('M_Mayu', 'M_Tail'):
            raise ValueError('Missing UMA renderer: '+name)
    for name in parts:
        if name in result or name == 'M_Cheek':
            continue
        match = re.fullmatch(r'(M_Body|M_Hair)_(?:Prop|Alpha)[0-9]+', name)
        if not match:
            raise ValueError('Unsupported UMA renderer: '+name)
        result[name] = match[1]
    return result


def batches(part, role):
    faces = part['f']
    # The outline pass can repeat the entire diffuse index buffer.
    if role != 'M_Face' and len(faces)==2 and faces[0]==faces[1]:
        return faces[:1]
    return faces


def attachments(job):
    path = job/'parts.json'
    if not path.is_file():
        return {}
    parts = json.loads(path.read_text('utf-8-sig'))
    return {name:sum(map(len, batches(parts[name], role))) for name,role in roles(parts).items()
            if name != role}


def verify(source, expected):
    if not expected:
        return
    report = json.loads((Path(source).parent/'source-report.json').read_text('utf-8'))
    for name, count in expected.items():
        if count <= 0 or report.get(name, {}).get('triangles') != count:
            raise ValueError('UMA attachment missing or incomplete: '+name)
