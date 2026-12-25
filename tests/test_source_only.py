"""Source-only import must reject incomplete jobs before any library update."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
from import_job import publish
from source_requirements import require_source


class SourceOnly(unittest.TestCase):
    def test_old_job_never_reuses_card_or_changes_library(self):
        for game in ('SCSP','MLTD','CGSS','UMA'):
            with self.subTest(game=game), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                library = root/'External'
                job = root/'job'
                (job/'media').mkdir(parents=True)
                (job/'media'/(game+'.fbx')).write_bytes(b'old merged input')
                (job/'source').mkdir()
                key = game.lower()+'_sample'
                (job/'model.json').write_text(json.dumps(dict(row=dict(game=game,key=key))))
                with self.assertRaisesRegex(ValueError, '新版下载器'):
                    publish(library,job)
                self.assertFalse(library.exists())
                library.mkdir()
                card = library/(key+'.json')
                card.write_bytes(b'unchanged')
                with self.assertRaisesRegex(ValueError, '新版下载器'):
                    publish(library,job)
                self.assertEqual(card.read_bytes(),b'unchanged')
                self.assertFalse((root/'ImportWork').exists())

    def test_source_inputs(self):
        with tempfile.TemporaryDirectory() as temp:
            job = Path(temp)
            (job/'source').mkdir()
            (job/'source/body').write_bytes(b'data')
            for game in ('SCSP','MLTD'):
                require_source(job,game)
            (job/'source-unity').mkdir()
            for game in ('CGSS','UMA'):
                with self.assertRaisesRegex(ValueError,'parts.json'):
                    require_source(job,game)
            (job/'parts.json').write_bytes(b'{}')
            with self.assertRaisesRegex(ValueError,'source-unity'):
                require_source(job,'CGSS')
            (job/'source-unity/head').write_bytes(b'data')
            for game in ('CGSS','UMA'):
                require_source(job,game)


if __name__ == '__main__':
    unittest.main()
