import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
from mmd_frames import sequence, vmd
from mmd_frame_report import report


class FrameTests(unittest.TestCase):
    def setUp(self):
        self.model = dict(roles=['Head','LeftArm','RightForeArm'],
                          bones=['頭','左腕','右ひじ'], morphs=['あ','まばたき'])

    def test_keys(self):
        frames = sequence(self.model)
        self.assertEqual(len(frames), 9)
        self.assertEqual(frames[7]['morphs'], {'1':.35,'0':.7})
        self.assertEqual(frames[0]['bones'], frames[8]['bones'])
        raw = vmd(self.model, frames)
        self.assertEqual(struct.unpack_from('<I',raw,50)[0], 27)
        self.assertEqual(struct.unpack_from('<I',raw,54+27*111)[0], 18)
        self.assertEqual(len(raw),58+27*111+18*23+16)
        self.model['morphs'] = []
        self.assertFalse(sequence(self.model)[4]['morphs'])

    def test_ambiguous(self):
        self.model['roles'].append('Head')
        with self.assertRaises(ValueError):
            sequence(self.model)

    def test_incomplete_report(self):
        with tempfile.TemporaryDirectory() as path:
            root = Path(path)
            (root/'comparison.json').write_text(json.dumps({'frames':[]}))
            (root/'keys.json').write_text('[]')
            with self.assertRaises(ValueError):
                report(root, ['.'])


if __name__ == '__main__':
    unittest.main()
