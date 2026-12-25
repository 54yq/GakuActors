import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
from live_hair import hair_slot, reflection_center, transform_offset
from source_skin import resolve_skin


def mesh(indices, weights=None):
    return SimpleNamespace(m_Vertices=[(), ()], m_BoneIndices=indices, m_BoneWeights=weights)


class SourceSkin(unittest.TestCase):
    def test_segmented_hair_slots(self):
        for name, slot in [('FrontHair', 'frontHair'), ('frontHair02', 'frontHair'),
                           ('sideHair_01', 'sideHair'), ('BACKHAIR-2', 'backHair'),
                           ('backlongHair', 'backHair'), ('backLongHair03', 'backHair')]:
            self.assertEqual(hair_slot(name), slot)
        for name in ('HairPin01', 'frontHairAccessory', 'frontHair01_extra', 'InBack', 'hair'):
            self.assertIsNone(hair_slot(name))

    def test_rigid_vertices_keep_their_own_indices(self):
        for indices in ([[1], [0]], [[41], [41]]):
            self.assertEqual(resolve_skin(mesh(indices), 42, 'part'), (indices, [[1.], [1.]]))

    def test_existing_weights_and_single_bone(self):
        data = mesh([[0, 1], [1, 0]], [[.2, .8], [.4, .6]])
        indices, weights = resolve_skin(data, 2, 'part')
        self.assertIs(indices, data.m_BoneIndices)
        self.assertIs(weights, data.m_BoneWeights)
        self.assertEqual(resolve_skin(mesh(None), 1, 'part'), ([[0], [0]], [[1.], [1.]]))

    def test_ambiguous_or_invalid_binding_fails(self):
        for indices in (None, [[0]], [[0, 1], [1, 0]], [[0], [-1]], [[0], [2]], [[0.5], [1]]):
            with self.subTest(indices=indices), self.assertRaises(ValueError):
                resolve_skin(mesh(indices), 2, 'part')

    def test_reflection_uses_controller_only_for_displaced_sphere(self):
        hair = dict(frontHair=[[0]*4 + [-.1, 1.5, .1]],
                    backHair=[[0]*4 + [.1, 1.45, -.1], [0]*4 + [.4, .6, -.6]])
        original = (.01, 1.42, .03)
        self.assertIs(reflection_center(original, .12, hair, self.fail), original)
        self.assertEqual(reflection_center((0, 3, 0), .12, hair, lambda: original), original)
        with self.assertRaises(ValueError):
            reflection_center((0, float('nan'), 0), .12, hair, self.fail)
        with self.assertRaises(ValueError):
            reflection_center((0, 3, 0), .12, hair, lambda: (0, 4, 0))

    def test_controller_local_to_model(self):
        node = SimpleNamespace(m_LocalScale=SimpleNamespace(x=2,y=1,z=1),
                               m_LocalRotation=SimpleNamespace(x=0,y=0,z=1,w=0),
                               m_LocalPosition=SimpleNamespace(x=0,y=1,z=0),
                               m_Father=SimpleNamespace(path_id=0))
        self.assertEqual(transform_offset(node, dict(x=.5,y=0,z=0)), (-1,1,0))
