import base64
import hashlib
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from pmx_full_bake import capture, checked_fixture


class FullBakeTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.counts = [1032, 3]
        self.data = dict(targets=["Head"], unit=0.1, frames=[])
        self.legacy = False
        self.requests = 0
        identity = [int(i % 5 == 0) for i in range(16)]
        for n in range(2):
            pose = dict(groups=[[identity, [0]]], morphs=dict(face=n))
            parts = [dict(name="layer", motionMm=dict(corners=c), sourceGroups=pose["groups"],
                          samples=[dict(i=i, actors=[0]*3, mmdDelta=[0]*3, pmxDeformed=[0]*3)
                                   for i in (0, c-1)]) for c in self.counts]
            self.data["frames"].append(dict(frame=n, pose=pose, morphs=pose["morphs"], parts=parts))

    def call(self, name, **kw):
        if name == "motion.status":
            return dict(time=1, loadedMotionKey="paused", playback=2, protectedContext=False)
        if not kw:
            return dict(rigs=[dict(instance=4, profile="PMX", externalId="example", targets=["Head"],
                                  shadowParts=[dict(mesh="layer", rendererId=i) for i in [6, 7]])])
        page = dict(scene=5, actor=dict(id=4), frame=123, endFrame=123, total=2)
        if "bake_pose" not in kw:
            page["renderers"] = [dict(index=i, renderer=dict(id=i+6), mesh=dict(id=i+20, vertexCount=c*2))
                                 for i, c in enumerate(self.counts)]
        else:
            self.requests += 1
            page["frame"] = page["endFrame"] = self.requests
            j, pose, ids = kw["offset"], kw["bake_pose"], kw["bake_indices"]
            self.assertLessEqual(len(ids), 1024)
            self.assertLessEqual(len(json.dumps(kw).encode()), 16384)
            source = "pmx" in pose
            count = self.counts[j] * (1 if source else 2)
            points = [[pose["morphs"]["face"], j, i+0.5] for i in range(count)]
            b = page["baked"] = dict(space="pmx" if source else "pose", renderer=dict(id=6+j),
                                     meshId=20+j, vertexCount=count, indices=ids, world=[points[i] for i in ids])
            if not source:
                b.update(contact=pose["contact"], solver="strands")
            if not self.legacy and pose.get("allVertices"):
                raw = b"".join(struct.pack("<3f", *pt) for pt in points)
                b["positionsF32LE"] = base64.b64encode(raw).decode()
        return dict(inspection=page)

    def test_library_and_carrier_identity(self):
        root = self.folder
        dest = root / "External/Audit/rig_test/4"
        dest.mkdir(parents=True)
        model = root.resolve() / "input.pmx"
        model.write_bytes(b"pmx")
        digest = hashlib.sha256(model.read_bytes()).hexdigest()
        (root / "External/rig_test.json").write_text(json.dumps(dict(source=str(model))))
        (root / "model.json").write_text(json.dumps(dict(sha256=digest)))
        (root / "comparison.json").write_text(json.dumps(dict(nativeSkirt="")))
        (dest / "rig.json").write_text(json.dumps(dict(names=["Head"], bind=[[0]*16])))
        (root / "bind.json").write_text(json.dumps(dict(Head=[0]*16)))
        rig = dict(instance=4, profile="PMX", externalId="rig_test", nativeSkirt=dict(source="", body="body"))
        fixture = checked_fixture(root, rig, root)
        self.assertEqual(fixture["sourceHash"], digest)
        self.assertEqual(fixture["carrierInstance"], 4)
        (root / "bind.json").write_text("{}")
        with self.assertRaisesRegex(ValueError, "bind"):
            checked_fixture(root, rig, root)
        model.write_bytes(b"other")
        with self.assertRaisesRegex(ValueError, "PMX differ"):
            checked_fixture(root, rig, root)

    def test_layers_and_legacy_order(self):
        for layer in ("solved", "pmxSource", "skinOnly"):
            for legacy, auto in [(False, False), (True, True), (True, False)]:
                self.legacy = legacy
                self.requests = 0
                report = capture(self.call, 4, self.data, self.folder, layer, legacy=legacy and not auto)
                self.assertEqual(self.requests, 6 + int(auto) if legacy else 4)
                self.assertEqual(json.loads((self.folder / f"full-{layer}.json").read_text()), report)
                for n in range(2):
                    row = report["frames"][n]
                    raw = (self.folder / f"{n}.{layer}.f32").read_bytes()
                    self.assertEqual(hashlib.sha256(raw).hexdigest(), row["sha256"])
                    self.assertEqual(raw, b"".join(struct.pack("<3f", n, j, i+.5)
                                                   for j, c in enumerate(self.counts) for i in range(c)))
                    self.assertEqual(len(row["parts"][0]["unityFrames"]), 2 if legacy else 1)

    def test_mismatch_preserves_previous_capture(self):
        marker = self.folder / "0.solved.f32"
        marker.write_bytes(b"existing")
        for failure in ("length", "sample", "mesh", "nonfinite"):
            def corrupt(name, **kw):
                r = self.call(name, **kw)
                if "bake_pose" in kw and kw["bake_pose"]["morphs"]["face"]:
                    b = r["inspection"]["baked"]
                    if failure == "length":
                        b["positionsF32LE"] = ""
                    elif failure == "sample":
                        b["world"][0][0] = -1
                    elif failure == "mesh":
                        b["meshId"] = -99
                    else:
                        raw = bytearray(base64.b64decode(b["positionsF32LE"]))
                        struct.pack_into("<f", raw, 12, float("nan"))
                        b["positionsF32LE"] = base64.b64encode(raw).decode()
                return r
            with self.assertRaises(RuntimeError):
                capture(corrupt, 4, self.data, self.folder)
            self.assertEqual(marker.read_bytes(), b"existing")
            self.assertEqual(list(self.folder.iterdir()), [marker])


if __name__ == "__main__":
    unittest.main()
