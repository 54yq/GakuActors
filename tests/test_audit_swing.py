import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/ExternalModel"))
from audit_swing import report


def row(n):
    return dict(mode="multi", epoch=3, errors=[],
                slots=[dict(slotIndex=0, actorInstanceId=11, bound=True, actorToken=25)],
                burst=[dict(slotIndex=0, actor=501, token=7, generation=1, reason="native",
                            injected=True, stateName="injecting", writes=10, sourceFrame=n,
                            sequence=n, matchedPasses=n, solverCalls=n, failedPasses=0,
                            deltaTime=.03)],
                physics=[dict(slotIndex=0, actor=501, actorToken=25, requestedBackend=2,
                              actualBackend=2, playbackState=1, unityFrame=n)],
                rigs=[dict(instance=11, externalId="rig", pmxStage=dict(swingHairBones=5,
                           swingHairDeltaMm=0, swingHairSamples=n))])


class AuditSwing(unittest.TestCase):
    def test_native_does_not_imply_hair(self):
        rows = [row(n) for n in range(1, 4)]
        self.assertFalse(report(rows[:2])["continuous"])
        check = report(rows)
        self.assertTrue(check["continuous"])
        self.assertFalse(check["slots"][0]["hair"]["observed"])
        self.assertEqual(check["slots"][0]["peakStepMs"], 30)
        rows[-1]["rigs"][0]["pmxStage"]["swingHairDeltaMm"] = .2
        self.assertTrue(report(rows)["slots"][0]["hair"]["observed"])
        rows[-1]["rigs"][0]["externalId"] = "other"
        self.assertFalse(report(rows)["continuous"])

    def test_incomplete_or_stalled_capture(self):
        for key, field, val in (("burst", "solverCalls", 1), ("burst", "failedPasses", 1),
                                ("burst", "writes", 0), ("physics", "actor", 999),
                                ("physics", "actualBackend", 1), ("slots", "bound", False)):
            with self.subTest(field=field):
                rows = [row(n) for n in range(1, 4)]
                rows[1][key][0][field] = val
                self.assertFalse(report(rows)["continuous"])
        with self.assertRaises(ValueError):
            report([])


if __name__ == "__main__":
    unittest.main()
