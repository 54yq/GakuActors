import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from pmx_grid import compare


class GridTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = d = Path(tmp.name)
        (d/"model.json").write_text('{"sha256":"fixture"}')
        (d/"keys.json").write_text("[]")
        (d/"keys.vmd").write_bytes(b"test")
        meta = dict(unit=1, axis=[1, 1, 1], skinTypes=[4, 0, 0, 0, 0], frames=[])
        a = np.array([0, 1, 2, 1, 2, 3], dtype="<i4")
        a.tofile(d/"pmx-triangles.i32")
        a.tofile(d/"all-indices.i32")
        a[:3].tofile(d/"source-indices.i32")
        for tick in range(10):
            n = max(0, tick-1)
            pts = np.zeros((4, 3), dtype="<f4")
            pts[0, 0] = n if n < 8 else 0
            pts[3, 1] = 1
            pts.tofile(d/f"{tick}-0.xyz")
            (a+1).tofile(d/f"{tick}-0.idx")
            draw = dict(buf=0, nv=4, nm=2, mats=[dict(faces=1)]*2)
            (d/f"{tick}.json").write_text(json.dumps(dict(n=tick, draws=[draw])))
            if tick:
                pts[a].tofile(d/f"{n}.all-bdef.f32")
                pts[:3].tofile(d/f"{n}.fitted.f32")
                meta["frames"].append(dict(frame=n, parts=[dict(name="part", motionMm=dict(corners=3))]))
            else:
                pts[:3].tofile(d/"preview.f32")
        (d/"comparison.json").write_text(json.dumps(meta))

    def test_hidden_positions_and_subnormal_errors(self):
        d = self.root
        np.array([np.nextafter(np.float32(0), np.float32(1))]+[0]*8, "<f4").tofile(d/"preview.f32")
        result = compare(d, d)
        self.assertEqual(result["hiddenCorners"], 3)
        self.assertEqual(result["display"]["nonzero"], 1)
        self.assertEqual(result["frames"][1]["source"]["count"], 6)
        self.assertFalse(result["live"])

    def test_physics_needs_matching_world_pose_and_draw(self):
        d = self.root
        def sha(p):
            return hashlib.sha256(p.read_bytes()).hexdigest()
        settings = dict(mode=269, physics=[dict(id=269, state=8), dict(id=272, state=0)])
        (d/"settings.json").write_text(json.dumps(settings))
        def proof():
            rows = []
            for n in range(9):
                (d/f"{n}.txt").write_text(str(n))
                rows.append(dict(frame=n, draw=n+1, exportSec=n/30,
                                 matrixSha256=sha(d/f"{n}.txt"), indexSha256=sha(d/f"{n+1}-0.idx"),
                                 xyzSha256=sha(d/f"{n+1}-0.xyz"), drivenVsOffMax=0, materialVsOffMax=0))
            p = d/"verification.json"
            p.write_text(json.dumps(dict(sha256="fixture", vmdSha256=sha(d/"keys.vmd"),
                                         frames=rows, physics=dict(rigidBodies=3))))
            return p
        pts = np.fromfile(d/"9-0.xyz", "<f4").reshape(-1, 3)
        pts[0, 0] = 8
        pts.tofile(d/"9-0.xyz")
        pts[[0, 1, 2, 1, 2, 3]].tofile(d/"8.all-bdef.f32")
        p = proof()
        with self.assertRaises(ValueError):
            compare(d, d)
        self.assertEqual(compare(d, d, physics=p)["physics"]["rigidBodies"], 3)
        (d/"5.txt").write_text("different")
        with self.assertRaisesRegex(ValueError, "packet"):
            compare(d, d, physics=p)
        settings["physics"][1]["state"] = 8
        (d/"settings.json").write_text(json.dumps(settings))
        with self.assertRaisesRegex(ValueError, "disabled"):
            compare(d, d, physics=proof())

    def test_mispaired_pose(self):
        d = self.root
        (d/"2-0.xyz").write_bytes((d/"3-0.xyz").read_bytes())
        with self.assertRaisesRegex(ValueError, "phase"):
            compare(d, d)

    def test_frame_delta_detects_single_ulp(self):
        d = self.root
        path = d/"3.fitted.f32"
        xyz = np.fromfile(path, "<f4")
        xyz[0] = np.nextafter(xyz[0], np.float32(np.inf))
        xyz.tofile(path)
        frames = compare(d, d)["frames"]
        for k in ("position", "frameDelta"):
            self.assertEqual([f["fitted"][k]["nonzero"] for f in frames],
                             [0, 0, 0, 1, 0, 0, 0, 0, 0])

    def test_reject_reordered_faces(self):
        d = self.root
        (d/"4-0.idx").write_bytes(np.array([1, 3, 2, 2, 3, 4], "<i4").tobytes())
        with self.assertRaisesRegex(ValueError, "triangles"):
            compare(d, d)

    def test_live_requires_all_solved_corners(self):
        d = self.root
        manifest = dict(sourceHash="fixture", layer="solved", corners=3, frames=[])
        for n in range(9):
            path = d / f"{n}.solved.f32"
            raw = (d / f"{n}.fitted.f32").read_bytes()
            path.write_bytes(raw)
            part = dict(offsetBytes=0, corners=3, name="part", bake=dict(contact=True))
            manifest["frames"].append(dict(frame=n, file=path.name, parts=[part],
                                           sha256=hashlib.sha256(raw).hexdigest()))
        report = d / "full-solved.json"
        report.write_text(json.dumps(manifest))
        result = compare(d, d, live=d)
        self.assertTrue(result["live"])
        self.assertTrue(all(not f["unity"]["motion"]["nonzero"] for f in result["frames"]))
        manifest["frames"][3]["parts"][0]["bake"]["contact"] = False
        report.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "partition"):
            compare(d, d, live=d)


if __name__ == "__main__":
    unittest.main()
