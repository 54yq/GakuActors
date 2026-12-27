"""SCSP control textures and explicitly selected costume materials."""
from pathlib import Path
import json
import struct
import re


def hair_container(path, kind):
    return re.fullmatch(r'm_hair_[a-z0-9_]+\.' + kind, Path(path).name.casefold()) is not None


def source_renderers(env):
    # A wardrobe bundle can contain the modelling FBX as a dependency
    # *and* the fitted prefab. Only the latter chooses costume materials.
    files = list(getattr(env, 'container', {}).items())
    prefabs = {ref.assetsfile for path, ref in files if hair_container(path, 'prefab')}
    models = {ref.assetsfile for path, ref in files if hair_container(path, 'fbx')} if prefabs else set()
    embedded = models - prefabs
    return (obj for obj in env.objects if obj.type.name == 'SkinnedMeshRenderer'
            and (not embedded or obj.assets_file not in embedded))


def strand_name(name):
    # Extra segments share the original back/side GLH1 tables. Keep their
    # semantic names distinct from numbered segments and from ornaments.
    stem = re.sub(r'[_-]?[0-9]+$', '', name.casefold())
    # GLH1 readers recognize numbered rear strands, including the nape.
    if stem == 'hairnape':
        return 'backHair-0' + name[len(stem):].lstrip('_-')
    if stem in ('pony', 'backhead', 'frontside'):
        return 'Hair_' + name
    return name


def renderer_name(name, materials):
    """Keep SCSP accessories out of the native substring-based strand classifier."""
    if ('hair' in name.casefold() and materials and
            all(m.m_Name.casefold().startswith('m_acce_') for m in materials)):
        return 'Acce_' + re.sub('hair', 'ornament', name, flags=re.I)
    if materials and all(m.m_Name.casefold().startswith('m_hair_') for m in materials):
        from live_hair import hair_slot
        # Name unfamiliar strands by the original ring-bearing material,
        # never by a substring shared with pins or other accessories.
        if not hair_slot(name) and all(any(k == '_AngelRingTex' and v.m_Texture.path_id
                         for k,v in getattr(getattr(m,'m_SavedProperties',None),'m_TexEnvs',()))
                         for m in materials):
            return 'HairDetail_' + name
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


def unlit_without_outline(shader, cache):
    """Confirm the actual shader. Some Unlit materials retain unused line settings."""
    if not shader:
        return False
    try:
        # A shader may be shared by materials in separate asset files.
        # Cache only within the lifetime of this UnityPy environment.
        key = id(shader.deref()) if hasattr(shader, 'deref') else id(shader)
        if key not in cache:
            form = shader.read().m_ParsedForm
            passes = [p for sub in form.m_SubShaders for p in sub.m_Passes]
            modes = [v for p in passes for k, v in p.m_State.m_Tags.tags if k.upper() == 'LIGHTMODE']
            cache[key] = (form.m_Name == 'Anim2D3D/Character Unlit' and 'UniversalForward' in modes
                          and not any('outline' in v.lower() for v in modes)
                          and not any('outline' in p.m_State.m_Name.lower()
                                      or 'outline' in p.m_UseName.split('/')[-1].lower() for p in passes))
        return cache[key]
    except (OSError, ValueError, LookupError, AttributeError, TypeError, EOFError, struct.error):
        # An optional shader dependency must not erase verified coverage.
        return False


def surface_state(mat, texture, shader_cache=None):
    """Read coverage from the active SCSP material, not a shared atlas or mesh name."""
    # Require both the source material and the diffuse asset family. Face,
    # skin and strand alpha channels can carry unrelated shading data.
    if not any('_' + family + '_' in mat.m_Name.lower() and texture.startswith(family + '_')
               for family in ('dress', 'acce')):
        return None
    props = mat.m_SavedProperties
    f, colors = dict(props.m_Floats), dict(props.m_Colors)
    if len(f) != len(props.m_Floats) or len(colors) != len(props.m_Colors):
        return None
    queue = mat.m_CustomRenderQueue
    cutoff, alpha = f.get('_Cutoff'), getattr(colors.get('_Color'), 'a', None)
    cull, zwrite = f.get('_Cull'), f.get('_ZWrite')
    if (type(queue) is not int or not -1 <= queue <= 5000
            or not all(type(v) in (int, float) and 0 <= v <= 1 for v in (cutoff, alpha))
            or type(cull) not in (int, float) or cull not in (0, 1, 2)
            or type(zwrite) not in (int, float) or zwrite not in (0, 1)):
        return None
    # Some accessory variants omit _UseAlphaClip. Their shader keyword
    # and active factors still distinguish clipping from actual blending.
    clip = f.get('_UseAlphaClip')
    keywords = getattr(mat, 'm_ValidKeywords', None)
    if '_UseAlphaClip' in f and (type(clip) not in (int, float) or clip not in (0, 1)):
        return None
    if keywords is not None:
        tested = '_ALPHATEST_ON' in keywords
        if clip is not None and tested != bool(clip):
            return None
        clip = tested
    factors = f.get('_BlendSrcFactor'), f.get('_BlendDstFactor')
    if clip:
        mode = 'clip'
    elif clip is None or not all(type(v) in (int, float) for v in factors):
        return None
    elif factors == (5, 10):
        mode = 'blend'
    elif factors == (1, 0):
        mode = 'opaque'
    else:
        return None
    state = dict(mode=mode, cutoff=float(cutoff), alpha=float(alpha),
                 cull=int(cull), zwrite=int(zwrite), queue=queue)
    # CharacterOutline's only FORWARD_OUTLINE pass has LightMode LB_Outline02.
    # A disabled pass can still have nonzero width and a valid Line texture.
    if ('LB_Outline02' in (getattr(mat, 'disabledShaderPasses', None) or ())
            or unlit_without_outline(getattr(mat, 'm_Shader', None),
                                     shader_cache if shader_cache is not None else {})):
        state['outline'] = False
    return tuple(sorted(state.items()))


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


def outline_state(props, slots):
    """Keep source units and RGBA. Zero width is an authored opt-out."""
    width = dict(props.m_Floats).get('_OutlineWidth')
    tint = dict(props.m_Colors).get('_OutlineColor')
    if width is None or tint is None:
        return None
    rgba = (tint.r, tint.g, tint.b, tint.a)
    if not all(isinstance(x, (int, float)) and 0 <= x <= 1 for x in (width, *rgba)):
        return None
    return width, rgba, '_OutlineTex' in slots


def outline_bindings(states, lines):
    # Line already contains the width factor. Never substitute a constant
    # for an ambiguous mask or for a missing authored texture.
    result = {}
    for key, values in sorted(states.items()):
        if len(values) != 1 or None in values:
            continue
        width, color, textured = next(iter(values))
        if textured == (key in lines):
            result[key] = dict(width=width, color=list(color), line=textured)
    return result


def outline_bytes(materials, surfaces=None):
    document = dict(version=1, materials=materials)
    if surfaces:
        document['surfaces'] = surfaces
    data = json.dumps(document, allow_nan=False,
                      ensure_ascii=False, sort_keys=True, indent=2).encode('utf8') + b'\n'
    if len(materials) > 128 or len(surfaces or {}) > 128 or len(data) > 65536:
        raise ValueError('SCSP outline budget exceeded')
    return data


def channel(flags):
    # SCM2 keeps the low two channel bits and stores the third above the wrap flags.
    return (flags & 3) | ((flags & 16) >> 2)


def face_shade_on(mat):
    # In CharacterOutline this controls both N.L and the self-shadow
    # comparison. The authored jaw mask is still read with the switch off.
    values = [v for k, v in mat.m_SavedProperties.m_Floats if k == '_ShadeOn']
    if len(values) != 1 or values[0] not in (0, 1):
        return None
    try:
        if mat.m_Shader.read().m_ParsedForm.m_Name == 'Anim2D3D/CharacterOutline':
            return bool(values[0])
    except (OSError, ValueError, LookupError, AttributeError, TypeError, EOFError, struct.error):
        pass
    return None


def face_shade_bindings(states):
    # Keep an empty map when a new export is ambiguous. Missing metadata
    # is reserved for imports predating the switch.
    return {key: next(iter(choices)) for key, choices in sorted(states.items())
            if len(choices) == 1 and None not in choices}


def collect(job, blends=None, parts=None, warnings=None, outlines=None, *, outline_inputs=None,
            surfaces=None, face_shades=None):
    import UnityPy
    # Upgrades can read verified prefab dependencies from different wardrobe
    # jobs, without rebuilding the model or decoding its textures again.
    metadata_only = outline_inputs is not None
    inputs = outline_inputs if metadata_only else sorted((job/'source').glob('*.bundle'))
    if not inputs:
        return {}
    env = UnityPy.load(*map(str, inputs))
    overrides = {} if metadata_only else costume_materials(env, parts or {})
    bindings, cache, shader_cache = {}, {}, {}
    for obj in source_renderers(env):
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
                if metadata_only:
                    continue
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
            texture = slots['_MainTex'].read().m_Name.lower()
            key = (name + '/' + texture).encode()
            if outlines is not None and len(key) <= 512:
                outlines.setdefault(key.decode(), set()).add(outline_state(props, slots))
            if surfaces is not None and len(key) <= 512:
                surfaces.setdefault(key.decode(), set()).add(surface_state(mat, texture, shader_cache))
            if metadata_only:
                continue
            if blends is not None:
                # Submeshes sharing a key must agree. A texture alone cannot
                # distinguish a cutout from a translucent garment.
                modes = blends.setdefault(key.decode(), set())
                modes.add(dress_state(mat))
            if face_shades is not None and name == 'face' and len(key) <= 512:
                face_shades.setdefault(key.decode(), set()).add(face_shade_on(mat))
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
    outlines = {}
    surfaces = {}
    face_shades = {}
    groups = collect(Path(job), blends, parts, warnings, outlines,
                     surfaces=surfaces, face_shades=face_shades)
    if card is not None:
        if face_shades:
            card['scspFaceShadeOn'] = face_shade_bindings(face_shades)
        warnings.update(k for k,modes in blends.items() if len(modes)>1)
        if warnings:
            card['materialWarnings']=sorted(warnings)[:24]
        states = dress_bindings(blends)
        if states:
            card['scspDressBlend'] = list(states)
            card['scspDressState'] = states
    lines = {key.decode() for (flags, *_), keys in groups.items()
             if channel(flags) == 2 for key in keys}
    materials = outline_bindings(outlines, lines)
    coverage = dress_bindings(surfaces)
    if materials or coverage:
        Path(destination).with_suffix('.outline.json').write_bytes(outline_bytes(materials, coverage))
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
