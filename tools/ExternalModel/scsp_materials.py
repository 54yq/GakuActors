"""SCSP control textures and explicitly selected costume materials."""
from pathlib import Path
import struct
import re


def strand_name(name):
    # Extra segments share the original back/side GLH1 tables. Keep their
    # semantic names distinct from numbered segments and from ornaments.
    stem = re.sub(r'[_-]?[0-9]+$', '', name.casefold())
    if stem in ('pony', 'backhead', 'frontside'):
        return 'Hair_' + name
    return name


def renderer_name(name, materials):
    """Keep SCSP accessories out of the native substring-based strand classifier."""
    if ('hair' in name.casefold() and materials and
            all(m.m_Name.casefold().startswith('m_acce_') for m in materials)):
        return 'Acce_' + re.sub('hair', 'ornament', name, flags=re.I)
    if materials and all(m.m_Name.casefold().startswith('m_hair_') for m in materials):
        return strand_name(name)
    return name


def eye_planes(slots, props):
    """Separate the lit and light-independent shares of one source highlight."""
    import numpy as np
    from UnityPy.export.Texture2DConverter import get_image_from_texture2d

    f = dict(props.m_Floats)
    colors = dict(props.m_Colors)
    uv = colors.get('_IrisUV')
    if (not uv or f.get('_UseParallaxMap') or '_HighlightLightInfluence' not in f
            or not {'_BaseTex', '_IrisTex', '_HighLightTex'} <= slots.keys()):
        return {}
    iris = slots['_IrisTex'].read()
    w, h = min(1024, iris.m_Width), min(1024, iris.m_Height)

    def sample(tex, u, v):
        image = get_image_from_texture2d(tex, flip=False).convert('RGBA')
        a = np.asarray(image, dtype=np.float32)/255
        if tex.m_ColorSpace == 1:
            rgb = a[:, :, :3]
            a[:, :, :3] = np.where(rgb <= .04045, rgb/12.92, ((rgb+.055)/1.055)**2.4)
        def axis(n, size, offset, wrap):
            p = ((np.arange(n, dtype=np.float32)+.5)/n+offset)*size-.5
            i = np.floor(p).astype(np.int32)
            bound = (lambda x: x % size) if wrap == 0 else (lambda x: x.clip(0, size-1))
            return bound(i), bound(i+1), (p-i).astype(np.float32)
        wrap = tex.m_TextureSettings
        x, xx, dx = axis(w, image.width, u, wrap.m_WrapU)
        y, yy, dy = axis(h, image.height, v, wrap.m_WrapV)
        rows = a[:, x]*(1-dx[:, None]) + a[:, xx]*dx[:, None]
        return rows[y]*(1-dy[:, None, None]) + rows[yy]*dy[:, None, None]

    sclera = sample(slots['_BaseTex'].read(), 0, 0)
    eye = sample(iris, uv.r, uv.g)
    high = sample(slots['_HighLightTex'].read(), uv.b, uv.a)
    tint = colors.get('_Color')
    if tint:
        sclera[:, :, :3] *= [tint.r, tint.g, tint.b]
    base = sclera[:, :, :3]*(1-eye[:, :, 3:]) + eye[:, :, :3]*eye[:, :, 3:]
    alpha = high[:, :, 3:]
    influence = min(1., max(0., f['_HighlightLightInfluence']))
    unlit = alpha*(1-influence)
    lit = (base*(1-alpha)+high[:, :, :3]*alpha*influence)/np.maximum(1-unlit, 1e-6)

    def rgba(rgb, opacity):
        rgb = np.where(rgb <= .0031308, rgb*12.92, 1.055*rgb**(1/2.4)-.055)
        return np.rint(np.concatenate((rgb, opacity), 2).clip(0, 1)*255).astype('uint8').tobytes()
    return {5: (29, w, h, rgba(lit, np.ones_like(alpha))),
            6: (30, w, h, rgba(high[:, :, :3], unlit))}


def plane(texture, kind, props):
    import numpy as np
    from PIL import Image
    from UnityPy.export.Texture2DConverter import get_image_from_texture2d

    # Native Texture2D uploads start at UV (0,0), unlike exported PNG files.
    image = get_image_from_texture2d(texture, flip=False).convert('RGB')
    rgb = np.asarray(image, dtype=np.float32) / 255
    if texture.m_ColorSpace == 1:
        rgb = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
    r, g, b = rgb.transpose(2, 0, 1)
    f = dict(props.m_Floats)
    if kind == 0:
        if r.min() == 1 or not f.get('_ShadeEffect', 1):
            return None
        result = 1 - (1 - r) * f.get('_ShadeEffect', 1)
    elif kind == 3:
        tint = dict(props.m_Colors).get('_SpecularColor')
        gain = (tint.r*.2126 + tint.g*.7152 + tint.b*.0722) if tint else 1
        result = np.stack((1 - g*f.get('_Roughness', 1), b*f.get('_Metallic', 0), r*gain), axis=2)
    elif kind == 2:
        # Convert the saved extrusion width relative to a standard dress shell.
        result = r * (f.get('_OutlineWidth', .0006) / .0006)
    elif kind == 4:
        result = r * (1 + (g-r)/np.maximum(r, 1/2048))
    else:
        result = r
    out = Image.fromarray(np.rint(result.clip(0, 1)*255).astype('uint8'))
    out.thumbnail((1024, 1024), Image.Resampling.BOX)
    wrap = texture.m_TextureSettings
    flags = (kind & 3) | ((kind & 4) << 2) | (4 if wrap.m_WrapU == 1 else 0) | (8 if wrap.m_WrapV == 1 else 0)
    return flags, *out.size, out.tobytes()


def dress_blend(mat):
    # SCSP stores the active factors separately from the legacy _SrcBlend.
    f = dict(mat.m_SavedProperties.m_Floats)
    return ('_dress_' in mat.m_Name.lower() and 3000 <= mat.m_CustomRenderQueue < 4000
            and f.get('_BlendSrcFactor') == 5 and f.get('_BlendDstFactor') == 10
            and f.get('_UseAlphaClip') == 0)


def dress_state(mat):
    """Hashable so conflicting submeshes cannot inherit a neighbour's state."""
    if not dress_blend(mat):
        return None
    props = mat.m_SavedProperties
    floats = dict(props.m_Floats)
    state = {k: floats[k] for k in ('_ZWrite', '_Cull', '_LightInfluence', '_ShadeEffect',
                                    '_ShadowEdgeSmoothness') if k in floats}
    if floats.get('_ShadeOn') == 0:
        state['_ShadeEffect'] = 0
    tint = dict(props.m_Colors).get('_Color')
    state['_AlphaGain'] = tint.a if tint else 1
    state['queue'] = mat.m_CustomRenderQueue
    return tuple(sorted(state.items()))


def dress_bindings(blends):
    return {key: dict(next(iter(states))) for key, states in sorted(blends.items())
            if len(states) == 1 and None not in states}


def costume_materials(env, parts):
    # Contacts are material-only prefabs. Do not pick up arbitrary
    # variants carried by shared head dependencies.
    result = {}
    for slot in ('eye_l','eye_r'):
        match = re.fullmatch(r'm_acce_8(\d{4})_[a-z0-9]+_(l1|r1)_(\d+)', Path(parts.get(slot,'')).stem)
        if not match:
            continue
        number, side, actor = match.groups()
        if not parts.get('head','').endswith('/m_head_'+actor+'.prefab'):
            continue
        if slot!='eye_'+side[0]:
            continue
        names = ['m_eye_'+side[0]+'_'+number,'m_eye_l_'+number]
        for name in names:
            matches = [m for o in env.objects if o.type.name=='Material'
                       for m in [o.read()] if m.m_Name.lower()==name]
            if len(matches)==1:
                result[slot] = matches[0].m_SavedProperties
                break
    return result


def collect(job, blends=None, parts=None, warnings=None):
    import UnityPy
    inputs = sorted((job/'source').glob('*.bundle'))
    if not inputs:
        return {}
    env = UnityPy.load(*map(str, inputs))
    overrides = costume_materials(env, parts or {})
    bindings, cache = {}, {}
    for obj in env.objects:
        if obj.type.name != 'SkinnedMeshRenderer':
            continue
        renderer = obj.read()
        mesh = renderer.m_Mesh.read()
        name = mesh.m_Name.split('(')[0].lower()
        if name in ('face_close', 'roomshoes') or name.startswith('ca_'):
            continue
        materials = [ref.read() for ref in renderer.m_Materials[:len(mesh.m_SubMeshes)]]
        name = renderer_name(name, materials).lower()
        for mat in materials:
            props = mat.m_SavedProperties
            if (warnings is not None and '_dress_' in mat.m_Name.lower()
                    and 3000 <= mat.m_CustomRenderQueue < 4000
                    and not dress_blend(mat) and dict(props.m_Floats).get('_UseAlphaClip')!=1):
                warnings.add(mat.m_Name)
            slots = {k:v.m_Texture for k,v in props.m_TexEnvs if v.m_Texture.path_id}
            if name in ('eyesclera_l', 'eyesclera_r') and '_IrisTex' in slots:
                stem = slots['_IrisTex'].read().m_Name.lower().removesuffix('_col')
                key = (name + '/' + stem + '_composite').encode()
                custom = overrides.get('eye_'+name[-1])
                if custom:
                    props = custom
                    slots = {k:v.m_Texture for k,v in props.m_TexEnvs if v.m_Texture.path_id}
                for kind, data in eye_planes(slots, props).items():
                    if bindings.setdefault((key, kind), data) != data:
                        bindings[key, kind] = None
                continue
            if mat.m_Name == 'Lit' or '_MainTex' not in slots:
                continue
            key = (name + '/' + slots['_MainTex'].read().m_Name.lower()).encode()
            if blends is not None:
                # Submeshes sharing a key must agree. A texture alone cannot
                # distinguish a cutout from a translucent garment.
                modes = blends.setdefault(key.decode(), set())
                modes.add(dress_state(mat))
            skin = name.startswith('bodyskin') or name == 'face'
            if 'hair' in name and '_AngelRingTex' in slots:
                tint = dict(props.m_Colors).get('_AngelRingColor')
                if tint and tint.r == tint.g == tint.b and 0 <= tint.r <= 1:
                    data = (19, 1, 1, bytes([round(tint.r*255)]))
                    if bindings.setdefault((b'@ring', 7), data) != data:
                        bindings[b'@ring', 7] = None
            for kind, slot in enumerate(('_ShadeTex','_RimEffectTex','_OutlineTex','_SpecularMap','_RimEffectTex')):
                if slot not in slots or (kind == 0 and not skin):
                    continue
                if kind == 3 and (skin or not any(k in mat.m_Name.lower() for k in ('_dress_', '_acce_'))
                                  or '_SPECULAR_ON' not in mat.m_ValidKeywords):
                    continue
                identity = (id(mat.object_reader.assets_file), mat.object_reader.path_id, kind)
                if identity not in cache:
                    cache[identity] = plane(slots[slot].read(), kind, props)
                data = cache[identity]
                pair = key, kind
                if bindings.setdefault(pair, data) != data:
                    bindings[pair] = None  # ambiguous mesh and diffuse pair
    groups = {}
    for (key, _), data in bindings.items():
        if data is not None:
            groups.setdefault(data, []).append(key)
    return groups


def pack(job, destination, card=None, parts=None):
    """Write only in the import staging directory, before the atomic publish."""
    blends = {}
    warnings=set()
    groups = collect(Path(job), blends, parts, warnings)
    if card is not None:
        warnings.update(k for k,modes in blends.items() if len(modes)>1)
        if warnings:
            card['materialWarnings']=sorted(warnings)[:24]
        states = dress_bindings(blends)
        if states:
            card['scspDressBlend'] = list(states)
            card['scspDressState'] = states
    if not groups:
        return 0
    if len(groups) > 512 or sum(len(p[-1]) for p in groups) > 32*1024**2:
        raise ValueError('SCSP control texture budget exceeded')
    with Path(destination).open('wb') as out:
        out.write(struct.pack('<4sH', b'SCM2', len(groups)))
        for (flags, w, h, pixels), keys in sorted(groups.items(), key=lambda item: sorted(item[1])):
            out.write(struct.pack('<4H', flags, w, h, len(keys)))
            for key in sorted(keys):
                if len(key) > 512 or len(keys) > 128:
                    raise ValueError('SCSP material binding too large')
                out.write(struct.pack('<H', len(key)) + key)
            out.write(pixels)
    return len(groups)
