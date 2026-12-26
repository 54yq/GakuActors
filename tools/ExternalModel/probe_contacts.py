"""Measure a paused Motion formation with the GakuAutoTools engine counters.

Use --reference initial.json from a saved scene. Default is inspection only.
--play measures ten seconds and seeks back. No capture, import or reassignment.
"""
import argparse
import json
from pathlib import Path
import sys
import time


def layout(state):
    models = {r["instance"]: r["externalId"] for r in state["actors.external_status"]["rigs"]}
    return [(s["slotIndex"], models[s["actorInstanceId"]], s["sourceSlotIndex"],
             s["offset"], s["hasTrack"]) for s in state["motion.formation"]["slots"] if s["bound"]]


def validate(reference, state):
    a, b = reference["motion.status"], state["motion.status"]
    x, y = reference["stage.status"]["result"], state["stage.status"]["result"]
    if y["playing"] or b["playback"] != 2 or not b["formationActive"]:
        raise ValueError("Pause both clocks with Motion in control")
    if (a["loadedMotionKey"] != b["loadedMotionKey"] or b["speed"] != 1 or
            abs(a["time"] - b["time"]) > .01 or b["duration"] - b["time"] < 10 or
            x["activeStageId"] != y["activeStageId"] or abs(x["time"] - y["time"]) > .01 or
            x["frameRate"] != y["frameRate"] or a["camera"]["owned"] != b["camera"]["owned"]):
        raise ValueError("Scene, camera, render settings or timeline differs")
    old, new = layout(reference), layout(state)
    if not old or len(old) != len(new):
        raise ValueError("Different actor count")
    for left, right in zip(old, new):
        if (left[:3] != right[:3] or not right[4] or
                any(abs(value - right[3][k]) > .0001 for k, value in left[3].items())):
            raise ValueError(f"Check Motion slot {left[0] + 1}")


def summarize(data):
    first, last = data["samples"][0], data["samples"][-1]
    seconds = last[0] - first[0]
    frames = last[1] - first[1]
    if frames <= 0 or seconds < 9.5:
        raise ValueError("Incomplete measurement")
    result = dict(seconds=seconds, frames=frames, fps=frames / seconds, actors={})
    before = {r["instance"]: r for r in data["pre"]["rigs"]}
    for rig in data["post"]["rigs"]:
        prev = before[rig["instance"]]
        row = result["actors"][rig["externalId"]] = {}
        for part in ("strandContact", "dynamicSkirt"):
            row[part] = {k: rig[part][k] - prev[part][k] for k in ("ticks", "uploads")}
        if "contactTiming" in rig:
            diff = {k: v - prev["contactTiming"][k] for k, v in rig["contactTiming"].items()}
            if diff["frames"] <= 0:
                raise ValueError("No contact samples")
            # batchNs is shared by all actors. totalNs excludes the shared batch.
            row["msPerFrame"] = {k[:-2]: v / diff["frames"] / 1e6
                                 for k, v in diff.items() if k.endswith("Ns")}
            row["counts"] = {k: v for k, v in diff.items() if not k.endswith("Ns")}
    return result


def measure(client, reference, output, play=False):
    call = client.call_tool
    state = {k: call(k) for k in ("motion.status", "motion.formation", "stage.status",
                                  "actors.scene_status", "actors.external_status")}
    validate(reference, state)
    data = dict(state=state, pre=state["actors.external_status"], samples=[])
    with output.open("x", encoding="utf8") as stream:
        try:
            if play:
                initial = state["motion.status"]
                start = time.perf_counter()
                try:
                    if not call("motion.transport", {"action": "play"})["ok"]:
                        raise RuntimeError("Play failed")
                    for j in range(101):
                        time.sleep(max(0, start + j / 10 - time.perf_counter()))
                        now = time.perf_counter()
                        ticks = client.status()["ticks"]
                        data["samples"].append([now - start, ticks, time.perf_counter() - now])
                        if time.perf_counter() - start >= 9.98:
                            break
                finally:
                    call("motion.transport", {"action": "pause"})
                    data["end"] = call("motion.status")
                    if data["end"]["loadedMotionKey"] != initial["loadedMotionKey"]:
                        raise RuntimeError("Track changed")
                    try:
                        data["post"] = call("actors.external_status")
                    finally:
                        call("motion.transport", {"action": "seek", "value": initial["time"]})
                data["restored"] = call("motion.status")
                if abs(data["restored"]["time"] - initial["time"]) > .01:
                    raise RuntimeError("Seek failed")
                if abs(data["end"]["time"] - initial["time"] - 10) > .3:
                    raise RuntimeError("Motion did not advance ten seconds")
                data["summary"] = summarize(data)
        finally:
            json.dump(data, stream, ensure_ascii=False, indent=2)
    return data.get("summary", layout(state))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--play", action="store_true")
    args = parser.parse_args()
    sys.path.insert(0, str(args.client))
    from client import GakuAutoToolsClient
    saved = json.loads(args.reference.read_text(encoding="utf8"))
    print(measure(GakuAutoToolsClient(), saved, args.output, args.play))
