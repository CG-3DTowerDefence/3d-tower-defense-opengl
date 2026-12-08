"""Generate an original pink cloud sheep with a black ram face and iron crown.

Run with Blender in background:
  blender --background --factory-startup --python tools/blender/make_pink_sheep.py -- <out.glb>

Blender is Z-up and its front view looks along -Y. The glTF exporter converts
this to the Y-up / +Z-forward convention used by the game.
"""

import math
import os
import sys

import bpy
from mathutils import Euler, Matrix, Vector

OUT_GLB = ""
OUT_BLEND = ""
OUT_PREVIEW = ""
OUT_HEAD = ""


def clear_scene():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for collection in (bpy.data.meshes, bpy.data.armatures, bpy.data.actions,
                       bpy.data.materials):
        for item in list(collection):
            if item.users == 0:
                collection.remove(item)


def make_material(name, color, rough=0.7, metallic=0.0, emission=0.0):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.diffuse_color = (*color, 1.0)
    shader = material.node_tree.nodes.get("Principled BSDF")
    if shader is not None:
        shader.inputs["Base Color"].default_value = (*color, 1.0)
        shader.inputs["Roughness"].default_value = rough
        shader.inputs["Metallic"].default_value = metallic
        if emission > 0.0:
            shader.inputs["Emission Color"].default_value = (*color, 1.0)
            shader.inputs["Emission Strength"].default_value = emission
    return material


def smooth_shade(obj):
    for polygon in obj.data.polygons:
        polygon.use_smooth = True
    return obj


def finish_part(obj, material, bone, bevel=0.0, smooth=False):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if bevel > 0.0:
        modifier = obj.modifiers.new("Bevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = 2
        modifier.limit_method = "ANGLE"
        modifier.angle_limit = math.radians(35.0)
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    if smooth:
        smooth_shade(obj)
    obj.data.materials.append(material)
    group = obj.vertex_groups.new(name=bone)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    return obj


def add_ico(name, center, scale, material, bone, subdivisions=2,
            rotation=(0.0, 0.0, 0.0), smooth=True):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=subdivisions, radius=1.0,
                                          location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = scale
    return finish_part(obj, material, bone, 0.0, smooth)


def add_uv_sphere(name, center, scale, material, bone, segments=24, rings=16,
                  rotation=(0.0, 0.0, 0.0), smooth=True):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segments, ring_count=rings,
                                         radius=1.0, location=center,
                                         rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = scale
    return finish_part(obj, material, bone, 0.0, smooth)


def add_tapered_sphere(name, center, scale, material, bone, segments=32, rings=24,
                       rotation=(0.0, 0.0, 0.0), taper=0.32, exponent=1.25,
                       shear=0.0, smooth=True):
    """Teardrop head, optionally sheared forward toward the muzzle (-Y)."""
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segments, ring_count=rings,
                                         radius=1.0, location=(0.0, 0.0, 0.0))
    obj = bpy.context.object
    obj.name = name
    for vertex in obj.data.vertices:
        t = (vertex.co.z + 1.0) * 0.5  # 0 at the muzzle, 1 at the crown
        factor = taper + (1.0 - taper) * (t ** exponent)
        vertex.co.x *= factor
        vertex.co.y *= factor
        if vertex.co.z < 0.0:
            vertex.co.y -= shear * (-vertex.co.z)
    obj.data.update()
    obj.location = center
    obj.rotation_euler = rotation
    obj.scale = scale
    return finish_part(obj, material, bone, 0.0, smooth)


def rotate_around(objects, pivot, rotation):
    matrix = (Matrix.Translation(pivot) @ rotation.to_matrix().to_4x4() @
              Matrix.Translation(-pivot))
    for obj in objects:
        obj.matrix_world = matrix @ obj.matrix_world
    bpy.context.view_layer.update()


def add_box(name, center, size, material, bone, rotation=(0.0, 0.0, 0.0), bevel=0.002):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = size
    return finish_part(obj, material, bone, bevel)


def add_cylinder(name, center, radius, depth, axis, material, bone,
                 vertices=20, bevel=0.002, smooth=False):
    if axis == "X":
        rotation = (0.0, math.pi / 2.0, 0.0)
    elif axis == "Y":
        rotation = (math.pi / 2.0, 0.0, 0.0)
    else:
        rotation = (0.0, 0.0, 0.0)
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius,
                                        depth=depth, location=center,
                                        rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finish_part(obj, material, bone, bevel, smooth)


def add_cone(name, center, radius1, radius2, depth, material, bone,
             vertices=8, rotation=(0.0, 0.0, 0.0), bevel=0.0, smooth=False):
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=radius1,
                                    radius2=radius2, depth=depth,
                                    location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finish_part(obj, material, bone, bevel, smooth)


def build_mesh():
    pink = make_material("WoolPink", (0.96, 0.48, 0.60), 0.96)
    pink_shade = make_material("WoolPinkShade", (0.82, 0.32, 0.44), 0.96)
    pink_light = make_material("WoolPinkLight", (0.99, 0.62, 0.71), 0.96)
    white = make_material("WoolWhite", (0.98, 0.93, 0.92), 0.95)
    skin = make_material("RamSkin", (0.030, 0.032, 0.040), 0.48)
    skin_light = make_material("RamSkinLight", (0.050, 0.052, 0.062), 0.50)
    skin_dark = make_material("RamSkinDark", (0.012, 0.012, 0.016), 0.42)
    hoof = make_material("RamHoof", (0.020, 0.020, 0.026), 0.36)
    eye = make_material("EyeOrange", (1.0, 0.32, 0.015), 0.28, 0.0, 0.15)
    pupil = make_material("Pupil", (0.012, 0.010, 0.010), 0.18)
    iron = make_material("CrownIron", (0.055, 0.058, 0.070), 0.34, 0.72)
    iron_tip = make_material("CrownTip", (0.38, 0.40, 0.44), 0.28, 0.80)

    parts = []

    # Huge cloud-like wool body.
    parts.append(add_ico("WoolCore", (0.0, 0.0, 0.30), (0.40, 0.36, 0.33), pink, "body", 2))
    for i in range(18):
        angle = math.tau * i / 18.0
        if -2.35 < angle < -0.75:
            continue  # leave a pocket for the face
        center = (math.cos(angle) * 0.335,
                  math.sin(angle) * 0.29,
                  0.28 + 0.075 * math.sin(i * 1.9))
        material = pink_light if i % 4 == 0 else (pink_shade if i % 5 == 0 else pink)
        parts.append(add_ico("WoolPuff", center,
                             (0.145 + 0.025 * (i % 3), 0.145, 0.14),
                             material, "body", 2))
    for i in range(7):
        angle = math.tau * i / 7.0
        parts.append(add_ico("WoolTop",
                             (math.cos(angle) * 0.22, math.sin(angle) * 0.18, 0.50),
                             (0.14, 0.13, 0.11), white if i % 2 else pink_light,
                             "body", 2))
    # A high white curl, like the reference cloud.
    parts.append(add_ico("WoolCurl", (0.0, -0.02, 0.62), (0.16, 0.14, 0.10), white, "body", 2))
    parts.append(add_ico("WoolCurl2", (0.10, -0.06, 0.66), (0.09, 0.08, 0.07), pink_light, "body", 2))

    # The reference face is a long teardrop seen from the side: widest under
    # the crown, narrowing into a blunt muzzle. The eye is a flat almond lying
    # on the side of the face; the nose is just a dark patch at the muzzle end.
    head_x = 0.0
    head_y = -0.44
    head_z = 0.37
    face_tilt = -0.22
    head_parts = []
    head_parts.append(add_tapered_sphere("Face",
                                         (head_x, head_y, head_z),
                                         (0.095, 0.120, 0.165), skin, "head",
                                         32, 24, (face_tilt, 0.0, 0.0),
                                         taper=0.50, exponent=0.85, shear=0.30))
    tilt_matrix = Euler((face_tilt, 0.0, 0.0), "XYZ").to_matrix()
    head_origin = Vector((head_x, head_y, head_z))

    def head_world(local):
        return head_origin + tilt_matrix @ Vector(local)

    for side in (-1.0, 1.0):
        eye_pos = head_world((side * 0.0735, -0.020, 0.020))
        head_parts.append(add_uv_sphere("Eye", tuple(eye_pos),
                                        (0.003, 0.034, 0.022), eye, "head", 22, 16))
        head_parts.append(add_uv_sphere("Pupil",
                                        (eye_pos.x + side * 0.0035, eye_pos.y, eye_pos.z),
                                        (0.0010, 0.0045, 0.018), pupil, "head", 14, 10))
        head_parts.append(add_uv_sphere("EyeGlint",
                                        (eye_pos.x + side * 0.0035,
                                         eye_pos.y - 0.008, eye_pos.z + 0.008),
                                        (0.0015, 0.003, 0.003), white, "head", 10, 6))
        head_parts.append(add_uv_sphere("Eyelid",
                                        (eye_pos.x, eye_pos.y, eye_pos.z + 0.016),
                                        (0.004, 0.035, 0.008), skin, "head", 18, 12))
        mark_pos = head_world((side * 0.0749, 0.015, 0.055))
        head_parts.append(add_uv_sphere("FaceMark", tuple(mark_pos),
                                        (0.0012, 0.030, 0.007), white, "head", 16, 10,
                                        rotation=(face_tilt, 0.0, 0.0)))

    # Iron crown: keep the approved five-spike silhouette, but sit it on the
    # new sloped skull and tilt it slightly with the head.
    crown_center = Vector((head_x, head_y + 0.032, head_z + 0.135))
    crown_parts = []
    crown_parts.append(add_cylinder("CrownBand",
                                    tuple(crown_center),
                                    0.056, 0.012, "Z", iron, "head", 24, 0.002, True))
    crown_spikes = (
        (-0.050, -0.018, 0.15), (-0.026, 0.030, 0.19), (0.016, 0.018, 0.17),
        (0.052, -0.013, 0.13), (0.060, 0.026, 0.10),
    )
    for index, (dx, dy, height) in enumerate(crown_spikes):
        base = (crown_center.x + dx, crown_center.y + dy, crown_center.z + 0.010)
        crown_parts.append(add_cone("CrownSpike",
                                    (base[0], base[1], base[2] + height * 0.5),
                                    0.013, 0.002, height,
                                    iron_tip if index == 2 else iron,
                                    "head", 6, (0.0, 0.0, 0.0)))
    rotate_around(crown_parts, crown_center, Euler((-0.14, 0.0, 0.0), "XYZ"))
    head_parts.extend(crown_parts)
    parts.extend(head_parts)

    # Short black legs and hooves under the cloud.
    for bone, x, y in (("leg.FL", 0.16, -0.15), ("leg.FR", -0.16, -0.15),
                       ("leg.RL", 0.16, 0.16), ("leg.RR", -0.16, 0.16)):
        parts.append(add_cylinder("Leg", (x, y, 0.10), 0.030, 0.20, "Z",
                                  skin, bone, 10, 0.002))
        parts.append(add_ico("Hoof", (x, y, 0.018), (0.045, 0.055, 0.028),
                             hoof, bone, 1))

    # Small wool tail.
    parts.append(add_ico("Tail", (0.0, 0.33, 0.32), (0.10, 0.09, 0.09), pink_light, "tail", 2))

    bpy.ops.object.select_all(action="DESELECT")
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = "PinkSheepMesh"
    mesh.data.name = "PinkSheepMeshData"
    return mesh


def build_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0.0, 0.0, 0.0))
    armature = bpy.context.object
    armature.name = "PinkSheepRig"
    armature.data.name = "PinkSheepArmature"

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
    add_bone("body", (0.0, 0.0, 0.14), (0.0, 0.0, 0.32), "root")
    add_bone("head", (0.0, -0.42, 0.40), (0.0, -0.42, 0.53), "body")
    add_bone("ear.L", (0.20, -0.28, 0.42), (0.29, -0.28, 0.42), "head")
    add_bone("ear.R", (-0.01, -0.28, 0.42), (-0.10, -0.28, 0.42), "head")
    for name, x, y in (("leg.FL", 0.16, -0.15), ("leg.FR", -0.16, -0.15),
                       ("leg.RL", 0.16, 0.16), ("leg.RR", -0.16, 0.16)):
        add_bone(name, (x, y, 0.22), (x, y, 0.02), "body")
    add_bone("tail", (0.0, 0.28, 0.31), (0.0, 0.38, 0.34), "body")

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

    # Idle: breathing cloud, sleepy head sway, ear twitch and tail.
    reset_pose(armature)
    for frame in (1, 13, 25, 37, 49):
        t = (frame - 1) / 48.0 * math.tau
        key_rotation(armature, "body", frame, (0.020 * math.sin(t), 0.0, 0.0))
        key_rotation(armature, "head", frame, (0.025 * math.sin(t + 0.5), 0.0, 0.03 * math.sin(t)))
        key_rotation(armature, "ear.L", frame, (0.0, 0.0, 0.12 * math.sin(t + 1.0)))
        key_rotation(armature, "ear.R", frame, (0.0, 0.0, -0.12 * math.sin(t + 1.0)))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.16 * math.sin(t + 0.8)))
    actions.append(finish_action(armature, "Idle", 1, 49))

    # Walk: tiny legs alternate under the cloud.
    reset_pose(armature)
    for frame in (1, 7, 13, 19, 25):
        t = (frame - 1) / 24.0 * math.tau
        swing = math.sin(t)
        key_rotation(armature, "leg.FL", frame, (0.32 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.FR", frame, (-0.32 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.RL", frame, (-0.32 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.RR", frame, (0.32 * swing, 0.0, 0.0))
        key_rotation(armature, "body", frame, (0.022 * abs(swing), 0.0, 0.0))
        key_rotation(armature, "head", frame, (-0.015 * abs(swing), 0.0, 0.0))
    actions.append(finish_action(armature, "Walk", 1, 25))

    # Attack: lower the crowned head and ram forward.
    reset_pose(armature)
    for frame, amount in ((1, 0.0), (6, -0.10), (11, 0.34), (16, 0.10), (20, 0.0)):
        key_rotation(armature, "body", frame, (0.08 * amount, 0.0, 0.0))
        key_rotation(armature, "head", frame, (0.42 * amount, 0.0, 0.0))
        key_rotation(armature, "ear.L", frame, (0.0, 0.0, 0.20 * amount))
        key_rotation(armature, "ear.R", frame, (0.0, 0.0, -0.20 * amount))
    actions.append(finish_action(armature, "Attack", 1, 21))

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
        background.inputs[0].default_value = (0.045, 0.052, 0.060, 1.0)
        background.inputs[1].default_value = 0.72

    bpy.ops.mesh.primitive_plane_add(size=8.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.object
    floor.name = "PreviewFloor"
    floor.data.materials.append(make_material("PreviewFloor", (0.11, 0.115, 0.12), 0.92))

    bpy.ops.object.camera_add(location=(1.75, -1.45, 0.92))
    camera = bpy.context.object
    camera.name = "PreviewCamera"
    look_at = Vector((0.0, -0.02, 0.34))
    camera.rotation_euler = (look_at - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.lens = 58.0
    scene.camera = camera

    def add_light(name, location, energy, size, color):
        data = bpy.data.lights.new(name, "AREA")
        data.energy = energy
        data.color = color
        data.size = size
        light = bpy.data.objects.new(name, data)
        bpy.context.collection.objects.link(light)
        light.location = location
        light.rotation_euler = (look_at - light.location).to_track_quat("-Z", "Y").to_euler()

    add_light("Key", (2.0, -2.7, 2.5), 420.0, 3.0, (1.0, 0.94, 0.91))
    add_light("Fill", (-2.6, -1.2, 1.6), 210.0, 2.4, (0.68, 0.78, 1.0))
    add_light("Rim", (0.0, 2.3, 2.1), 260.0, 2.2, (1.0, 0.78, 0.58))
    add_light("FaceFill", (0.6, -2.0, 0.8), 85.0, 1.5, (0.86, 0.92, 1.0))

    scene.render.engine = "BLENDER_EEVEE_NEXT"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 640
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = OUT_PREVIEW
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0


def main():
    global OUT_GLB, OUT_BLEND, OUT_PREVIEW, OUT_HEAD
    argv = sys.argv
    argv = argv[argv.index("--") + 1:] if "--" in argv else []
    if not argv:
        raise SystemExit("Usage: blender --background --python make_pink_sheep.py -- <out.glb>")

    OUT_GLB = os.path.abspath(argv[0])
    OUT_BLEND = os.path.splitext(OUT_GLB)[0] + ".blend"
    OUT_PREVIEW = os.path.splitext(OUT_GLB)[0] + "_preview.png"
    OUT_HEAD = os.path.splitext(OUT_GLB)[0] + "_head_preview.png"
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

    scene = bpy.context.scene
    camera = scene.camera
    camera.location = (1.35, -0.95, 0.62)
    camera.rotation_euler = (Vector((0.0, -0.44, 0.37)) - camera.location).to_track_quat(
        "-Z", "Y").to_euler()
    camera.data.lens = 75.0
    scene.render.filepath = OUT_HEAD
    bpy.ops.render.render(write_still=True)

    bpy.ops.wm.save_as_mainfile(filepath=OUT_BLEND)
    print(f"WROTE {OUT_GLB}")
    print(f"WROTE {OUT_PREVIEW}")
    print(f"WROTE {OUT_HEAD}")
    print(f"WROTE {OUT_BLEND}")


if __name__ == "__main__":
    main()
