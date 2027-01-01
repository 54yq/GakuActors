import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'/'ExternalModel'))
from live_hair import hair_slot, reflection_center, reflection_meshes, transform_offset
from source_skin import resolve_skin


def mesh(indices, weights=None):
    return SimpleNamespace(m_Vertices=[(), ()], m_BoneIndices=indices, m_BoneWeights=weights)


class SourceSkin(unittest.TestCase):
    def test_scsp_unweighted_arm_parents(self):
        from source_skin import restore_scsp_arms
        ns = SimpleNamespace
        shoulder = ns(path_id=1, read=lambda: ns(m_GameObject=ns(read=lambda: ns(m_Name='LeftShoulder'))))
        child = ns(m_Father=ns(read=lambda: ns(m_Father=shoulder)),
                   m_LocalPosition=ns(x=0,y=0,z=0), m_LocalRotation=ns(x=0,y=0,z=0,w=1),
                   m_LocalScale=ns(x=1,y=1,z=1))
        transforms = [ns(read=lambda: child)]
        original = [('LeftArm1_rot', 'LeftArm', object())]
        bones = original.copy()
        restore_scsp_arms(bones, transforms, {})
        self.assertEqual(bones, original + [('LeftArm','LeftShoulder',original[0][2])])
        restore_scsp_arms(bones, transforms, {})
        self.assertEqual(len(bones), 2)
        bones = original.copy()
        restore_scsp_arms(bones, transforms, {'LeftArm': 1})
        self.assertEqual(bones, original)
        child.m_LocalPosition.x = .03
        restore_scsp_arms(bones, transforms, {})
        self.assertEqual(bones, original)

    def test_nape_uses_rear_reflection_table(self):
        from scsp_materials import renderer_name
        for name in ('hairNape', 'HairNape_02'):
            label = renderer_name(name, [SimpleNamespace(m_Name='M_hair_01')])
            self.assertRegex(label, r'^backHair-[0-9]+$')
            self.assertEqual(hair_slot(name), 'backHair')
            self.assertEqual(hair_slot(label), hair_slot(name))
        self.assertIsNone(hair_slot('hairNapePin'))

    def test_reflection_follows_bound_material_and_prefab(self):
        from scsp_materials import renderer_name, source_renderers
        value = SimpleNamespace(m_Texture=SimpleNamespace(path_id=87))
        mat = SimpleNamespace(m_Name='M_hair_42',m_SavedProperties=SimpleNamespace(
            m_TexEnvs=[('_AngelRingTex',value)]))
        pin = SimpleNamespace(m_Name='M_Acce_pin',m_SavedProperties=mat.m_SavedProperties)
        for name in ('thinhair','FrontHairB','Wisps'):
            self.assertEqual(hair_slot(renderer_name(name,[mat])), 'backHair')
            self.assertIsNone(hair_slot(renderer_name(name,[pin])))
        owner = lambda f: SimpleNamespace(assets_file=f,assetsfile=f,type=SimpleNamespace(name='SkinnedMeshRenderer'))
        hair, old, other = owner(1),owner(2),owner(3)
        env = SimpleNamespace(objects=[old,hair,other],container={'dep/m_hair_04.fbx':old})
        self.assertEqual(list(source_renderers(env)),env.objects)
        env.container['m_hair_04_001.prefab']=hair
        self.assertEqual(list(source_renderers(env)),[hair,other])

    def test_accessory_hair_keeps_its_own_uv_mesh(self):
        ns = SimpleNamespace

        def pointer(file, key):
            return ns(path_id=key, deref=lambda: ns(assets_file=file, path_id=key))

        def renderer(owner, file, material):
            skin = ns(m_Mesh=pointer(file, 1), m_Materials=[pointer(material, 7)])
            return ns(assets_file=owner, type=ns(name='SkinnedMeshRenderer'), read=lambda: skin)

        # The same name and even the same local ID can refer to separate geometry.
        meshes = {(file, 1): ns(m_Name='backHair', m_SubMeshes=[0], source=file)
                  for file in ('base', 'extension', 'pin', 'embedded')}
        env = ns(container={'m_hair_01.prefab': ns(assetsfile='hair'),
                            'm_acce_02.prefab': ns(assetsfile='accessory'),
                            'm_hair_01.fbx': ns(assetsfile='model')},
                 objects=[renderer('accessory', 'extension', 'ring'),
                          renderer('hair', 'base', 'ring'),
                          renderer('accessory', 'base', 'ring'),
                          renderer('accessory', 'pin', 'ornament'),
                          renderer('model', 'embedded', 'ring')])

        def sections():
            return [(slot, mesh.source, main) for slot, mesh, main in
                    reflection_meshes(env, meshes, {('ring', 7)})]

        self.assertEqual(sections(), [('backHair', 'base', True), ('backHair', 'extension', False)])
        meshes['extension', 1].m_Name = 'Wisps'
        self.assertEqual(sections()[-1], ('backHair', 'extension', False))
        meshes['extension', 1].m_Name = 'sideHair'
        self.assertEqual(sections()[-1], ('sideHair', 'extension', False))
        env.objects.append(renderer('hair', 'pin', 'ring'))
        with self.assertRaisesRegex(ValueError, 'single hairstyle'):
            sections()

    def test_reflection_without_prefabs_preserves_legacy_meshes(self):
        env = SimpleNamespace(container={}, objects=[])
        mesh = SimpleNamespace(m_Name='frontHair')
        self.assertEqual(list(reflection_meshes(env, {('old', 1): mesh}, set())),
                         [('frontHair', mesh, True)])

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
