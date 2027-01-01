"""Geometry-only regressions for the direct path. No game files required."""
import io
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
from source_job import Writer, channels, clean, convert


def surface():
    return dict(v=[[0,0,0],[1,0,0],[0,1,0],[0,0,1],[1,0,1],[0,1,1]],
                b=[('Head','',np.eye(4)),('Hair1','Head',np.eye(4))],
                uv=[[0,0],[1,0],[0,1]]*2, i=[[0],[0],[0],[1],[0],[0]],
                w=[[1.]]*6, f=[[[0,1,2],[3,4,5]]])


def encode(name, part, shapes):
    text = io.StringIO()
    writer = Writer(text)
    writer.part(name,part,np.eye(4),['skin'],shapes)
    writer.finish()
    return text.getvalue(), writer.stats[name]


class SourceJob(unittest.TestCase):
    def test_small_authored_hair_anchor_survives(self):
        from source_job import combined_head_hair
        data = surface()
        data['w'][3] = [.10000007]
        mask = combined_head_hair(data, data['f'], {}, np.eye(4))
        np.testing.assert_array_equal(mask, [False] * 3 + [True] * 3)

    def test_sparse_face_anchor_is_not_a_hair_island(self):
        from source_job import combined_head_hair
        faces = [np.array([(0, j, j + 1) for j in range(1, 11)] + [(12, 13, 14)])]
        data = dict(b=surface()['b'], i=[[1]] + [[0]] * 11 + [[1], [0], [0]], w=[[.25]] * 15)
        shapes = {}
        for j, name in enumerate(('A', 'eye_l_smile', 'eye_r_smile')):
            shapes[name] = np.zeros((15, 3))
            shapes[name][3*j:3*j+3, 1] = .003
        mask = combined_head_hair(data, faces, shapes, np.eye(4))
        np.testing.assert_array_equal(mask, [False] * 12 + [True] * 3)
        split = [np.asarray([f for f in faces[0] if mask[f[0]] == k]) for k in (False, True)]
        np.testing.assert_array_equal(combined_head_hair(data, split, shapes, np.eye(4)), mask)
        data['w'][0] = [.10000007]
        np.testing.assert_array_equal(combined_head_hair(data, faces, shapes, np.eye(4)), mask)
        data['i'][1] = [1]
        self.assertTrue(combined_head_hair(data, faces, shapes, np.eye(4)).all())
        data['i'][1] = [0]
        del shapes['eye_l_smile']
        self.assertTrue(combined_head_hair(data, faces, shapes, np.eye(4)).all())

    def test_island_split(self):
        text, info = encode('M_Head',surface(),{})
        self.assertIn('Material::ActorsHair_',text)
        self.assertIn('Material::skin',text)
        self.assertEqual(info['triangles'],2)
        self.assertEqual(info['textures'],['skin','skin'])
        self.assertNotIn('Blender',text)

    def test_unweighted_hair_keeps_skin_material(self):
        data = surface()
        data['i'] = [[0]]*6
        text, _ = encode('M_Head',data,{})
        self.assertNotIn('Material::ActorsHair_',text)

    def test_neutral_teeth_still_have_complete_vowels(self):
        _, info = encode('teeth',surface(),{'I':np.ones((6,3))*.001})
        self.assertTrue(set('AIUEO').issubset(info['channels']))
        self.assertIn('mouth_003',info['channels'])

    def test_mltd_panel_skipping_unskinned_joint(self):
        from types import SimpleNamespace
        from source_job import unity_parent

        def node(i, name, parent=None):
            transform = SimpleNamespace(m_Father=parent,
                m_GameObject=SimpleNamespace(read=lambda: SimpleNamespace(m_Name=name)))
            return SimpleNamespace(file_id=0, path_id=i, read=lambda: transform)

        hip = node(1, 'KOSHI')
        panel = node(2, 'skirt_A0', hip)
        pivot = node(3, 'skirt_A1', panel)
        ribbon = node(4, 'skirtRibbon_R0', pivot).read()
        self.assertEqual(unity_parent(ribbon, {1,2,4}), 'skirt_A0')
        self.assertEqual(unity_parent(ribbon, {1,2,3,4}), 'skirt_A1')
        self.assertEqual(unity_parent(ribbon, {1,4}), 'skirt_A1')
        self.assertEqual(unity_parent(ribbon, set()), 'skirt_A1')
        pivot.read().m_Father = pivot
        with self.assertRaises(ValueError):
            unity_parent(ribbon, {1,2,4})

    def test_mltd_full_closure(self):
        left = np.array([[.001,-.02,0],[0,0,0]])
        right = np.array([[0,0,0],[0,-.01,-.002]])
        data = {'E_metoji_l':left, 'E_metoji_r':right, 'E_wink_l':left*.45}
        out = dict(channels(data))
        np.testing.assert_allclose(out['eye_003'],left+right)
        np.testing.assert_allclose(out['eye_013'],(left+right)*.70)
        np.testing.assert_allclose(out['eye_004'],left)
        np.testing.assert_allclose(out['eye_005'],right)
        np.testing.assert_allclose(out['E_wink_l'],left*.45)
        data['eye_003'] = left*.9
        authored = [v for key,v in channels(data) if key.lower()=='eye_003']
        self.assertEqual(len(authored),1)
        np.testing.assert_allclose(authored[0],left*.9)

    def test_eyelid_depth_and_mouth(self):
        shut = np.array([[0.,-.01,0.]])
        half = np.array([[0.,-.005,.001]])
        data = {'A':shut}
        for side in 'lr':
            data['eye_'+side+'_close'] = shut
            data['eye_'+side+'_half'] = half
        out = dict(channels(data))
        np.testing.assert_allclose(out['mid_eye_l_close'],half)
        self.assertIn('SourcePose_A',out)
        self.assertIn('eye_005',out)

    def test_bad_source_does_not_publish_or_consume_fbx(self):
        with tempfile.TemporaryDirectory() as tmp:
            job = Path(tmp)
            (job/'media').mkdir()
            (job/'media/CGSS.fbx').write_bytes(b'not an input')
            with self.assertRaises(FileNotFoundError):
                convert(job,job/'export','CGSS')
            self.assertFalse((job/'export/CGSS.fbx').exists())
            with self.assertRaises(FileExistsError):
                convert(job,job/'export','CGSS')

    def test_invalid_names_and_nonfinite_data(self):
        for value in ('../file','a"b','C:/path','..'):
            with self.assertRaises(ValueError):
                clean(value)
        data = surface()
        data['uv'][1][0] = np.nan
        with self.assertRaises(ValueError):
            encode('face',data,{})


if __name__=='__main__':
    unittest.main()
