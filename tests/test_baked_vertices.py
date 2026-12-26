import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from capture_render_state import bake_vertices


class BakeVerticesTest(unittest.TestCase):
    row = {"index": 29, "renderer": {"id": -13}, "mesh": {"id": -14, "vertexCount": 250000}}

    def request(self, name, **args):
        self.assertEqual(name, "actors.external_status")
        self.assertLessEqual(len(json.dumps(args)), 4096)
        ids = args["bake_indices"]
        return {"inspection": {"actor": {"id": -12}, "offset": 29, "frame": 7, "endFrame": 7,
                               "baked": {"phase": "pre_render", "renderer": {"id": -13}, "meshId": -14, "vertexCount": 250000,
                                         "indices": ids, "world": [[i, 0, 0] for i in ids]}}}

    def test_paging_preserves_duplicates_and_order(self):
        ids = [249999, 123456, 123456] * 400
        result = bake_vertices(self.request, -12, self.row, ids, lambda: 1)
        self.assertEqual(len(result["frames"]), 4)
        self.assertEqual([v[0] for v in result["world"]], ids)

    def test_changed_pose_or_mesh(self):
        with self.assertRaises(RuntimeError):
            bake_vertices(self.request, -12, self.row, [0], iter([1, 2]).__next__)
        with self.assertRaises(RuntimeError):
            bake_vertices(self.request, -12, dict(self.row, renderer={"id": -99}), [0], lambda: 1)

    def test_each_page_must_confirm_pre_render(self):
        for phase in (None, "tick"):
            def changed(name, **args):
                response = self.request(name, **args)
                if args["bake_indices"][0] == 384:
                    data = response["inspection"]["baked"]
                    if phase is None:
                        del data["phase"]
                    else:
                        data["phase"] = phase
                return response
            with self.assertRaisesRegex(RuntimeError, "pre-render"):
                bake_vertices(changed, -12, self.row, range(385), lambda: 1)

    def test_rejects_invalid_indices_before_call(self):
        for ids in ([], [-1], [250000], [True], [0.5]):
            with self.assertRaises(ValueError):
                bake_vertices(None, -12, self.row, ids, None)


if __name__ == "__main__":
    unittest.main()
