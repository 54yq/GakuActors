"""SCSP outline transfer, including upgrades of existing local cards."""
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace as NS
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
import scsp_materials as scsp
import upgrade_outline as upgrade


def ptr(obj):
    return NS(path_id=1, read=lambda: obj)


def material(width=.0006, texture=False):
    slots = [('_MainTex', NS(m_Texture=ptr(NS(m_Name='DRESS_Col'))))]
    if texture:
        slots.append(('_OutlineTex', NS(m_Texture=ptr('line'))))
    tint = NS(r=.125, g=.25, b=.5, a=1)
    props = NS(m_Floats=[('_OutlineWidth', width)], m_Colors=[('_OutlineColor', tint)],
               m_TexEnvs=slots)
    return NS(m_Name='M_Dress_00', m_CustomRenderQueue=2000, m_SavedProperties=props,
              object_reader=NS(assets_file=object(), path_id=1))


def renderer(*materials):
    mesh = NS(m_Name='Dress(Clone)', m_SubMeshes=[1]*len(materials))
    obj = NS(m_Mesh=ptr(mesh), m_Materials=list(map(ptr, materials)))
    return NS(type=NS(name='SkinnedMeshRenderer'), read=lambda: obj)


def accessory(clip=1, factors=(5, 10), width=.0006):
    mat = material(width)
    mat.m_Name = 'M_Acce_Ornament'
    mat.m_CustomRenderQueue = 3000
    mat.m_ValidKeywords = ['_ALPHATEST_ON'] if clip else []
    props = mat.m_SavedProperties
    props.m_TexEnvs[0][1].m_Texture = ptr(NS(m_Name='Acce_shared_col_02'))
    props.m_Colors.append(('_Color', NS(a=1.)))
    props.m_Floats.extend([('_Cutoff', .5), ('_Cull', 0.), ('_ZWrite', 1.),
                           ('_BlendSrcFactor', factors[0]), ('_BlendDstFactor', factors[1]),
                           ('_SrcBlend', 1.), ('_DstBlend', 0.)])
    if clip is not None:
        props.m_Floats.append(('_UseAlphaClip', clip))
    return mat


class Outlines(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.job = self.root/'job'
        (self.job/'source').mkdir(parents=True)
        (self.job/'source'/'model.bundle').touch()
        self.scm = self.job/'SCSP.scsp'
        self.ink = self.job/'SCSP.outline.json'

    def pack(self, *materials):
        env = NS(objects=[renderer(*materials)])
        with patch('UnityPy.load', return_value=env):
            return scsp.pack(self.job, self.scm)

    def test_zero_width_without_a_texture_preserves_tint_and_has_no_scm(self):
        self.assertEqual(self.pack(material(0)), 0)
        self.assertFalse(self.scm.exists())
        self.assertEqual(json.loads(self.ink.read_bytes()), dict(version=1, materials={
            'dress/dress_col':dict(width=0, color=[.125, .25, .5, 1], line=False)}))

    def test_shared_accessory_atlas_and_legacy_upgrade_preserve_per_mesh_coverage(self):
        env = NS(objects=[])
        for name, mat in [('wingopcity01', accessory()), ('wingopcity02', accessory(width=0)),
                          ('wingopcity03', accessory(0, (1, 0))), ('Hairpin', accessory(None))]:
            obj = renderer(mat)
            obj.read().m_Mesh.read().m_Name = name
            env.objects.append(obj)
        app = self.root/'app'
        source = app/'ExternalModels'/'old'/'SCSP.fbx'
        source.parent.mkdir(parents=True)
        source.write_bytes(b'fbx')
        card = app/'External'/'card.json'
        output = self.root/'out'
        with patch('UnityPy.load', return_value=env), \
             patch.object(upgrade, 'recover', return_value=('composed', ['verified.bundle'])):
            self.assertEqual(scsp.pack(self.job, self.scm), 0)
            result = upgrade.stage(card, dict(source=str(source)), [], output)
        self.assertEqual((output/result['file']).read_bytes(), self.ink.read_bytes())
        doc = json.loads(self.ink.read_bytes())
        self.assertEqual(doc['version'], 1)
        coverage = doc['surfaces']
        self.assertEqual(coverage['wingopcity01/acce_shared_col_02'],
                         dict(mode='clip', cull=0, cutoff=.5, zwrite=1, queue=3000, alpha=1))
        self.assertEqual(coverage['wingopcity02/acce_shared_col_02']['mode'], 'clip')
        self.assertEqual(doc['materials']['wingopcity02/acce_shared_col_02']['width'], 0)
        self.assertEqual(coverage['wingopcity03/acce_shared_col_02']['mode'], 'opaque')
        self.assertEqual(coverage['acce_ornamentpin/acce_shared_col_02']['mode'], 'blend')
        self.assertEqual(list(source.parent.iterdir()), [source])

    def test_dress_surface_preserves_cutoff_depth_and_tint_without_outline_constants(self):
        mat = accessory(0)
        mat.m_Name = 'M_Costume_Dress_01'
        mat.m_CustomRenderQueue = -1
        props = mat.m_SavedProperties
        props.m_TexEnvs[0][1].m_Texture = ptr(NS(m_Name='Dress_Col'))
        props.m_Colors = [('_Color', NS(a=.75))]
        props.m_Floats = dict(props.m_Floats, _Cull=2., _Cutoff=.3, _ZWrite=0.)
        self.assertEqual(self.pack(mat), 0)
        self.assertEqual(json.loads(self.ink.read_bytes()), dict(version=1, materials={}, surfaces={
            'dress/dress_col':dict(mode='blend', cull=2, cutoff=.3, zwrite=0, queue=-1, alpha=.75)}))

    def test_ambiguous_coverage_does_not_override_ink_or_another_mesh(self):
        for other in (accessory(0), accessory(0, (1, 0)), accessory(0, (1, 3))):
            self.assertEqual(self.pack(accessory(), other), 0)
            doc = json.loads(self.ink.read_bytes())
            self.assertNotIn('surfaces', doc)
            self.assertIn('dress/acce_shared_col_02', doc['materials'])

    def test_disabled_shader_pass_preserves_authored_width_without_drawing_it(self):
        mat = accessory()
        mat.disabledShaderPasses = ['LB_Outline02']
        self.assertEqual(self.pack(mat), 0)
        doc = json.loads(self.ink.read_bytes())
        key = 'dress/acce_shared_col_02'
        self.assertIs(doc['surfaces'][key]['outline'], False)
        self.assertEqual(doc['materials'][key]['width'], .0006)
        self.assertEqual(self.pack(mat, accessory()), 0)
        self.assertNotIn('surfaces', json.loads(self.ink.read_bytes()))
        mat.disabledShaderPasses = ['ShadowCaster']
        self.assertEqual(self.pack(mat), 0)
        self.assertNotIn('outline', json.loads(self.ink.read_bytes())['surfaces'][key])

    def test_unlit_requires_a_verified_shader_and_no_outline_pass(self):
        mat = accessory()
        forward = NS(m_Name='', m_Tags=NS(tags=[('LIGHTMODE', 'UniversalForward')]))
        shadow = NS(m_Name='', m_Tags=NS(tags=[]))
        passes = [NS(m_State=forward, m_UseName=''),
                  NS(m_State=shadow, m_UseName='Anim2D3D/CharacterOutline/SHADOW_CASTER')]
        form = NS(m_Name='Anim2D3D/Character Unlit', m_SubShaders=[NS(m_Passes=passes)])
        mat.m_Shader = ptr(NS(m_ParsedForm=form))

        def state():
            return dict(scsp.surface_state(mat, 'acce_col'))

        self.assertIs(state()['outline'], False)
        with patch.object(form, 'm_Name', 'Anim2D3D/Hair'):
            self.assertNotIn('outline', state())
        with patch.object(passes[1], 'm_UseName', 'Anim2D3D/CharacterOutline/FORWARD_OUTLINE'):
            self.assertNotIn('outline', state())
        with patch.object(shadow.m_Tags, 'tags', [('LIGHTMODE', 'LB_Outline02')]):
            self.assertNotIn('outline', state())
        with patch.object(mat.m_Shader, 'read', side_effect=FileNotFoundError):
            self.assertNotIn('outline', state())
            self.assertEqual(state()['mode'], 'clip')

    def test_surface_validation_excludes_other_channels_and_invalid_states(self):
        mat = accessory()
        for texture in ('hair_col', 'face_col', 'bodyskin_00', 'dress_col'):
            self.assertIsNone(scsp.surface_state(mat, texture))
        for family in ('Hair', 'Face', 'BodySkin'):
            with patch.object(mat, 'm_Name', 'M_' + family + '_Main'):
                self.assertIsNone(scsp.surface_state(mat, 'acce_col'))
        props = mat.m_SavedProperties
        props.m_Floats = dict(props.m_Floats)
        for field, value in [('_Cutoff', float('nan')), ('_Cull', .5), ('_UseAlphaClip', 2),
                             ('_UseAlphaClip', 0), ('_ZWrite', 2)]:
            with patch.dict(props.m_Floats, {field: value}):
                self.assertIsNone(scsp.surface_state(mat, 'acce_col'))
        with patch.object(mat, 'm_CustomRenderQueue', -2):
            self.assertIsNone(scsp.surface_state(mat, 'acce_col'))
        with patch.object(props, 'm_Colors', [('_Color', NS(a=float('inf')))]):
            self.assertIsNone(scsp.surface_state(mat, 'acce_col'))
        legacy = accessory(None)
        legacy.m_ValidKeywords = ['_ALPHATEST_ON']
        self.assertEqual(dict(scsp.surface_state(legacy, 'acce_col'))['mode'], 'clip')
        self.assertIsNone(scsp.surface_state(accessory(0, (1, 3)), 'acce_col'))

    def test_existing_weighted_line_unchanged(self):
        with patch.object(scsp, 'plane', return_value=(14, 1, 1, b'\x40')):
            self.assertEqual(self.pack(material(.0003, True)), 1)
        key = b'dress/dress_col'
        self.assertEqual(self.scm.read_bytes(),
                         struct.pack('<4s6H', b'SCM2', 1, 14, 1, 1, 1, len(key)) + key + b'\x40')
        row = json.loads(self.ink.read_bytes())['materials'][key.decode()]
        self.assertTrue(row['line'])
        self.assertEqual(row['width'], .0003)
        self.assertEqual(upgrade.line_keys(self.scm), {key.decode()})
        self.scm.with_suffix('.scsp2').write_bytes(
            struct.pack('<4s6H', b'SCM2', 1, 30, 1, 1, 1, len(key)) + key + b'\x00'*4)
        self.assertEqual(upgrade.line_keys(self.scm), set())

    def test_duplicate_bindings_must_agree(self):
        for second in (material(0), material(float('nan')), material(-1)):
            self.assertEqual(self.pack(material(), second), 0)
            self.assertFalse(self.ink.exists())
        self.assertEqual(self.pack(material(), material()), 0)
        self.assertIn('dress/dress_col', json.loads(self.ink.read_bytes())['materials'])

    def test_shared_belt_with_and_without_line_keeps_only_the_existing_mask(self):
        with patch.object(scsp, 'plane', return_value=(2, 1, 1, b'\x80')):
            self.assertEqual(self.pack(material(), material(texture=True)), 1)
        self.assertFalse(self.ink.exists())
        self.assertEqual(upgrade.line_keys(self.scm), {'dress/dress_col'})

    def test_incomplete_constants_and_missing_masks_do_not_enable_lines(self):
        mat = material()
        mat.m_SavedProperties.m_Colors.clear()
        self.assertEqual(self.pack(mat), 0)
        self.assertFalse(self.ink.exists())
        self.assertEqual(scsp.outline_bindings({'a/b':{(.0005, (1,1,1,1), True)}}, set()), {})

    def test_truncated_control_file_cannot_substitute_a_constant(self):
        self.scm.write_bytes(struct.pack('<4s6H', b'SCM1', 1, 2, 1, 1, 1, 3) + b'a/b')
        with self.assertRaises(ValueError):
            upgrade.line_keys(self.scm)

    def test_upgrade_is_isolated_and_idempotent(self):
        app = self.root/'app'
        source = app/'ExternalModels'/'old'/'variant'/'SCSP.fbx'
        source.parent.mkdir(parents=True)
        source.write_bytes(b'fbx')
        card = app/'External'/'card.json'
        card.parent.mkdir()
        row = dict(game='SCSP', source=str(source))
        card.write_text(json.dumps(row), 'utf8')
        output = self.root/'out'
        with patch.object(upgrade, 'recover', return_value=('original', ['verified.bundle'])), \
             patch('UnityPy.load', return_value=NS(objects=[renderer(material())])):
            self.assertEqual(upgrade.stage(card, row, [], None)['status'], 'verified')
            self.assertFalse(output.exists())
            with self.assertRaisesRegex(ValueError, 'Unsafe'):
                upgrade.stage(card, row, [], app/'ExternalModels')
            result = upgrade.stage(card, row, [], output)
            self.assertEqual(result['status'], 'staged')
            self.assertEqual(result['file'], 'old/variant/SCSP.outline.json')
            self.assertEqual(upgrade.stage(card, row, [], output)['status'], 'unchanged')
            target = output/result['file']
            target.write_bytes(b'prior')
            with self.assertRaises(FileExistsError):
                upgrade.stage(card, row, [], output)
            self.assertEqual(target.read_bytes(), b'prior')
        self.assertEqual(list(source.parent.iterdir()), [source])
        self.assertEqual(source.read_bytes(), b'fbx')
        self.assertEqual(json.loads(card.read_bytes()), row)

    def test_no_manifest_or_foreign_source_never_guessed(self):
        card = self.root/'External'/'card.json'
        with self.assertRaisesRegex(ValueError, 'outside'):
            upgrade.stage(card, dict(source=str(self.job/'SCSP.fbx')), [], self.root/'out')
        with self.assertRaisesRegex(ValueError, 'Missing'):
            upgrade.recover({}, card.stem, self.job/'SCSP.fbx', [])
        self.assertFalse((self.root/'out').exists())

    def test_legacy_recovery_requires_matching_pixels_and_skips_extra_accessories(self):
        parts = dict(head='m_head_11.prefab', hair='m_hair_11_001_00000.prefab',
                     dress='m_dress_001_11x.prefab', headwear='m_acce_01234_11x_00_11.prefab')
        key = 'scsp_m_dress_001_11x'
        cache = [(self.job, key, parts, 'revision')]
        media = self.job/'media'
        media.mkdir()
        source = self.root/'SCSP.fbx'
        for filename in ('11_face_00_col.png', '11_hair_00_col.png', 'Dress_001_11x_col.png'):
            (self.root/filename).touch()
            (media/filename).touch()
        with patch('PIL.Image.open') as image, patch.object(
                upgrade.wardrobe, 'resources', side_effect=lambda job, p: [(p, job/p, 'x')]):
            pixels = image.return_value.__enter__.return_value.convert.return_value.tobytes
            pixels.return_value = b'same'
            mode, paths = upgrade.recover({}, key, source, cache)
            self.assertEqual(mode, 'legacy')
            self.assertCountEqual(paths, [self.job/parts[k] for k in upgrade.wardrobe.REQUIRED])
            pixels.side_effect = [b'old', b'new']
            with self.assertRaisesRegex(ValueError, 'Missing'):
                upgrade.recover({}, key, source, cache)

    def test_outfit_recovery_requires_consistent_dependencies_and_revision(self):
        a, b = self.root/'a', self.root/'b'
        parts = dict(dress='m_dress_001_11x.prefab', hair='m_hair_11_001.prefab', head='m_head_11.prefab')
        key = 'scsp_look_'+upgrade.wardrobe.token(parts)
        row = dict(outfit=parts, jobKey=key)
        cache = [(a,'a',dict(dress=parts['dress']),'d1'),
                 (b,'b',dict(hair=parts['hair'], head=parts['head']),'d2')]
        with patch.object(upgrade.wardrobe, 'resources', side_effect=lambda job, p: [(p, job/p, 'x')]):
            mode, paths = upgrade.recover(row, key, None, cache)
            self.assertEqual(mode, 'composed')
            self.assertCountEqual(paths, [a/parts['dress'], b/parts['hair'], b/parts['head']])
        with patch.object(upgrade.wardrobe, 'resources', side_effect=lambda job, p: [('common', job/p, job.name)]):
            with self.assertRaisesRegex(ValueError, 'Conflicting'):
                upgrade.recover(row, key, None, cache)
        with self.assertRaisesRegex(ValueError, 'Missing'):
            upgrade.recover(dict(row, outfitRevision='new'), key, None, [(a, key, parts, 'old')])


if __name__ == '__main__':
    unittest.main()
