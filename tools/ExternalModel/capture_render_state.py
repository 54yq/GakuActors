"""Capture one paused Live actor without changing playback or actor bindings."""
import argparse
import json
import time
from pathlib import Path


def bake_vertices(call, instance, row, indices, pose_key):
    """Read paused pre-render BakeMesh results in input order. Pages span Unity frames.

    row is a renderer returned by actors.external_status(inspect=instance).
    pose_key must return an immutable scene/clip/time identity and reject playback.
    """
    indices = list(indices)
    count = row["mesh"]["vertexCount"]
    if not indices or any(type(i) is not int or not 0 <= i < count for i in indices):
        raise ValueError("Invalid vertex selection")
    pose = pose_key()
    points, frames = [], []
    # Stay under the 4096-byte Actors request limit even with 6-digit indices.
    for start in range(0, len(indices), 384):
        page = indices[start:start+384]
        result = call("actors.external_status", inspect=instance, offset=row["index"],
                      mesh_id=row["mesh"]["id"], bake_indices=page)["inspection"]
        data = result["baked"]
        # Identical clip times and frame counters can also describe the gap
        # between Motion writing the carrier and Actors updating its proxies.
        if data.get("phase") != "pre_render":
            raise RuntimeError("This Actors build did not confirm pre-render BakeMesh sampling")
        if (result["actor"]["id"] != instance or result["frame"] is None or
                result["frame"] != result["endFrame"] or result["offset"] != row["index"] or
                data["meshId"] != row["mesh"]["id"] or data["vertexCount"] != count or
                data["renderer"]["id"] != row["renderer"]["id"] or data["indices"] != page or
                len(data["world"]) != len(page) or pose_key() != pose):
            raise RuntimeError("Pose, mesh or vertex selection changed during BakeMesh")
        points.extend(data["world"])
        frames.append(result["frame"])
    return {"frames": frames, "indices": indices, "world": points}


def snapshot(call, instance, geometry=True):
    """Read paged Unity state. Render-frame light samples are a separate time domain."""
    def current():
        stage = call("stage.status")
        if stage["playing"] or not stage["duration"]:
            raise RuntimeError("Pause an active Live before sampling")
        performer = next(x for x in stage["performers"] if x["id"] == stage["presetCast"][0])
        return {k: stage.get(k) for k in ("activeStageId", "performanceVersion", "time", "presetCast",
                "presetCameraShot", "liveShadows", "pluginVersion")}, performer

    stage, performer = current()
    actors = call("actors.scene_status")["actors"]
    actor = next(x for x in actors if x["instance"] == instance)
    if actor["name"] not in performer["label"]:
        raise RuntimeError("Actor is not the selected performer")
    if call("stage.lighting_probe", action="read", limit=1)["status"] == "recording":
        raise RuntimeError("Another lighting probe is recording")
    call("stage.lighting_probe", action="start", frames=8, fixtureMode="baseline")
    for _ in range(40):
        time.sleep(.08)
        sample = call("stage.lighting_probe", action="read", limit=8)
        if sample["status"] == "complete":
            break
    else:
        call("stage.lighting_probe", action="stop")
        raise RuntimeError("Lighting sample timed out")
    frames = sample["frames"]
    if len(frames) != 8 or any(x["actorAtRender"]["id"] != performer["id"] or
                              abs(x["stageTime"]-stage["time"]) > .002 or
                              abs(x["cameraTime"]-stage["time"]) > .002 for x in frames):
        raise RuntimeError("Stage, camera or actor changed")
    pages, renderers = [], []
    while True:
        page = call("actors.external_status", inspect=instance, offset=len(renderers),
                    limit=4, geometry=geometry)["inspection"]
        if page["actor"]["id"] != instance or page["scene"] != actor["scene"]:
            raise RuntimeError("Scene changed")
        rows = page.pop("renderers")
        if page["total"] > 512 or (pages and page["total"] != pages[0]["total"]):
            raise RuntimeError("Renderer list unstable or too large")
        pages.append(page)
        renderers.extend(rows)
        if len(renderers) == page["total"]:
            break
        if not rows:
            raise RuntimeError("Incomplete renderer page")
    if len({r["renderer"]["id"] for r in renderers}) != len(renderers) or current() != (stage, performer):
        raise RuntimeError("Actor or timeline changed while paging")
    rigs = call("actors.external_status")["rigs"]
    rig = next((r for r in rigs if r["instance"] == instance), {})
    return dict(stage=stage, performer=performer, actor=actor, pages=pages,
                renderers=renderers, lighting=sample, rig=rig)


def main():
    from client import GakuAutoToolsClient
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--instance", type=int)
    parser.add_argument("--skip-geometry", action="store_true")
    args = parser.parse_args()
    client = GakuAutoToolsClient(timeout=30)

    def call(name, **params):
        response = client.call_tool(name, params)
        result = response.get("result", response)
        if not response.get("ok") or result.get("ok") is False:
            raise RuntimeError(str(result)[:300])
        return result

    stage = call("stage.status")
    label = next(x["label"] for x in stage["performers"] if x["id"] == stage["presetCast"][0])
    ids = [x["instance"] for x in call("actors.scene_status")["actors"] if x["name"] in label]
    if not args.instance and len(ids) != 1:
        parser.error("Use --instance for an ambiguous actor")
    data = snapshot(call, args.instance or ids[0], not args.skip_geometry)
    args.output.mkdir(parents=True, exist_ok=True)
    name = f"{data['actor']['instance']}_{round(stage['time']*1000000)}_{time.time_ns()}.json"
    with (args.output/name).open("x", encoding="utf-8") as handle:
        json.dump(data, handle, ensure_ascii=False)
    print(args.output/name)


if __name__ == "__main__":
    main()
