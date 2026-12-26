"""Read actual PMX renderers at pre-render, one complete mesh per request."""
import base64
import hashlib
import json
import math
import sys
from array import array
from datetime import datetime, timezone
from pathlib import Path


def _require(ok, message):
    if not ok:
        raise RuntimeError(message)


def _positions(bake, count):
    encoded = bake.pop("positionsF32LE")
    _require(isinstance(encoded, str) and len(encoded) == 16 * count, "Unexpected live payload size")
    raw = base64.b64decode(encoded, validate=True)
    _require(len(raw) == count * 12, "Invalid live float32 array")
    floats = array("f")
    floats.frombytes(raw)
    if sys.byteorder != "little":
        floats.byteswap()
    _require(len(floats) == 3 * count and all(map(math.isfinite, floats)), "Nonfinite live vertex")
    axes = [memoryview(floats)[k::3] for k in range(3)]
    bounds = dict(min=[min(x) for x in axes], max=[max(x) for x in axes],
                  centerOfMass=[math.fsum(x)/count for x in axes])
    return raw, bounds


def capture_live(call, instance, folder):
    """Save liveFull.json and a per-request journal without retaining vertex dumps.

    call follows pmx_bake.compare's signature. A request always samples one
    material in a single committed render frame. Materials can span frames.
    """
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    started = datetime.now(timezone.utc).isoformat()
    result = dict(instance=instance, started=started, phase="pre_render", space="rendererLocal",
                  format="xyz-f32le", ok=False, parts=[])
    digest = hashlib.sha256()

    def log(event, **fields):
        record = dict(started=started, instance=instance, event=event, **fields)
        with (folder / "liveFull.jsonl").open("a", encoding="utf8") as stream:
            stream.write(json.dumps(record, ensure_ascii=False, allow_nan=False) + "\n")

    def get_rig():
        rows = [r for r in call("actors.external_status")["rigs"] if r["instance"] == instance]
        _require(len(rows) == 1 and rows[0]["profile"] == "PMX", "Expected one live PMX actor")
        rig = rows[0]
        stage = rig["pmxStage"]
        _require(not stage["failed"] and stage["proxies"] > 0 and stage["updates"] > 0, "PMX stage failed")
        _require(0 < len(rig["shadowParts"]) <= 128, "Empty or oversized PMX palette")
        return rig

    def identity(rig):
        return rig["externalId"], [(p["mesh"], p["rendererId"]) for p in rig["shadowParts"]]

    try:
        log("begin")
        first = get_rig()
        key, parts = identity(first)
        result.update(external=key, stageBefore=first["pmxStage"], expectedParts=len(parts))
        required = {rid for _, rid in parts}
        _require(len(required) == len(parts) and 0 not in required, "Duplicate or missing PMX renderer")
        rows, offset, scene, total = {}, 0, None, None
        while True:
            page = call("actors.external_status", inspect=instance, offset=offset, limit=6)["inspection"]
            if total is None:
                scene, total = page["scene"], page["total"]
                _require(scene is not None and 0 < total <= 512, "Invalid live renderer count")
                result["scene"] = scene
            _require(page["actor"]["id"] == instance and page["scene"] == scene and page["total"] == total
                     and page["offset"] == offset, "Scene or renderer list changed")
            # Empty/null renderer slots are possible. Offset is the Unity index.
            for row in page["renderers"]:
                rid = row["renderer"]["id"]
                if rid in required:
                    _require(rid not in rows and offset <= row["index"] < min(total, offset+6),
                             "Ambiguous live renderer")
                    rows[rid] = row
            offset += 6
            if offset >= total:
                break
        _require(rows.keys() == required, "Missing live PMX renderer")
        for j, (name, rid) in enumerate(parts):
            row = rows[rid]
            mesh, cnt = row["mesh"]["id"], row["mesh"]["vertexCount"]
            _require(mesh and type(cnt) is int and 0 < cnt <= 250000, "Empty or oversized PMX mesh")
            ids = sorted({0, cnt//2, cnt-1})
            page = call("actors.external_status", inspect=instance, offset=row["index"], limit=1,
                        mesh_id=mesh, bake_indices=ids, bake_pose={"liveFull": True})["inspection"]
            b = page["baked"]
            frame = page["frame"]
            _require(page["actor"]["id"] == instance and page["scene"] == scene
                     and page["offset"] == row["index"] and b["renderer"]["id"] == rid
                     and b["meshId"] == mesh and b["vertexCount"] == cnt and b["indices"] == ids,
                     "PMX actor, partition or mesh changed")
            _require(type(frame) is int and frame >= 0 and frame == page["endFrame"] == b["poseFrame"]
                     == b["renderFrame"] and b["phase"] == "pre_render" and b["poseUpdates"] > 0
                     and b["space"] == "rendererLocal", "Uncommitted PMX render frame")
            _require(not result["parts"] or frame >= result["parts"][-1]["frame"], "Render clock went backwards")
            _require(type(b["active"]) is bool and type(b["enabled"]) is bool, "Missing renderer activity readback")
            _require(len(b["localToWorld"]) == 16 and all(map(math.isfinite, b["localToWorld"]))
                     and len(b["world"]) == len(ids) and all(len(x) == 3 and all(map(math.isfinite, x))
                                                          for x in b["world"]), "Invalid world readback")
            raw, bounds = _positions(b, cnt)
            digest.update(raw)
            part = dict(index=j, name=name, frame=frame, poseUpdates=b["poseUpdates"], rendererId=rid,
                        meshId=mesh, vertices=cnt, active=b["active"], enabled=b["enabled"],
                        forceRenderingOff=b["forceRenderingOff"], visible=b["isVisible"],
                        drawEnabled=b["active"] and b["enabled"] and b["forceRenderingOff"] is not True,
                        bounds=bounds, collapsed=bounds["min"] == bounds["max"],
                        localToWorld=b["localToWorld"], indices=ids, world=b["world"],
                        sha256=hashlib.sha256(raw).hexdigest())
            result["parts"].append(part)
            log("part", part=part)
        last = get_rig()
        _require(identity(last) == (key, parts), "PMX identity changed during collection")
        records = result["parts"]
        result.update(stageAfter=last["pmxStage"], vertices=sum(p["vertices"] for p in records),
                      activeParts=sum(p["active"] for p in records),
                      drawEnabledParts=sum(p["drawEnabled"] for p in records),
                      visibleParts=sum(p["visible"] is True for p in records),
                      collapsedParts=[p["index"] for p in records if p["collapsed"]],
                      firstFrame=records[0]["frame"], lastFrame=records[-1]["frame"],
                      distinctFrames=len({p["frame"] for p in records}), sha256=digest.hexdigest())
        _require(result["drawEnabledParts"] > 0, "No enabled PMX renderer")
        _require(any(p["drawEnabled"] and not p["collapsed"] for p in records),
                 "All enabled PMX geometry collapsed")
        result["ok"] = True
        log("complete", vertices=result["vertices"], sha256=result["sha256"])
        return result
    except Exception as exc:
        result["error"] = str(exc)[:500]
        log("failed", completed=len(result["parts"]), error=result["error"])
        raise
    finally:
        result["finished"] = datetime.now(timezone.utc).isoformat()
        (folder / "liveFull.json").write_text(json.dumps(result, ensure_ascii=False, allow_nan=False), "utf8")
