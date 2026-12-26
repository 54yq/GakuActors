"""Compare MMDBridge 1.3 draw packets with the PMX source, display and fitted grids."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np


def read(p):
    return json.loads(p.read_text("utf-8-sig"))


def require(cond, message):
    if not cond:
        raise ValueError(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_points(path, count):
    require(0 < count <= 1000000 and path.stat().st_size == count * 12, f"Wrong size: {path}")
    a = np.fromfile(path, "<f4").reshape(-1, 3)
    require(np.isfinite(a).all(), f"Nonfinite points: {path}")
    return a


def stats(error, parts=None):
    require(error.dtype == np.float64 and len(error) and np.isfinite(error).all(), "Invalid errors")
    distances = np.linalg.norm(error, axis=1) * 1000
    i = int(distances.argmax())
    result = dict(count=len(error), nonzero=int(np.any(error != 0, axis=1).sum()),
                  maxMm=float(distances[i]), rmsMm=float(np.sqrt(np.mean(distances**2))))
    if parts is not None:
        start = 0
        for j, p in enumerate(parts):
            end = start+p["motionMm"]["corners"]
            if start <= i < end:
                result.update(part=p["name"], partition=j, corner=i-start)
            start = end
        require(start == len(error), "Partition coverage")
    return result


def verify_physics(native, fitted, manifest, model):
    """Require a synchronized, physics-on MMDExport and MMDBridge run."""
    settings = read(native / "settings.json")
    modes = {item["id"]: item["state"] for item in settings["physics"]}
    require(settings["mode"] == 269 and modes[269] & 8 and not modes[272] & 8, "Physics disabled")
    proof = read(manifest)
    require(proof["sha256"] == model["sha256"] and proof["vmdSha256"] == sha(native / "keys.vmd")
            and len(proof["frames"]) == 9, "Physics fixture mismatch")
    for n, frame in enumerate(proof["frames"]):
        require(frame["frame"] == n and frame["draw"] == n+1 and abs(frame["exportSec"]*30-n) < .001,
                "Physics timeline")
        require(frame["matrixSha256"] == sha(fitted / f"{n}.txt")
                and frame["indexSha256"] == sha(native / f"{n+1}-0.idx")
                and frame["xyzSha256"] == sha(native / f"{n+1}-0.xyz"), "Physics packet mismatch")
        require(frame["drivenVsOffMax"] == 0 and frame["materialVsOffMax"] == 0
                and not (frame.get("morphsVsOff") or {}).get("nonzero", 0), "Changed animation inputs")
    return proof


def compare(native, fitted, live=None, old=None, physics=None):
    data = read(fitted / "comparison.json")
    model = read(native / "model.json")
    require(model == read(fitted / "model.json"), "Different PMX input")
    require(read(native / "keys.json") == read(fitted / "keys.json"), "Different motion")
    unit = np.float32(data["unit"])
    axis = np.asarray(data["axis"], dtype=np.float64)
    require(unit > 0 and np.isfinite(unit) and axis.shape == (3,) and np.all(abs(axis) == 1), "Axes")
    triangles = np.fromfile(fitted / "pmx-triangles.i32", "<i4")
    ids = np.fromfile(fitted / "source-indices.i32", "<i4")
    all_ids = np.fromfile(fitted / "all-indices.i32", "<i4")
    require(0 < len(ids) <= len(triangles) == len(all_ids) <= 900000, "Coverage")
    require(triangles.min() >= 0 and len(triangles) % 3 == 0, "Index range")

    def faces(ix):
        # Keep the order inside each triangle, even when a material was split.
        return np.sort(ix.reshape(-1, 3).copy().view("V12").ravel())

    require(np.array_equal(faces(triangles), faces(all_ids)), "Source face mapping")
    require(np.array_equal(faces(ids), faces(all_ids)) if len(ids) == len(all_ids)
            else _subset(ids, all_ids), "Visible face mapping")
    require(len(data["frames"]) == 9, "Fixture length")
    count = sum(data["skinTypes"])
    packets = []
    for tick in range(10):
        desc = read(native / f"{tick}.json")
        require(desc["n"] == tick and len(desc["draws"]) == 1, "Expected one PMX draw buffer")
        draw = desc["draws"][0]
        require(draw["buf"] == 0 and draw["nv"] == count and draw["nm"] == len(draw["mats"])
                and sum(m["faces"] for m in draw["mats"]) * 3 == len(triangles), "Draw size")
        path = native / f"{tick}-0.idx"
        require(path.stat().st_size == triangles.nbytes, "Truncated indices")
        gpu = np.fromfile(path, "<i4")
        require(gpu.min() >= 1 and gpu.max() <= count and np.array_equal(gpu-1, triangles),
                "MMDBridge one-based triangles differ from PMX")
        packets.append(read_points(native / f"{tick}-0.xyz", count))

    # In the isolated 9.32 AVI exporter the draw precedes evaluation of the
    # next frame. Use one fixed offset for the sequence, never retime per pose.
    # With dynamics the first integration already moves the rest mesh and
    # momentum survives the last key. Keep the per-frame phase check below.
    proof = None
    if physics is None:
        require(np.array_equal(packets[0], packets[1]) and np.array_equal(packets[1], packets[9]),
                "Expected duplicate lead-in and exact return")
    else:
        proof = verify_physics(native, fitted, physics, model)
    frames = packets[1:]
    out = dict(model=model, vertices=count, indexedVertices=len(np.unique(all_ids)),
               fittedVertices=len(np.unique(ids)), corners=len(all_ids), visibleCorners=len(ids),
               hiddenCorners=len(all_ids)-len(ids), drawOffset=1, vmd=sha(native/"keys.vmd"),
               frames=[], live=False)
    display = read_points(fitted / "preview.f32", len(ids))
    if proof:
        out["physics"] = dict(mode=269, proof=sha(physics), rigidBodies=proof["physics"]["rigidBodies"])
    out["display"] = stats(display.astype("f8") - frames[0][ids]*unit)
    manifest = None
    if live is not None:
        manifest = read(live/"full-solved.json")
        require(manifest["sourceHash"] == model["sha256"] and manifest["layer"] == "solved"
                and manifest["corners"] == len(ids) and len(manifest["frames"]) == 9, "Live input")
        out["live"] = True
    if old is not None:
        require(read(old/"model.json") == model and read(old/"bind.json") == read(fitted/"bind.json")
                and sha(old/"source-indices.i32") == sha(fitted/"source-indices.i32"), "Baseline mismatch")

    rest = {}
    for n, (mmd, f) in enumerate(zip(frames, data["frames"])):
        require(f["frame"] == n, "Frame order")
        raw = read_points(fitted/f"{n}.all-bdef.f32", len(all_ids))
        actual = mmd[all_ids]
        src_error = raw.astype("f8")-actual
        # Reject phase errors without applying a tolerance to any error metric.
        expected = np.sum(src_error**2)
        for other in frames:
            if np.array_equal(mmd, other):
                continue
            require(expected < np.sum((raw.astype("f8")-other[all_ids])**2), f"Draw phase {n}")
        row = dict(frame=n, packet=n+1, digest=sha(native/f"{n+1}-0.xyz"),
                   source=stats(src_error*float(unit)), contacts=f.get("contacts"))
        goal = mmd[ids].astype("f8")
        displacement = (goal-frames[0][ids])*axis*float(unit)
        # Keep the original PMX-unit displacement diagnostic. The second
        # comparison subtracts the two independently encoded Unity frames,
        # so a nonzero result cannot be hidden by an epsilon or RMS rounding.
        encoded = (mmd[ids]*unit)*axis
        encoded_displacement = encoded-(frames[0][ids]*unit)*axis
        points = {"fitted": read_points(fitted/f"{n}.fitted.f32", len(ids))}
        if old is not None:
            points["previous"] = read_points(old/f"{n}.fitted.f32", len(ids))
        if manifest is not None:
            record = manifest["frames"][n]
            path = live / f"{n}.solved.f32"
            require(record["frame"] == n and record["file"] == path.name and
                    sha(path) == record["sha256"], "Wrong BakeMesh frame")
            offset = 0
            require(len(record["parts"]) == len(f["parts"]), "Incomplete parts")
            for part, target in zip(record["parts"], f["parts"]):
                require(part["name"] == target["name"] and part["corners"] == target["motionMm"]["corners"]
                        and part["offsetBytes"] == offset and part["bake"]["contact"] is True,
                        "Wrong BakeMesh partition")
                offset += 12*part["corners"]
            require(offset == path.stat().st_size, "Partial BakeMesh")
            points["unity"] = read_points(path, len(ids))
            row["unityVsFitted"] = stats(points["unity"].astype("f8")-points["fitted"], f["parts"])
        for key, value in points.items():
            if n == 0:
                rest[key] = value
            absolute = value.astype("f8") - encoded
            movement = value.astype("f8") - rest[key] - displacement
            movement_f32 = value.astype("f8") - rest[key] - encoded_displacement
            row[key] = dict(position=stats(absolute, f["parts"]), motion=stats(movement, f["parts"]),
                            frameDelta=stats(movement_f32, f["parts"]))
        out["frames"].append(row)
    return out


def _subset(ids, all_ids):
    from collections import Counter
    def triangles(ix):
        return Counter(ix.reshape(-1, 3).copy().view("S12").ravel().tolist())
    return not (triangles(ids)-triangles(all_ids))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path)
    parser.add_argument("fitted", type=Path)
    parser.add_argument("--live", type=Path)
    parser.add_argument("--old", type=Path)
    parser.add_argument("--physics", type=Path, help="Verified physical capture manifest")
    args = parser.parse_args()
    print(json.dumps(compare(args.native, args.fitted, args.live, args.old, args.physics),
                     indent=2, ensure_ascii=False, allow_nan=False))
