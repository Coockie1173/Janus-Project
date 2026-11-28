"""Pushes every TopFlag face of the scene a little forward along its normal.

A face is TopFlag when its material's name has "TopFlag" in it, or the material has a
custom property of that name. Every mesh in the scene is looked at once, also when several
objects share it. The faces are torn off the rest of their mesh first (DETACH), so the
geometry around them stays where it is; a vertex on several TopFlag faces goes along their
mean normal, so a TopFlag strip stays in one piece.

OFFSET is in world units: an object scaled up gets the same push as one that is not.

Blender: open it in the Text Editor and Run Script. Ctrl+Z undoes it.
"""

import bmesh
import bpy

FLAG = "TopFlag"
OFFSET = 0.01     # world units along the normal
DETACH = True     # tear TopFlag faces off their neighbours instead of dragging them along


def is_flagged(material):
    if material is None:
        return False
    return FLAG.lower() in material.name.lower() or FLAG in material.keys()


def push(obj):
    """Moves the object's TopFlag faces. Returns how many faces moved"""
    flagged_slots = {i for i, slot in enumerate(obj.material_slots) if is_flagged(slot.material)}
    if not flagged_slots:
        return 0

    bm = bmesh.new()
    bm.from_mesh(obj.data)
    faces = [f for f in bm.faces if f.material_index in flagged_slots]
    if not faces:
        bm.free()
        return 0

    if DETACH:
        bmesh.ops.split(bm, geom=faces, use_only_faces=True)
        # split keeps the face objects but gives them new vertices: look them up again
        faces = [f for f in bm.faces if f.material_index in flagged_slots]

    # normals live in object space: going to world and back keeps OFFSET in world units
    # with any scale, also an uneven one
    to_world = obj.matrix_world.to_3x3()
    normal_to_world = to_world.inverted_safe().transposed()
    to_local = to_world.inverted_safe()

    bm.normal_update()
    normals = {}
    for face in faces:
        for vert in face.verts:
            normals[vert] = normals.get(vert, face.normal * 0) + face.normal

    for vert, normal in normals.items():
        if normal.length < 1e-8:
            continue
        world_normal = (normal_to_world @ normal).normalized()
        vert.co += to_local @ (world_normal * OFFSET)

    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()
    return len(faces)


def main():
    if bpy.context.object is not None and bpy.context.object.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')

    done = set()
    total_faces = 0
    total_objects = 0
    for obj in bpy.context.scene.objects:
        if obj.type != 'MESH' or obj.data in done:
            continue
        done.add(obj.data)
        moved = push(obj)
        if moved:
            total_faces += moved
            total_objects += 1
            print(f"{obj.name}: {moved} TopFlag faces")

    print(f"pushed {total_faces} faces in {total_objects} meshes by {OFFSET}")


main()
