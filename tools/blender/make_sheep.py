"""Generate an original fat sheep monster with a wizard hat and star staff.

Run with Blender in background:
  blender --background --factory-startup --python tools/blender/make_sheep.py -- <out.glb>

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


def finish_part(obj, material, bone, bevel=0.0):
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
    obj.data.materials.append(material)
    group = obj.vertex_groups.new(name=bone)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    return obj


def add_ico(name, center, scale, material, bone, subdivisions=2, rotation=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=subdivisions, radius=1.0,
                                          location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = scale
    return finish_part(obj, material, bone, 0.0)


def add_box(name, center, size, material, bone, rotation=(0.0, 0.0, 0.0), bevel=0.002):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    obj.scale = size
    return finish_part(obj, material, bone, bevel)


def add_cylinder(name, center, radius, depth, axis, material, bone,
                 vertices=16, bevel=0.002):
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
    return finish_part(obj, material, bone, bevel)


def add_cone(name, center, radius1, radius2, depth, material, bone,
             vertices=20, rotation=(0.0, 0.0, 0.0), bevel=0.002):
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=radius1,
                                    radius2=radius2, depth=depth,
                                    location=center, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finish_part(obj, material, bone, bevel)


def smooth_shade(obj):
    for polygon in obj.data.polygons:
        polygon.use_smooth = True
    return obj


def rotate_around(objects, pivot, rotation):
    matrix = (Matrix.Translation(pivot) @ rotation.to_matrix().to_4x4() @
              Matrix.Translation(-pivot))
    for obj in objects:
        obj.matrix_world = matrix @ obj.matrix_world
    bpy.context.view_layer.update()


def add_floppy_crown(name, base_center, base_radius, height, bend_x, bend_y,
                     material, bone, rings=8, segments=24):
    vertices = []
    for ring in range(rings + 1):
        t = ring / rings
        center = Vector(base_center) + Vector((bend_x * t * t,
                                               bend_y * t * t,
                                               height * t))
        radius = base_radius * (1.0 - t) ** 0.90 + 0.006
        for segment in range(segments):
            angle = math.tau * segment / segments
            vertices.append((center.x + math.cos(angle) * radius,
                             center.y + math.sin(angle) * radius,
                             center.z))
    faces = []
    for ring in range(rings):
        for segment in range(segments):
            current = ring * segments + segment
            nxt = ring * segments + (segment + 1) % segments
            upper = (ring + 1) * segments + (segment + 1) % segments
            upper_current = (ring + 1) * segments + segment
            faces.append((current, nxt, upper, upper_current))
    bottom_center = len(vertices)
    vertices.append((base_center[0], base_center[1], base_center[2]))
    for segment in range(segments):
        faces.append((bottom_center, (segment + 1) % segments, segment))
    top = Vector(base_center) + Vector((bend_x, bend_y, height))
    top_center = len(vertices)
    vertices.append((top.x, top.y, top.z))
    last_ring = rings * segments
    for segment in range(segments):
        faces.append((top_center, last_ring + segment,
                      last_ring + (segment + 1) % segments))

    mesh = bpy.data.meshes.new(name + "Mesh")
    mesh.from_pydata(vertices, [], faces)
    mesh.validate()
    mesh.update()
    for polygon in mesh.polygons:
        polygon.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    return finish_part(obj, material, bone, 0.0)


def add_rod(name, start, end, radius, material, bone, vertices=10):
    start = Vector(start)
    end = Vector(end)
    direction = end - start
    length = direction.length
    quat = direction.to_track_quat("Z", "Y")
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius,
                                        depth=length,
                                        location=(start + end) * 0.5,
                                        rotation=quat.to_euler())
    obj = bpy.context.object
    obj.name = name
    return finish_part(obj, material, bone, 0.001)


def add_star(name, center, radius, thickness, direction, material, bone):
    direction = Vector(direction).normalized()
    quat = direction.to_track_quat("Z", "Y")
    points = []
    for i in range(10):
        r = radius if i % 2 == 0 else radius * 0.42
        angle = math.pi / 2.0 + math.pi * i / 5.0
        points.append((math.cos(angle) * r, math.sin(angle) * r))
    vertices = []
    for x, y in points:
        vertices.append((x, y, thickness * 0.5))
    for x, y in points:
        vertices.append((x, y, -thickness * 0.5))
    front_center = len(vertices)
    vertices.append((0.0, 0.0, thickness * 0.5))
    back_center = len(vertices)
    vertices.append((0.0, 0.0, -thickness * 0.5))

    faces = []
    for i in range(10):
        nxt = (i + 1) % 10
        faces.append((front_center, i, nxt))
        faces.append((back_center, 10 + nxt, 10 + i))
        faces.append((i, 10 + i, 10 + nxt, nxt))

    mesh = bpy.data.meshes.new(name + "Mesh")
    mesh.from_pydata(vertices, [], faces)
    mesh.validate()
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = center
    obj.rotation_euler = quat.to_euler()
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    return finish_part(obj, material, bone, 0.0)


def build_mesh():
    wool = make_material("Wool", (0.91, 0.89, 0.83), 0.95)
    wool_shade = make_material("WoolShade", (0.80, 0.78, 0.71), 0.95)
    skin = make_material("SheepSkin", (0.018, 0.018, 0.023), 0.48)
    hoof = make_material("SheepHoof", (0.025, 0.025, 0.028), 0.38)
    eye_white = make_material("EyeWhite", (0.95, 0.94, 0.88), 0.35)
    pupil = make_material("Pupil", (0.015, 0.012, 0.012), 0.18)
    hat_red = make_material("HatRed", (0.34, 0.005, 0.009), 0.92)
    hat_dark = make_material("HatBand", (0.12, 0.008, 0.012), 0.94)
    staff_black = make_material("StaffBlack", (0.010, 0.010, 0.014), 0.42)
    star_red = make_material("StarRed", (0.62, 0.002, 0.008), 0.30, 0.10, 0.35)

    hat_shader = hat_red.node_tree.nodes.get("Principled BSDF")
    if hat_shader is not None:
        sheen = hat_shader.inputs.get("Sheen Weight")
        if sheen is not None:
            sheen.default_value = 0.70
        sheen_rough = hat_shader.inputs.get("Sheen Roughness")
        if sheen_rough is not None:
            sheen_rough.default_value = 0.80
        sheen_tint = hat_shader.inputs.get("Sheen Tint")
        if sheen_tint is not None:
            sheen_tint.default_value = (1.0, 0.35, 0.35, 1.0)
        specular = hat_shader.inputs.get("Specular IOR Level")
        if specular is not None:
            specular.default_value = 0.22

    parts = []

    # Fat, round wool body.
    parts.append(add_ico("WoolBody", (0.0, 0.0, 0.30), (0.30, 0.30, 0.27), wool, "body", 2))
    for i in range(12):
        angle = math.tau * i / 12.0
        if -2.35 < angle < -0.80:
            continue  # keep the face clear
        center = (math.cos(angle) * 0.235,
                  math.sin(angle) * 0.215,
                  0.28 + 0.06 * math.sin(i * 1.7))
        material = wool if i % 3 else wool_shade
        parts.append(add_ico("WoolPuff", center,
                             (0.12 + 0.02 * (i % 3), 0.12, 0.12), material, "body", 2))
    for i in range(5):
        angle = math.tau * i / 5.0
        parts.append(add_ico("WoolTop",
                             (math.cos(angle) * 0.16, math.sin(angle) * 0.14, 0.48),
                             (0.12, 0.11, 0.10), wool if i % 2 else wool_shade, "body", 2))
    # Fluffy collar around the face.
    for side in (-1.0, 1.0):
        parts.append(add_ico("WoolCheek", (side * 0.17, -0.22, 0.40),
                             (0.11, 0.09, 0.11), wool, "body", 2))
    parts.append(add_ico("WoolForehead", (0.0, -0.22, 0.49),
                         (0.16, 0.08, 0.07), wool, "body", 2))

    # Black exposed face and muzzle.
    parts.append(add_ico("Face", (0.0, -0.31, 0.37), (0.155, 0.13, 0.145), skin, "head", 2))
    parts.append(add_ico("Muzzle", (0.0, -0.405, 0.335), (0.085, 0.065, 0.060), skin, "head", 2))
    for side in (-1.0, 1.0):
        parts.append(add_ico("EyeWhite", (side * 0.062, -0.415, 0.405),
                             (0.034, 0.018, 0.040), eye_white, "head", 1))
        parts.append(add_ico("Pupil", (side * 0.060, -0.432, 0.407),
                             (0.016, 0.008, 0.020), pupil, "head", 1))
    # Mouth grip where the staff sits.
    parts.append(add_ico("Mouth", (0.0, -0.435, 0.315), (0.045, 0.018, 0.022), hoof, "head", 1))

    # Black ears.
    for side, bone in ((-1.0, "ear.R"), (1.0, "ear.L")):
        parts.append(add_ico("Ear", (side * 0.19, -0.285, 0.44),
                             (0.105, 0.035, 0.050), skin, bone, 1,
                             rotation=(0.0, side * 0.28, 0.0)))

    # Black legs and hooves.
    for bone, x, y in (("leg.FL", 0.17, -0.18), ("leg.FR", -0.17, -0.18),
                       ("leg.RL", 0.17, 0.18), ("leg.RR", -0.17, 0.18)):
        parts.append(add_cylinder("Leg", (x, y, 0.13), 0.045, 0.24, "Z", skin, bone, 12, 0.002))
        parts.append(add_ico("Hoof", (x, y, 0.025), (0.060, 0.070, 0.035), hoof, bone, 1))

    # Wool tail.
    parts.append(add_ico("Tail", (0.0, 0.315, 0.31), (0.10, 0.09, 0.09), wool, "tail", 2))

    # Soft floppy wizard hat, pushed forward and cocked a little.
    brim = add_cylinder("HatBrim", (0.0, -0.31, 0.500), 0.180, 0.014, "Z",
                        hat_dark, "head", 32, 0.003)
    smooth_shade(brim)
    band = add_cylinder("HatBand", (0.0, -0.31, 0.523), 0.140, 0.034, "Z",
                        hat_red, "head", 28, 0.002)
    smooth_shade(band)
    crown = add_floppy_crown("HatCrown", (0.0, -0.31, 0.532), 0.135, 0.175,
                             0.028, 0.060, hat_red, "head")
    hat_parts = [brim, band, crown]
    # Wool tufts push up around the brim so the hat looks nestled, not floating.
    for side in (-1.0, 1.0):
        hat_parts.append(add_ico("HatWoolSide", (side * 0.13, -0.27, 0.495),
                                 (0.080, 0.070, 0.060), wool, "head", 2))
    hat_parts.append(add_ico("HatWoolBack", (0.0, -0.16, 0.505),
                             (0.095, 0.075, 0.060), wool, "head", 2))
    rotate_around(hat_parts, Vector((0.0, -0.31, 0.52)),
                  Euler((math.radians(-3.0), math.radians(7.0), 0.0), "XYZ"))
    parts.extend(hat_parts)

    # Staff: black rod with a red five-pointed star, held in the mouth.
    mouth = Vector((0.0, -0.44, 0.325))
    staff_tip = Vector((0.48, -0.72, 0.42))
    parts.append(add_rod("Staff", mouth, staff_tip, 0.014, staff_black, "head", 10))
    parts.append(add_star("StaffStar", staff_tip, 0.075, 0.020,
                          staff_tip - mouth, star_red, "head"))

    bpy.ops.object.select_all(action="DESELECT")
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    mesh = bpy.context.object
    mesh.name = "SheepMesh"
    mesh.data.name = "SheepMeshData"
    return mesh


def build_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0.0, 0.0, 0.0))
    armature = bpy.context.object
    armature.name = "SheepRig"
    armature.data.name = "SheepArmature"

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
    add_bone("body", (0.0, 0.0, 0.16), (0.0, 0.0, 0.32), "root")
    add_bone("head", (0.0, -0.10, 0.42), (0.0, -0.10, 0.56), "body")
    add_bone("ear.L", (0.11, -0.28, 0.45), (0.24, -0.28, 0.45), "head")
    add_bone("ear.R", (-0.11, -0.28, 0.45), (-0.24, -0.28, 0.45), "head")
    for name, x, y in (("leg.FL", 0.17, -0.18), ("leg.FR", -0.17, -0.18),
                       ("leg.RL", 0.17, 0.18), ("leg.RR", -0.17, 0.18)):
        add_bone(name, (x, y, 0.25), (x, y, 0.02), "body")
    add_bone("tail", (0.0, 0.27, 0.31), (0.0, 0.37, 0.34), "body")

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

    # Idle: wool breathing, head/ear twitch and tail wag.
    reset_pose(armature)
    for frame in (1, 13, 25, 37, 49):
        t = (frame - 1) / 48.0 * math.tau
        key_rotation(armature, "body", frame, (0.018 * math.sin(t), 0.0, 0.0))
        key_rotation(armature, "head", frame, (0.020 * math.sin(t + 0.4), 0.0, 0.0))
        key_rotation(armature, "ear.L", frame, (0.0, 0.0, 0.10 * math.sin(t + 1.1)))
        key_rotation(armature, "ear.R", frame, (0.0, 0.0, -0.10 * math.sin(t + 1.1)))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.18 * math.sin(t + 0.8)))
    actions.append(finish_action(armature, "Idle", 1, 49))

    # Walk: four legs alternate, body and staff bob with the head.
    reset_pose(armature)
    for frame in (1, 7, 13, 19, 25):
        t = (frame - 1) / 24.0 * math.tau
        swing = math.sin(t)
        key_rotation(armature, "leg.FL", frame, (0.38 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.FR", frame, (-0.38 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.RL", frame, (-0.38 * swing, 0.0, 0.0))
        key_rotation(armature, "leg.RR", frame, (0.38 * swing, 0.0, 0.0))
        key_rotation(armature, "body", frame, (0.025 * abs(swing), 0.0, 0.0))
        key_rotation(armature, "head", frame, (-0.018 * abs(swing), 0.0, 0.0))
        key_rotation(armature, "tail", frame, (0.0, 0.0, 0.20 * swing))
    actions.append(finish_action(armature, "Walk", 1, 25))

    # Attack: head and staff lunge forward.
    reset_pose(armature)
    for frame, amount in ((1, 0.0), (6, -0.10), (11, 0.30), (16, 0.10), (20, 0.0)):
        key_rotation(armature, "body", frame, (0.10 * amount, 0.0, 0.0))
        key_rotation(armature, "head", frame, (0.45 * amount, 0.0, 0.0))
        key_rotation(armature, "ear.L", frame, (0.0, 0.0, 0.18 * amount))
        key_rotation(armature, "ear.R", frame, (0.0, 0.0, -0.18 * amount))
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
        background.inputs[0].default_value = (0.032, 0.038, 0.045, 1.0)
        background.inputs[1].default_value = 0.7

    bpy.ops.mesh.primitive_plane_add(size=8.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.object
    floor.name = "PreviewFloor"
    floor.data.materials.append(make_material("PreviewFloor", (0.09, 0.095, 0.10), 0.92))

    bpy.ops.object.camera_add(location=(1.35, -1.85, 0.92))
    camera = bpy.context.object
    camera.name = "PreviewCamera"
    look_at = Vector((0.0, 0.0, 0.37))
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

    add_light("Key", (2.0, -2.7, 2.5), 300.0, 3.0, (1.0, 0.96, 0.91))
    add_light("Fill", (-2.5, -1.2, 1.5), 170.0, 2.6, (0.64, 0.75, 1.0))
    add_light("Rim", (0.0, 2.3, 2.1), 230.0, 2.3, (1.0, 0.78, 0.58))

    scene.render.engine = "BLENDER_EEVEE_NEXT"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 640
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = OUT_PREVIEW
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = -0.18


def main():
    global OUT_GLB, OUT_BLEND, OUT_PREVIEW
    argv = sys.argv
    argv = argv[argv.index("--") + 1:] if "--" in argv else []
    if not argv:
        raise SystemExit("Usage: blender --background --python make_sheep.py -- <out.glb>")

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
