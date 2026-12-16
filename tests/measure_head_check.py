"""Run with the bundled Actors interpreter and a local game root. Reads only."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "desktop-rust/src"))
import model_parts as parts


class FaceMeasurement(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.index = parts.inventory(GAME)
        _, rows, models, _ = cls.index
        cls.sizes = {n: parts.face_size(rows, models, n) for n, i in models.items()
                     if n.endswith("_face") and parts.cached(rows[i])}
        print("Measured", len(cls.sizes), "cached faces")

    def test_real_mesh_ratios(self):
        self.assertTrue(self.sizes)
        small = min(self.sizes, key=self.sizes.get)
        large = max(self.sizes, key=self.sizes.get)
        with patch.object(parts, "inventory", return_value=self.index):
            for target in (small, large):
                body = target.removesuffix("_face") + "_body"
                for face in self.sizes:
                    with self.subTest(target=target, face=face):
                        ratio = round(1000 * self.sizes[target] / self.sizes[face])
                        with patch.object(parts, "face_size", side_effect=lambda r,m,n:self.sizes[n]):
                            if 750 <= ratio <= 1300:
                                result = parts.measure_head(GAME, [body, face, target])
                                self.assertEqual(result["scale"], ratio)
                            else:
                                with self.assertRaises(ValueError):
                                    parts.measure_head(GAME, [body, face, target])

    def test_missing_model_does_not_guess(self):
        _, rows, models, _ = self.index
        with self.assertRaises(ValueError):
            parts.face_size(rows, models, "unknown")


if __name__ == "__main__":
    GAME = Path(sys.argv.pop(1))
    unittest.main()
