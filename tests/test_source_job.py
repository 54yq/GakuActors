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
