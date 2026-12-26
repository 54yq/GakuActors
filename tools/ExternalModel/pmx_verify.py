"""Independent audit of the three sampled BakeMesh layers. No game or file writes."""
import math
import struct


def require(ok, message):
    if not ok:
        raise ValueError(message)


def finite(obj):
    if isinstance(obj, (dict, list)):
        for value in obj.values() if isinstance(obj, dict) else obj:
            finite(value)
    elif isinstance(obj, float):
        require(math.isfinite(obj), "nonfinite input")


def vec(v):
    require(len(v) == 3 and all(type(x) in (float, int) for x in v), "invalid point")
    return v


def diff(x, y):
    return tuple(a-b for a, b in zip(vec(x), vec(y)))


def stats(values):
    require(values and all(map(math.isfinite, values)), "missing or nonfinite samples")
    return dict(samples=len(values), nonzero=sum(x != 0 for x in values), maxMm=max(values),
                rmsMm=math.sqrt(sum(x*x for x in values)/len(values)))


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def verify(data, report):
    """Raise on invalid pairings. Keep measured differences and missing tests visible."""
    layers = dict(solved=report, skinOnly=report["skinOnly"], pmxSource=report["pmxSource"])
    finite(data)
    finite(report)
    frames, unit, axis = data["frames"], data["unit"], vec(data["axis"])
    require(len(frames) == 9 and unit > 0 and all(abs(x) == 1 for x in axis), "bad fixture")
    require(data.get("externalId", report["external"]) == report["external"], "fixture mismatch")
    for key in ("clock", "scene", "instance", "external"):
        require(all(layer[key] == report[key] for layer in layers.values()), key + " changed")
    require(all(len(layer["frames"]) == 9 for layer in layers.values()), "incomplete bake")
    channels = {k for f in frames for weights in (f.get("morphs", {}), f["pose"]["morphs"]) for k in weights}
    require(all(0 <= w <= 1 for f in frames for weights in (f.get("morphs", {}), f["pose"]["morphs"])
                for w in weights.values()), "invalid weights")
    result = dict(external=report["external"], frames=9, channels=sorted(channels),
                  cornersPerFrame=sum(p["motionMm"]["corners"] for p in frames[0]["parts"]),
                  samplesPerFrame=sum(len(p["samples"]) for p in frames[0]["parts"]))
    coords, corrections = {}, {}
    shape_parts = {(j, k) for layer in layers.values() for f in layer["frames"]
                   for j, part in enumerate(f["parts"]) for k in part["bake"].get("weights", {})}
    for name, layer in layers.items():
        source = name == "pmxSource"
        scale = 1000 * (unit if source else 1)
        motion, absolute, binds, weights, summaries = [], [], [], [], []
        missing, baseline, constant = [], {}, {}
        used = set()
        coords[name] = []
        for n, (ref, frame) in enumerate(zip(frames, layer["frames"], strict=True)):
            require(ref["frame"] == frame["frame"] == n, "frame order")
            expected = ref.get("morphs", {}) if source else ref["pose"]["morphs"]
            used.update(k for k, w in expected.items() if w != 0)
            found, dist, pos = set(), [], []
            require(len(ref["parts"]) == len(frames[0]["parts"]), "part count changed")
            for j, (p, record) in enumerate(zip(ref["parts"], frame["parts"], strict=True)):
                b = record["bake"]
                counterpart = report["frames"][n]["parts"][j]["bake"]
                first = layer["frames"][0]["parts"][j]["bake"]
                ids = [s["i"] for s in p["samples"]]
                count = p["motionMm"]["corners"]
                require(record["name"] == p["name"] == frames[0]["parts"][j]["name"], "part changed")
                require(ids and len(set(ids)) == len(ids) and all(type(i) is int and 0 <= i < count for i in ids)
                        and count == frames[0]["parts"][j]["motionMm"]["corners"]
                        and ids == b["indices"] == first["indices"] == counterpart["indices"], "indices")
                for k in ("meshId", "renderer"):
                    require(b[k] == first[k] == counterpart[k], "renderer changed")
                require(b["vertexCount"] == first["vertexCount"] and
                        b["bindCount"] == first["bindCount"] > 0 and b["bindMaxAbs"] >= 0, "bind metadata")
                binds.append(b["bindMaxAbs"])
                if source:
                    palette = sorted(i for m, ix in p["sourceGroups"] for i in ix)
                    require(b["space"] == "pmx" and b["vertexCount"] == b["sourceCount"] == count
                            and all(len(m) == 16 and m[3::4] == [0, 0, 0, 1] for m, ix in p["sourceGroups"])
                            and palette == list(range(b["bindCount"])), "source layout")
                else:
                    require(b["space"] == "pose" and b["contact"] is (name == "solved")
                            and count <= b["vertexCount"] <= 2*count and all(
                                b[k] == first[k] == counterpart[k] for k in ("solver", "vertexCount", "bindCount")),
                            "carrier layout")
                    require(b["solver"] in ("static", "strands", "cloth", "panel"), "unknown solver")
                    if b["solver"] == "static":
                        require(b["world"] == counterpart["world"], "static layer changed")
                    if name == "skinOnly":
                        corrections.setdefault(b["solver"], []).extend(
                            1000*math.dist(x, y) for x, y in zip(b["world"], counterpart["world"], strict=True))
                for k, amount in b.get("weights", {}).items():
                    require(k in expected, "unrequested shape")
                    found.add((j, k))
                    if amount is None:
                        missing.append((n, j, k))
                    else:
                        weights.append(abs(amount - f32(f32(expected[k])*100)))
                for s, point in zip(p["samples"], b["world"], strict=True):
                    key = j, s["i"]
                    target = s["pmxDeformed"] if source else s["skinOnly" if name == "skinOnly" else "actors"]
                    offset = diff(point, target)
                    if n == 0:
                        baseline[key] = point, target
                        if any(offset):
                            constant[key] = offset
                    elif constant.get(key) != offset:
                        constant.pop(key, None)
                    d = diff(point, baseline[key][0])
                    goal = diff(target, baseline[key][1]) if source else vec(s["mmdDelta"])
                    dist.append(scale * math.dist(d, goal))
                    pos.append(scale * math.dist(point, target))
                    coords[name].append(tuple(x*a*unit for x, a in zip(point, axis)) if source else point)
            missing.extend((n, None, k) for k in sorted(channels - {k for _, k in found}))
            missing.extend((n, j, k) for j, k in sorted(shape_parts - found))
            summaries.append(dict(motion=stats(dist), absolute=stats(pos)))
            for key, actual in summaries[-1]["motion"].items():
                require(actual == frame[key], f"{name} frame {n} inconsistent {key}")
            for key in ("nonzero", "maxMm", "rmsMm"):
                require(summaries[-1]["absolute"][key] == frame["offlinePosition"+key[0].upper()+key[1:]],
                        f"{name} frame {n} inconsistent absolute {key}")
            motion.extend(dist)
            absolute.extend(pos)
        result[name] = dict(motion=stats(motion), absolute=stats(absolute), frames=summaries,
                            constantOffsets=len(constant), bindMaxAbs=max(binds), bindsExact=not any(binds),
                            weightReads=len(weights), weightMaxAbs=max(weights, default=None),
                            missingWeights=missing, untestedChannels=sorted(channels - used),
                            morphsExercised=bool(used),
                            weightsExact=(not any(weights) and not missing and used == channels) if used else None)
    # Axis and authored unit conversion only. Source vs carrier includes the body fit.
    result["contactBySolver"] = {k: stats(v) for k, v in corrections.items()}
    result["between"] = {}
    for a, b in (("solved", "skinOnly"), ("skinOnly", "pmxSource"), ("solved", "pmxSource")):
        result["between"][a+"Vs"+b[0].upper()+b[1:]] = stats(
            [1000*math.dist(x, y) for x, y in zip(coords[a], coords[b], strict=True)])
    # The first frame defines displacement and is not an independent pass.
    result["nonBaseline"] = {}
    for name in layers:
        motion = [f["motion"] for f in result[name]["frames"][1:]]
        result["nonBaseline"][name] = dict(
            samples=sum(f["samples"] for f in motion),
            nonzero=sum(f["nonzero"] for f in motion),
            maxMm=max(f["maxMm"] for f in motion),
            zeroFrames=[n for n, f in enumerate(motion, 1) if f["nonzero"] == 0])
    finite(result)
    return result
