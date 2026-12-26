import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from pmx_bake import carrier_inputs, compare, layers, map_pose, source_pose
from pmx_verify import verify


class PoseBakeTest(unittest.TestCase):
    def setUp(self):
        self.space = "pose"
        identity = [int(i % 5 == 0) for i in range(16)]
        self.data = dict(targets=["Head", "Hips"], frames=[])
        for n in (0, 1):
            m = identity.copy()
            m[12] = n
            part = dict(name="layer", motionMm=dict(corners=3),
                        samples=[dict(i=0, mmdDelta=[n, 0, 0], actors=[n, 0, 0])])
            self.data["frames"].append(dict(frame=n, parts=[part, part], pose=dict(
                groups=[[m, [0]], [identity, [1]]], morphs={"mouth": n})))

    def call(self, name, **kw):
        if name == "motion.status":
            return dict(time=1, loadedMotionKey="paused", playback=2, protectedContext=False)
        if not kw:
            return dict(rigs=[dict(instance=4, profile="PMX", externalId="example",
                                  targets=["Hips", "Head", "RearHair_S"],
                                  shadowParts=[dict(mesh="layer", rendererId=i) for i in [6, 7]])])
        page = dict(scene=5, actor=dict(id=4), frame=123, endFrame=123, total=2)
        if "bake_pose" not in kw:
            page["renderers"] = [dict(index=i, renderer=dict(id=i+6),
                                      mesh=dict(id=i+20, vertexCount=6)) for i in range(2)]
        else:
            i = kw["offset"]
            x = kw["bake_pose"]["morphs"].get("mouth", 0)
            page["baked"] = dict(space=self.space, renderer=dict(id=6+i), meshId=20+i,
                                 vertexCount=6, indices=[0], world=[[x+i, 0, 0]])
        return dict(inspection=page)

    def test_palette_and_repeated_materials(self):
        pose = map_pose(self.data["frames"][1], self.data["targets"], ["Hips", "Head", "RearHair_S"])
        self.assertEqual(pose["groups"][1][1], [1, 2])
        result = compare(self.call, 4, self.data)
        self.assertEqual([f["rmsMm"] for f in result["frames"]], [0, 0])
        self.assertEqual(result["frames"][1]["samples"], 2)

    def test_reject_live_world_and_invalid_palette(self):
        self.space = "world"
        with self.assertRaises(RuntimeError):
            compare(self.call, 4, self.data)
        with self.assertRaises(ValueError):
            map_pose(self.data["frames"][0], ["Head", "Head"], ["Head"])

    def test_contact_is_independent_and_exact(self):
        with self.assertRaisesRegex(RuntimeError, "isolate"):
            layers(self.call, 4, self.data)

        def request(name, **kw):
            row = self.call(name, **kw)
            if "bake_pose" in kw:
                pose = kw["bake_pose"]
                bake = row["inspection"]["baked"]
                bake.update(contact=pose["contact"], solver="static" if kw["offset"] else "strands")
                if pose["contact"] and not kw["offset"]:
                    bake["world"][0][0] += 0.125 + 1e-9 * pose["morphs"]["mouth"]
            return row

        result = layers(request, 4, self.data)
        self.assertEqual(result["skinOnly"]["frames"][1]["maxMm"], 0)
        self.assertEqual(result["frames"][0]["maxMm"], 0)
        self.assertEqual(result["frames"][1]["nonzero"], 1)
        self.assertGreater(result["frames"][1]["maxMm"], 0)

    def test_bindings_are_selected_by_actor_and_active_costume(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            rig = dict(instance=-123, profile="PMX", externalId="rig_test", nativeSkirt=dict(source="costume"))
            capture = root/"External"/"Audit"/"rig_test"/"-123"
            capture.mkdir(parents=True)
            (root/"NativeSkirt"/"1-1").mkdir(parents=True)
            model = root/"model.pmx"
            model.touch()
            (root/"External"/"rig_test.json").write_text(json.dumps({"source": str(model)}))
            matrix = [int(i % 5 == 0) for i in range(16)]
            (capture/"rig.json").write_text(json.dumps(dict(names=["Head"], bind=[matrix])))
            with self.assertRaisesRegex(ValueError, "active carrier"):
                carrier_inputs(root, rig)
            skin = root/"NativeSkirt"/"1-1"/"costume.skin"
            skin.touch()
            self.assertEqual(carrier_inputs(root, rig), ({"Head": matrix}, model, [skin]))
            with self.assertRaises(FileNotFoundError):
                carrier_inputs(root, dict(rig, instance=-124))
            self.data["carrierInstance"] = 7
            with self.assertRaisesRegex(ValueError, "Different carrier"):
                compare(self.call, 4, self.data)

    def test_verify_retains_nonzero_absolute_error_and_missing_expression(self):
        from copy import deepcopy
        self.data.update(unit=1, axis=[1, 1, 1])
        self.data["frames"] = [deepcopy(self.data["frames"][0]) for _ in range(9)]
        for n, frame in enumerate(self.data["frames"]):
            frame["frame"] = n
            frame["pose"]["morphs"].clear()
            for part in frame["parts"]:
                part["sourceGroups"] = frame["pose"]["groups"]
                part["samples"][0].update(pmxDeformed=[0, 0, 0], skinOnly=[0, 0, 0])

        def request(name, **kw):
            result = self.call(name, **kw)
            if "bake_pose" in kw:
                pose = kw["bake_pose"]
                b = result["inspection"]["baked"]
                b.update(bindCount=2, bindMaxAbs=0)
                if "pmx" in pose:
                    b.update(space="pmx", vertexCount=3, sourceCount=3)
                else:
                    b.update(contact=pose["contact"], solver="static")
            return result
        report = layers(request, 4, self.data)
        result = verify(self.data, report)
        self.assertEqual(result["nonBaseline"]["solved"]["nonzero"], 0)
        self.assertEqual(result["solved"]["constantOffsets"], 1)
        self.assertIsNone(result["solved"]["weightsExact"])
        self.assertEqual(result["pmxSource"]["absolute"]["nonzero"], 9)
        report["frames"][1]["parts"][0]["bake"]["bindMaxAbs"] = 1e-16
        self.assertFalse(verify(self.data, report)["solved"]["bindsExact"])
        report["frames"][1]["parts"][0]["bake"]["world"][0][0] = float("nan")
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            verify(self.data, report)

    def test_source_probe_uses_authored_units_and_its_own_frame_zero(self):
        self.data["unit"] = .1
        for frame in self.data["frames"]:
            for part in frame["parts"]:
                part["sourceGroups"] = [frame["pose"]["groups"][0]]
                part["samples"][0]["pmxDeformed"] = [frame["frame"] + 3, 0, 0]

        def request(name, **kw):
            row = self.call(name, **kw)
            if "bake_pose" in kw:
                pose = kw["bake_pose"]
                self.assertEqual(set(pose), {"pmx", "groups", "morphs"})
                self.assertEqual(kw["offset"], pose["pmx"])
                matrix = pose["groups"][0][0]
                self.assertEqual(len(matrix), 12)
                row["inspection"]["baked"].update(
                    vertexCount=3, space="pmx", world=[[matrix[9]+4, 0, 0]])
            return row

        # A persistent absolute error must remain visible even with exact motion.
        for f in compare(request, 4, self.data, source=True)["frames"]:
            self.assertEqual(f["maxMm"], 0)
            self.assertEqual(f["offlinePositionMaxMm"], 100)
            self.assertEqual(f["offlinePositionNonzero"], 2)
        part["sourceGroups"][0][0][15] = 0
        with self.assertRaises(ValueError):
            source_pose(frame, part, 0)

    def test_added_eyes_follow_head_without_overriding_authored_gaze(self):
        frame = self.data["frames"][1]
        pose = map_pose(frame, ["Head", "RightEye"], ["LeftEye", "Head", "RightEye"])
        self.assertEqual(pose["groups"][0][1], [0, 1])
        self.assertEqual(pose["groups"][1][1], [2])

    def test_exact_zero_is_not_a_tolerance(self):
        self.data["frames"][1]["parts"][0]["samples"][0]["mmdDelta"][0] += 1e-12
        result = compare(self.call, 4, self.data)
        self.assertEqual(result["frames"][0]["nonzero"], 0)
        self.assertEqual(result["frames"][1]["nonzero"], 2)
        self.assertGreater(result["frames"][1]["rmsMm"], 0)

    def test_late_prop_root_is_added_once(self):
        self.data["hasStand"] = True
        for announced in (False, True):
            def request(name, **kw):
                result = self.call(name, **kw)
                if "rigs" in result and announced:
                    result["rigs"][0]["targets"].append("ExternalStand")
                if "bake_pose" in kw:
                    groups = kw["bake_pose"]["groups"]
                    self.assertEqual(sorted(i for _, ids in groups for i in ids), list(range(4)))
                    self.assertEqual(next(m for m, ids in groups if 3 in ids)[12], 0)
                return result
            compare(request, 4, self.data)


if __name__ == "__main__":
    unittest.main()
