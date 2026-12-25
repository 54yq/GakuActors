"""UMA attachment regressions without model assets."""
import json
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
import uma_parts
import import_job


class Attachments(unittest.TestCase):
    def setUp(self):
        self.parts = dict.fromkeys(('M_Body', 'M_Hair', 'M_Face', 'M_Cheek', 'M_Body_Prop2',
                                   'M_Hair_Prop0', 'M_Hair_Alpha1'), {'f':[[[0,1,2]],[[0,1,2]]]})

    def test_anchors_and_optional_brows(self):
        roles = uma_parts.roles(self.parts)
        self.assertEqual(roles['M_Body_Prop2'], 'M_Body')
        self.assertEqual(roles['M_Hair_Alpha1'], 'M_Hair')
        self.assertEqual(roles['M_Hair_Prop0'], 'M_Hair')
        self.assertNotIn('M_Cheek', roles)
        self.assertNotIn('M_Mayu', roles)

    def test_unsupported_is_not_silently_lost(self):
        with self.assertRaises(ValueError):
            uma_parts.roles(dict(self.parts, M_Unknown={}))

    def test_cleanup_cannot_mask_conversion_result(self):
        with tempfile.TemporaryDirectory() as root:
            with patch.object(import_job.time, 'sleep'), patch.object(
                    tempfile.TemporaryDirectory, 'cleanup', side_effect=[PermissionError(),None]) as cleanup:
                with import_job.conversion_work(root) as folder:
                    self.assertTrue(folder.is_dir())
                self.assertEqual(cleanup.call_count, 2)
            with self.assertRaisesRegex(ValueError,'bad rig'):
                with import_job.conversion_work(root):
                    raise ValueError('bad rig')

    def test_outline_and_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder/'parts.json').write_text(json.dumps(self.parts))
            expected = uma_parts.attachments(folder)
            self.assertEqual(expected, {'M_Body_Prop2':1, 'M_Hair_Alpha1':1, 'M_Hair_Prop0':1})
            source = folder/'UMA.fbx'
            report = folder/'source-report.json'
            report.write_text('{}')
            with self.assertRaises(ValueError):
                uma_parts.verify(source, expected)
            report.write_text(json.dumps({k:dict(triangles=n) for k,n in expected.items()}))
            uma_parts.verify(source, expected)
            self.assertEqual(len(uma_parts.batches(self.parts['M_Face'],'M_Face')),2)


if __name__=='__main__':
    unittest.main()
