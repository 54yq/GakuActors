"""Run with the importer's UnityPy environment, without game assets."""
from pathlib import Path
from types import SimpleNamespace as NS
import sys
import tempfile
import unittest
from unittest.mock import patch
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
import scsp_materials as scsp


class Controls(unittest.TestCase):
    def test_face_lighting_is_bound_to_the_source_shader(self):
        shader = NS(m_Name='Anim2D3D/CharacterOutline')
        props = NS(m_Floats=[('_ShadeEffect', 1.), ('_ShadeOn', 0.)])
        mat = NS(m_SavedProperties=props, m_Shader=NS(read=lambda: NS(m_ParsedForm=shader)))
        self.assertIs(scsp.face_shade_on(mat), False)
        props.m_Floats[-1] = ('_ShadeOn', 1.)
        self.assertIs(scsp.face_shade_on(mat), True)
        shader.m_Name = 'Universal Render Pipeline/Lit'
        self.assertIsNone(scsp.face_shade_on(mat))
        shader.m_Name = 'Anim2D3D/CharacterOutline'
        for values in ([], [('_ShadeOn', .5)], [('_ShadeOn', 0.), ('_ShadeOn', 1.)]):
            props.m_Floats = values
            self.assertIsNone(scsp.face_shade_on(mat))

    def test_ambiguous_face_lighting_does_not_override_neighbours(self):
        hints = {'face/a': {False}, 'face/b': {True}, 'face/c': {False, True},
                 'face/d': {None}, 'face/e': {False, None}}
        self.assertEqual(scsp.face_shade_bindings(hints), {'face/a': False, 'face/b': True})
        with tempfile.TemporaryDirectory() as d:
            def fake_collect(*args, **kw):
                kw['face_shades'].update({'face/c': {False, True}})
                return {}
            row = {}
            with patch.object(scsp, 'collect', side_effect=fake_collect):
                self.assertEqual(scsp.pack(Path(d), Path(d)/'test.scsp', row), 0)
            self.assertEqual(row['scspFaceShadeOn'], {})

    def test_dress_state_preserves_depth_sort_and_coverage(self):
        values = dict(_BlendSrcFactor=5, _BlendDstFactor=10, _UseAlphaClip=0,
                      _ZWrite=0, _Cull=2, _ShadeOn=0, _LightInfluence=.8)
        mat = NS(m_Name='M_other_dress_lace', m_CustomRenderQueue=3012,
                 m_SavedProperties=NS(m_Floats=values, m_Colors={'_Color': NS(a=.75)}))
        lace = scsp.dress_state(mat)
        values['_ZWrite'] = 1
        veil = scsp.dress_state(mat)
        values['_UseAlphaClip'] = 1
        cutout = scsp.dress_state(mat)
        self.assertIsNone(cutout)
        states = scsp.dress_bindings({'lace/a': {lace}, 'veil/a': {veil},
                                      'mixed/a': {lace, veil}, 'solid/a': {cutout},
                                      'shared/a': {cutout, veil}})
        self.assertEqual(list(states), ['lace/a', 'veil/a'])
        self.assertEqual(states['lace/a'], dict(queue=3012, _ZWrite=0, _Cull=2,
                         _ShadeEffect=0, _LightInfluence=.8, _AlphaGain=.75))
        self.assertEqual(states['veil/a']['_ZWrite'], 1)

    def test_translucent_dress_requires_source_blend(self):
        values = dict(_BlendSrcFactor=5, _BlendDstFactor=10, _UseAlphaClip=0)
        mat = NS(m_Name='M_costume_dress_00', m_CustomRenderQueue=3000,
                 m_SavedProperties=NS(m_Floats=values))
        self.assertTrue(scsp.dress_blend(mat))
        for field, other in [('_BlendSrcFactor',1),('_BlendDstFactor',0),('_UseAlphaClip',1)]:
            with patch.dict(values, {field:other}):
                self.assertFalse(scsp.dress_blend(mat))
        mat.m_CustomRenderQueue = 2450
        self.assertFalse(scsp.dress_blend(mat))
        mat.m_CustomRenderQueue = 3000
        mat.m_Name = 'M_eye_L'
        self.assertFalse(scsp.dress_blend(mat))

    def test_accessory_names_match_material_keys(self):
        pin, strand = NS(m_Name='M_Acce_pin'), NS(m_Name='M_hair_main')
        for name in ('hairpin', 'HairPin_Opacity3', 'sideHair_Ribbon'):
            label = scsp.renderer_name(name, [pin])
            self.assertNotIn('hair', label.lower())
            self.assertEqual(label.lower(), scsp.renderer_name(name.lower(), [pin]).lower())
        for materials in ([], [strand], [pin, strand]):
            self.assertEqual(scsp.renderer_name('frontHair', materials), 'frontHair')
        self.assertEqual(scsp.renderer_name('earring', [pin]), 'earring')

    def test_channels(self):
        tex = NS(m_TextureSettings=NS(m_WrapU=1, m_WrapV=1), m_ColorSpace=0)
        props = NS(m_Floats=[('_Metallic', .4), ('_Roughness', 1), ('_OutlineWidth', .0012)],
                   m_Colors=[])
        with patch('UnityPy.export.Texture2DConverter.get_image_from_texture2d') as decode:
            decode.return_value = Image.new('RGB', (1, 1), 'white')
            self.assertIsNone(scsp.plane(tex, 0, props))
            decode.assert_called_once_with(tex, flip=False)
            decode.return_value = Image.new('RGB', (1, 1), (64, 96, 200))
            self.assertEqual(scsp.plane(tex, 0, props)[3], bytes([64]))
            self.assertEqual(scsp.plane(tex, 1, props), (13, 1, 1, bytes([64])))
            self.assertEqual(scsp.plane(tex, 2, props)[3], bytes([128]))
            self.assertEqual(scsp.plane(tex, 3, props)[3], bytes([159, 80, 64]))
            tex.m_ColorSpace = 1
            self.assertEqual(scsp.plane(tex, 1, props)[3], bytes([13]))
            decode.return_value = Image.new('RGB', (1, 1), 'black')
            self.assertEqual(scsp.plane(tex, 2, props)[3], bytes([0]))
            decode.return_value = Image.new('RGB', (1, 1), (0, 255, 0))
            self.assertEqual(scsp.plane(tex, 4, props)[3], bytes([0]))
            decode.return_value = Image.new('RGB', (1, 1), (255, 0, 0))
            self.assertEqual(scsp.plane(tex, 4, props)[3], bytes([0]))

    def test_eye_split(self):
        def ref(pixels):
            image = Image.new('RGBA', (2, 1))
            image.putdata(pixels)
            return NS(read=lambda: NS(image=image, m_Width=2, m_Height=1, m_ColorSpace=1,
                                      m_TextureSettings=NS(m_WrapU=1, m_WrapV=1)))
        black, white = (0, 0, 0, 255), (255, 255, 255, 255)
        slots = dict(_BaseTex=ref([white, white]), _IrisTex=ref([black, black]),
                     _HighLightTex=ref([white, (255, 255, 255, 0)]))
        uv = NS(r=0, g=0, b=0, a=0)
        props = NS(m_Floats=[('_HighlightLightInfluence', .4)], m_Colors=[('_IrisUV', uv)])
        with patch('UnityPy.export.Texture2DConverter.get_image_from_texture2d',
                   side_effect=lambda tex, flip: tex.image):
            layers = scsp.eye_planes(slots, props)
            self.assertEqual(layers[5][3], bytes(white + black))
            self.assertEqual(layers[6][3][3::4], bytes([153, 0]))
            uv.b = .5
            self.assertEqual(scsp.eye_planes(slots, props)[6][3][3::4], bytes([0, 0]))
            props.m_Floats.append(('_UseParallaxMap', 1))
            self.assertEqual(scsp.eye_planes(slots, props), {})

    def test_no_source(self):
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
            out = Path(folder)/'test.scsp'
            self.assertEqual(scsp.pack(Path(folder), out), 0)
            self.assertFalse(out.exists())


if __name__ == '__main__':
    unittest.main()
