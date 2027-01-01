"""Real-capture adapter. Preserve original replay verdicts and detect missing samples.

The original Actors tests remain authoritative. The side-channel tracks each
panel triangle in stable existing index order against the aggregate thigh mesh.
Two different thigh triangles under the same panel still count as one hit.
"""
from pathlib import Path
import argparse
import gzip
import hashlib
import json
import math
import statistics
import struct
import subprocess
import tempfile


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def json_file(path):
    return json.loads(path.read_text("utf-8-sig"))


def segments(samples, max_us=100_000):
    if not samples or max_us <= 0:
        raise ValueError("No samples or invalid maximum step")
    first = 0
    for i in range(1, len(samples)):
        a, ta = samples[i-1]
        b, tb = samples[i]
        if b != a+1 or not 0 < tb-ta <= max_us:
            yield first, i
            first = i
    yield first, len(samples)


def describe(values):
    s = sorted(values)
    if not s or not all(math.isfinite(v) for v in s):
        raise ValueError("No valid data")
    return dict(min=s[0], median=statistics.median(s), p95=s[math.ceil(.95*len(s))-1], max=s[-1])


def events(steps):
    if not steps:
        raise ValueError("No contact trace")
    out = dict(initial=len(steps[0]), hits=0, entry=0, exit=0, oneFrameHit=0, oneFrameGap=0,
               repeatEntry=0, longestObservedFrames=0, maxFaces=0)
    seen, run = set(), {}
    for i, curr in enumerate(steps):
        out["hits"] += len(curr)
        out["maxFaces"] = max(out["maxFaces"], len(curr))
        if i:
            prev = steps[i-1]
            out["entry"] += len(curr - prev)
            out["exit"] += len(prev - curr)
            out["repeatEntry"] += len((curr - prev) & seen)
            if i > 1:
                out["oneFrameHit"] += len(prev - curr - steps[i-2])       # 010
                out["oneFrameGap"] += len((curr & steps[i-2]) - prev)     # 101
        run = {idx: run.get(idx, 0)+1 for idx in curr}
        out["longestObservedFrames"] = max(out["longestObservedFrames"], max(run.values(), default=0))
        seen.update(curr)
    out["unique"] = len(seen)
    if out["initial"] + out["entry"] - out["exit"] != len(steps[-1]):
        raise ValueError("Unbalanced contact trace")
    return out


def summarize(samples, rows, max_us=100_000):
    if len(rows) != len(samples) or len(rows) < 2:
        raise ValueError("Need two or more aligned capture frames")
    if len(list(segments(samples, max_us))) != 1:
        raise ValueError("Reinitialize the solver at every segment boundary")
    if [r["frame"] for r in rows] != [f for f, t in samples]:
        raise ValueError("Inconsistent engine frame identity")
    if len({(r["faces"], r["points"], r["body"]) for r in rows}) != 1:
        raise ValueError("Geometry cardinality changed")
    faces = rows[0]["faces"]
    if min(faces, rows[0]["points"], rows[0]["body"]) <= 0:
        raise ValueError("No eligible mesh")
    dt = [samples[i][1] - samples[i-1][1] for i in range(1, len(rows))]
    for row in rows:
        for key in ("raw", "final"):
            ids = row[key]
            if len(ids) != len(set(ids)) or any(type(i) is not int or not 0 <= i < faces for i in ids):
                raise ValueError(f"Invalid {key} contact IDs")
    raw, final = [[set(t[k]) for t in rows] for k in ("raw", "final")]
    worst = max(range(1, len(rows)), key=lambda i: rows[i]["step"])
    step = [r["step"] for r in rows[1:]]
    return dict(first=samples[0][0], last=samples[-1][0], frames=len(rows), pairs=len(dt),
                spanUs=sum(dt), dtUs=describe(dt), faces=faces, sampledBody=rows[0]["body"],
                points=rows[0]["points"], raw=events(raw), final=events(final),
                newlyHit=sum(len(y-x) for x, y in zip(raw, final)),
                cleared=sum(len(x-y) for x, y in zip(raw, final)),
                sharp=sum(r["sharp"] for r in rows), created=sum(r["created"] for r in rows),
                flips=sum(r["flips"] for r in rows), peakStretch=max(r["stretch"] for r in rows),
                peakLocalCorrectionMm=max(r["peak"] for r in rows), stepMm=describe(step),
                rateMmPerSecond=describe([v*1e6/t for v, t in zip(step, dt)]),
                worstStep=dict(frame=rows[worst]["frame"], dtUs=dt[worst-1], node=rows[worst]["node"]))


def trace(executable, rig, frames, model, mode, folder, max_us=100_000):
    names = json_file(rig)["names"]
    stride = 12+64*len(names)
    data = frames.read_bytes()
    if not names or len(data) % stride:
        raise ValueError("Truncated motion capture")
    samples = [struct.unpack_from("<iq", data, i) for i in range(0, len(data), stride)]
    report = dict(mode=mode, modelSha256=digest(model), rigSha256=digest(rig),
                  framesSha256=digest(frames), maxUs=max_us, windows=[])
    for start, stop in segments(samples, max_us):
        if stop == start+1:
            raise ValueError("Singleton segment, cannot evaluate continuity")
        with tempfile.TemporaryDirectory(dir=folder) as scratch:
            chunk = Path(scratch) / "capture.bin"
            chunk.write_bytes(data[start*stride:stop*stride])
            args = [rig, chunk, model] if mode == "fbx" else [rig, model, mode, "--frames", chunk]
            result = subprocess.run([executable.resolve(), *args], capture_output=True)
        if result.returncode not in (0, 6):
            raise RuntimeError(result.stderr.decode("utf-8", "replace")[-512:])
        original = json.loads(result.stdout)
        if original.get("skip") or original.get("result") == "skipped":
            report["skip"] = original.get("skip", "no eligible FBX panels")
            break
        rows = [json.loads(line[9:]) for line in result.stderr.splitlines() if line.startswith(b"@contact ")]
        metrics = summarize(samples[start:stop], rows, max_us)
        check_counts(mode, original, rows)
        report["windows"].append(dict(originalExit=result.returncode, summary=metrics,
                                      samples=samples[start:stop], trace=rows))
    return report


def check_counts(mode, original, rows):
    if mode == "fbx":
        valid = (len(rows) == original["frames"] and
                 sum(len(r["final"]) for r in rows) == original["thighHits"])
    else:
        valid = len(rows) == len(original["frames"]) and all(
            r["frame"] == o["frame"] and len(r["final"]) == o["hits"] and len(r["raw"]) == o["initialHits"]
            for r, o in zip(rows, original["frames"]))
    if not valid:
        raise ValueError("Side-channel traces disagree with the original geometry test")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for field in ("executable", "rig", "frames", "model", "out"):
        p.add_argument(field, type=Path)
    p.add_argument("--mode", choices=["fbx","production","labels","surface","bend"], required=True)
    args = p.parse_args()
    if args.out.exists():
        p.error("Output already exists")
    result = trace(args.executable, args.rig, args.frames, args.model, args.mode, args.out.parent)
    with args.out.open("xb") as f:
        f.write(gzip.compress(json.dumps(result, separators=(",", ":")).encode("utf-8"), mtime=0))
    if result.get("skip"):
        print("SKIPPED", result["skip"])
        raise SystemExit(4)
    print(json.dumps([r["summary"] for r in result["windows"]], indent=2))
    if any(r["originalExit"] != 0 for r in result["windows"]):
        raise SystemExit(6)
