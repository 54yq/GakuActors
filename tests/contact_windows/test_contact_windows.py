"""Independent contact identity, timing and evidence checks. No game needed."""
from pathlib import Path
import unittest
if __package__:
    from . import contact_windows as cw
else:
    import contact_windows as cw


class TemporalContactTests(unittest.TestCase):
    def test_gap_is_not_a_hit(self):
        eq = cw.events([{4}, set(), {4}])
        self.assertEqual((eq["initial"], eq["oneFrameGap"], eq["oneFrameHit"], eq["repeatEntry"]), (1, 1, 0, 1))
        direct = cw.events([set(), {4}, set()])
        self.assertEqual((direct["oneFrameHit"], direct["oneFrameGap"], direct["entry"], direct["exit"]), (1, 0, 1, 1))

    def test_equal_counts_do_not_imply_same_identity(self):
        trace = cw.events([{1, 7}, {2, 7}, {3, 7}])
        self.assertEqual((trace["unique"], trace["entry"], trace["exit"], trace["repeatEntry"]), (4, 2, 2, 0))
        self.assertEqual(trace["longestObservedFrames"], 3)

    def test_first_last_are_censored(self):
        trace = cw.events([{4}])
        self.assertEqual((trace["entry"], trace["exit"], trace["oneFrameHit"], trace["oneFrameGap"]), (0, 0, 0, 0))

    def test_split_on_missing_duplicate_or_stale(self):
        times = [(6, 0), (7, 5000), (23, 9000), (23, 9200), (24, 9200), (25, 109201)]
        self.assertEqual(list(cw.segments(times)), [(0, 2), (2, 3), (3, 4), (4, 5), (5, 6)])

    def test_step_is_not_velocity(self):
        base = dict(faces=2, points=4, body=1, raw=[0], final=[1], sharp=0, created=0, flips=0,
                    stretch=1., peak=1., step=2., node=3)
        rows = [dict(base,frame=i) for i in (20, 21, 22)]
        samples = [(20, 0), (21, 10000), (22, 30000)]
        metrics = cw.summarize(samples, rows)
        self.assertEqual((metrics["stepMm"]["max"], metrics["rateMmPerSecond"]["max"]), (2., 200.))
        self.assertEqual(metrics["rateMmPerSecond"]["min"], 100.)
        self.assertEqual((metrics["newlyHit"], metrics["cleared"]), (3, 3))
        bad = [dict(rows[0], raw=[0,0]), *rows[1:]]
        with self.assertRaises(ValueError):
            cw.summarize(samples, bad)
        with self.assertRaises(ValueError):
            cw.summarize(samples, [dict(rows[0], body=0), *rows[1:]])
        with self.assertRaises(ValueError):
            cw.summarize([(20, 5), (21, 4), (22, 3)], rows)

    def test_original_replay_verdicts(self):
        rows = [dict(frame=20, raw=[2, 3], final=[2])]
        fb = dict(frames=1, thighHits=1)
        pmx = dict(frames=[dict(frame=20, initialHits=2, hits=1)])
        cw.check_counts("fbx", fb, rows)
        cw.check_counts("production", pmx, rows)
        with self.assertRaises(ValueError):
            cw.check_counts("fbx", dict(fb, thighHits=0), rows)
        with self.assertRaises(ValueError):
            cw.check_counts("production", pmx, [dict(rows[0], frame=19)])

    def test_instrumentation_targets(self):
        if __package__:
            from . import prepare_observer as build
        else:
            import prepare_observer as build
        for name in ("pmx_skirt_replay.cpp", "external_cloth_replay.cpp"):
            result = build.project(Path(__file__).resolve().parents[1] / name)
            self.assertEqual(result.count("observer.emit("), 1)
            self.assertEqual(result.count("tally.record("), 1)
        with self.assertRaises(ValueError):
            build.sub("abcabc", "abc", "new")


if __name__ == "__main__":
    unittest.main()
