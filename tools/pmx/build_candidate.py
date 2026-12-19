"""Bake one PMX actor and VMD clip using Blender and MMD Tools."""

import argparse
from array import array
import hashlib
import importlib
import json
import math
import re
import struct
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import bpy


def read_glb(path):
    with path.open("rb") as stream:
        magic, version, size = struct.unpack("<4sII", stream.read(12))
        if magic != b"glTF" or version != 2 or size != path.stat().st_size:
            raise ValueError("Expected a glTF 2.0 binary from Blender")
        length, kind = struct.unpack("<I4s", stream.read(8))
        if kind != b"JSON":
            raise ValueError("The glTF JSON chunk is missing")
        document = json.loads(stream.read(length))
        length, kind = struct.unpack("<I4s", stream.read(8))
        if kind != b"BIN\x00":
            raise ValueError("The glTF binary chunk is missing")
        return document, stream.read(length)


def read_float_accessor(document, binary, index):
    accessor = document["accessors"][index]
    if accessor["componentType"] != 5126 or "sparse" in accessor:
        raise ValueError("Expected dense FLOAT animation samples")
    components = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[accessor["type"]]
    view = document["bufferViews"][accessor["bufferView"]]
    offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", components * 4)
    return [
        struct.unpack_from(f"<{components}f", binary, offset + sample * stride)
        for sample in range(accessor["count"])
    ]


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def inspect_animation(path):
    document, binary = read_glb(path)
    joints = {node for skin in document.get("skins", []) for node in skin["joints"]}
    if not joints or not any("skin" in node for node in document["nodes"]):
        raise ValueError("The export has no skinned actor")
    if len(document.get("animations", [])) != 1:
        raise ValueError("Expected one baked animation")

    animation = document["animations"][0]
    animated_joints = set()
    animated_morphs = set()
    duration = 0.0
    for channel in animation["channels"]:
        target = channel["target"]
        sampler = animation["samplers"][channel["sampler"]]
        times = read_float_accessor(document, binary, sampler["input"])
        values = read_float_accessor(document, binary, sampler["output"])
        node = document["nodes"][target["node"]]
        duration = max(duration, times[-1][0])
        if target["path"] == "weights":
            names = document["meshes"][node["mesh"]].get("extras", {}).get("targetNames", [])
            if not names or len(values) != len(times) * len(names):
                raise ValueError("Could not bind the exported morph animation")
            for index, name in enumerate(names):
                if any(abs(sample[0] - values[index][0]) > 1e-6 for sample in values[index::len(names)]):
                    animated_morphs.add(name)
        elif target["node"] in joints and any(
            any(abs(component - initial) > 1e-6 for component, initial in zip(sample, values[0]))
            for sample in values[1:]
        ):
            animated_joints.add(node["name"])
    if not animated_joints:
        raise ValueError("The exported clip has no changing skin-joint transforms")
    return {
        "durationSeconds": duration,
        "skinJointCount": len(joints),
        "animatedJoints": sorted(animated_joints),
        "animatedMorphs": sorted(animated_morphs),
    }


def write_array(stream, values):
    if sys.byteorder != "little":
        values = values[:]
        values.byteswap()
    values.tofile(stream)


def texture_reference(textures, index, root):
    if not 0 <= index < len(textures):
        return None
    path = Path(textures[index].path)
    try:
        return path.resolve().relative_to(root).as_posix()
    except ValueError:
        return None


def encode_diffuse_texture(path, scratch):
    raw = path.read_bytes()
    image = bpy.data.images.load(str(path), check_existing=False)
    try:
        width, height = image.size
        if not 0 < width <= 8192 or not 0 < height <= 8192:
            raise ValueError(f"Invalid preview texture dimensions: {path.name}")
        alpha = False
        if image.channels == 4:
            pixels = array("f", [0.0]) * len(image.pixels)
            image.pixels.foreach_get(pixels)
            alpha = any(value < 1.0 - 1e-6 for value in pixels[3::4])
        if raw.startswith(b"\x89PNG\r\n\x1a\n") or raw.startswith(b"\xff\xd8\xff"):
            payload = raw
        else:
            image.filepath_raw = str(scratch)
            image.file_format = "PNG"
            image.save()
            payload = scratch.read_bytes()
        return payload, {
            "width": width, "height": height, "hasTransparency": alpha,
            "sourceSha256": hashlib.sha256(raw).hexdigest(),
            "payloadSha256": hashlib.sha256(payload).hexdigest(),
            "encodedBytes": len(payload),
        }
    finally:
        bpy.data.images.remove(image)


def collect_preview_materials(model, root, buckets, scratch):
    texture_ids = {}
    payloads, texture_report, material_report, records = [], [], [], []
    first_index = 0
    for source_index, (material, indices) in enumerate(zip(model.materials, buckets)):
        if len(indices) != material.vertex_count:
            raise ValueError(f"PMX material {source_index} requires {material.vertex_count} indices and Blender produced {len(indices)}")
        if not indices:
            continue
        diffuse = tuple(material.diffuse)
        if len(diffuse) != 4 or not all(math.isfinite(value) and 0.0 <= value <= 16.0 for value in diffuse) or diffuse[3] > 1.0:
            raise ValueError(f"Invalid diffuse RGBA for PMX material {source_index}")
        diffuse_path = texture_reference(model.textures, material.texture, root)
        texture_id = -1
        unavailable = None
        if material.texture >= 0:
            if diffuse_path is None:
                unavailable = "outside_model_folder"
            elif not (root / diffuse_path).is_file():
                unavailable = "missing"
            else:
                texture_file = (root / diffuse_path).resolve(strict=True)
                if texture_file not in texture_ids:
                    payload, info = encode_diffuse_texture(texture_file, scratch)
                    texture_ids[texture_file] = len(payloads)
                    payloads.append(payload)
                    texture_report.append({"sourcePath": diffuse_path, **info})
                texture_id = texture_ids[texture_file]
        alpha = texture_id >= 0 and texture_report[texture_id]["hasTransparency"]
        flags = int(material.is_double_sided) | (2 if alpha else 0)
        records.append(struct.pack("<Ii4fI", len(indices), texture_id, *diffuse, flags))
        details = {
            "sourceIndex": source_index, "name": material.name, "firstIndex": first_index,
            "indexCount": len(indices), "diffuse": diffuse, "doubleSided": material.is_double_sided,
            "textureIndex": texture_id, "sourceDiffuseTextureIndex": material.texture,
            "diffusePath": diffuse_path, "diffuseUnavailable": unavailable, "textureHasTransparency": alpha,
            "sphereMode": material.sphere_texture_mode,
            "spherePath": texture_reference(model.textures, material.sphere_texture, root),
            "sharedToonIndex": material.toon_texture if material.is_shared_toon_texture else None,
            "toonPath": texture_reference(model.textures, material.toon_texture, root) if not material.is_shared_toon_texture else None,
        }
        material_report.append(details)
        first_index += len(indices)
    if not 1 <= len(records) <= 512 or len(payloads) > 256:
        raise ValueError("The in-game preview supports up to 512 materials and 256 diffuse textures")
    if sum(info["width"] * info["height"] for info in texture_report) > 96 * 1024 * 1024:
        raise ValueError("The in-game preview exceeds the decoded diffuse texture budget of 100,663,296 pixels")
    return records, payloads, material_report, texture_report


def mesh_topology(meshes):
    fingerprint = []
    for _, mesh in meshes:
        vertices = array("I", [0]) * len(mesh.loops)
        materials = array("I", [0]) * len(mesh.polygons)
        mesh.loops.foreach_get("vertex_index", vertices)
        mesh.polygons.foreach_get("material_index", materials)
        fingerprint.append((len(mesh.vertices), vertices, materials))
    return fingerprint


def preview_layout(meshes, source_materials, loop_bindings=None):
    # Keep Blender's original vertex order and split only corners that carry a UV seam.
    base_count = sum(len(mesh.vertices) for _, mesh in meshes)
    uvs = array("f", [0.0]) * (2 * base_count)
    duplicates = []
    primary = [None] * base_count
    seams = {}
    buckets = [array("I") for _ in source_materials]
    offset = 0
    source_names = [material.name for material in source_materials]
    for _, mesh in meshes:
        layer = mesh.uv_layers[0] if mesh.uv_layers else None
        if not layer:
            raise ValueError("PMX preview mesh has no original UV layer")
        names = [material.mmd_material.name_j for material in mesh.materials]
        if names != source_names:
            if any(source_names.count(name) != 1 for name in names):
                raise ValueError("Cannot identify every Blender material by its original PMX name")
            material_order = [source_names.index(name) for name in names]
        else:
            material_order = range(len(source_names))
        bindings = array("i", [-1]) * len(mesh.loops) if loop_bindings is not None else None
        mesh.calc_loop_triangles()
        for triangle in mesh.loop_triangles:
            corners = []
            for vertex, loop in zip(triangle.vertices, triangle.loops):
                index = offset + vertex
                uv = tuple(layer.data[loop].uv)
                if not all(map(math.isfinite, uv)):
                    raise ValueError("PMX preview mesh has a non-finite UV")
                if primary[index] is None:
                    primary[index] = uv
                    uvs[index * 2:index * 2 + 2] = array("f", uv)
                elif primary[index] != uv:
                    key = (index, uv)
                    if key not in seams:
                        seams[key] = base_count + len(duplicates)
                        duplicates.append(index)
                        uvs.extend(uv)
                    index = seams[key]
                if bindings is not None:
                    bindings[loop] = index
                corners.append(index)
            a, b, c = corners
            original = material_order[mesh.polygons[triangle.polygon_index].material_index]
            buckets[original].extend((a, c, b))
        if bindings is not None:
            loop_bindings.append(bindings)
        offset += len(mesh.vertices)
    return uvs, duplicates, buckets


def sample_preview_uvs(meshes, loop_bindings, initial, frame):
    import numpy as np

    sampled = initial.copy()
    for (_, mesh), bindings in zip(meshes, loop_bindings):
        layer = mesh.uv_layers[0] if mesh.uv_layers else None
        if not layer:
            raise ValueError(f"The in-game preview lost its UV layer at frame {frame}")
        corners = np.empty((len(bindings), 2), dtype=np.float32)
        layer.data.foreach_get("uv", corners.reshape(-1))
        by_loop = np.asarray(bindings)
        used = by_loop >= 0
        vertices = by_loop[used]
        uv = corners[used]
        sampled[vertices] = uv
        if not np.isfinite(uv).all() or not np.array_equal(sampled[vertices], uv):
            raise ValueError(f"The in-game preview has invalid UVs or a new UV seam at frame {frame}")
    return sampled


def write_animated_uvs(stream, samples):
    import numpy as np

    changed = np.zeros(len(samples[0]), dtype=bool)
    for frame in samples[1:]:
        changed |= np.any(frame != samples[0], axis=1)
    indices = np.flatnonzero(changed).astype("<u4")
    count = len(indices)
    if count:
        if stream.tell() + 4 + count * (4 + 8 * len(samples)) > 96 * 1024 * 1024:
            raise ValueError("The in-game preview with animated UVs exceeds 96 MiB. Use fewer frames")
        stream.write(struct.pack("<I", count))
        stream.write(indices.tobytes())
        for frame in samples:
            stream.write(frame[indices].astype("<f4", copy=False).tobytes())
        stream.seek(0)
        stream.write(b"ARPMX003")
    return count


def bake_game_preview(path, scene, objects, model, model_root, yaw_degrees, start_frame, frames, animated_uvs=False):
    """Write evaluated motion with the original UVs, material groups and diffuse maps."""
    if not objects:
        raise ValueError("No skinned meshes are available for the in-game preview")
    first = scene.frame_start + start_frame
    radians = math.radians(yaw_degrees % 360)
    cosine, sine = math.cos(radians), math.sin(radians)
    cosine = 0.0 if abs(cosine) < 1e-12 else cosine
    sine = 0.0 if abs(sine) < 1e-12 else sine
    scratch = path.parent.parent / "converted-diffuse.png"
    loop_bindings = [] if animated_uvs else None
    if animated_uvs:
        import numpy as np
    uv_samples = []

    with path.open("wb") as stream:
        expected = None
        for frame in range(first, first + frames):
            scene.frame_set(frame)
            graph = bpy.context.evaluated_depsgraph_get()
            meshes = []
            try:
                for obj in objects:
                    evaluated = obj.evaluated_get(graph)
                    meshes.append((evaluated, evaluated.to_mesh()))
                topology = mesh_topology(meshes)
                if expected is None:
                    expected = topology
                    uvs, duplicates, buckets = preview_layout(meshes, model.materials, loop_bindings)
                    if animated_uvs:
                        uv_samples.append(np.frombuffer(uvs, dtype=np.float32).reshape(-1, 2))
                    vertex_count = len(uvs) // 2
                    index_count = sum(map(len, buckets))
                    records, payloads, materials, textures = collect_preview_materials(model, model_root, buckets, scratch)
                    if not 3 <= vertex_count <= 262144 or index_count < 3:
                        raise ValueError("The in-game preview requires 3 to 262,144 vertices and at least one triangle")
                    fixed_bytes = (32 + 4 * index_count + 8 * vertex_count + sum(map(len, records)) +
                                   sum(4 + len(payload) for payload in payloads))
                    capacity = (96 * 1024 * 1024 - fixed_bytes) // (12 * vertex_count)
                    if capacity < 2:
                        raise ValueError("This model cannot fit two in-game preview frames within 96 MiB")
                    if frames > capacity:
                        raise ValueError(f"The in-game preview exceeds 96 MiB. Use --game-frame-count {capacity} or fewer")
                    stream.write(struct.pack("<8s6I", b"ARPMX002", vertex_count, index_count, frames, 30, len(records), len(payloads)))
                    for indices in buckets:
                        write_array(stream, indices)
                elif topology != expected:
                    raise ValueError(f"The in-game preview mesh topology changed at frame {frame}")
                elif animated_uvs:
                    uv_samples.append(sample_preview_uvs(meshes, loop_bindings, uv_samples[0], frame))

                points = array("f")
                for evaluated, mesh in meshes:
                    transform = evaluated.matrix_world
                    for vertex in mesh.vertices:
                        x, y, z = transform @ vertex.co
                        rotated = (cosine * x + sine * y, z, -sine * x + cosine * y)
                        if not all(abs(value) <= 1000 for value in rotated):
                            raise ValueError(f"The in-game preview mesh has an invalid vertex at frame {frame}")
                        points.extend(rotated)
                for vertex in duplicates:
                    points.extend(points[vertex * 3:vertex * 3 + 3])
                write_array(stream, points)
            finally:
                for evaluated, _ in meshes:
                    evaluated.to_mesh_clear()
        write_array(stream, uvs)
        for record in records:
            stream.write(record)
        for payload in payloads:
            stream.write(struct.pack("<I", len(payload)))
            stream.write(payload)
        animated_uv_count = write_animated_uvs(stream, uv_samples) if animated_uvs else 0
    scene.frame_set(scene.frame_start)
    report = {
        "format": "ARPMX003" if animated_uv_count else "ARPMX002",
        "yawDegrees": yaw_degrees, "vertexCount": vertex_count,
        "duplicateUvVertices": len(duplicates), "indexCount": index_count, "frameCount": frames,
        "sourceStartFrame": start_frame, "sourceEndFrame": start_frame + frames - 1,
        "previewSha256": sha256(path),
        "materials": materials, "textures": textures,
    }
    if animated_uvs:
        report["animatedUvVertices"] = animated_uv_count
    return report


def build(args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.preferences.addon_enable(module=args.addon)
    pmx_reader = importlib.import_module(args.addon + ".core.pmx")
    vmd_reader = importlib.import_module(args.addon + ".core.vmd")
    pmx = pmx_reader.load(str(args.model))
    vmd = vmd_reader.File()
    vmd.load(filepath=str(args.motion))
    source_bones = {bone.name for bone in pmx.bones}
    source_morphs = {morph.name for morph in pmx.morphs}
    matched_bones = source_bones.intersection(vmd.boneAnimation)
    if not matched_bones:
        raise ValueError("No VMD bone tracks match PMX bone names")
    end = max(
        key.frame_number
        for collection in (vmd.boneAnimation, vmd.shapeKeyAnimation)
        for keys in collection.values()
        for key in keys
    )
    if args.game_preview:
        game_start = args.game_start_frame if args.game_start_frame is not None else 0
        remaining = end + 1 - game_start
        game_count = args.game_frame_count if args.game_frame_count is not None else remaining
        if not 2 <= game_count <= remaining:
            raise ValueError(f"The in-game preview window must contain at least two frames within VMD frames 0–{end}")

    bpy.ops.mmd_tools.import_model(
        filepath=str(args.model), types={"MESH", "ARMATURE", "MORPHS"},
        scale=args.scale, clean_model=False, rename_bones=False,
    )
    roots = [obj for obj in bpy.context.scene.objects if obj.mmd_type == "ROOT"]
    if len(roots) != 1:
        raise ValueError("Expected one MMD model root")
    root = roots[0]
    bpy.ops.object.select_all(action="DESELECT")
    root.select_set(True)
    bpy.context.view_layer.objects.active = root
    if any(isinstance(morph, pmx_reader.GroupMorph)
           and any(key.weight for key in vmd.shapeKeyAnimation.get(morph.name, ()))
           for morph in pmx.morphs):
        # Group tracks animate the model's morph slider. Binding before import
        # connects that slider to the evaluated component shapes.
        if bpy.ops.mmd_tools.morph_slider_setup(type="BIND") != {"FINISHED"}:
            raise ValueError("MMD Tools could not bind the PMX group morphs")
        bpy.ops.object.select_all(action="DESELECT")
        root.select_set(True)
        bpy.context.view_layer.objects.active = root
    vmd_options = dict(scale=args.scale, margin=0, bone_mapper="PMX", update_scene_settings=False)
    properties = bpy.ops.mmd_tools.import_vmd.get_rna_type().properties
    if "directory" in properties and "use_NLA" in properties:
        vmd_options.update(directory=str(args.motion.parent), files=[{"name": args.motion.name}])
    else:
        vmd_options["filepath"] = str(args.motion)
    if bpy.ops.mmd_tools.import_vmd(**vmd_options) != {"FINISHED"}:
        raise ValueError("MMD Tools could not apply the VMD")

    scene = bpy.context.scene
    scene.name = "VMD"
    scene.render.fps = 30
    scene.render.fps_base = 1
    scene.frame_start = 1  # MMD Tools places VMD frame 0 at Blender frame 1.
    scene.frame_end = end + 1
    scene.frame_set(1)
    # Keep the morph slider active for evaluation. Select only the renderable rig for export.
    preview_meshes = []
    for obj in root.children_recursive:
        skinned = obj.type == "MESH" and any(mod.type == "ARMATURE" for mod in obj.modifiers)
        if skinned:
            preview_meshes.append(obj)
        if obj.type == "ARMATURE" or skinned:
            obj.select_set(True)

    with TemporaryDirectory(prefix=".pmx-candidate-", dir=args.output.parent) as temporary:
        package = Path(temporary) / "candidate"
        package.mkdir()
        if args.game_preview:
            preview_report = bake_game_preview(package / "preview.arpmx", scene, preview_meshes,
                                               pmx, args.model.parent, args.game_yaw, game_start, game_count,
                                               animated_uvs=args.game_animated_uvs)
        manifest = {
            "format": "actor-replacement.pmx-candidate/v1",
            "id": "pmx." + args.id,
            "displayName": args.name or pmx.name or args.id,
            "mmdUnitsToMeters": args.scale,
            "sourceFps": 30,
            "sourceEndFrame": end,
            "sourceModelSha256": sha256(args.model),
            "sourceMotionSha256": sha256(args.motion),
            "unmatchedBoneTracks": sorted(vmd.boneAnimation.keys() - source_bones),
            "unmatchedMorphTracks": sorted(vmd.shapeKeyAnimation.keys() - source_morphs),
        }
        if not args.game_preview_only:
            glb_path = package / "actor.glb"
            result = bpy.ops.export_scene.gltf(
                filepath=str(glb_path), export_format="GLB", use_selection=True,
                export_yup=True, export_animations=True, export_animation_mode="SCENE",
                export_force_sampling=True, export_frame_range=True, export_frame_step=1,
                export_anim_slide_to_zero=True, export_anim_scene_split_object=False,
            )
            if result != {"FINISHED"}:
                raise ValueError("Blender could not export the animated actor")
            report = inspect_animation(glb_path)
            if not math.isclose(report["durationSeconds"], end / 30, rel_tol=1e-7, abs_tol=1e-6):
                raise ValueError("The exported clip duration differs from the VMD frame range")
            manifest["modelAndClip"] = "actor.glb"
            manifest["matchingMorphTracksWithoutAnimatedShape"] = sorted(
                source_morphs.intersection(vmd.shapeKeyAnimation) - set(report["animatedMorphs"])
            )
            manifest.update(report)
        if args.game_preview:
            manifest["gamePreview"] = "preview.arpmx"
            manifest["gamePreviewReport"] = preview_report
        (package / "candidate.json").write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8",
        )
        package.rename(args.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--motion", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--id", required=True)
    parser.add_argument("--name")
    parser.add_argument("--scale", type=float, default=0.08)
    parser.add_argument("--game-preview", action="store_true", help="Also bake a preview mesh for the game")
    parser.add_argument("--game-preview-only", action="store_true", help="Bake the game preview without exporting a GLB")
    parser.add_argument("--game-animated-uvs", action="store_true", help="Retain animated UV0 in compatible game previews")
    parser.add_argument("--game-yaw", type=float, default=0.0, help="Rotate the Unity preview around Y in degrees")
    parser.add_argument("--game-start-frame", type=int, help="First source VMD frame to bake for the game (30 fps, default 0)")
    parser.add_argument("--game-frame-count", type=int, help="Number of source frames to bake for the game (default through the end)")
    parser.add_argument("--addon", default="mmd_tools", help="Installed MMD Tools module name")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    args.game_preview |= args.game_preview_only
    args.model = args.model.resolve(strict=True)
    args.motion = args.motion.resolve(strict=True)
    args.output = args.output.resolve()
    if args.model.suffix.lower() != ".pmx" or args.motion.suffix.lower() != ".vmd":
        parser.error("expected one .pmx model and one .vmd motion")
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,47}", args.id):
        parser.error("--id must contain up to 48 lowercase ASCII letters, digits, underscores, or hyphens")
    if not math.isfinite(args.scale) or args.scale <= 0:
        parser.error("--scale must be finite and positive")
    if not math.isfinite(args.game_yaw):
        parser.error("--game-yaw must be finite")
    if (args.game_start_frame is not None or args.game_frame_count is not None) and not args.game_preview:
        parser.error("--game-start-frame and --game-frame-count require --game-preview")
    if args.game_animated_uvs and not args.game_preview:
        parser.error("--game-animated-uvs requires --game-preview")
    if args.game_start_frame is not None and args.game_start_frame < 0:
        parser.error("--game-start-frame must be nonnegative")
    if args.game_frame_count is not None and args.game_frame_count < 2:
        parser.error("--game-frame-count must be at least two")
    if args.output.exists():
        parser.error("--output must name a new directory")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    build(args)


if __name__ == "__main__":
    main()
