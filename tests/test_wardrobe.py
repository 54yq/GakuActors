import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
import wardrobe
import import_job


def write(path, data):
    path.write_text(json.dumps(data), 'utf8')


class Wardrobe(unittest.TestCase):
    def test_outfit_keeps_both_eyes_and_decorated_hair(self):
        self.assertEqual(wardrobe.identify('m_acce_82826_21mdnm_l1_21.prefab'),('eye_l','21'))
        self.assertEqual(wardrobe.identify('m_acce_82826_21mdnm_r1_21.prefab'),('eye_r','21'))
        self.assertNotEqual(wardrobe.title('hair','m_hair_27_018_00000.prefab'),
                            wardrobe.title('hair','m_hair_27_018_42083.prefab'))
        with self.assertRaises(ValueError):
            import_job.complete(self.library,'../example')

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.library = self.root/'External'

    def job(self, name, parts):
        folder = self.root/name
        (folder/'media').mkdir(parents=True)
        (folder/'source').mkdir()
        files = ['preview','eye_composite','21_eye_high','21_hair_00_col',
                 '21_hair_00_Rnoise','Hair_RingMask']
        for f in files:
            (folder/'media'/(f+'.png')).write_bytes(b'test')
        write(folder/'model.json', dict(row=dict(game='scsp', name='person',
              dress='test', key='scsp_'+name)))
        entries, outputs = [], []
        for i,part in enumerate(parts):
            content = part.encode()
            path = f'source/{i}.bundle'
            (folder/path).write_bytes(content)
            entries.append(dict(id=part, file=str(i), dependencies=[]))
            outputs.append(dict(file=str(i), output=path, sha256=hashlib.sha256(content).hexdigest()))
        write(folder/'manifest.json',dict(selected_ids=parts, entries=entries, outputs=outputs))
        return folder

    def test_separate_parts_survive_source_removal_and_reassemble(self):
        parts = {}
        names = ['head_21','hair_21_001_00000','dress_1234_21abc_00',
                 'acce_01234_21abc_00_21','acce_21234_21abc_00_21']
        for i,name in enumerate(names):
            job = self.job('job'+str(i), ['m_'+name+'.prefab'])
            parts.update(wardrobe.selection(job))
            result = import_job.publish(self.library, job)
            self.assertEqual(result['result'],'part')
            self.assertNotIn('id',result)
            job.rename(self.root/('removed'+str(i)))
        self.assertEqual(set(parts),{'head','hair','dress','headwear','earring'})
        self.assertFalse(list(self.library.glob('*.json')))
        del parts['earring']
        dest = self.root/'mixed'
        wardrobe.assemble(self.library,'21',parts,dest)
        self.assertEqual({p.read_text() for p in (dest/'source').iterdir()},set(parts.values()))
        with self.assertRaises(ValueError):
            wardrobe.assemble(self.library,'21',dict(parts,hair='m_hair_22_001_00000.prefab'),self.root/'bad')

    def test_old_card_and_new_hair_never_alias(self):
        job = self.job('base',['m_head_21.prefab','m_hair_21_001_00000.prefab','m_dress_1234_21abc_00.prefab'])
        parts = wardrobe.selection(job)
        self.library.mkdir()
        card = self.library/'scsp_base.json'
        write(card,dict(game='SCSP',originalSource=str(job/'media'/'SCSP.fbx')))
        def lookup(p):
            return import_job.existing(self.library,'scsp_base',job/'media'/'SCSP.fbx',p)[0]
        self.assertEqual(lookup(parts),card)
        changed = dict(parts,hair='m_hair_21_020_00000.prefab')
        self.assertNotEqual(lookup(changed),card)
        self.assertEqual(lookup(changed),lookup(dict(reversed(list(changed.items())))))
        self.assertNotEqual(lookup(changed),lookup(dict(changed,headwear='m_acce_01234_21abc_00_21.prefab')))

    def test_reject_cross_character_and_missing_data(self):
        job = self.job('mismatch',['m_head_21.prefab','m_hair_14_001_00000.prefab'])
        with self.assertRaises(ValueError):
            wardrobe.selection(job)
        job = self.job('broken',['m_hair_21_001_00000.prefab'])
        (job/'source/0.bundle').write_bytes(b'')
        with self.assertRaises(ValueError):
            import_job.publish(self.library,job)
        self.assertFalse(wardrobe.inventory(self.library)[0])

    def test_accessory_slots(self):
        for prefix, expected in [('0','headwear'),('1','glasses'),('2','earring'),('9','acce9')]:
            self.assertEqual(wardrobe.identify('m_acce_'+prefix+'1234_foo_00_21.prefab'),(expected,'21'))

    def test_foreign_part_requires_opt_in_and_matching_slot(self):
        hair = 'm_hair_14_001_00000.prefab'
        sources = {('14', hair): self.root}
        with self.assertRaises(ValueError):
            wardrobe.part_source(sources, '21', 'hair', hair)
        with self.assertRaises(ValueError):
            wardrobe.part_source(sources, '21', 'head', hair, True)
        self.assertEqual(wardrobe.part_source(sources, '21', 'hair', hair, True), self.root)

    def test_runtime_model_is_not_a_preset(self):
        job = self.job('base',['m_head_21.prefab','m_hair_21_001_00000.prefab','m_dress_1234_21abc_00.prefab'])
        parts = wardrobe.selection(job)
        wardrobe.store(self.library, job, parts)
        self.library.mkdir(exist_ok=True)
        before = wardrobe.inventory(self.library)[0]
        write(self.library/'scsp_look_test.json',dict(game='SCSP', outfit=parts, costume='test', wardrobeRuntime=True))
        self.assertEqual(wardrobe.inventory(self.library)[0], before)

    def test_normal_non_scsp_lookup(self):
        self.library.mkdir()
        path = self.library/'uma_sample.json'
        write(path,dict(game='UMA',source='test'))
        self.assertEqual(import_job.existing(self.library,'uma_sample','test')[0],path)
