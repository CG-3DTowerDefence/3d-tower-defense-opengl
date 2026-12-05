"""Generate a low-poly rigged monster and export a skinned GLB.

Run with Blender in background:
  blender --background --python tools/blender/make_monster.py -- <out.glb>

Blender is Z-up and its front view looks along -Y. The glTF exporter converts
this to the Y-up / +Z-forward convention used by the game.
"""

import math
import os
import sys

import bpy


def clear_scene():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for collection in (
        bpy.data.meshes,
        bpy.data.armatures,
        bpy.data.actions,
        bpy.data.materials,
    ):
        for item in list(collection):
            if item.users == 0:
                collection.remove(item)


def make_material(name, color, emission=0.0):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.diffuse_color = (*color, 1.0)
    shader = material.node_tree.nodes.get("Principled BSDF")
    if shader is not None:
        shader.inputs["Base Color"].default_value = (*color, 1.0)
        shader.inputs["Roughness"].default_value = 0.72
        if emission > 0.0:
            shader.inputs["Emission Color"].default_value = (*color, 1.0)
            shader.inputs["Emission Strength"].default_value = emission
    return material


def add_box(name, center, size, material, bone, rotation=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = size
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    obj.data.materials.append(material)
    group = obj.vertex_groups.new(name=bone)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    return obj


def build_mesh():
    body = make_material("MonsterBody", (0.62, 0.16, 0.13))
    belly = make_material("MonsterBelly", (0.86, 0.48, 0.30))
    horn = make_material("MonsterHorn", (0.88, 0.80, 0.62))
    eye = make_material("MonsterEye", (1.0, 0.86, 0.24), emission=2.5)

    parts = [
        # Body and head.
        add_box("Body", (0.0, 0.0, 0.32), (0.29, 0.24, 0.25), body, "spine"),
        add_box("Belly", (0.0, -0.128, 0.30), (0.19, 0.025, 0.14), belly, "spine"),
        add_box("Head", (0.0, -0.01, 0.51), (0.25, 0.23, 0.18), body, "head"),
        add_box("Snout", (0.0, -0.155, 0.49), (0.13, 0.09, 0.08), belly, "head"),
        add_box("EyeL", (0.07, -0.128, 0.545), (0.045, 0.025, 0.045), eye, "head"),
        add_box("EyeR", (-0.07, -0.128, 0.545), (0.045, 0.025, 0.045), eye, "head"),
        add_box("HornL", (0.09, 0.015, 0.625), (0.045, 0.045, 0.08), horn, "head",
                rotation=(0.0, -0.25, 0.0)),
        add_box("HornR", (-0.09, 0.015, 0.625), (0.045, 0.045, 0.08), horn, "head",
                rotation=(0.0, 0.25, 0.0)),
        # Limbs.
        add_box("LegL", (0.10, 0.01, 0.12), (0.09, 0.11, 0.24), body, "leg.L"),
        add_box("LegR", (-0.10, 0.01, 0.12), (0.09, 0.11, 0.24), body, "leg.R"),
        add_box("ArmL", (0.17, -0.02, 0.36), (0.07, 0.09, 0.19), body, "arm.L",
                rotation=(0.30, 0.0, 0.0)),
        add_box("ArmR", (-0.17, -0.02, 0.36), (0.07, 0.09, 0.19), body, "arm.R",
                rotation=(0.30, 0.0, 0.0)),
        # Tail.
        add_box("Tail", (0.0, 0.16, 0.29), (0.055, 0.18, 0.055), body, "spine",
                rotation=(-0.35, 0.0, 0.0)),
    ]

    bpy.ops.object.select_all(action="DESELECT")
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = "MonsterMesh"
    mesh.data.name = "MonsterMeshData"
    return mesh


def build_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0.0, 0.0, 0.0))
    armature = bpy.context.object
    armature.name = "MonsterRig"
    armature.data.name = "MonsterArmature"

    bones = armature.data.edit_bones
    for bone in list(bones):
        bones.remove(bone)

    def add_bone(name, head, tail, parent=None, connected=False):
        bone = bones.new(name)
        bone.head = head
        bone.tail = tail
        if parent is not None:
            bone.parent = bones[parent]
            bone.use_connect = connected
        return bone

    add_bone("root", (0.0, 0.0, 0.0), (0.0, 0.0, 0.10))
    add_bone("hips", (0.0, 0.0, 0.22), (0.0, 0.0, 0.32), "root")
    add_bone("spine", (0.0, 0.0, 0.32), (0.0, 0.0, 0.45), "hips", True)
    add_bone("head", (0.0, 0.0, 0.45), (0.0, 0.0, 0.60), "spine", True)
    add_bone("leg.L", (0.10, 0.01, 0.24), (0.10, 0.01, 0.02), "hips")
    add_bone("leg.R", (-0.10, 0.01, 0.24), (-0.10, 0.01, 0.02), "hips")
    add_bone("arm.L", (0.16, -0.01, 0.42), (0.21, -0.06, 0.29), "spine")
    add_bone("arm.R", (-0.16, -0.01, 0.42), (-0.21, -0.06, 0.29), "spine")

    bpy.ops.object.mode_set(mode="OBJECT")
    return armature


def bind(mesh, armature):
    modifier = mesh.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    mesh.parent = armature
    mesh.matrix_parent_inverse = armature.matrix_world.inverted()


def reset_pose(armature):
    for bone in armature.pose.bones:
        bone.rotation_mode = "XYZ"
        bone.rotation_euler = (0.0, 0.0, 0.0)
        bone.location = (0.0, 0.0, 0.0)
        bone.scale = (1.0, 1.0, 1.0)


def insert_rotation(armature, bone_name, frame, rotation):
    bone = armature.pose.bones[bone_name]
    bone.rotation_mode = "XYZ"
    bone.rotation_euler = rotation
    bone.keyframe_insert("rotation_euler", frame=frame)


def finish_action(armature, name, start, end):
    action = armature.animation_data.action
    action.name = name
    action.use_fake_user = True
    action.frame_start = start
    action.frame_end = end
    action.use_frame_range = True
    # Keep the action out of the active slot; it is pushed to NLA below.
    armature.animation_data.action = None
    return action


def build_actions(armature):
    if armature.animation_data is None:
        armature.animation_data_create()

    actions = []

    # Idle: subtle breathing and arm sway, 48-frame loop.
    reset_pose(armature)
    for frame in (1, 13, 25, 37, 49):
        t = (frame - 1) / 48.0 * math.tau
        insert_rotation(armature, "spine", frame, (0.035 * math.sin(t), 0.0, 0.0))
        insert_rotation(armature, "head", frame, (-0.025 * math.sin(t), 0.0, 0.0))
        insert_rotation(armature, "arm.L", frame, (0.10 * math.sin(t), 0.0, 0.0))
        insert_rotation(armature, "arm.R", frame, (-0.10 * math.sin(t), 0.0, 0.0))
    actions.append(finish_action(armature, "Idle", 1, 49))

    # Walk: opposite leg/arm swings, 24-frame loop.
    reset_pose(armature)
    for frame in (1, 7, 13, 19, 25):
        t = (frame - 1) / 24.0 * math.tau
        swing = math.sin(t)
        insert_rotation(armature, "leg.L", frame, (0.55 * swing, 0.0, 0.0))
        insert_rotation(armature, "leg.R", frame, (-0.55 * swing, 0.0, 0.0))
        insert_rotation(armature, "arm.L", frame, (-0.35 * swing, 0.0, 0.0))
        insert_rotation(armature, "arm.R", frame, (0.35 * swing, 0.0, 0.0))
        insert_rotation(armature, "spine", frame, (0.04 * abs(swing), 0.0, 0.0))
        insert_rotation(armature, "head", frame, (-0.03 * abs(swing), 0.0, 0.0))
    actions.append(finish_action(armature, "Walk", 1, 25))

    # Attack: arms raise, strike forward, then recover. 20 frames, non-looping.
    reset_pose(armature)
    for frame, raise_amount in ((1, 0.0), (6, -1.15), (11, 0.25), (16, 0.05), (20, 0.0)):
        insert_rotation(armature, "arm.L", frame, (raise_amount, 0.0, 0.0))
        insert_rotation(armature, "arm.R", frame, (raise_amount, 0.0, 0.0))
        insert_rotation(armature, "spine", frame, (-0.08 * raise_amount, 0.0, 0.0))
        insert_rotation(armature, "head", frame, (0.06 * raise_amount, 0.0, 0.0))
    actions.append(finish_action(armature, "Attack", 1, 20))

    # One NLA track per action gives the glTF exporter stable clip names.
    for action in actions:
        track = armature.animation_data.nla_tracks.new()
        track.name = action.name
        strip = track.strips.new(action.name, int(action.frame_start), action)
        strip.name = action.name
        track.mute = False

    return actions


def export_glb(path):
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.export_scene.gltf(
        filepath=path,
        export_format="GLB",
        use_selection=False,
        export_apply=False,
        export_yup=True,
        export_skins=True,
        export_animations=True,
        export_animation_mode="NLA_TRACKS",
        export_cameras=False,
        export_lights=False,
    )


def main():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    else:
        argv = []

    if not argv:
        raise SystemExit("Usage: blender --background --python make_monster.py -- <out.glb>")

    out_path = os.path.abspath(argv[0])
    os.makedirs(os.path.dirname(out_path), exist_ok=True)

    clear_scene()
    mesh = build_mesh()
    armature = build_armature()
    bind(mesh, armature)
    build_actions(armature)

    # Rest pose for the saved .blend and for a quick viewport check.
    reset_pose(armature)
    bpy.context.view_layer.update()

    export_glb(out_path)
    blend_path = os.path.splitext(out_path)[0] + ".blend"
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print(f"WROTE {out_path}")
    print(f"WROTE {blend_path}")


if __name__ == "__main__":
    main()
