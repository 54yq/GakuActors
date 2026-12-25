"""Offline SCSP material accessories. No application or game connection."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
import facewear


class Facewear(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.library = self.root/'External'
        self.library.mkdir()
        self.source = self.root/'ExternalModels'/'model'/'SCSP.fbx'
        self.source.parent.mkdir(parents=True)
        self.source.write_bytes(b'original')
        self.parts = dict(head='m_head_14.prefab', acce9='m_acce_91234_sample_00_14.prefab')
        self.folder = self.source.with_suffix('.facewear')
        self.base = self.source.parent/'14_face_00_col.png'
        self.image = Image.new('RGBA', (128, 128), 'white')
        self.image.save(self.base)
        self.image.paste('red', (10, 10, 20, 20))
        self.image.paste('pink', (75, 80, 85, 90))

    def test_full_and_independent_layer(self):
        with patch.object(facewear, 'material', return_value=('14_face_1234_col', self.image)) as read:
            for _ in range(2):
                self.assertTrue(facewear.prepare(self.root, self.source, self.parts))
            read.assert_called_once()
        with Image.open(self.folder/self.base.name) as whole:
            self.assertEqual(whole.tobytes(), self.image.tobytes())
        with Image.open(self.folder/'acce_9_face_cutout.png') as layer:
            self.assertEqual(layer.getpixel((79, 85))[3], 255)
            self.assertEqual(layer.getpixel((15, 15))[3], 0)
            self.assertEqual(layer.getpixel((21, 85))[3], 0)
        with Image.open(self.base) as base:
            self.assertEqual(base.getpixel((79, 85)), (255, 255, 255, 255))

    def test_unselected_mesh_only_and_cross_actor(self):
        with patch.object(facewear, 'material', return_value=None) as read:
            self.assertFalse(facewear.prepare(self.root, self.source, {'head':self.parts['head']}))
            read.assert_not_called()
            self.assertFalse(facewear.prepare(self.root, self.source, self.parts))
            with self.assertRaises(ValueError):
                facewear.prepare(self.root, self.source, dict(self.parts, head='m_head_03.prefab'))
        self.assertFalse(self.folder.exists())

    def test_old_card_and_unmanaged_source(self):
        card = self.library/'old.json'
        data = dict(game='SCSP', importMode='direct', source=str(self.source),
                    originalSource=str(self.root/'media'/'SCSP.fbx'), faceResponse=77)
        card.write_text(json.dumps(data), 'utf8')
        before = card.read_bytes()
        with patch.object(facewear.wardrobe, 'inventory', return_value=({}, {})), \
             patch.object(facewear.wardrobe, 'selection', return_value=self.parts), \
             patch.object(facewear.wardrobe, 'resources', return_value=[]), \
             patch.object(facewear, 'material', return_value=('14_face_1234_col', self.image)):
            self.assertEqual(facewear.upgrade(self.library), {'old':'material'})
            self.assertEqual(card.read_bytes(), before)
            self.assertEqual(self.source.read_bytes(), b'original')
            data['source'] = str(self.root/'other'/'SCSP.fbx')
            card.write_text(json.dumps(data), 'utf8')
            self.assertIn('error', facewear.upgrade(self.library)['old'])


if __name__ == '__main__':
    unittest.main()
