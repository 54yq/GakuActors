"""Synthetic single-model PMM header tests. No MMD or model assets required."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools' / 'ExternalModel'))
from mmd_reference import tables, compare


def project(names):
    labels = b''.join(bytes([len(s)]) + s for s in names)
    return (b'Polygon Movie maker 0002'.ljust(54, b'\0') + b'\1\0\0\0' +
            bytes(257) + struct.pack('<I', len(names)) + labels + bytes(4))


class ReferenceTests(unittest.TestCase):
    def test_labels_are_positional(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'm.pmm'
            prefix = 'A' * 19
            path.write_bytes(project([prefix.encode()] * 2 + [b'', '锤'.encode('gbk')]))
            native = tables(path)
            actor = dict(bones=[prefix+'1', prefix+'2', 'untitled', '锤'], morphs=['blink'])
            report = compare(native, actor)
            self.assertEqual(report['bones']['shortened'], [0, 1])
            self.assertEqual(report['bones']['duplicateLabels'], 1)
            self.assertEqual(report['bones']['legacyEncoding'], [3])
            self.assertEqual(report['bones']['differences'][0]['index'], 2)
            self.assertIsNone(report['morphs']['differences'][0]['native'])

    def test_invalid_files(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'broken.pmm'
            ok = project([])
            for bad in (b'', ok[:-1], ok[:54]+b'\2'+ok[55:], ok[:-8]+b'\xff'*4,
                        ok.replace(b'0002', b'0001')):
                path.write_bytes(bad)
                with self.assertRaises(ValueError):
                    tables(path)


if __name__ == '__main__':
    unittest.main()
