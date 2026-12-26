"""Capture complete isolated PMX BakeMesh positions in PMX partition order."""
import argparse
import base64
import hashlib
import json
import math
import struct
import tempfile
from pathlib import Path

from pmx_bake import carrier_inputs, compare


LAYERS = ("solved", "skinOnly", "pmxSource")
XYZ = struct.Struct("<3f")


def checked_fixture(library, rig, folder):
    """Allow a new instance only after checking the model and actual bind table."""
    binds, model, _ = carrier_inputs(library, rig)
    digest = hashlib.sha256(model.read_bytes()).hexdigest()
    if digest != json.loads((folder / "model.json").read_text("utf-8-sig"))["sha256"]:
        raise ValueError("MMD and Actors PMX differ")
    if binds != json.loads((folder / "bind.json").read_text("utf-8-sig")):
        raise ValueError("Carrier bind table differs")
    data = json.loads((folder / "comparison.json").read_text("utf8"))
    if data["nativeSkirt"] != rig["nativeSkirt"]["source"]:
        raise ValueError("Carrier skin differs")
    data.update(externalId=rig["externalId"], carrierInstance=rig["instance"],
                carrierBody=rig["nativeSkirt"]["body"], sourceHash=digest)
    return data


def _size(args):
    return len(json.dumps(args, allow_nan=False).encode("utf8"))


def _legacy(call, name, args, count):
    """Older plugins bake the same isolated pose separately on each page."""
    result, raw, frames = None, bytearray(), []
    i = 0
    while i < count:
        start = max(i - 1, 0)
        end = min(start + 1024, count)
        while True:
            ids = list(range(start, end))
            query = dict(args, bake_indices=ids)
            if _size(query) <= 16384:
                break
            if end <= i + 1:
                raise ValueError("Pose too large for Actors")
            end = (end+i)//2
        response = call(name, **query)
        page = response["inspection"]
        b = page["baked"]
        if (page["actor"]["id"] != args["inspect"] or page["frame"] != page["endFrame"]
                or type(page["frame"]) is not int or b["meshId"] != args["mesh_id"]
                or b["indices"] != ids or len(b["world"]) != len(ids)):
            raise RuntimeError("Invalid BakeMesh page")
        identity = page["scene"], {k: v for k, v in b.items() if k not in ("indices", "world")}
        if result is None:
            result, first = response, identity
        elif identity != first:
            raise RuntimeError("Mesh or pose changed while paging")
        if i and XYZ.pack(*b["world"][0]) != raw[-XYZ.size:]:
            raise RuntimeError("BakeMesh overlap changed")
        for point in b["world"][int(i > 0):]:
            raw.extend(XYZ.pack(*point))
        frames.append(page["frame"])
        i = end
    # Preserve the public sample view. Keep all page times in the manifest.
    b = result["inspection"]["baked"]
    b["indices"] = args["bake_indices"]
    b["world"] = [list(XYZ.unpack_from(raw, i * XYZ.size)) for i in b["indices"]]
    return result, raw, frames


def capture(call, instance, data, folder, layer="solved", *, legacy=False):
    """Write <frame>.<layer>.f32, packed little-endian xyz with no header.

    Reuse compare's scene, actor, mesh, carrier, timeline and sample checks.
    The first motionMm.corners entries preserve source order. FabricSides
    may append additional reverse faces, which are outside the PMX domain.
    """
    if layer not in LAYERS:
        raise ValueError("Unknown bake layer")
    folder = Path(folder)
    frames = data["frames"]
    if not frames or not frames[0]["parts"]:
        raise ValueError("Empty fixture")
    layout = [(p["name"], p["motionMm"]["corners"]) for p in frames[0]["parts"]]
    if any(type(c) is not int or not 0 < c <= 250000 for _, c in layout):
        raise ValueError("Invalid PMX corner count")
    if any([(p["name"], p["motionMm"]["corners"]) for p in f["parts"]] != layout for f in frames):
        raise ValueError("PMX partition layout changed")
    source = layer == "pmxSource"
    manifest = dict(layer=layer, format="xyz-f32le", corners=sum(c for _, c in layout),
                    sourceHash=data.get("sourceHash"), frames=[])
    index, packed = 0, None
    frame_bytes = bytearray()

    def read(name, **args):
        nonlocal index, packed
        if "bake_pose" not in args:
            return call(name, **args)
        n, j = divmod(index, len(layout))
        label, count = layout[j]
        query = dict(args, bake_pose=dict(args["bake_pose"], allVertices=True))
        full = not legacy and packed is not False and _size(query) <= 16384
        if full:
            response = call(name, **query)
            page = response["inspection"]
            b = page["baked"]
            if "positionsF32LE" not in b:
                if packed is True:
                    raise RuntimeError("Full BakeMesh response disappeared")
                # Versions predating allVertices ignore the optional pose field.
                packed = full = False
            else:
                packed = True
                if type(page["frame"]) is not int or not count <= b["vertexCount"] <= 2 * count:
                    raise RuntimeError("Invalid full mesh header")
                blob = b.pop("positionsF32LE")
                if not isinstance(blob, str) or len(blob) != 16 * b["vertexCount"]:
                    raise RuntimeError("Invalid full mesh byte count")
                raw = base64.b64decode(blob, validate=True)
                for i, point in zip(args["bake_indices"], b["world"], strict=True):
                    if not 0 <= i < count or XYZ.unpack_from(raw, i*XYZ.size) != tuple(point):
                        raise RuntimeError("Sample differs from full BakeMesh")
                raw = raw[:count*XYZ.size]
                times = [page["frame"]]
        if not full:
            response, raw, times = _legacy(call, name, args, count)
            b = response["inspection"]["baked"]
        if len(raw) != XYZ.size*count or not all(map(math.isfinite, memoryview(raw).cast("f"))):
            raise RuntimeError("Invalid BakeMesh coordinates")
        if not j:
            manifest["frames"].append(dict(frame=n, file=f"{n}.{layer}.f32", parts=[]))
        record = manifest["frames"][-1]
        info = {k: v for k, v in b.items() if k not in ("world", "indices")}
        record["parts"].append(dict(name=label, offsetBytes=len(frame_bytes), corners=count,
                                    unityFrames=times, transfer="packed" if full else "indexed", bake=info))
        frame_bytes.extend(raw)
        index += 1
        if j+1 == len(layout):
            if len(frame_bytes) != manifest["corners"] * XYZ.size:
                raise RuntimeError("Incomplete mesh")
            record["sha256"] = hashlib.sha256(frame_bytes).hexdigest()
            (stage / record["file"]).write_bytes(frame_bytes)
            frame_bytes.clear()
        return response

    # Never publish a partial capture when the scene or identity check fails.
    with tempfile.TemporaryDirectory(dir=folder, prefix=".pmx-bake-") as temp:
        stage = Path(temp)
        result = compare(read, instance, data, contact=None if source else layer == "solved", source=source)
        if index != len(layout)*len(frames):
            raise RuntimeError("Incomplete capture")
        for key in ("scene", "instance", "external", "clock"):
            manifest[key] = result[key]
        manifest["clock"] = list(manifest["clock"])
        path = stage / f"full-{layer}.json"
        path.write_text(json.dumps(manifest, ensure_ascii=False, allow_nan=False), "utf8")
        for row in manifest["frames"]:
            (stage / row["file"]).replace(folder / row["file"])
        path.replace(folder / path.name)
    return manifest


if __name__ == "__main__":
    from client import GakuAutoToolsClient

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("instance", type=int)
    parser.add_argument("--library", required=True, type=Path, help="Actors root with External/Audit and NativeSkirt")
    parser.add_argument("--layer", choices=LAYERS, default="solved")
    parser.add_argument("--live-full", action="store_true",
                        help="Also inspect current pre-render geometry separately from replay")
    parser.add_argument("--legacy", action="store_true", help="Use the existing indexed BakeMesh endpoint only")
    options = parser.parse_args()
    client = GakuAutoToolsClient(timeout=30)

    def invoke(name, **params):
        response = client.call_tool(name, params)
        result = response.get("result", response)
        if not response.get("ok") or result.get("ok") is False:
            raise RuntimeError(str(result)[:300])
        return result

    actor = next(r for r in invoke("actors.external_status")["rigs"] if r["instance"] == options.instance)
    fixture = checked_fixture(options.library, actor, options.folder)
    if options.live_full:
        from pmx_live_readback import capture_live
        live = capture_live(invoke, options.instance, options.folder)
        print(f"Live: {live['vertices']} vertices across {live['distinctFrames']} render frames")
    report = capture(invoke, options.instance, fixture, options.folder, options.layer, legacy=options.legacy)
    print(f"{len(report['frames'])} frames, {report['corners']} corners per frame, {options.layer}")
