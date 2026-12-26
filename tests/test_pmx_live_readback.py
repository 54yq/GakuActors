import base64
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from pmx_live_readback import capture_live


class LiveReadbackTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.change = {}

    def call(self, name, **kw):
        self.assertEqual(name, "actors.external_status")
        if not kw:
            return dict(rigs=[dict(instance=12, profile="PMX", externalId="model",
                                   pmxStage=dict(failed=False, proxies=4, updates=10),
                                   shadowParts=[dict(mesh="coat", rendererId=42)])])
        row = dict(index=0, renderer=dict(id=42), mesh=dict(id=7, vertexCount=3))
        page = dict(scene=9, actor=dict(id=12), offset=0, total=1, renderers=[row],
                    frame=23, endFrame=23)
        if "bake_pose" in kw:
            self.assertEqual(kw["bake_pose"], {"liveFull": True})
            blob = base64.b64encode(struct.pack("<9f", *range(9))).decode("ascii")
            bake = dict(renderer=row["renderer"], meshId=7, vertexCount=3,
                        indices=[0, 1, 2], poseFrame=23, renderFrame=23, phase="pre_render",
                        poseUpdates=10, space="rendererLocal", active=True, enabled=True,
                        localToWorld=[int(i % 5 == 0) for i in range(16)],
                        world=[[0, 0, 0]]*3, forceRenderingOff=False, isVisible=True,
                        positionsF32LE=blob)
            bake.update(self.change)
            page["baked"] = bake
        return dict(inspection=page)

    def test_complete_renderer(self):
        q = capture_live(self.call, 12, self.folder)
        self.assertTrue(q["ok"])
        self.assertEqual((q["vertices"], q["distinctFrames"]), (3, 1))
        self.assertEqual(q["parts"][0]["bounds"]["max"], [6, 7, 8])

    def test_reject_mixed_or_incomplete_frame(self):
        for change in (dict(renderFrame=22), dict(phase="update"), dict(meshId=8),
                       dict(positionsF32LE=""), dict(enabled=False)):
            with self.subTest(change=change):
                self.change = change
                with self.assertRaises(RuntimeError):
                    capture_live(self.call, 12, self.folder)
                self.assertFalse(json.loads((self.folder / "liveFull.json").read_text("utf8"))["ok"])


if __name__ == "__main__":
    unittest.main()
