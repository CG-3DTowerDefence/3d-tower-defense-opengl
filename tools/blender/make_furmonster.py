"""Generate an original shaggy yellow monster with a skeletal rig.

Run with Blender in background:
  blender --background --factory-startup --python tools/blender/make_furmonster.py -- <out.glb>

Blender is Z-up and its front view looks along -Y. The glTF exporter converts
this to the Y-up / +Z-forward convention used by the game.
"""

import math
import os
import sys

import bpy
from mathutils import Vector

OUT_GLB = ""
OUT_BLEND = ""
OUT_PREVIEW = ""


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


def make_material(name, color, rough=0.8):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.diffuse_color = (*color, 1.0)
    shader = material.node_tree.nodes.get("Principled BSDF")
    if shader is not None:
        shader.inputs["Base Color"].default_value = (*color, 1.0)
        shader.inputs["Roughness"].default_value = rough
    return material


def finish_part(obj, material, bone):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    obj.data.materials.append(material)
    group = obj.vertex_groups.new(name=bone)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    return obj


def add_ico(name, center, scale, material, bone, subdivisions=2):
    bpy.ops.mesh.primitive_ico_sphere_add(
        subdivisions=subdivisions, radius=1.0, location=center
    )
    obj = bpy.context.object
    obj.name = name
    obj.scale = scale
    return finish_part(obj, material, bone)


def add_box(name, center, size, material, bone, rotation=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = size
    return finish_part(obj, material, bone)


def add_cone(name, base, direction, length, radius, material, bone, vertices=5):
    direction = Vector(direction).normalized()
    quat = direction.to_track_quat("Z", "Y")
    center = Vector(base) + direction * length * 0.5
    bpy.ops.mesh.primitive_cone_add(
        vertices=vertices,
        radius1=radius,
        radius2=0.0,
        depth=length,
        location=center,
        rotation=quat.to_euler(),
    )
    obj = bpy.context.object
    obj.name = name
    return finish_part(obj, material, bone)


def add_tuft(name, base, direction, length, radius, material, bone):
    return add_cone(name, base, direction, length, radius, material, bone, vertices=4)


def build_mesh():
    fur = make_material("FurYellow", (0.96, 0.76, 0.16), 0.9)
    fur_tip = make_material("FurGold", (0.99, 0.55, 0.08), 0.85)
    fur_dark = make_material("FurShade", (0.78, 0.48, 0.10), 0.9)
    eye = make_material("Eye", (0.035, 0.028, 0.020), 0.25)
    eye_light = make_material("EyeLight", (0.98, 0.96, 0.82), 0.3)
    claw = make_material("Claw", (0.28, 0.18, 0.10), 0.7)
    mouth = make_material("Mouth", (0.12, 0.04, 0.03), 0.8)
    tooth = make_material("Tooth", (0.95, 0.92, 0.80), 0.5)

    parts = []
    body_center = (0.0, 0.0, 0.31)
    head_center = (0.0, -0.02, 0.50)

    # Rounded shaggy body and head.
    parts.append(add_ico("Body", body_center, (0.22, 0.19, 0.24), fur, "spine"))
    parts.append(add_ico("Head", head_center, (0.17, 0.16, 0.16), fur, "head"))

    # Face: eyes, highlights, mouth, teeth.
    for side in (-1.0, 1.0):
        parts.append(add_ico("Eye", (side * 0.065, -0.152, 0.535),
                             (0.036, 0.022, 0.042), eye, "head", 1))
        parts.append(add_ico("EyeLight", (side * 0.062, -0.172, 0.548),
                             (0.012, 0.008, 0.012), eye_light, "head", 1))
    parts.append(add_ico("Mouth", (0.0, -0.158, 0.442),
                         (0.075, 0.020, 0.038), mouth, "head", 1))
    for side in (-1.0, 1.0):
        parts.append(add_tuft("Tooth", (side * 0.030, -0.171, 0.452),
                              (0.0, -0.1, -1.0), 0.055, 0.020, tooth, "head"))

    # Two stubby horns to make it read as a monster, not a rabbit.
    for side in (-1.0, 1.0):
        parts.append(add_cone("Horn", (side * 0.095, 0.005, 0.625),
                              (side * 0.35, 0.10, 1.0), 0.14, 0.045,
                              fur_dark, "head", 5))

    # Shaggy fur around the body sides and back.
    for i in range(14):
        angle = math.tau * i / 14.0
        if -2.5 < angle < -0.65:  # keep the face clear
            continue
        base = (math.cos(angle) * 0.185, math.sin(angle) * 0.155,
                0.28 + 0.10 * math.sin(i * 1.7))
        direction = (math.cos(angle) * 1.0, math.sin(angle) * 1.0,
                     0.25 + 0.25 * math.sin(i * 2.1))
        material = fur_tip if i % 3 == 0 else fur_dark
        parts.append(add_tuft("BodyFur", base, direction,
                              0.17 + 0.05 * (i % 4), 0.055, material, "spine"))

    # A messy mane/topknot: longer strands pointing up and backward.
    for i in range(10):
        angle = math.tau * i / 10.0
        base = (math.cos(angle) * 0.11, math.sin(angle) * 0.10 + 0.01, 0.60)
        direction = (math.cos(angle) * 0.55, math.sin(angle) * 0.35 + 0.25, 1.0)
        parts.append(add_tuft("Mane", base, direction,
                              0.20 + 0.05 * (i % 3), 0.050,
                              fur_tip if i % 2 == 0 else fur, "head"))

    # Back fur / mane around the neck.
    for i in range(8):
        angle = -0.55 + 1.35 * i / 7.0
        base = (math.cos(angle) * 0.19, math.sin(angle) * 0.17, 0.43)
        direction = (math.cos(angle) * 0.8, math.sin(angle) * 0.8, 0.15)
        parts.append(add_tuft("NeckFur", base, direction,
                              0.16 + 0.04 * (i % 3), 0.055,
                              fur_dark if i % 2 else fur, "spine"))

    # Short arms with claws.
    for side in (-1.0, 1.0):
        parts.append(add_ico("Arm", (side * 0.205, -0.005, 0.36),
                             (0.065, 0.070, 0.115), fur, "arm.L" if side > 0 else "arm.R", 1))
        for finger in (-1, 0, 1):
            parts.append(add_tuft(
                "ArmClaw",
                (side * 0.255, -0.055 + finger * 0.040, 0.285),
                (side * 0.25, -0.55, -0.35), 0.075, 0.022, claw,
                "arm.L" if side > 0 else "arm.R"))

    # Stubby legs and foot claws.
    for side in (-1.0, 1.0):
        bone = "leg.L" if side > 0 else "leg.R"
        parts.append(add_ico("Leg", (side * 0.10, 0.02, 0.12),
                             (0.085, 0.095, 0.13), fur, bone, 1))
        for toe in (-1, 0, 1):
            parts.append(add_tuft(
                "FootClaw", (side * 0.10 + toe * 0.045, -0.095, 0.055),
                (toe * 0.15, -1.0, -0.15), 0.065, 0.020, claw, bone))

    # Shaggy tail.
    for i in range(5):
        base = (0.0, 0.17 + i * 0.055, 0.30 + i * 0.035)
        direction = (0.0, 1.0, 0.55 + 0.12 * i)
        parts.append(add_tuft("TailFur", base, direction,
                              0.20 - i * 0.025, 0.060 - i * 0.006,
                              fur_tip if i % 2 == 0 else fur_dark, "tail"))

    bpy.ops.object.select_all(action="DESELECT")
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = "FurMonsterMesh"
    mesh.data.name = "FurMonsterMeshData"
    return mesh


def build_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0.0, 0.0, 0.0))
    armature = bpy.context.object
    armature.name = "FurMonsterRig"
    armature.data.name = "FurMonsterArmature"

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
    add_bone("head", (0.0, 0.0, 0.45), (0.0, 0.0, 0.62), "spine", True)
    add_bone("arm.L", (0.17, 0.0, 0.42), (0.26, -0.03, 0.28), "spine")
    add_bone("arm.R", (-0.17, 0.0, 0.42), (-0.26, -0.03, 0.28), "spine")
    add_bone("leg.L", (0.10, 0.02, 0.22), (0.10, 0.02, 0.02), "hips")
    add_bone("leg.R", (-0.10, 0.02, 0.22), (-0.10, 0.02, 0.02), "hips")
    add_bone("tail", (0.0, 0.14, 0.28), (0.0, 0.40, 0.38), "hips")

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


def key_rotation(armature, bone_name, frame, rotation):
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
    armature.animation_data.action = None
    return action


def build_actions(armature):
    if armature.animation_data is None:
        armature.animation_data_create()

    actions = []

    # Idle: breathing, head sway, tail wag.
    reset_pose(armature)
    for frame in (1, 13, 25, 37, 49):
        t = (frame - 1) / 48.0 * math.tau
        key_rotation(armature, "spine", frame, (0.03 * math.sin(t), 0.02 * math.sin(t), 0.0))
        key_rotation(armature, "head", frame, (-0.025 * math.sin(t), 0.0, 0.03 * math.sin(t)))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.20 * math.sin(t + 0.8)))
        key_rotation(armature, "arm.L", frame, (0.08 * math.sin(t), 0.0, 0.0))
        key_rotation(armature, "arm.R", frame, (-0.08 * math.sin(t), 0.0, 0.0))
    actions.append(finish_action(armature, "Idle", 1, 49))

    # Walk: alternating legs, arms, tail.
    reset_pose(armature)
    for frame in (1, 7, 13, 19, 25):
        t = (frame - 1) / 24.0 * math.tau
        swing = math.sin(t)
        key_rotation(armature, "leg.L", frame, (0.50 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.R", frame, (-0.50 * swing, 0.0, 0.0))
        key_rotation(armature, "arm.L", frame, (-0.30 * swing, 0.0, 0.0))
        key_rotation(armature, "arm.R", frame, (0.30 * swing, 0.0, 0.0))
        key_rotation(armature, "spine", frame, (0.04 * abs(swing), 0.0, 0.0))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.22 * swing))
    actions.append(finish_action(armature, "Walk", 1, 25))

    # Attack: rear back, lunge forward, claw swipe.
    reset_pose(armature)
    for frame, amount in ((1, 0.0), (6, -0.45), (11, 0.9), (16, 0.35), (20, 0.0)):
        key_rotation(armature, "spine", frame, (0.20 * amount, 0.0, 0.0))
        key_rotation(armature, "head", frame, (0.15 * amount, 0.0, 0.0))
        key_rotation(armature, "arm.L", frame, (-1.0 * amount, 0.0, 0.0))
        key_rotation(armature, "arm.R", frame, (-1.0 * amount, 0.0, 0.0))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.30 * amount))
    actions.append(finish_action(armature, "Attack", 1, 20))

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


def setup_preview():
    scene = bpy.context.scene
    world = scene.world
    if world is None:
        world = bpy.data.worlds.new("World")
        scene.world = world
    world.use_nodes = True
    background = world.node_tree.nodes.get("Background")
    if background is not None:
        background.inputs[0].default_value = (0.045, 0.055, 0.075, 1.0)
        background.inputs[1].default_value = 0.7

    # Calm floor.
    bpy.ops.mesh.primitive_plane_add(size=6.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.object
    floor.name = "PreviewFloor"
    floor_material = make_material("PreviewFloor", (0.10, 0.12, 0.15), 0.95)
    floor.data.materials.append(floor_material)

    # Three-quarter front camera.
    bpy.ops.object.camera_add(location=(1.35, -1.65, 0.95))
    camera = bpy.context.object
    camera.name = "PreviewCamera"
    look_at = Vector((0.0, 0.0, 0.35))
    camera.rotation_euler = (look_at - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.lens = 55.0
    scene.camera = camera

    def add_light(name, kind, location, energy, size, color):
        light_data = bpy.data.lights.new(name, kind)
        light_data.energy = energy
        light_data.color = color
        if kind == "AREA":
            light_data.size = size
        light = bpy.data.objects.new(name, light_data)
        bpy.context.collection.objects.link(light)
        light.location = location
        light.rotation_euler = (Vector((0, 0, 0.4)) - light.location).to_track_quat("-Z", "Y").to_euler()
        return light

    add_light("Key", "AREA", (2.0, -2.5, 2.6), 420.0, 2.4, (1.0, 0.90, 0.72))
    add_light("Fill", "AREA", (-2.3, -1.0, 1.7), 220.0, 2.0, (0.55, 0.70, 1.0))
    add_light("Rim", "AREA", (0.0, 2.2, 2.0), 320.0, 2.0, (1.0, 0.72, 0.45))

    scene.render.engine = "BLENDER_EEVEE_NEXT"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 640
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = OUT_PREVIEW
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"


def main():
    global OUT_GLB, OUT_BLEND, OUT_PREVIEW
    argv = sys.argv
    argv = argv[argv.index("--") + 1:] if "--" in argv else []
    if not argv:
        raise SystemExit("Usage: blender --background --python make_furmonster.py -- <out.glb>")

    OUT_GLB = os.path.abspath(argv[0])
    OUT_BLEND = os.path.splitext(OUT_GLB)[0] + ".blend"
    OUT_PREVIEW = os.path.splitext(OUT_GLB)[0] + "_preview.png"
    os.makedirs(os.path.dirname(OUT_GLB), exist_ok=True)

    clear_scene()
    mesh = build_mesh()
    armature = build_armature()
    bind(mesh, armature)
    build_actions(armature)
    reset_pose(armature)
    bpy.context.view_layer.update()

    export_glb(OUT_GLB)

    setup_preview()
    bpy.ops.render.render(write_still=True)

    bpy.ops.wm.save_as_mainfile(filepath=OUT_BLEND)
    print(f"WROTE {OUT_GLB}")
    print(f"WROTE {OUT_PREVIEW}")
    print(f"WROTE {OUT_BLEND}")


if __name__ == "__main__":
    main()
