"""Read-only Swing audit. Run while Motion is playing. No tracing or playback commands."""
import argparse
import json
import sys
import time
from collections import Counter
from pathlib import Path


def select(obj, keys):
    return {k: obj[k] for k in keys.split() if k in obj}


def sample(client, include_scene=False):
    errors = []
    start = time.monotonic()

    def get(name):
        args = {"action": "status"} if name == "motion.formation" else {}
        try:
            try:
                data = client.call_tool(name, args)
            except Exception as ex:
                if "buffer retry limit" not in str(ex):
                    raise
                data = client.call_tool(name, args)
            value = data.get("result", data)
            if data.get("ok") is False or not isinstance(value, dict) or value.get("ok") is False:
                errors.append(name + ": " + str(value.get("reason", "unavailable")
                                             if isinstance(value, dict) else "bad result")[:150])
            return value if isinstance(value, dict) else {}
        except Exception as ex:
            errors.append(name + ": " + str(ex)[:150])
            return {}

    formation = get("motion.formation")
    burst = get("diag.burst")
    physics = get("diag.physics")
    solo = burst.get("mode") == "single"
    actor = get("motion.status").get("actor", {}) if solo else {}
    rigs = get("actors.external_status").get("rigs", [])
    scene = get("actors.scene_status") if include_scene else {}
    slots = formation.get("slots", [])
    if solo:
        matches = [s for s in slots if s.get("occupied") and s.get("actorToken")
                   and s["actorToken"] == actor.get("actorToken")]
        if len(matches) != 1 and not actor.get("actorToken"):
            matches = [s for s in slots if s.get("occupied") and s.get("bound")]
        slots = matches if len(matches) == 1 else [dict(slotIndex=-1, actorToken=actor.get("actorToken"),
                                                        occupied=True, bound=True)]
    return dict(ms=round(1000 * (time.monotonic() - start), 3), errors=errors,
                mode=burst.get("mode"), epoch=formation.get("actorEpoch"),
                scene=scene.get("scene"), actors=[select(a, "instance imported name scene")
                                                   for a in scene.get("actors", [])],
                slots=[select(s, "slotIndex occupied bound actorInstanceId actorToken character physicsBackend")
                       for s in slots if s.get("occupied")],
                physics=[physics] if solo else physics.get("slots", []),
                burst=[{k: v for k, v in burst.items() if k not in ("slots", "single")}]
                if solo else burst.get("slots", []),
                rigs=[select(r, "instance profile externalId pmxBdefParts pmxStage scspPivots poseTiming "
                                "faceTicks faceWrites hairFrame strandContact dynamicSkirt contactTiming "
                                "hairSwing swingHair") for r in rigs])


def find(rows, key, value):
    found = [r for r in rows if r.get(key) == value]
    return found[0] if len(found) == 1 else {}


def inspect_slot(row, index):
    s = find(row["slots"], "slotIndex", index)
    rig = find(row["rigs"], "instance", s["actorInstanceId"]) if s.get("actorInstanceId") else {}
    solo = row["mode"] == "single"
    b, p = [row[key][0] if solo and row[key] else find(row[key], "slotIndex", index)
            for key in ("burst", "physics")]
    ident = (row.get("epoch"), s.get("actorInstanceId"), s.get("actorToken"), p.get("actor"),
             b.get("token"), b.get("generation"), rig.get("externalId"))
    reasons = []
    if row["errors"]:
        reasons.append("rpc_error")
    if not s or not p or not b or not s.get("actorInstanceId") or not s.get("actorToken"):
        reasons.append("missing_slot")
    elif s.get("bound") is False:
        reasons.append("unbound")
    if not p.get("actor") or p.get("actor") != b.get("actor") or (
            not solo and (not b.get("token") or not s.get("actorToken")
                          or p.get("actorToken") != s["actorToken"])):
        reasons.append("actor_mismatch")
    if not solo:
        for field in ("token", "actor"):
            if b.get(field) and sum(x.get(field) == b[field] for x in row["burst"]) > 1:
                reasons.append("duplicate_" + field)
    if p.get("playbackState") != 1:
        reasons.append("not_playing")
    if b.get("faulted") or b.get("fault") or p.get("bridgeFault") or b.get("injectionFault"):
        reasons.append("fault")
    if not (p.get("requestedBackend") == p.get("actualBackend") == 2 and b.get("reason") == "native"
            and b.get("stateName") == "injecting" and b.get("injected") and b.get("writes", 0) > 0
            and b.get("generation", 0) > 0 and b.get("sequence", 0) > 0
            and b.get("sourceFrame", -1) >= max(0, b.get("minimumFrame", 0))):
        reasons.append(b.get("reason") if b.get("reason") and b["reason"] != "native" else "no_native_write")
    if any(rig.get(k, {}).get("failed") or rig.get(k, {}).get("error")
           for k in ("pmxStage", "scspPivots", "strandContact", "dynamicSkirt")):
        reasons.append("external_rig_failure")
    return ident, b, p, rig, reasons


def report(rows, slots=None):
    if not rows:
        raise ValueError("empty capture")
    occupied = {s["slotIndex"] for r in rows for s in r["slots"]}
    targets = slots if slots is not None else sorted({s["slotIndex"] for r in rows for s in r["slots"]
                                                       if s.get("bound", True)} or occupied)
    results = []
    for index in targets:
        issues, advances, best, run, native = Counter(), 0, 0, 0, 0
        peak = delta = 0
        step_ms = []
        hair_steps = changes = 0
        prev = None
        for row in rows:
            ident, b, p, rig, bad = inspect_slot(row, index)
            stage = rig.get("pmxStage", {})
            if b.get("deltaTime") is not None:
                step_ms.append(1000 * b["deltaTime"])
            peak = max(peak, stage.get("swingHairPeakMm", 0))
            delta = max(delta, stage.get("swingHairDeltaMm", 0))
            native += not bad
            issues.update(bad)
            if prev:
                old, ob, op, os, old_bad = prev
                if old != ident:
                    issues["identity_changed"] += 1
                    run = 0
                elif not bad and not old_bad:
                    stuck = [k for k in ("sourceFrame", "sequence", "matchedPasses", "solverCalls")
                             if b.get(k, 0) <= ob.get(k, 0)]
                    if p.get("unityFrame", -1) <= op.get("unityFrame", -1):
                        stuck.append("unityFrame")
                    if b.get("failedPasses") != ob.get("failedPasses"):
                        stuck.append("failedPasses_changed")
                    if stuck:
                        issues.update(stuck)
                        run = 0
                    else:
                        advances += 1
                        run += 1
                        best = max(run, best)
                        if (stage.get("swingHairBones", 0) > 0 and
                                stage.get("swingHairSamples", 0) > os.get("swingHairSamples", 0)):
                            hair_steps += 1
                            changes += stage.get("swingHairDeltaMm", 0) > 0
                else:
                    run = 0
            prev = ident, b, p, stage, bad
        verified = best >= 2 and advances == len(rows) - 1 and not issues
        results.append(dict(slotIndex=index, instance=ident[1], profile=rig.get("profile"),
                            externalId=rig.get("externalId"), samples=len(rows), native=native,
                            advancingPairs=advances, longestAdvancingRun=best, continuous=verified,
                            peakStepMs=max(step_ms, default=None),
                            issues=dict(issues), finalBurst=select(b, "reason detail writes sequence sourceFrame "
                            "matchedPasses failedPasses solverCalls generation"),
                            finalPhysics=select(p, "unityFrame clipTime actualBackend playbackState"),
                            hair=dict(bones=stage.get("swingHairBones"), peakMm=peak if hair_steps else None,
                                      deltaMm=delta if hair_steps else None, advancingPairs=hair_steps,
                                      movingPairs=changes, observed=changes > 0),
                            strandContact=select(rig.get("strandContact", {}), "ticks uploads failed remainingDeep")))
    return dict(continuous=bool(results) and all(r["continuous"] for r in results),
                samples=len(rows), slots=results, otherOccupied=sorted(occupied - set(targets)),
                errors=dict(Counter(e for r in rows for e in r["errors"])))


def capture(client, seconds, interval):
    rows = []
    start = time.monotonic()
    while time.monotonic() - start < seconds:
        now = time.monotonic()
        rows.append(dict(t=round(now-start, 4), **sample(client, not rows)))
        wait = min(start + seconds, now + interval) - time.monotonic()
        if wait > 0:
            time.sleep(wait)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=float, default=10)
    parser.add_argument("--interval", type=float, default=.25)
    parser.add_argument("--slots", type=int, nargs="+")
    parser.add_argument("--out", type=Path, help="New JSON file with raw samples and report")
    parser.add_argument("--replay", type=Path, help="Recompute a report offline")
    args = parser.parse_args()
    if not (0 < args.seconds <= 300 and .1 <= args.interval <= 30):
        parser.error("seconds must be in (0,300], interval in [0.1,30]")
    if args.out and args.out.exists():
        parser.error("output already exists")
    if args.replay:
        rows = json.loads(args.replay.read_bytes())["rows"]
    else:
        # Set PYTHONPATH to the GakuAutoTools Python client directory for live capture.
        from client import GakuAutoToolsClient, DEFAULT_URL
        rows = capture(GakuAutoToolsClient(base_url=DEFAULT_URL, timeout=3), args.seconds, args.interval)
    if not rows:
        parser.error("empty capture")
    summary = report(rows, args.slots)
    if args.out:
        with args.out.open("x", encoding="utf-8") as f:
            json.dump(dict(report=summary, rows=rows), f, ensure_ascii=False, allow_nan=False)
    print(json.dumps(summary, ensure_ascii=False, indent=2, allow_nan=False))
    return 0 if summary["continuous"] else 1


if __name__ == "__main__":
    sys.exit(main())
