"""Offline tests for desktop costume thumbnail prefetch. No game or network required."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'desktop-rust/src'))
import model_icon_cache as icons


class AutoIcons(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.game = Path(tmp.name)
        self.manifest = self.game / 'octo/pdb/400/1/octocacheevai'
        self.manifest.parent.mkdir(parents=True)
        self.manifest.write_bytes(b'one')
        self.stamp = icons.manifest_stamp(self.game)
        self.cache = icons.cache_directory(self.game)
        self.index = {}
        self.blob = b'icon data'
        self.png = b'\x89PNG\r\n\x1a\nexample'
        self.requests = []
        patches = [
            mock.patch.object(icons.urllib.request, 'urlopen', side_effect=self.fetch),
            mock.patch.object(icons, 'decode_icon', return_value=self.png),
            contextlib.redirect_stdout(io.StringIO()),
        ]
        for patch in patches:
            patch.__enter__()
            self.addCleanup(patch.__exit__, None, None, None)

    def fetch(self, request, **kwargs):
        self.requests.append(request.full_url)
        return io.BytesIO(self.blob)

    def add(self, number, name=None, data=None):
        name = name or f'img_cos_demo-cstm-{number:04}_body'
        data = self.blob if data is None else data
        row = icons.make_record(self.game, self.cache, name, number, hashlib.md5(data).hexdigest(),
                                len(data), f'objet_{number}')
        self.index.setdefault(name, []).append(row)
        return row

    def auto(self, attempt=0):
        return icons.prefetch(self.index, icons.costume_records(self.index), True,
                              workers=1, manifest=self.stamp, auto_game=self.game, auto_round=attempt)

    def test_missing_only_then_reuse_and_repair(self):
        head = self.add(1, 'img_cos_costume_head_demo-cstm-0100_head')
        self.add(2, 'img_chr_demo_00-thumb-circle')
        self.add(3, 'mdl_chr_demo-cstm-0100_body')
        self.add(4)
        self.add(4)
        self.assertEqual(self.auto()['downloaded'], 1)
        self.assertEqual(self.auto()['png_cache'], 1)
        head['png'].write_bytes(b'broken')
        self.assertEqual(self.auto()['local_extracted'], 1)
        self.assertEqual(self.requests, [icons.CDN + 'objet_1'])
        self.assertFalse(head['game_path'].exists())
        self.assertEqual(icons.cached_png(head), self.png)
        self.index.clear()
        self.blob = b'updated data'
        self.add(1, head['name'])
        self.assertEqual(self.auto()['downloaded'], 1)
        self.assertEqual(len(self.requests), 2)

    def test_wrong_bytes_do_not_become_cache_hits(self):
        row = self.add(1, data=b'bad bytes')
        self.assertEqual(self.auto()['failed'], 1)
        self.assertFalse(row['bundle'].exists())
        self.assertFalse(row['png'].exists())
        self.assertFalse(list(self.cache.rglob('*.part')))

    def test_offline_mode_and_changed_manifest_do_not_download(self):
        self.add(1)
        report = icons.prefetch(self.index, icons.costume_records(self.index), False, manifest=self.stamp)
        self.assertEqual(report['failed'], 1)
        self.manifest.write_bytes(b'different')
        with self.assertRaises(ValueError):
            self.auto()
        self.assertFalse(self.requests)
        self.assertEqual(json.loads((self.cache / 'prefetch-report.json').read_text('utf8')), report)

    def test_auto_batches_back_off_and_rotate_after_failures(self):
        for i in range(30):
            self.add(i)
        with mock.patch.object(icons, 'prepare_record', side_effect=OSError('offline')) as prepare:
            report = self.auto()
            self.assertEqual((report['total'], report['failed'], prepare.call_count), (30, 30, 4))
            self.auto(1)
            self.assertEqual(prepare.call_args_list[4].args[1]['id'], 25)
        with mock.patch.object(icons, 'prepare_record', return_value={'kind':'downloaded','bytes':10}):
            report = self.auto()
            self.assertEqual((report['ready'], report['failed'], report['downloaded_bytes']), (24, 6, 240))

    def test_changed_during_transfer_does_not_publish_old_report(self):
        self.add(1)
        with mock.patch.object(icons, 'prepare_record', side_effect=lambda *_: self.manifest.write_bytes(b'new data')):
            with self.assertRaises(ValueError):
                self.auto()
        self.assertFalse((self.cache / 'prefetch-report.json').exists())

    def test_embedded_arguments_and_no_index_rewrite(self):
        self.add(1)
        args = ['icons', str(self.game), '--prefetch', '--download', '--auto-manifest', self.stamp, '--auto-round', '0']
        with mock.patch.object(icons, 'icon_index', return_value=self.index), mock.patch.object(sys, 'argv', args):
            icons.main()
            self.assertEqual(len(self.requests), 1)
            self.assertFalse((self.cache / 'index.json').exists())
            self.manifest.write_bytes(b'new manifest')
            with self.assertRaises(ValueError):
                icons.main()
            self.assertEqual(len(self.requests), 1)


if __name__ == '__main__':
    unittest.main()
