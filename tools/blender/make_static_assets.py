"""Generate all 8 low-poly hard-surface static PBR glTF (.glb) assets for Step 6B.

Conventions (matching tools/blender/make_monster.py):
  - 1 tile = 1.0 world unit
  - Origin at bottom center (Y = 0.0)
  - +Y up, +Z forward for directional towers

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_static_assets.py -- assets/models

Standalone fallback (when bpy is not installed on the current machine):
  python tools/blender/make_static_assets.py -- assets/models
"""

from dataclasses import dataclass, field
import json
import math
import os
import struct
import sys

try:
    import bpy  # type: ignore
    HAS_BPY = True
except ImportError:
    HAS_BPY = False


@dataclass
class MatSpec:
    name: str
    base_color: tuple
    metallic: float = 0.1
    roughness: float = 0.7
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0


@dataclass
class PartSpec:
    kind: str  # "box" or "cylinder"
    center: tuple  # (x, y, z) in game Y-up, +Z-forward coordinates
    size: tuple    # box: (sx, sy, sz); cylinder: (radius_x, height, radius_z)
    material: str
    rotation: tuple = (0.0, 0.0, 0.0)  # Euler XYZ in radians (game Y-up)
    segments: int = 8
    top_scale: float = 1.0


def _rot_matrix(rx: float, ry: float, rz: float):
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
    # Rz * Ry * Rx
    return (
        (cy * cz, cz * sx * sy - cx * sz, cx * cz * sy + sx * sz),
        (cy * sz, cx * cz + sx * sy * sz, cx * sy * sz - cz * sx),
        (-sy, cy * sx, cx * cy),
    )


def _mul_mat_vec(m, v):
    return (
        m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
        m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
        m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2],
    )


def _normalize(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < 1e-8:
        return (0.0, 1.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


def _cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _build_box_geometry(part: PartSpec):
    hx, hy, hz = part.size[0] * 0.5, part.size[1] * 0.5, part.size[2] * 0.5
    ts = part.top_scale
    # 6 faces with outward CCW winding, flat normals, and valid [0,1] UVs
    faces = [
        # +Z front
        ((-hx, -hy, hz), (hx, -hy, hz), (hx * ts, hy, hz * ts), (-hx * ts, hy, hz * ts)),
        # -Z back
        ((hx, -hy, -hz), (-hx, -hy, -hz), (-hx * ts, hy, -hz * ts), (hx * ts, hy, -hz * ts)),
        # +X right
        ((hx, -hy, hz), (hx, -hy, -hz), (hx * ts, hy, -hz * ts), (hx * ts, hy, hz * ts)),
        # -X left
        ((-hx, -hy, -hz), (-hx, -hy, hz), (-hx * ts, hy, hz * ts), (-hx * ts, hy, -hz * ts)),
        # +Y top
        ((-hx * ts, hy, hz * ts), (hx * ts, hy, hz * ts), (hx * ts, hy, -hz * ts), (-hx * ts, hy, -hz * ts)),
        # -Y bottom
        ((-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)),
    ]
    rm = _rot_matrix(*part.rotation)
    verts, norms, uvs, indices = [], [], [], []
    for quad in faces:
        pts = [_add(part.center, _mul_mat_vec(rm, p)) for p in quad]
        n = _normalize(_cross(_sub(pts[1], pts[0]), _sub(pts[2], pts[0])))
        base = len(verts)
        verts.extend(pts)
        norms.extend([n, n, n, n])
        uvs.extend([(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)])
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return verts, norms, uvs, indices


def _build_cylinder_geometry(part: PartSpec):
    rx, h, rz = part.size
    hy = h * 0.5
    ts = part.top_scale
    segs = max(3, part.segments)
    rm = _rot_matrix(*part.rotation)
    verts, norms, uvs, indices = [], [], [], []

    ring_b = []
    ring_t = []
    for i in range(segs):
        a = (2.0 * math.pi * i) / segs + math.pi / segs
        ca, sa = math.cos(a), math.sin(a)
        ring_b.append((rx * ca, -hy, rz * sa))
        ring_t.append((rx * ts * ca, hy, rz * ts * sa))

    # Sides (faceted hard-surface normals)
    for i in range(segs):
        j = (i + 1) % segs
        q = (ring_b[i], ring_b[j], ring_t[j], ring_t[i])
        pts = [_add(part.center, _mul_mat_vec(rm, p)) for p in q]
        n = _normalize(_cross(_sub(pts[1], pts[0]), _sub(pts[2], pts[0])))
        base = len(verts)
        u0, u1 = i / segs, (i + 1) / segs
        verts.extend(pts)
        norms.extend([n, n, n, n])
        uvs.extend([(u0, 0.0), (u1, 0.0), (u1, 1.0), (u0, 1.0)])
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    # Top cap
    top_center = _add(part.center, _mul_mat_vec(rm, (0.0, hy, 0.0)))
    top_n = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))
    base = len(verts)
    verts.append(top_center)
    norms.append(top_n)
    uvs.append((0.5, 0.5))
    for i in range(segs):
        p = _add(part.center, _mul_mat_vec(rm, ring_t[i]))
        a = (2.0 * math.pi * i) / segs
        verts.append(p)
        norms.append(top_n)
        uvs.append((0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a)))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + j, base + 1 + i])

    # Bottom cap
    bot_center = _add(part.center, _mul_mat_vec(rm, (0.0, -hy, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_center)
    norms.append(bot_n)
    uvs.append((0.5, 0.5))
    for i in range(segs):
        p = _add(part.center, _mul_mat_vec(rm, ring_b[i]))
        a = (2.0 * math.pi * i) / segs
        verts.append(p)
        norms.append(bot_n)
        uvs.append((0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a)))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _export_glb_standalone(path: str, materials: list, parts: list):
    mat_index = {m.name: idx for idx, m in enumerate(materials)}
    buckets = {m.name: ([], [], [], []) for m in materials}
    for part in parts:
        if part.kind == "box":
            v, n, uv, ind = _build_box_geometry(part)
        else:
            v, n, uv, ind = _build_cylinder_geometry(part)
        bv, bn, buv, bi = buckets[part.material]
        offset = len(bv)
        bv.extend(v)
        bn.extend(n)
        buv.extend(uv)
        bi.extend([i + offset for i in ind])

    bin_chunks = bytearray()
    buffer_views = []
    accessors = []
    primitives = []

    def append_bytes(data: bytes, target: int):
        while len(bin_chunks) % 4 != 0:
            bin_chunks.append(0)
        offset = len(bin_chunks)
        bin_chunks.extend(data)
        bv_idx = len(buffer_views)
        buffer_views.append({
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(data),
            "target": target,
        })
        return bv_idx

    for m in materials:
        bv, bn, buv, bi = buckets[m.name]
        if not bi:
            continue
        pos_bytes = b"".join(struct.pack("<3f", *p) for p in bv)
        norm_bytes = b"".join(struct.pack("<3f", *n) for n in bn)
        uv_bytes = b"".join(struct.pack("<2f", *t) for t in buv)
        idx_bytes = b"".join(struct.pack("<I", i) for i in bi)

        pos_bv = append_bytes(pos_bytes, 34962)
        norm_bv = append_bytes(norm_bytes, 34962)
        uv_bv = append_bytes(uv_bytes, 34962)
        idx_bv = append_bytes(idx_bytes, 34963)

        min_p = [min(p[c] for p in bv) for c in range(3)]
        max_p = [max(p[c] for p in bv) for c in range(3)]

        pos_acc = len(accessors)
        accessors.append({
            "bufferView": pos_bv,
            "componentType": 5126,
            "count": len(bv),
            "type": "VEC3",
            "min": min_p,
            "max": max_p,
        })
        norm_acc = len(accessors)
        accessors.append({
            "bufferView": norm_bv,
            "componentType": 5126,
            "count": len(bn),
            "type": "VEC3",
        })
        uv_acc = len(accessors)
        accessors.append({
            "bufferView": uv_bv,
            "componentType": 5126,
            "count": len(buv),
            "type": "VEC2",
        })
        idx_acc = len(accessors)
        accessors.append({
            "bufferView": idx_bv,
            "componentType": 5125,
            "count": len(bi),
            "type": "SCALAR",
        })

        primitives.append({
            "attributes": {
                "POSITION": pos_acc,
                "NORMAL": norm_acc,
                "TEXCOORD_0": uv_acc,
            },
            "indices": idx_acc,
            "material": mat_index[m.name],
        })

    while len(bin_chunks) % 4 != 0:
        bin_chunks.append(0)

    gltf_materials = []
    uses_emissive_strength = False
    for m in materials:
        entry = {
            "name": m.name,
            "pbrMetallicRoughness": {
                "baseColorFactor": [m.base_color[0], m.base_color[1], m.base_color[2], 1.0],
                "metallicFactor": m.metallic,
                "roughnessFactor": m.roughness,
            },
        }
        if m.emission_strength > 0.0:
            entry["emissiveFactor"] = [m.emission[0], m.emission[1], m.emission[2]]
            if m.emission_strength > 1.0:
                entry["extensions"] = {
                    "KHR_materials_emissive_strength": {
                        "emissiveStrength": m.emission_strength
                    }
                }
                uses_emissive_strength = True
        gltf_materials.append(entry)

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/blender/make_static_assets.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": os.path.splitext(os.path.basename(path))[0], "mesh": 0}],
        "meshes": [{"name": "Mesh", "primitives": primitives}],
        "materials": gltf_materials,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_chunks)}],
    }
    if uses_emissive_strength:
        gltf["extensionsUsed"] = ["KHR_materials_emissive_strength"]

    json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_length = 12 + 8 + len(json_bytes) + 8 + len(bin_chunks)
    header = struct.pack("<III", 0x46546C67, 2, total_length)
    json_chunk = struct.pack("<II", len(json_bytes), 0x4E4F534A) + json_bytes
    bin_chunk = struct.pack("<II", len(bin_chunks), 0x004E4942) + bytes(bin_chunks)

    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.write(header)
        f.write(json_chunk)
        f.write(bin_chunk)


def _export_glb_blender(path: str, materials: list, parts: list):
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for col in (bpy.data.meshes, bpy.data.materials):
        for item in list(col):
            if item.users == 0:
                col.remove(item)

    bpy_mats = {}
    for m in materials:
        mat = bpy.data.materials.new(m.name)
        mat.use_nodes = True
        shader = mat.node_tree.nodes.get("Principled BSDF")
        if shader is not None:
            shader.inputs["Base Color"].default_value = (*m.base_color, 1.0)
            shader.inputs["Metallic"].default_value = m.metallic
            shader.inputs["Roughness"].default_value = m.roughness
            if m.emission_strength > 0.0:
                shader.inputs["Emission Color"].default_value = (*m.emission, 1.0)
                shader.inputs["Emission Strength"].default_value = m.emission_strength
        bpy_mats[m.name] = mat

    # Convert game Y-up/+Z-forward to Blender Z-up/-Y-forward (x' = x, y' = -z, z' = y)
    created = []
    for idx, part in enumerate(parts):
        if part.kind == "box":
            v, _, uv, ind = _build_box_geometry(part)
        else:
            v, _, uv, ind = _build_cylinder_geometry(part)
        mesh = bpy.data.meshes.new(f"part_{idx}")
        bl_verts = [(p[0], -p[2], p[1]) for p in v]
        faces = [(ind[i], ind[i + 1], ind[i + 2]) for i in range(0, len(ind), 3)]
        mesh.from_pydata(bl_verts, [], faces)
        uv_layer = mesh.uv_layers.new(name="UVMap")
        for poly in mesh.polygons:
            for loop_idx in poly.loop_indices:
                vi = mesh.loops[loop_idx].vertex_index
                uv_layer.data[loop_idx].uv = uv[vi]
        mesh.materials.append(bpy_mats[part.material])
        obj = bpy.data.objects.new(f"part_{idx}", mesh)
        bpy.context.collection.objects.link(obj)
        created.append(obj)

    bpy.ops.object.select_all(action="DESELECT")
    for obj in created:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = created[0]
    bpy.ops.object.join()

    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=os.path.abspath(path),
        export_format="GLB",
        export_yup=True,
        export_texcoords=True,
        export_normals=True,
        export_tangents=True,
        export_materials="EXPORT",
    )


def build_tower_linear():
    mats = [
        MatSpec("ArmorBlue", (0.19, 0.48, 0.78), metallic=0.18, roughness=0.60),
        MatSpec("ChassisMetal", (0.28, 0.33, 0.39), metallic=0.88, roughness=0.28),
        MatSpec("GlowBlue", (0.30, 0.85, 1.00), metallic=0.10, roughness=0.22,
                emission=(0.24, 0.82, 1.00), emission_strength=3.2),
    ]
    parts = [
        # Heavy armored octagonal base (Y=0..0.18)
        PartSpec("cylinder", (0.0, 0.09, 0.0), (0.38, 0.18, 0.38), "ChassisMetal", segments=8, top_scale=0.86),
        PartSpec("box", (0.0, 0.19, 0.0), (0.52, 0.12, 0.52), "ArmorBlue", top_scale=0.90),
        # Corner stabilizer feet touching Y=0
        PartSpec("box", (-0.28, 0.06, 0.24), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("box", (0.28, 0.06, 0.24), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("box", (-0.28, 0.06, -0.24), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("box", (0.28, 0.06, -0.24), (0.14, 0.12, 0.14), "ChassisMetal"),
        # Turret body & shoulder shields (Y=0.25..0.64)
        PartSpec("box", (0.0, 0.44, -0.04), (0.40, 0.34, 0.44), "ArmorBlue", top_scale=0.88),
        PartSpec("box", (-0.24, 0.45, -0.02), (0.10, 0.28, 0.38), "ChassisMetal"),
        PartSpec("box", (0.24, 0.45, -0.02), (0.10, 0.28, 0.38), "ChassisMetal"),
        PartSpec("box", (0.0, 0.65, -0.08), (0.26, 0.10, 0.28), "ChassisMetal", top_scale=0.82),
        # Twin heavy railgun barrels pointing strictly +Z
        PartSpec("box", (-0.10, 0.48, 0.24), (0.08, 0.10, 0.42), "ChassisMetal"),
        PartSpec("box", (0.10, 0.48, 0.24), (0.08, 0.10, 0.42), "ChassisMetal"),
        PartSpec("box", (0.0, 0.48, 0.42), (0.28, 0.12, 0.07), "ArmorBlue"),
        # Emissive energy rail & muzzle core
        PartSpec("box", (0.0, 0.48, 0.26), (0.07, 0.055, 0.36), "GlowBlue"),
        PartSpec("box", (0.0, 0.63, 0.12), (0.16, 0.055, 0.08), "GlowBlue"),
        PartSpec("box", (-0.10, 0.48, 0.46), (0.05, 0.05, 0.04), "GlowBlue"),
        PartSpec("box", (0.10, 0.48, 0.46), (0.05, 0.05, 0.04), "GlowBlue"),
    ]
    return mats, parts


def build_tower_fan():
    mats = [
        MatSpec("ArmorOrange", (0.86, 0.46, 0.16), metallic=0.18, roughness=0.56),
        MatSpec("FrameSteel", (0.30, 0.32, 0.36), metallic=0.88, roughness=0.26),
        MatSpec("GlowAmber", (1.00, 0.68, 0.22), metallic=0.10, roughness=0.20,
                emission=(1.00, 0.56, 0.14), emission_strength=3.4),
    ]
    parts = [
        # High-ground lightweight tripod/quad pedestal (Y=0..0.24)
        PartSpec("cylinder", (0.0, 0.06, 0.0), (0.34, 0.12, 0.34), "FrameSteel", segments=6, top_scale=0.85),
        PartSpec("cylinder", (0.0, 0.22, 0.0), (0.22, 0.22, 0.22), "ArmorOrange", segments=6, top_scale=0.80),
        # Central reactor turret
        PartSpec("box", (0.0, 0.44, -0.06), (0.42, 0.24, 0.34), "ArmorOrange", top_scale=0.88),
        PartSpec("cylinder", (0.0, 0.60, -0.06), (0.14, 0.12, 0.14), "GlowAmber", segments=8),
        # Wide fan-shaped 3-barrel emitter array pointing +Z
        PartSpec("box", (0.0, 0.46, 0.14), (0.58, 0.14, 0.14), "FrameSteel"),
        # Center barrel (+Z)
        PartSpec("box", (0.0, 0.47, 0.28), (0.11, 0.11, 0.26), "FrameSteel"),
        PartSpec("box", (0.0, 0.47, 0.42), (0.08, 0.08, 0.05), "GlowAmber"),
        # Left splayed barrel (-28 deg)
        PartSpec("box", (-0.24, 0.47, 0.25), (0.10, 0.10, 0.24), "FrameSteel", rotation=(0.0, -0.46, 0.0)),
        PartSpec("box", (-0.31, 0.47, 0.36), (0.07, 0.07, 0.05), "GlowAmber", rotation=(0.0, -0.46, 0.0)),
        # Right splayed barrel (+28 deg)
        PartSpec("box", (0.24, 0.47, 0.25), (0.10, 0.10, 0.24), "FrameSteel", rotation=(0.0, 0.46, 0.0)),
        PartSpec("box", (0.31, 0.47, 0.36), (0.07, 0.07, 0.05), "GlowAmber", rotation=(0.0, 0.46, 0.0)),
        # Side armor fins
        PartSpec("box", (-0.27, 0.44, -0.04), (0.08, 0.20, 0.28), "ArmorOrange"),
        PartSpec("box", (0.27, 0.44, -0.04), (0.08, 0.20, 0.28), "ArmorOrange"),
    ]
    return mats, parts


def build_tower_pusher():
    mats = [
        MatSpec("ArmorCrimson", (0.78, 0.24, 0.20), metallic=0.16, roughness=0.60),
        MatSpec("HydraulicMetal", (0.32, 0.35, 0.40), metallic=0.88, roughness=0.28),
        MatSpec("HazardGlow", (1.00, 0.82, 0.24), metallic=0.10, roughness=0.22,
                emission=(1.00, 0.74, 0.16), emission_strength=3.0),
    ]
    parts = [
        # Heavy wide hydraulic chassis (Y=0..0.28)
        PartSpec("box", (0.0, 0.09, -0.02), (0.64, 0.18, 0.60), "HydraulicMetal", top_scale=0.94),
        PartSpec("box", (0.0, 0.30, -0.10), (0.50, 0.28, 0.42), "ArmorCrimson", top_scale=0.88),
        # Rear hydraulic accumulator cylinders
        PartSpec("cylinder", (-0.16, 0.46, -0.22), (0.08, 0.22, 0.08), "HydraulicMetal", segments=8),
        PartSpec("cylinder", (0.16, 0.46, -0.22), (0.08, 0.22, 0.08), "HydraulicMetal", segments=8),
        # Twin hydraulic piston rods pushing toward +Z
        PartSpec("box", (-0.16, 0.32, 0.16), (0.08, 0.08, 0.26), "HydraulicMetal"),
        PartSpec("box", (0.16, 0.32, 0.16), (0.08, 0.08, 0.26), "HydraulicMetal"),
        # Wide heavy ramming push-plate facing +Z
        PartSpec("box", (0.0, 0.33, 0.32), (0.66, 0.42, 0.11), "ArmorCrimson"),
        PartSpec("box", (0.0, 0.33, 0.39), (0.58, 0.30, 0.04), "HydraulicMetal"),
        # Warning emissive light bars on push plate & top beacon
        PartSpec("box", (-0.22, 0.44, 0.415), (0.14, 0.055, 0.03), "HazardGlow"),
        PartSpec("box", (0.22, 0.44, 0.415), (0.14, 0.055, 0.03), "HazardGlow"),
        PartSpec("box", (0.0, 0.50, -0.05), (0.18, 0.08, 0.10), "HazardGlow"),
    ]
    return mats, parts


def build_tower_puller():
    mats = [
        MatSpec("ArmorViolet", (0.48, 0.30, 0.76), metallic=0.20, roughness=0.58),
        MatSpec("WinchMetal", (0.28, 0.32, 0.38), metallic=0.88, roughness=0.25),
        MatSpec("CoilGlow", (0.64, 0.44, 1.00), metallic=0.10, roughness=0.20,
                emission=(0.56, 0.36, 1.00), emission_strength=3.4),
    ]
    parts = [
        # Compact anchored base (Y=0..0.18)
        PartSpec("cylinder", (0.0, 0.09, 0.0), (0.36, 0.18, 0.36), "WinchMetal", segments=8, top_scale=0.88),
        # Armored winch housing
        PartSpec("box", (0.0, 0.34, -0.06), (0.44, 0.34, 0.42), "ArmorViolet", top_scale=0.90),
        # Top cable winch drum (horizontal cylinder along X)
        PartSpec("cylinder", (0.0, 0.56, -0.08), (0.11, 0.34, 0.11), "WinchMetal",
                 rotation=(0.0, 0.0, math.pi * 0.5), segments=10),
        # Emissive induction coil rings around winch & front
        PartSpec("cylinder", (0.0, 0.56, -0.08), (0.125, 0.06, 0.125), "CoilGlow",
                 rotation=(0.0, 0.0, math.pi * 0.5), segments=10),
        PartSpec("box", (0.0, 0.36, 0.18), (0.22, 0.16, 0.10), "CoilGlow"),
        # Electromagnetic claw / grapple forks pointing +Z
        PartSpec("box", (-0.17, 0.36, 0.28), (0.08, 0.12, 0.28), "WinchMetal", rotation=(0.0, 0.18, 0.0)),
        PartSpec("box", (0.17, 0.36, 0.28), (0.08, 0.12, 0.28), "WinchMetal", rotation=(0.0, -0.18, 0.0)),
        PartSpec("box", (-0.12, 0.36, 0.41), (0.05, 0.07, 0.08), "CoilGlow", rotation=(0.0, -0.45, 0.0)),
        PartSpec("box", (0.12, 0.36, 0.41), (0.05, 0.07, 0.08), "CoilGlow", rotation=(0.0, 0.45, 0.0)),
    ]
    return mats, parts


def build_route_box():
    mats = [
        MatSpec("CrateBody", (0.22, 0.46, 0.45), metallic=0.08, roughness=0.78),
        MatSpec("FrameMetal", (0.30, 0.34, 0.38), metallic=0.84, roughness=0.32),
        MatSpec("HazardTrim", (0.82, 0.72, 0.34), metallic=0.14, roughness=0.62),
    ]
    parts = [
        # Main matte crate body (Y=0..0.50)
        PartSpec("box", (0.0, 0.25, 0.0), (0.72, 0.50, 0.72), "CrateBody"),
        # Metallic corner posts
        PartSpec("box", (-0.34, 0.26, -0.34), (0.10, 0.52, 0.10), "FrameMetal"),
        PartSpec("box", (0.34, 0.26, -0.34), (0.10, 0.52, 0.10), "FrameMetal"),
        PartSpec("box", (-0.34, 0.26, 0.34), (0.10, 0.52, 0.10), "FrameMetal"),
        PartSpec("box", (0.34, 0.26, 0.34), (0.10, 0.52, 0.10), "FrameMetal"),
        # Top & bottom metallic rim frames
        PartSpec("box", (0.0, 0.03, 0.0), (0.78, 0.06, 0.78), "FrameMetal"),
        PartSpec("box", (0.0, 0.49, 0.0), (0.78, 0.06, 0.78), "FrameMetal"),
        # Diagonal reinforcement ribs on sides
        PartSpec("box", (0.0, 0.26, 0.365), (0.58, 0.07, 0.04), "FrameMetal", rotation=(0.0, 0.0, 0.48)),
        PartSpec("box", (0.0, 0.26, -0.365), (0.58, 0.07, 0.04), "FrameMetal", rotation=(0.0, 0.0, -0.48)),
        # Top tactical hazard straps
        PartSpec("box", (-0.20, 0.525, 0.0), (0.09, 0.03, 0.76), "HazardTrim"),
        PartSpec("box", (0.20, 0.525, 0.0), (0.09, 0.03, 0.76), "HazardTrim"),
    ]
    return mats, parts


def build_pillar():
    mats = [
        MatSpec("WeatheredStone", (0.62, 0.55, 0.46), metallic=0.02, roughness=0.90),
        MatSpec("CarvedBand", (0.45, 0.40, 0.34), metallic=0.05, roughness=0.84),
        MatSpec("IronClamp", (0.32, 0.34, 0.37), metallic=0.78, roughness=0.38),
    ]
    parts = [
        # Stepped plinth base (Y=0..0.24)
        PartSpec("box", (0.0, 0.07, 0.0), (0.44, 0.14, 0.44), "CarvedBand", top_scale=0.92),
        PartSpec("cylinder", (0.0, 0.19, 0.0), (0.21, 0.10, 0.21), "WeatheredStone", segments=8, top_scale=0.90),
        # Faceted octagonal stone shaft (Y=0.24..1.58)
        PartSpec("cylinder", (0.0, 0.91, 0.0), (0.175, 1.34, 0.175), "WeatheredStone", segments=8, top_scale=0.94),
        # Segmented decorative carved rings & iron clamps
        PartSpec("cylinder", (0.0, 0.62, 0.0), (0.20, 0.09, 0.20), "CarvedBand", segments=8),
        PartSpec("cylinder", (0.0, 0.62, 0.0), (0.21, 0.03, 0.21), "IronClamp", segments=8),
        PartSpec("cylinder", (0.0, 1.18, 0.0), (0.195, 0.09, 0.195), "CarvedBand", segments=8),
        PartSpec("cylinder", (0.0, 1.18, 0.0), (0.205, 0.03, 0.205), "IronClamp", segments=8),
        # Stepped capital top (Y=1.58..1.80)
        PartSpec("cylinder", (0.0, 1.63, 0.0), (0.21, 0.10, 0.21), "WeatheredStone", segments=8, top_scale=1.12),
        PartSpec("box", (0.0, 1.74, 0.0), (0.44, 0.12, 0.44), "CarvedBand"),
    ]
    return mats, parts


def build_rubble():
    mats = [
        MatSpec("RockWarm", (0.58, 0.47, 0.37), metallic=0.02, roughness=0.92),
        MatSpec("RockSlate", (0.44, 0.41, 0.38), metallic=0.04, roughness=0.88),
        MatSpec("DebrisMetal", (0.34, 0.36, 0.39), metallic=0.72, roughness=0.44),
    ]
    parts = [
        # Main fractured boulders resting on Y=0
        PartSpec("cylinder", (-0.06, 0.21, -0.02), (0.24, 0.42, 0.21), "RockWarm",
                 rotation=(0.12, 0.35, -0.14), segments=6, top_scale=0.62),
        PartSpec("cylinder", (0.16, 0.15, 0.10), (0.18, 0.30, 0.16), "RockSlate",
                 rotation=(-0.15, 0.90, 0.18), segments=5, top_scale=0.58),
        PartSpec("box", (-0.18, 0.10, 0.16), (0.22, 0.20, 0.19), "RockSlate",
                 rotation=(0.10, 0.52, -0.12), top_scale=0.72),
        PartSpec("box", (0.14, 0.09, -0.18), (0.24, 0.18, 0.20), "RockWarm",
                 rotation=(-0.08, -0.44, 0.10), top_scale=0.68),
        PartSpec("cylinder", (0.02, 0.07, 0.24), (0.12, 0.14, 0.11), "RockWarm",
                 rotation=(0.06, 0.2, 0.08), segments=5, top_scale=0.70),
        PartSpec("box", (-0.22, 0.06, -0.16), (0.16, 0.12, 0.15), "RockSlate",
                 rotation=(0.0, 0.85, 0.0), top_scale=0.75),
        # Broken iron pillar band embedded in rubble
        PartSpec("box", (0.04, 0.24, 0.06), (0.24, 0.04, 0.07), "DebrisMetal",
                 rotation=(0.25, 0.60, -0.35)),
    ]
    return mats, parts


def build_float_pad():
    mats = [
        MatSpec("PontoonTeal", (0.24, 0.56, 0.68), metallic=0.12, roughness=0.64),
        MatSpec("DeckGrate", (0.34, 0.40, 0.46), metallic=0.84, roughness=0.30),
        MatSpec("DeckStrip", (0.60, 0.92, 0.96), metallic=0.22, roughness=0.40),
    ]
    # Bottom at Y = 0.0, top deck surface flush at Y = 0.13 (matches kPadThickness)
    parts = [
        # Four corner buoyant pontoons (Y = 0.0 .. 0.09)
        PartSpec("cylinder", (-0.31, 0.045, -0.31), (0.11, 0.09, 0.11), "PontoonTeal", segments=8),
        PartSpec("cylinder", (0.31, 0.045, -0.31), (0.11, 0.09, 0.11), "PontoonTeal", segments=8),
        PartSpec("cylinder", (-0.31, 0.045, 0.31), (0.11, 0.09, 0.11), "PontoonTeal", segments=8),
        PartSpec("cylinder", (0.31, 0.045, 0.31), (0.11, 0.09, 0.11), "PontoonTeal", segments=8),
        # Perimeter buoyancy frame (Y = 0.03 .. 0.10)
        PartSpec("box", (0.0, 0.065, -0.34), (0.64, 0.07, 0.09), "PontoonTeal"),
        PartSpec("box", (0.0, 0.065, 0.34), (0.64, 0.07, 0.09), "PontoonTeal"),
        PartSpec("box", (-0.34, 0.065, 0.0), (0.09, 0.07, 0.64), "PontoonTeal"),
        PartSpec("box", (0.34, 0.065, 0.0), (0.09, 0.07, 0.64), "PontoonTeal"),
        # Metallic non-slip grated deck (Y = 0.08 .. 0.125)
        PartSpec("box", (0.0, 0.102, 0.0), (0.76, 0.046, 0.76), "DeckGrate"),
        # Three raised cyan alignment rails flush to Y = 0.13
        PartSpec("box", (-0.23, 0.122, 0.0), (0.08, 0.016, 0.70), "DeckStrip"),
        PartSpec("box", (0.0, 0.122, 0.0), (0.08, 0.016, 0.70), "DeckStrip"),
        PartSpec("box", (0.23, 0.122, 0.0), (0.08, 0.016, 0.70), "DeckStrip"),
    ]
    return mats, parts


ASSETS = {
    "tower_linear.glb": build_tower_linear,
    "tower_fan.glb": build_tower_fan,
    "tower_pusher.glb": build_tower_pusher,
    "tower_puller.glb": build_tower_puller,
    "route_box.glb": build_route_box,
    "pillar.glb": build_pillar,
    "rubble.glb": build_rubble,
    "float_pad.glb": build_float_pad,
}


def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    out_dir = args[0] if args else os.path.join("assets", "models")
    exporter = _export_glb_blender if HAS_BPY else _export_glb_standalone
    mode = "Blender bpy" if HAS_BPY else "standalone glTF 2.0"
    print(f"Generating {len(ASSETS)} static PBR GLB assets into '{out_dir}' ({mode})...")
    for filename, builder in ASSETS.items():
        mats, parts = builder()
        out_path = os.path.join(out_dir, filename)
        exporter(out_path, mats, parts)
        print(f"  [OK] {out_path} ({os.path.getsize(out_path)} bytes, {len(mats)} materials, {len(parts)} parts)")


if __name__ == "__main__":
    main()
