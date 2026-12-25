"""Remove only paired SCSP jaw ink strips. Preserve the central nose islands."""
import bpy


def trim_jaw_ink(obj):
    if obj.type != 'MESH' or obj.name.casefold() != 'faceline':
        return 0
    mesh = obj.data
    positions = [obj.matrix_world @ v.co for v in mesh.vertices]
    if not positions:
        return 0
    low = min(v.z for v in positions)
    height = max(v.z for v in positions) - low
    radius = max(abs(v.x) for v in positions)
    if not (.025 < radius < .10 and .02 < height < .12):
        return 0
    adjacent = [set() for _ in positions]
    for edge in mesh.edges:
        a, b = edge.vertices
        adjacent[a].add(b)
        adjacent[b].add(a)
    left = set(range(len(positions)))
    sides = [set(), set()]
    nose = set()
    while left:
        island = set()
        stack = [left.pop()]
        while stack:
            i = stack.pop()
            island.add(i)
            for j in adjacent[i]:
                if j in left:
                    left.remove(j)
                    stack.append(j)
        pts = [positions[i] for i in island]
        if all(abs(p.x) < .10*radius and p.z > low+.65*height for p in pts):
            nose.update(island)
        elif all(p.x > .15*radius for p in pts):
            sides[0].update(island)
        elif all(p.x < -.15*radius for p in pts):
            sides[1].update(island)
        else:
            return 0
    if not nose or not all(sides) or min(map(len,sides)) < .8*max(map(len,sides)):
        return 0
    for side in sides:
        if min(positions[i].z for i in side) > low+.1*height:
            return 0
    if bpy.context.mode != 'OBJECT':
        raise RuntimeError("Expected object mode for jaw cleanup")
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode='EDIT')
    try:
        bpy.ops.mesh.select_mode(type='VERT')
        bpy.ops.mesh.select_all(action='DESELECT')
        import bmesh
        bm = bmesh.from_edit_mesh(mesh)
        bm.verts.ensure_lookup_table()
        for i in sides[0] | sides[1]:
            bm.verts[i].select_set(True)
        bmesh.update_edit_mesh(mesh)
        bpy.ops.mesh.delete(type='VERT')
    finally:
        bpy.ops.object.mode_set(mode='OBJECT')
    if len(mesh.vertices) != len(nose) or not mesh.polygons:
        raise RuntimeError("SCSP nose ink topology changed unexpectedly")
    return len(positions)-len(nose)
