"""Explicit non-SCSP outline controls and safe fallback, no game assets."""
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace as NS
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools' / 'ExternalModel'))
import source_outline as outline


def material(width=.0005, key='_Outline'):
    return NS(m_Floats=[(key, width)], m_TexEnvs=[],
              m_Colors=[('_OutlineColor', NS(r=.3, g=.2, b=.1, a=1))])


def renderer(*materials):
    image = NS(m_Name='hair_a', m_Width=2, m_Height=2,
               image=Image.new('RGBA', (2, 2), 'blue'),
               object_reader=NS(path_id=1, assets_file=object()))
    texture = NS(path_id=1, read=lambda: image)
    pointers = []
    for props in materials:
        props.m_TexEnvs.append(('_MainTex', NS(m_Texture=texture)))
        pointers.append(NS(read=lambda props=props: NS(m_SavedProperties=props)))
    mesh = NS(m_Name='Hair(SoftNormal)', m_SubMeshes=materials)
    skin = NS(m_Mesh=NS(read=lambda: mesh), m_Materials=pointers)
    return NS(type=NS(name='SkinnedMeshRenderer'), read=lambda: skin)


class SourceOutline(unittest.TestCase):
    def test_distinct_units_and_opt_out(self):
        self.assertEqual(outline.material_state('MLTD', material())[0], .0005)
        self.assertEqual(outline.material_state('UMA', material(.325, '_OutlineWidth'))[0], .325)
        self.assertEqual(outline.material_state('MLTD', material(0))[0], 0)
        self.assertIsNone(outline.material_state('UMA', material()))
        for width in [-1, float('nan'), float('inf'), True]:
            self.assertIsNone(outline.material_state('MLTD', material(width)))

    def test_no_implicit_width_or_texture_fallback(self):
        props = material(.0015, '_outlineZOffset')
        props.m_Colors.append(('_outlineParam', NS(r=.7, g=.65, b=0, a=0)))
        self.assertIsNone(outline.material_state('CGSS', props))
        props.m_Floats.append(('_OutlineWidth', .4))
        props.m_TexEnvs.append(('_OutlineTex', NS(m_Texture=NS(path_id=7))))
        self.assertIsNone(outline.material_state('CGSS', props))
        props.m_TexEnvs.clear()
        props.m_Colors.clear()
        self.assertIsNone(outline.material_state('CGSS', props))

    def test_match_pixels_and_reject_shared_slot_conflicts(self):
        with tempfile.TemporaryDirectory() as tmp:
            job = Path(tmp)
            (job/'source').mkdir()
            (job/'source/ch_sample').touch()
            (job/'source/ca_sample').touch()
            src = job/'MLTD.fbx'
            src.touch()
            target = src.with_suffix('.outline.json')
            self.assertEqual(outline.pack(job, src, 'UMA'), 0)
            with patch.object(outline, '_objects') as objects:
                objects.return_value = [renderer(material())]
                Image.new('RGBA', (2, 2), 'red').save(job/'hair_a.png')
                self.assertEqual(outline.pack(job, src, 'MLTD'), 0)
                objects.assert_called_once_with([job/'source/ch_sample'])
                Image.new('RGBA', (2, 2), 'blue').save(job/'hair_a.png')
                objects.return_value = [renderer(material(), material(.001))]
                self.assertEqual(outline.pack(job, src, 'MLTD'), 0)
                self.assertFalse(target.exists())
                objects.return_value = [renderer(material(), material())]
                self.assertEqual(outline.pack(job, src, 'MLTD'), 1)
                self.assertEqual(json.loads(target.read_bytes()), dict(version=1, materials={
                    'hair/hair_a': dict(width=.0005, color=[.3, .2, .1, 1], line=False)}))
                with self.assertRaises(FileExistsError):
                    outline.pack(job, src, 'MLTD')

    def test_unreadable_optional_bundle_keeps_staged_fbx(self):
        with tempfile.TemporaryDirectory() as tmp:
            job = Path(tmp)
            (job/'source-unity').mkdir()
            (job/'source-unity/pfb_chr.bundle').touch()
            src = job/'UMA.fbx'
            src.write_bytes(b'unchanged')
            for issue in (FileNotFoundError(), RuntimeError('invalid bundle')):
                with patch.object(outline, '_objects', side_effect=issue):
                    self.assertEqual(outline.pack(job, src, 'UMA'), 0)
                self.assertFalse(src.with_suffix('.outline.json').exists())
                self.assertEqual(src.read_bytes(), b'unchanged')


if __name__ == '__main__':
    unittest.main()
