"""Compare MMDExport pose samples to Unity BakeMesh on a paused PMX actor."""
import argparse
import hashlib
import json
import math
import re
import struct
import subprocess
from pathlib import Path


def carrier_inputs(library, rig):
    """Resolve the actual actor's native bind table and skirt, never a preview preset."""
    key = rig["externalId"]
    if rig["profile"] != "PMX" or not re.fullmatch(r"[A-Za-z0-9_-]+", key):
        raise ValueError("Expected a local PMX actor")
    root = library / "External"
    capture = root / "Audit" / key / str(int(rig["instance"])) / "rig.json"
    if not capture.is_file():
        raise FileNotFoundError(f"Missing carrier audit {capture}")
    audit = json.loads(capture.read_text("utf-8-sig"))
    names, matrices = audit["names"], audit["bind"]
    if "sourceSkeleton" in audit:
        # mesh.bin indexes one physical palette. Only its carrier prefix
        # belongs in the bind fixture used to regenerate a source skeleton.
        stage = audit["sourceSkeleton"]
        start = stage["offset"]
        if (type(start) is not int or not 0 < start < len(names) or
                names[start:] != [f"PMX/{i}/{name}" for i, name in enumerate(stage["names"])] or
                matrices[start:] != stage["bind"] or len(names) != len(matrices)):
            raise ValueError("Invalid source skeleton audit")
        names, matrices = names[:start], matrices[:start]
    binds = dict(zip(names, matrices, strict=True))
    if not binds or len(binds) != len(names) or any(
            len(m) != 16 or not all(map(math.isfinite, m)) for m in binds.values()):
        raise ValueError("Invalid carrier bind table")
    model = Path(json.loads((root / (key + ".json")).read_text("utf-8-sig"))["source"])
    if not model.is_absolute() or model.suffix.lower() != ".pmx" or not model.is_file():
        raise ValueError("Missing PMX source")
    name = rig["nativeSkirt"]["source"]
    skins = []
    if name:
        skins = [f for f in (library / "NativeSkirt").glob("*/*.skin") if f.stem == name]
        if len(skins) != 1:
            raise ValueError("Cannot identify the active carrier skin")
    return binds, model, skins


def calibrate(library, rig, folder, frame_tool):
    """Rebuild a nine-frame fixture from its hash-verified PMX and live carrier."""
    binds, model, skins = carrier_inputs(library, rig)
    digest = hashlib.sha256(model.read_bytes()).hexdigest()
    if json.loads((folder / "model.json").read_text("utf-8-sig"))["sha256"] != digest:
        raise ValueError("MMDExport and imported PMX differ")
    path = folder / "bind.json"
    path.write_text(json.dumps(binds, ensure_ascii=False, allow_nan=False), "utf8")
    subprocess.run([frame_tool.resolve(strict=True), path, model, folder, *skins], check=True)
    comparison = folder / "comparison.json"
    data = json.loads(comparison.read_text("utf8"))
    if data["nativeSkirt"] != rig["nativeSkirt"]["source"]:
        raise ValueError("Native skirt mismatch")
    data.update(externalId=rig["externalId"], carrierInstance=rig["instance"], sourceHash=digest,
                carrierBody=rig["nativeSkirt"]["body"])
    comparison.write_text(json.dumps(data, ensure_ascii=False, allow_nan=False), "utf8")
    return data


def map_pose(frame, targets, live):
    """Palette indices vary by carrier and by native skirt/secondary bindings."""
    if len(set(targets)) != len(targets) or len(set(live)) != len(live):
        raise ValueError("Ambiguous bone palette")
    source = {}
    for matrix, indices in frame["pose"]["groups"]:
        for i in indices:
            source[targets[i]] = matrix
    if set(source) != set(targets):
        raise ValueError("Incomplete skin palette")
    groups = {}
    identity = [int(i % 5 == 0) for i in range(16)]
    for i, name in enumerate(live):
        key = name
        if key not in source:
            # Unanimated secondary joints inherit the same rigid driver as
            # the offline fixture. Native skirt and stand stay in bind pose.
            # The game adds eye transforms after fitting the PMX. With no
            # independent gaze keys they inherit the head skin transform.
            if "Hair" in name or "Ear" in name or name in ("LeftEye", "RightEye", "Head_Face"):
                key = "Head"
            elif name.startswith(("LeftHand", "RightHand", "LeftArm", "RightArm",
                                  "LeftForeArm", "RightForeArm")):
                key = name.split("_")[0].split("Hand")[0] + "Hand" if "Hand" in name else name.split("_")[0]
                if key not in source:
                    raise ValueError("Unknown arm binding " + name)
        matrix = tuple(source.get(key, identity))
        groups.setdefault(matrix, []).append(i)
    return dict(groups=list(groups.items()), morphs=frame["pose"]["morphs"])


def source_pose(frame, part, j):
    """Transmit only transforms and expression weights. Keep all float32 bits."""
    def compact(x):
        if not math.isfinite(x):
            raise ValueError("Nonfinite matrix")
        result = int(x) if x == int(x) else float(format(x, ".9g"))
        if struct.pack("f", result) != struct.pack("f", x) and x != 0:
            raise ValueError("Lossy matrix")
        return result

    groups = []
    for matrix, ids in part["sourceGroups"]:
        if len(matrix) != 16 or matrix[3::4] != [0, 0, 0, 1]:
            raise ValueError("Non-affine PMX transform")
        groups.append(([compact(x) for i, x in enumerate(matrix) if i % 4 != 3], ids))
    return dict(pmx=j, groups=groups, morphs=frame.get("morphs", {}))


def compare(call, instance, data, *, contact=None, source=False):
    def status():
        motion = call("motion.status")
        if motion["playback"] not in (0, 2) or motion["protectedContext"]:
            raise RuntimeError("Requires paused, unprotected scene")
        return motion["playback"], motion["loadedMotionKey"], motion["time"]

    clock = status()
    rig = next(r for r in call("actors.external_status")["rigs"] if r["instance"] == instance)
    if rig["profile"] != "PMX":
        raise ValueError("Not a PMX actor")
    if (data.get("externalId", rig["externalId"]) != rig["externalId"] or
            data.get("carrierInstance", instance) != instance or
            ("nativeSkirt" in data and data["nativeSkirt"] != rig["nativeSkirt"]["source"]) or
            ("carrierBody" in data and data["carrierBody"] != rig["nativeSkirt"]["body"])):
        raise ValueError("Different carrier, regenerate the pose fixture")
    rows = {}
    offset = 0
    scene = None
    while True:
        page = call("actors.external_status", inspect=instance, offset=offset, limit=6)["inspection"]
        if scene is None:
            scene = page["scene"]
        if (page["scene"] != scene or page["actor"]["id"] != instance or
                not page["renderers"] or page["total"] > 512):
            raise RuntimeError("Renderer list changed")
        for row in page["renderers"]:
            rows[row["renderer"]["id"]] = row
        offset += len(page["renderers"])
        if offset == page["total"]:
            break
    # The importer emits shadowParts in PMX partition order, with optional
    # sidecars appended. Labels and vertex counts can both repeat.
    parts = rig["shadowParts"]
    targets = list(rig["targets"])
    # Older plugins snapshot targets before appending the optional prop root.
    if data.get("hasStand") and "ExternalStand" not in targets:
        targets.append("ExternalStand")
    if len(parts) < len(data["frames"][0]["parts"]):
        raise ValueError("Missing source partitions")
    baseline = {}
    native_base = {}
    report = dict(instance=instance, scene=scene, external=rig["externalId"], clock=clock, frames=[])
    for index, frame in enumerate(data["frames"]):
        if index != frame["frame"] or status() != clock:
            raise RuntimeError("Timeline changed")
        pose = map_pose(frame, data["targets"], targets)
        if contact is not None:
            pose["contact"] = contact
        records, errors, offline = [], [], []
        for j, part in enumerate(frame["parts"]):
            if source:
                pose = source_pose(frame, part, j)
            row = rows[parts[j]["rendererId"]]
            count = part["motionMm"]["corners"]
            # FabricSides appends reversed faces after the source corners.
            if parts[j]["mesh"] != part["name"] or not count <= row["mesh"]["vertexCount"] <= count*2:
                raise ValueError("Unexpected mesh " + part["name"])
            ids = [s["i"] for s in part["samples"]]
            args = dict(inspect=instance, offset=row["index"], limit=1, mesh_id=row["mesh"]["id"],
                        bake_indices=ids, bake_pose=pose)
            if len(json.dumps(args).encode()) > 16384:
                raise ValueError("Pose exceeds Actors transport limit")
            page = call("actors.external_status", **args)["inspection"]
            bake = page["baked"]
            if contact is not None and (bake.get("contact") is not contact or
                                        bake.get("solver") not in ("static", "strands", "cloth", "panel")):
                raise RuntimeError("Plugin cannot isolate contact state")
            if (page["actor"]["id"] != instance or page["scene"] != scene or
                    page["frame"] != page["endFrame"] or bake.get("space") != ("pmx" if source else "pose") or
                    bake["renderer"]["id"] != row["renderer"]["id"] or bake["meshId"] != args["mesh_id"] or
                    bake["vertexCount"] != (count if source else row["mesh"]["vertexCount"]) or bake["indices"] != ids or
                    len(bake["world"]) != len(ids)):
                raise RuntimeError("Pose bake mismatch")
            distances = []
            for sample, point in zip(part["samples"], bake["world"]):
                k = (j, sample["i"])
                if not index:
                    baseline[k] = point
                    if source:
                        native_base[k] = sample["pmxDeformed"]
                delta = [x-y for x, y in zip(point, baseline[k])]
                if source:
                    expected = [x-y for x, y in zip(sample["pmxDeformed"], native_base[k])]
                    distance = 1000*data["unit"]*math.dist(delta, expected)
                    offline.append(1000*data["unit"]*math.dist(point, sample["pmxDeformed"]))
                else:
                    distance = 1000*math.dist(delta, sample["mmdDelta"])
                    # Before contact correction the expected geometry differs
                    # from the solved mesh even on a stationary timeline.
                    target = sample.get("skinOnly", sample["actors"]) if contact is False else sample["actors"]
                    offline.append(1000*math.dist(point, target))
                if not math.isfinite(distance):
                    raise ValueError("Nonfinite sample")
                errors.append(distance)
                distances.append(distance)
            records.append(dict(name=part["name"], unityFrame=page["frame"], bake=bake,
                                nonzero=sum(x != 0 for x in distances), maxMm=max(distances),
                                worstIndex=ids[distances.index(max(distances))],
                                rmsMm=math.sqrt(math.fsum(x*x for x in distances)/len(distances))))
        if status() != clock:
            raise RuntimeError("Pose changed while paging")
        report["frames"].append(dict(frame=index, samples=len(errors), parts=records,
                                     nonzero=sum(x != 0 for x in errors),
                                     offlinePositionMaxMm=max(offline),
                                     offlinePositionNonzero=sum(x != 0 for x in offline),
                                     offlinePositionRmsMm=math.sqrt(sum(x*x for x in offline)/len(offline)),
                                     rmsMm=math.sqrt(sum(x*x for x in errors)/len(errors)), maxMm=max(errors)))
    return report


def layers(call, instance, data):
    """Keep the skin-only and collision-corrected displacements independent."""
    solved = compare(call, instance, data, contact=True)
    raw = compare(call, instance, data, contact=False)
    for key in ("clock", "instance", "scene", "external"):
        if solved[key] != raw[key]:
            raise RuntimeError("Pose changed while paging")
    for a, b in zip(solved["frames"], raw["frames"], strict=True):
        for sa, sb in zip(a["parts"], b["parts"], strict=True):
            for key in ("solver", "indices", "meshId", "vertexCount"):
                if sa["bake"][key] != sb["bake"][key]:
                    raise RuntimeError("Mesh changed between bakes")
            if sa["bake"]["solver"] == "static" and sa["bake"]["world"] != sb["bake"]["world"]:
                raise RuntimeError("Static mesh changed between bakes")
    solved["skinOnly"] = raw
    if "sourceGroups" in data["frames"][0]["parts"][0]:
        original = compare(call, instance, data, source=True)
        if any(solved[k] != original[k] for k in ("clock", "instance", "scene", "external")):
            raise RuntimeError("Pose changed while paging")
        solved["pmxSource"] = original
    return solved


if __name__ == "__main__":
    from client import GakuAutoToolsClient
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("instance", type=int)
    parser.add_argument("--library", type=Path, help="Actors root with External/Audit and NativeSkirt")
    parser.add_argument("--frame-tool", type=Path, help="pmx_frames executable for live bind calibration")
    args = parser.parse_args()
    if bool(args.library) != bool(args.frame_tool):
        parser.error("--library and --frame-tool must be supplied together")
    client = GakuAutoToolsClient(timeout=30)

    def call(name, **params):
        response = client.call_tool(name, params)
        result = response.get("result", response)
        if not response.get("ok") or result.get("ok") is False:
            raise RuntimeError(str(result)[:300])
        return result

    if args.library:
        actor = next(x for x in call("actors.external_status")["rigs"] if x["instance"] == args.instance)
        source = calibrate(args.library, actor, args.folder, args.frame_tool)
    else:
        source = json.loads((args.folder/"comparison.json").read_text("utf8"))
    result = layers(call, args.instance, source)
    (args.folder/"baked.json").write_text(json.dumps(result, ensure_ascii=False, allow_nan=False), "utf8")
    if "pmxSource" in result:
        from pmx_verify import verify
        metrics = verify(source, result)
        (args.folder/"verification.json").write_text(json.dumps(metrics, ensure_ascii=False, allow_nan=False), "utf8")
