"""Generate all 8 hard-surface static PBR glTF (.glb) assets with embedded 256x256 PNG textures (Step 12B).

Conventions (matching tools/blender/make_monster.py):
  - 1 tile = 1.0 world unit
  - Origin at bottom center (min Y == 0.0)
  - +Y up, +Z forward for directional towers
  - All embedded PBR textures strictly 256x256 PNG (zero external dependencies):
      * baseColorTexture         (sRGB RGBA, alpha strictly 255)
      * normalTexture            (linear tangent-space RGB, alpha 255)
      * metallicRoughnessTexture (linear RGBA, G = Roughness, B = Metallic)
      * emissiveTexture          (sRGB RGBA, when emission_strength > 0)

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_static_assets.py -- assets/models

Standalone fallback (pure Python stdlib, zero third-party deps):
  python tools/blender/make_static_assets.py -- assets/models
"""

from dataclasses import dataclass
import json
import math
import os
import struct
import sys
import tempfile
import zlib

try:
    import bpy  # type: ignore
    HAS_BPY = True
except ImportError:
    HAS_BPY = False


TEX_SIZE = 256


@dataclass
class MatSpec:
    name: str
    base_color: tuple
    metallic: float = 0.1
    roughness: float = 0.7
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "armor_plate"  # armor_plate | brushed_metal | hazard_stripe | carved_stone | deck_grate | emissive_circuit
    normal_scale: float = 1.0
    seed: int = 1


@dataclass
class PartSpec:
    kind: str  # "box", "bevel_box", or "cylinder"
    center: tuple  # (x, y, z) in game Y-up, +Z-forward coordinates
    size: tuple    # box/bevel_box: (sx, sy, sz); cylinder: (radius_x, height, radius_z)
    material: str
    rotation: tuple = (0.0, 0.0, 0.0)  # Euler XYZ in radians (game Y-up)
    segments: int = 12
    top_scale: float = 1.0
    bevel: float = 0.14  # chamfer ratio for bevel_box
    uv_scale: float = 1.0


# ---------------------------------------------------------------------------
# Pure Python stdlib PNG encoder (256x256 RGBA, zero external dependencies)
# ---------------------------------------------------------------------------

def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def _encode_png_rgba(width: int, height: int, rows: list) -> bytes:
    """Encode a list of height bytes-like rows (each length width*4) into valid RGBA PNG bytes."""
    raw = bytearray()
    for row in rows:
        raw.append(0)  # PNG filter type 0 (None)
        raw.extend(row)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )


def _clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def _byte_lin(v: float) -> int:
    return int(_clamp01(v) * 255.0 + 0.5)


def _byte_srgb(v: float) -> int:
    v = _clamp01(v)
    if v <= 0.0031308:
        s = 12.92 * v
    else:
        s = 1.055 * (v ** (1.0 / 2.4)) - 0.055
    return int(_clamp01(s) * 255.0 + 0.5)


def _hash2(ix: int, iy: int, seed: int) -> float:
    n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _tile_noise_grid(period: int, seed: int):
    return [[_hash2(x % period, y % period, seed) for x in range(period)] for y in range(period)]


def _sample_tile_noise(grid, period: int, u: float, v: float) -> float:
    fx = (u * period) % period
    fy = (v * period) % period
    x0 = int(fx)
    y0 = int(fy)
    x1 = (x0 + 1) % period
    y1 = (y0 + 1) % period
    tx = fx - x0
    ty = fy - y0
    sx = tx * tx * (3.0 - 2.0 * tx)
    sy = ty * ty * (3.0 - 2.0 * ty)
    a = grid[y0][x0]
    b = grid[y0][x1]
    c = grid[y1][x0]
    d = grid[y1][x1]
    return (a + (b - a) * sx) * (1.0 - sy) + (c + (d - c) * sx) * sy


def _height_to_normal_png(height_map: list, strength: float) -> bytes:
    """Convert a 256x256 tileable float height map [0..1] into tangent-space RGB normal PNG."""
    n = TEX_SIZE
    rows = []
    for y in range(n):
        ym = (y - 1) % n
        yp = (y + 1) % n
        row = bytearray(n * 4)
        h_ym = height_map[ym]
        h_y = height_map[y]
        h_yp = height_map[yp]
        for x in range(n):
            xm = (x - 1) % n
            xp = (x + 1) % n
            # 3x3 Sobel filter (tileable)
            gx = (
                (h_ym[xp] + 2.0 * h_y[xp] + h_yp[xp])
                - (h_ym[xm] + 2.0 * h_y[xm] + h_yp[xm])
            ) * strength
            gy = (
                (h_yp[xm] + 2.0 * h_yp[x] + h_yp[xp])
                - (h_ym[xm] + 2.0 * h_ym[x] + h_ym[xp])
            ) * strength
            nx = -gx
            ny = -gy
            nz = 1.0
            inv_l = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            o = x * 4
            row[o] = _byte_lin(nx * inv_l * 0.5 + 0.5)
            row[o + 1] = _byte_lin(ny * inv_l * 0.5 + 0.5)
            row[o + 2] = _byte_lin(nz * inv_l * 0.5 + 0.5)
            row[o + 3] = 255
        rows.append(row)
    return _encode_png_rgba(n, n, rows)


# Cache generated procedural texture PNGs per (surface, metallic, roughness, emission_flag, seed)
_TEX_CACHE = {}


def _generate_material_textures(mat: MatSpec) -> dict:
    """Synthesize 256x256 PBR PNG byte blobs for a material.

    Returns dict with keys: "baseColor", "normal", "metallicRoughness", and optional "emissive".
    Note: baseColorTexture is a modulation/detail map around neutral luminance (~0.92..1.0) so
    multiplying by glTF baseColorFactor keeps accurate material color in BOTH PBR and Legacy modes!
    MetallicRoughnessTexture stores absolute G = Roughness and B = Metallic (factors set to 1.0).
    """
    has_emissive = mat.emission_strength > 0.0
    key = (mat.surface, round(mat.metallic, 3), round(mat.roughness, 3), has_emissive, mat.seed)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = TEX_SIZE
    inv_n = 1.0 / n
    g4 = _tile_noise_grid(4, mat.seed * 13 + 1)
    g8 = _tile_noise_grid(8, mat.seed * 17 + 3)
    g16 = _tile_noise_grid(16, mat.seed * 23 + 7)
    g32 = _tile_noise_grid(32, mat.seed * 31 + 11)

    bc_rows = []
    mr_rows = []
    em_rows = [] if has_emissive else None
    height_map = [[0.5] * n for _ in range(n)]
    normal_strength = 2.6

    base_m = mat.metallic
    base_r = mat.roughness
    surf = mat.surface

    for y in range(n):
        v = y * inv_n
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        em_row = bytearray(n * 4) if has_emissive else None
        h_row = height_map[y]

        for x in range(n):
            u = x * inv_n
            n8 = _sample_tile_noise(g8, 8, u, v)
            n16 = _sample_tile_noise(g16, 16, u, v)
            n32 = _sample_tile_noise(g32, 32, u, v)
            fbm = 0.55 * n8 + 0.30 * n16 + 0.15 * n32

            r_col = 1.0
            g_col = 1.0
            b_col = 1.0
            rough = base_r
            metal = base_m
            h = 0.5
            em_v = 0.0

            if surf == "armor_plate":
                # 2x2 armored tactical plates with beveled panel seams, corner rivets & worn edges
                pu = (u * 2.0) % 1.0
                pv = (v * 2.0) % 1.0
                du = min(pu, 1.0 - pu)
                dv = min(pv, 1.0 - pv)
                edge = min(du, dv)
                # Recessed seam groove at edge < 0.035, raised chamfer ridge at 0.035..0.075
                if edge < 0.028:
                    seam = 1.0 - edge / 0.028
                    h = 0.15 + 0.12 * (1.0 - seam)
                    shade = 0.42 + 0.25 * (1.0 - seam)
                    rough = min(0.92, base_r + 0.26)
                    metal = base_m * 0.4
                elif edge < 0.068:
                    # Subtle metallic edge chipping on armor bevel
                    bevel_t = (edge - 0.028) / 0.040
                    chip = 1.0 if (fbm > 0.62 and bevel_t < 0.55) else 0.0
                    h = 0.32 + 0.30 * bevel_t
                    shade = 0.96 + 0.08 * chip
                    rough = base_r * (0.48 if chip > 0.5 else 0.92)
                    metal = 0.85 if chip > 0.5 else base_m
                else:
                    # Main painted armor face with subtle brush grain & micro-wear
                    grain = _sample_tile_noise(g32, 32, u * 0.5, v * 2.0)
                    h = 0.62 + 0.04 * (fbm - 0.5) + 0.02 * (grain - 0.5)
                    shade = 0.90 + 0.14 * fbm
                    rough = _clamp01(base_r + 0.14 * (0.5 - fbm))
                    metal = base_m

                # Four corner rivets per panel
                for rx in (0.11, 0.89):
                    for ry in (0.11, 0.89):
                        dx = pu - rx
                        dy = pv - ry
                        d2 = dx * dx + dy * dy
                        if d2 < 0.0014:
                            dome = math.sqrt(max(0.0, 1.0 - d2 / 0.0014))
                            h = max(h, 0.64 + 0.28 * dome)
                            shade = 0.78 + 0.22 * dome
                            metal = 0.86
                            rough = 0.28
                # Central recessed tech line
                if abs(pv - 0.5) < 0.014 and 0.18 < pu < 0.82:
                    h -= 0.18
                    shade *= 0.62
                    rough = min(0.90, rough + 0.18)

                r_col = g_col = b_col = shade
                normal_strength = 3.0

            elif surf == "brushed_metal":
                # Anisotropic brushed gunmetal with cooling louvers and bolted flange frame
                brush = 0.60 * _sample_tile_noise(g32, 32, u * 0.25, v * 4.0) + 0.40 * n16
                du = min(u, 1.0 - u)
                dv = min(v, 1.0 - v)
                edge = min(du, dv)
                h = 0.58 + 0.07 * (brush - 0.5)
                shade = 0.84 + 0.22 * brush
                rough = _clamp01(base_r + 0.16 * (0.5 - brush))
                metal = _clamp01(base_m + 0.06 * (brush - 0.5))

                # Border seam
                if edge < 0.032:
                    h = 0.25
                    shade *= 0.52
                    rough = min(0.85, base_r + 0.30)
                    metal = base_m * 0.55
                # Stamped horizontal cooling louvers in center band
                elif 0.18 < u < 0.82 and 0.22 < v < 0.78:
                    slot_v = ((v - 0.22) * 10.0) % 1.0
                    if 0.25 < slot_v < 0.68:
                        ramp = (slot_v - 0.25) / 0.43
                        h = 0.22 + 0.34 * ramp
                        shade *= 0.48 + 0.46 * ramp
                        rough = _clamp01(base_r + 0.22 * (1.0 - ramp))
                # Corner hex bolts
                for bx in (0.09, 0.91):
                    for by in (0.09, 0.91):
                        d2 = (u - bx) ** 2 + (v - by) ** 2
                        if d2 < 0.0009:
                            dome = math.sqrt(max(0.0, 1.0 - d2 / 0.0009))
                            h = 0.65 + 0.30 * dome
                            shade = 0.95
                            rough = 0.20
                            metal = 0.94

                r_col = g_col = b_col = shade
                normal_strength = 3.2

            elif surf == "hazard_stripe":
                # 45-degree industrial caution stripes with worn paint and tread plate bump
                diag = ((u + v) * 4.0) % 1.0
                is_dark = diag < 0.44
                tread = 0.5 + 0.5 * math.sin(u * 2.0 * math.pi * 16.0) * math.sin(v * 2.0 * math.pi * 16.0)
                h = 0.52 + 0.12 * tread + (0.04 if not is_dark else 0.0) + 0.05 * (fbm - 0.5)
                wear = 1.0 if fbm > 0.76 else 0.0
                if is_dark:
                    shade = 0.18 + 0.08 * fbm + 0.22 * wear
                    rough = _clamp01(0.68 - 0.28 * wear)
                    metal = 0.18 + 0.55 * wear
                else:
                    shade = 0.92 + 0.10 * fbm
                    rough = _clamp01(base_r - 0.12 * (fbm - 0.5))
                    metal = base_m + 0.35 * wear
                r_col = g_col = b_col = shade
                normal_strength = 2.2

            elif surf in ("natural_stone", "matte_deck", "matte_trim", "satin_clamp"):
                cloud = 0.80 * _sample_tile_noise(g4, 4, u, v) + 0.20 * n8
                fine = n16 - 0.5
                if surf == "natural_stone":
                    bedding = math.sin(2.0 * math.pi * (u + 2.0 * v + 0.20 * cloud))
                    shade = 0.94 + 0.08 * cloud + 0.018 * bedding
                    h = 0.55 + 0.042 * cloud + 0.012 * bedding + 0.009 * fine
                    rough = max(0.78, min(0.90, base_r + 0.08 * (cloud - 0.5)))
                    normal_strength = 2.1
                elif surf == "matte_deck":
                    # Two shallow pressed drainage grooves, with rounded lips.
                    d = min(abs(u - 0.28), abs(u - 0.72))
                    lip = _clamp01(d / 0.04)
                    groove = 1.0 - lip * lip * (3.0 - 2.0 * lip)
                    shade = 0.94 + 0.06 * cloud - 0.045 * groove
                    h = 0.55 + 0.035 * cloud + 0.008 * fine - 0.034 * groove
                    rough = base_r + 0.07 * (cloud - 0.5) + 0.04 * groove
                    normal_strength = 1.9
                else:
                    shade = 0.93 + 0.08 * cloud + 0.02 * fine
                    h = 0.55 + 0.028 * cloud + 0.010 * fine
                    rough = base_r + 0.06 * (cloud - 0.5)
                    normal_strength = 1.6
                r_col = g_col = b_col = shade

            elif surf == "carved_stone":
                # Layered weathered sandstone / slate with carved relief bands & stone pores
                n4 = _sample_tile_noise(g4, 4, u, v)
                strata = 0.5 + 0.5 * math.sin(v * 2.0 * math.pi * 3.0 + n4 * 2.4)
                rock = 0.42 * n4 + 0.30 * n8 + 0.18 * n16 + 0.10 * n32
                h = 0.55 * rock + 0.25 * strata + 0.20 * n16
                # Carved masonry course lines (horizontal + staggered vertical)
                hv = (v * 3.0) % 1.0
                course = int(v * 3.0)
                hu = (u * 2.0 + (0.5 if course % 2 == 1 else 0.0)) % 1.0
                groove = min(min(hv, 1.0 - hv), min(hu, 1.0 - hu) * 0.85)
                if groove < 0.045:
                    g_t = groove / 0.045
                    h *= 0.35 + 0.65 * g_t
                    shade = 0.44 + 0.48 * g_t
                    rough = 0.96
                else:
                    shade = 0.76 + 0.34 * rock + 0.08 * (strata - 0.5)
                    rough = _clamp01(base_r + 0.14 * (0.5 - rock))
                # Subtle warm/cool mineral speckling
                r_col = shade * (0.98 + 0.06 * n8)
                g_col = shade * (0.97 + 0.04 * n16)
                b_col = shade * (0.94 + 0.06 * (1.0 - n8))
                metal = base_m
                normal_strength = 4.2

            elif surf == "deck_grate":
                # Industrial non-slip diamond-plate / perforated steel walkway deck
                gu = (u * 8.0) % 1.0
                gv = (v * 8.0) % 1.0
                # Crossed diamond ribs
                d1 = abs(gu - 0.5) + abs(gv - 0.5)
                rib = max(0.0, 1.0 - abs(d1 - 0.32) / 0.10)
                frame = 1.0 if (min(gu, 1.0 - gu) < 0.08 or min(gv, 1.0 - gv) < 0.08) else 0.0
                raise_v = max(rib, frame * 0.85)
                h = 0.24 + 0.58 * raise_v + 0.04 * (n32 - 0.5)
                shade = 0.46 + 0.54 * raise_v + 0.08 * (fbm - 0.5)
                rough = _clamp01(base_r + 0.28 * (1.0 - raise_v))
                metal = _clamp01(base_m - 0.16 * (1.0 - raise_v))
                r_col = g_col = b_col = shade
                normal_strength = 3.8

            elif surf == "emissive_circuit":
                # Segmented energy core cells framed by dark metallic heat-sink ribs
                cu = (u * 4.0) % 1.0
                cv = (v * 4.0) % 1.0
                du = min(cu, 1.0 - cu)
                dv = min(cv, 1.0 - cv)
                border = min(du, dv)
                if border < 0.12:
                    # Dark metallic divider rib
                    h = 0.78
                    shade = 0.26 + 0.10 * fbm
                    rough = 0.34
                    metal = 0.84
                    em_v = 0.0
                else:
                    # Recessed luminous plasma cell with glowing core gradient
                    cx = (cu - 0.5) * 2.0
                    cy = (cv - 0.5) * 2.0
                    rad = min(1.0, math.sqrt(cx * cx + cy * cy))
                    core = 0.65 + 0.35 * (1.0 - rad * rad) + 0.10 * (n16 - 0.5)
                    h = 0.26 + 0.18 * (1.0 - rad)
                    shade = 0.90 + 0.14 * core
                    rough = 0.18
                    metal = 0.08
                    em_v = _clamp01(core)
                r_col = g_col = b_col = shade
                normal_strength = 2.8

            h_row[x] = _clamp01(h)
            o = x * 4
            bc_row[o] = _byte_srgb(r_col)
            bc_row[o + 1] = _byte_srgb(g_col)
            bc_row[o + 2] = _byte_srgb(b_col)
            bc_row[o + 3] = 255  # Strictly opaque alpha = 1.0!

            # glTF 2.0 MetallicRoughness: R = unused (255), G = Roughness, B = Metallic, A = 255
            mr_row[o] = 255
            mr_row[o + 1] = _byte_lin(rough)
            mr_row[o + 2] = _byte_lin(metal)
            mr_row[o + 3] = 255

            if has_emissive:
                eb = _byte_srgb(em_v)
                em_row[o] = eb
                em_row[o + 1] = eb
                em_row[o + 2] = eb
                em_row[o + 3] = 255

        bc_rows.append(bc_row)
        mr_rows.append(mr_row)
        if has_emissive:
            em_rows.append(em_row)

    result = {
        "baseColor": _encode_png_rgba(n, n, bc_rows),
        "normal": _height_to_normal_png(height_map, normal_strength),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
    }
    if has_emissive:
        result["emissive"] = _encode_png_rgba(n, n, em_rows)

    _TEX_CACHE[key] = result
    return result


# ---------------------------------------------------------------------------
# Vector math & hard-surface geometry builders
# ---------------------------------------------------------------------------

def _rot_matrix(rx: float, ry: float, rz: float):
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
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


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _append_quad(verts, norms, uvs, indices, pts, uv_quad):
    n = _normalize(_cross(_sub(pts[1], pts[0]), _sub(pts[2], pts[0])))
    base = len(verts)
    verts.extend(pts)
    norms.extend([n, n, n, n])
    uvs.extend(uv_quad)
    indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])


def _build_box_geometry(part: PartSpec):
    hx, hy, hz = part.size[0] * 0.5, part.size[1] * 0.5, part.size[2] * 0.5
    ts = part.top_scale
    s = part.uv_scale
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
    uv_q = [(0.0, 0.0), (s, 0.0), (s, s), (0.0, s)]
    for quad in faces:
        pts = [_add(part.center, _mul_mat_vec(rm, p)) for p in quad]
        _append_quad(verts, norms, uvs, indices, pts, uv_q)
    return verts, norms, uvs, indices


def _build_bevel_box_geometry(part: PartSpec):
    """Build a crisp 3-tier chamfered hard-surface box (top/bottom bevel rings) for rich specular edge highlights."""
    hx, hy, hz = part.size[0] * 0.5, part.size[1] * 0.5, part.size[2] * 0.5
    b = min(part.bevel, 0.30)
    by = hy * b
    bx = min(hx * b, by * 1.4, hx * 0.25)
    bz = min(hz * b, by * 1.4, hz * 0.25)
    ts = part.top_scale

    # 4 vertical cross-section rings (y, rx, rz)
    rings_def = [
        (-hy, hx - bx, hz - bz),
        (-hy + by, hx, hz),
        (hy - by, hx * ts, hz * ts),
        (hy, (hx - bx) * ts, (hz - bz) * ts),
    ]
    rings = []
    for y, rx, rz in rings_def:
        # CCW around +Y when viewed from outside (+Z front, +X right, -Z back, -X left)
        rings.append([
            (-rx, y, rz),
            (rx, y, rz),
            (rx, y, -rz),
            (-rx, y, -rz),
        ])

    rm = _rot_matrix(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    v_coords = [0.0, 0.14 * s, 0.86 * s, s]
    for tier in range(3):
        r0 = rings[tier]
        r1 = rings[tier + 1]
        v0, v1 = v_coords[tier], v_coords[tier + 1]
        for side in range(4):
            nxt = (side + 1) % 4
            quad = (r0[side], r0[nxt], r1[nxt], r1[side])
            pts = [_add(part.center, _mul_mat_vec(rm, p)) for p in quad]
            _append_quad(verts, norms, uvs, indices, pts,
                         [(0.0, v0), (s, v0), (s, v1), (0.0, v1)])

    # Top cap (+Y)
    top_q = [rings[3][0], rings[3][1], rings[3][2], rings[3][3]]
    _append_quad(verts, norms, uvs, indices,
                 [_add(part.center, _mul_mat_vec(rm, p)) for p in top_q],
                 [(0.0, 0.0), (s, 0.0), (s, s), (0.0, s)])
    # Bottom cap (-Y)
    bot_q = [rings[0][3], rings[0][2], rings[0][1], rings[0][0]]
    _append_quad(verts, norms, uvs, indices,
                 [_add(part.center, _mul_mat_vec(rm, p)) for p in bot_q],
                 [(0.0, 0.0), (s, 0.0), (s, s), (0.0, s)])
    return verts, norms, uvs, indices


def _build_cylinder_geometry(part: PartSpec):
    rx, h, rz = part.size
    hy = h * 0.5
    ts = part.top_scale
    segs = max(4, part.segments)
    s = part.uv_scale
    rm = _rot_matrix(*part.rotation)
    verts, norms, uvs, indices = [], [], [], []

    ring_b = []
    ring_t = []
    for i in range(segs):
        a = (2.0 * math.pi * i) / segs + math.pi / segs
        ca, sa = math.cos(a), math.sin(a)
        ring_b.append((rx * ca, -hy, rz * sa))
        ring_t.append((rx * ts * ca, hy, rz * ts * sa))

    for i in range(segs):
        j = (i + 1) % segs
        q = (ring_b[i], ring_b[j], ring_t[j], ring_t[i])
        pts = [_add(part.center, _mul_mat_vec(rm, p)) for p in q]
        u0, u1 = (i / segs) * s, ((i + 1) / segs) * s
        _append_quad(verts, norms, uvs, indices, pts,
                     [(u0, 0.0), (u1, 0.0), (u1, s), (u0, s)])

    # Top cap
    top_center = _add(part.center, _mul_mat_vec(rm, (0.0, hy, 0.0)))
    top_n = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))
    base = len(verts)
    verts.append(top_center)
    norms.append(top_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        p = _add(part.center, _mul_mat_vec(rm, ring_t[i]))
        a = (2.0 * math.pi * i) / segs
        verts.append(p)
        norms.append(top_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + j, base + 1 + i])

    # Bottom cap
    bot_center = _add(part.center, _mul_mat_vec(rm, (0.0, -hy, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_center)
    norms.append(bot_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        p = _add(part.center, _mul_mat_vec(rm, ring_b[i]))
        a = (2.0 * math.pi * i) / segs
        verts.append(p)
        norms.append(bot_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _compute_tangents(verts: list, norms: list, uvs: list, indices: list) -> list:
    """Compute MikkTSpace-style orthogonal vertex tangents (tx, ty, tz, w) with handedness w in {-1, +1}."""
    count = len(verts)
    tan_acc = [[0.0, 0.0, 0.0] for _ in range(count)]
    bitan_acc = [[0.0, 0.0, 0.0] for _ in range(count)]
    for i in range(0, len(indices) - 2, 3):
        ia, ib, ic = indices[i], indices[i + 1], indices[i + 2]
        ab = _sub(verts[ib], verts[ia])
        ac = _sub(verts[ic], verts[ia])
        du1 = uvs[ib][0] - uvs[ia][0]
        dv1 = uvs[ib][1] - uvs[ia][1]
        du2 = uvs[ic][0] - uvs[ia][0]
        dv2 = uvs[ic][1] - uvs[ia][1]
        det = du1 * dv2 - dv1 * du2
        if abs(det) <= 1e-8:
            continue
        inv_det = 1.0 / det
        tx = (ab[0] * dv2 - ac[0] * dv1) * inv_det
        ty = (ab[1] * dv2 - ac[1] * dv1) * inv_det
        tz = (ab[2] * dv2 - ac[2] * dv1) * inv_det
        bx = (ac[0] * du1 - ab[0] * du2) * inv_det
        by = (ac[1] * du1 - ab[1] * du2) * inv_det
        bz = (ac[2] * du1 - ab[2] * du2) * inv_det
        for idx in (ia, ib, ic):
            tan_acc[idx][0] += tx
            tan_acc[idx][1] += ty
            tan_acc[idx][2] += tz
            bitan_acc[idx][0] += bx
            bitan_acc[idx][1] += by
            bitan_acc[idx][2] += bz

    tangents = []
    for i in range(count):
        n = _normalize(norms[i])
        t = tuple(tan_acc[i])
        ndott = _dot(n, t)
        t = (t[0] - n[0] * ndott, t[1] - n[1] * ndott, t[2] - n[2] * ndott)
        t_len2 = _dot(t, t)
        if t_len2 < 1e-10:
            axis = (0.0, 1.0, 0.0) if abs(n[1]) < 0.9 else (1.0, 0.0, 0.0)
            t = _normalize(_cross(axis, n))
            w = 1.0
        else:
            inv_l = 1.0 / math.sqrt(t_len2)
            t = (t[0] * inv_l, t[1] * inv_l, t[2] * inv_l)
            w = -1.0 if _dot(_cross(n, t), tuple(bitan_acc[i])) < 0.0 else 1.0
        tangents.append((t[0], t[1], t[2], w))
    return tangents


def _build_part_geometry(part: PartSpec):
    if part.kind == "bevel_box":
        return _build_bevel_box_geometry(part)
    if part.kind == "box":
        return _build_box_geometry(part)
    return _build_cylinder_geometry(part)


def _collect_and_ground_buckets(materials: list, parts: list):
    """Build geometry per material bucket and strictly ground the combined model to min Y == 0.0."""
    buckets = {m.name: ([], [], [], []) for m in materials}
    min_y = 1e9
    for part in parts:
        v, n, uv, ind = _build_part_geometry(part)
        for p in v:
            if p[1] < min_y:
                min_y = p[1]
        bv, bn, buv, bi = buckets[part.material]
        offset = len(bv)
        bv.extend(v)
        bn.extend(n)
        buv.extend(uv)
        bi.extend([i + offset for i in ind])

    if abs(min_y) > 1e-6 and min_y < 1e8:
        for m in materials:
            bv = buckets[m.name][0]
            for i in range(len(bv)):
                p = bv[i]
                bv[i] = (p[0], p[1] - min_y, p[2])
    return buckets


# ---------------------------------------------------------------------------
# glTF 2.0 (.glb) Exporters (Standalone pure Python & Blender 4.5 headless)
# ---------------------------------------------------------------------------

def _export_glb_standalone(path: str, materials: list, parts: list):
    mat_index = {m.name: idx for idx, m in enumerate(materials)}
    buckets = _collect_and_ground_buckets(materials, parts)

    bin_chunks = bytearray()
    buffer_views = []
    accessors = []
    primitives = []
    images = []
    textures = []
    samplers = [{
        "magFilter": 9729,  # GL_LINEAR
        "minFilter": 9987,  # GL_LINEAR_MIPMAP_LINEAR
        "wrapS": 10497,     # GL_REPEAT
        "wrapT": 10497,     # GL_REPEAT
    }]

    def append_bytes(data: bytes, target=None) -> int:
        while len(bin_chunks) % 4 != 0:
            bin_chunks.append(0)
        offset = len(bin_chunks)
        bin_chunks.extend(data)
        bv_idx = len(buffer_views)
        bv = {
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(data),
        }
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)
        return bv_idx

    total_verts = 0
    total_tris = 0
    all_min_y = 1e9
    all_max_y = -1e9

    for m in materials:
        bv, bn, buv, bi = buckets[m.name]
        if not bi:
            continue
        bt = _compute_tangents(bv, bn, buv, bi)
        total_verts += len(bv)
        total_tris += len(bi) // 3
        for p in bv:
            all_min_y = min(all_min_y, p[1])
            all_max_y = max(all_max_y, p[1])

        pos_bytes = b"".join(struct.pack("<3f", *p) for p in bv)
        norm_bytes = b"".join(struct.pack("<3f", *n) for n in bn)
        uv_bytes = b"".join(struct.pack("<2f", *t) for t in buv)
        tan_bytes = b"".join(struct.pack("<4f", *t) for t in bt)
        idx_bytes = b"".join(struct.pack("<I", i) for i in bi)

        pos_bv = append_bytes(pos_bytes, 34962)
        norm_bv = append_bytes(norm_bytes, 34962)
        uv_bv = append_bytes(uv_bytes, 34962)
        tan_bv = append_bytes(tan_bytes, 34962)
        idx_bv = append_bytes(idx_bytes, 34963)

        min_p = [min(p[c] for p in bv) for c in range(3)]
        max_p = [max(p[c] for p in bv) for c in range(3)]

        pos_acc = len(accessors)
        accessors.append({
            "bufferView": pos_bv, "componentType": 5126, "count": len(bv),
            "type": "VEC3", "min": min_p, "max": max_p,
        })
        norm_acc = len(accessors)
        accessors.append({
            "bufferView": norm_bv, "componentType": 5126, "count": len(bn), "type": "VEC3",
        })
        uv_acc = len(accessors)
        accessors.append({
            "bufferView": uv_bv, "componentType": 5126, "count": len(buv), "type": "VEC2",
        })
        tan_acc = len(accessors)
        accessors.append({
            "bufferView": tan_bv, "componentType": 5126, "count": len(bt), "type": "VEC4",
        })
        idx_acc = len(accessors)
        accessors.append({
            "bufferView": idx_bv, "componentType": 5125, "count": len(bi), "type": "SCALAR",
        })

        primitives.append({
            "attributes": {
                "POSITION": pos_acc,
                "NORMAL": norm_acc,
                "TEXCOORD_0": uv_acc,
                "TANGENT": tan_acc,
            },
            "indices": idx_acc,
            "material": mat_index[m.name],
        })

    def embed_png(png_bytes: bytes, label: str) -> int:
        bv_idx = append_bytes(png_bytes, target=None)
        img_idx = len(images)
        images.append({
            "bufferView": bv_idx,
            "mimeType": "image/png",
            "name": label,
        })
        tex_idx = len(textures)
        textures.append({
            "sampler": 0,
            "source": img_idx,
        })
        return tex_idx

    gltf_materials = []
    uses_emissive_strength = False
    for m in materials:
        tex_map = _generate_material_textures(m)
        bc_tex = embed_png(tex_map["baseColor"], f"{m.name}_baseColor")
        mr_tex = embed_png(tex_map["metallicRoughness"], f"{m.name}_mr")
        nm_tex = embed_png(tex_map["normal"], f"{m.name}_normal")

        entry = {
            "name": m.name,
            "pbrMetallicRoughness": {
                "baseColorFactor": [m.base_color[0], m.base_color[1], m.base_color[2], 1.0],
                "baseColorTexture": {"index": bc_tex},
                "metallicFactor": 1.0,
                "roughnessFactor": 1.0,
                "metallicRoughnessTexture": {"index": mr_tex},
            },
            "normalTexture": {
                "index": nm_tex,
                "scale": m.normal_scale,
            },
        }
        if m.emission_strength > 0.0 and "emissive" in tex_map:
            em_tex = embed_png(tex_map["emissive"], f"{m.name}_emissive")
            entry["emissiveFactor"] = [m.emission[0], m.emission[1], m.emission[2]]
            entry["emissiveTexture"] = {"index": em_tex}
            if m.emission_strength > 1.0:
                entry["extensions"] = {
                    "KHR_materials_emissive_strength": {
                        "emissiveStrength": m.emission_strength
                    }
                }
                uses_emissive_strength = True
        gltf_materials.append(entry)

    while len(bin_chunks) % 4 != 0:
        bin_chunks.append(0)

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/blender/make_static_assets.py (Step 12B)"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": os.path.splitext(os.path.basename(path))[0], "mesh": 0}],
        "meshes": [{"name": "Mesh", "primitives": primitives}],
        "materials": gltf_materials,
        "textures": textures,
        "images": images,
        "samplers": samplers,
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

    return total_verts, total_tris, len(images), all_min_y, all_max_y


def _export_glb_blender(path: str, materials: list, parts: list):
    """Blender 4.5 headless export with embedded 256x256 procedural PBR PNG textures."""
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for col in (bpy.data.meshes, bpy.data.materials, bpy.data.images):
        for item in list(col):
            if item.users == 0:
                col.remove(item)

    buckets = _collect_and_ground_buckets(materials, parts)
    tmp_dir = tempfile.mkdtemp(prefix="td_pbr_")

    def load_packed_png(png_bytes: bytes, name: str, colorspace: str):
        fpath = os.path.join(tmp_dir, f"{name}.png")
        with open(fpath, "wb") as f:
            f.write(png_bytes)
        img = bpy.data.images.load(fpath)
        img.colorspace_settings.name = colorspace
        img.pack()
        return img

    bpy_mats = {}
    img_count = 0
    for m in materials:
        mat = bpy.data.materials.new(m.name)
        mat.use_nodes = True
        nt = mat.node_tree
        shader = nt.nodes.get("Principled BSDF")
        tex_map = _generate_material_textures(m)
        if shader is not None:
            bc_node = nt.nodes.new("ShaderNodeTexImage")
            bc_node.image = load_packed_png(tex_map["baseColor"], f"{m.name}_bc", "sRGB")
            img_count += 1
            mix_node = nt.nodes.new("ShaderNodeMix")
            mix_node.data_type = "RGBA"
            mix_node.blend_type = "MULTIPLY"
            mix_node.inputs["Factor"].default_value = 1.0
            mix_node.inputs["B"].default_value = (*m.base_color, 1.0)
            nt.links.new(bc_node.outputs["Color"], mix_node.inputs["A"])
            nt.links.new(mix_node.outputs["Result"], shader.inputs["Base Color"])

            mr_node = nt.nodes.new("ShaderNodeTexImage")
            mr_node.image = load_packed_png(tex_map["metallicRoughness"], f"{m.name}_mr", "Non-Color")
            img_count += 1
            sep = nt.nodes.new("ShaderNodeSeparateColor")
            nt.links.new(mr_node.outputs["Color"], sep.inputs["Color"])
            nt.links.new(sep.outputs["Green"], shader.inputs["Roughness"])
            nt.links.new(sep.outputs["Blue"], shader.inputs["Metallic"])

            nm_node = nt.nodes.new("ShaderNodeTexImage")
            nm_node.image = load_packed_png(tex_map["normal"], f"{m.name}_nm", "Non-Color")
            img_count += 1
            nmap = nt.nodes.new("ShaderNodeNormalMap")
            nmap.inputs["Strength"].default_value = m.normal_scale
            nt.links.new(nm_node.outputs["Color"], nmap.inputs["Color"])
            nt.links.new(nmap.outputs["Normal"], shader.inputs["Normal"])

            if m.emission_strength > 0.0 and "emissive" in tex_map:
                em_node = nt.nodes.new("ShaderNodeTexImage")
                em_node.image = load_packed_png(tex_map["emissive"], f"{m.name}_em", "sRGB")
                img_count += 1
                em_mix = nt.nodes.new("ShaderNodeMix")
                em_mix.data_type = "RGBA"
                em_mix.blend_type = "MULTIPLY"
                em_mix.inputs["Factor"].default_value = 1.0
                em_mix.inputs["B"].default_value = (*m.emission, 1.0)
                nt.links.new(em_node.outputs["Color"], em_mix.inputs["A"])
                nt.links.new(em_mix.outputs["Result"], shader.inputs["Emission Color"])
                shader.inputs["Emission Strength"].default_value = m.emission_strength
        bpy_mats[m.name] = mat

    created = []
    total_verts = 0
    total_tris = 0
    all_min_y = 1e9
    all_max_y = -1e9
    for idx, m in enumerate(materials):
        v, _, uv, ind = buckets[m.name]
        if not ind:
            continue
        total_verts += len(v)
        total_tris += len(ind) // 3
        for p in v:
            all_min_y = min(all_min_y, p[1])
            all_max_y = max(all_max_y, p[1])
        mesh = bpy.data.meshes.new(f"part_{idx}")
        bl_verts = [(p[0], -p[2], p[1]) for p in v]
        faces = [(ind[i], ind[i + 1], ind[i + 2]) for i in range(0, len(ind), 3)]
        mesh.from_pydata(bl_verts, [], faces)
        uv_layer = mesh.uv_layers.new(name="UVMap")
        for poly in mesh.polygons:
            for loop_idx in poly.loop_indices:
                vi = mesh.loops[loop_idx].vertex_index
                uv_layer.data[loop_idx].uv = uv[vi]
        mesh.materials.append(bpy_mats[m.name])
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
    return total_verts, total_tris, img_count, all_min_y, all_max_y


# ---------------------------------------------------------------------------
# 8 Upgraded Hard-Surface Static Assets (~450-1,400 verts each, minY == 0.0)
# ---------------------------------------------------------------------------

def build_tower_linear():
    mats = [
        MatSpec("ArmorBlue", (0.20, 0.50, 0.82), metallic=0.18, roughness=0.54,
                surface="armor_plate", normal_scale=1.0, seed=11),
        MatSpec("ChassisMetal", (0.30, 0.35, 0.42), metallic=0.88, roughness=0.28,
                surface="brushed_metal", normal_scale=1.0, seed=12),
        MatSpec("GlowBlue", (0.32, 0.86, 1.00), metallic=0.10, roughness=0.20,
                emission=(0.24, 0.84, 1.00), emission_strength=3.3,
                surface="emissive_circuit", normal_scale=0.85, seed=13),
    ]
    parts = [
        # Heavy 12-sided armored pedestal + upper collar (Y=0..0.24)
        PartSpec("cylinder", (0.0, 0.08, 0.0), (0.40, 0.16, 0.40), "ChassisMetal", segments=12, top_scale=0.88),
        PartSpec("bevel_box", (0.0, 0.19, 0.0), (0.54, 0.13, 0.54), "ArmorBlue", top_scale=0.90),
        # 4 beveled corner outrigger feet strictly touching Y=0
        PartSpec("bevel_box", (-0.28, 0.06, 0.25), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("bevel_box", (0.28, 0.06, 0.25), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("bevel_box", (-0.28, 0.06, -0.25), (0.14, 0.12, 0.14), "ChassisMetal"),
        PartSpec("bevel_box", (0.28, 0.06, -0.25), (0.14, 0.12, 0.14), "ChassisMetal"),
        # Swivel turret ring
        PartSpec("cylinder", (0.0, 0.27, -0.02), (0.23, 0.07, 0.23), "ChassisMetal", segments=12),
        # Beveled armored turret housing + side cheek plates + rear vent radiator
        PartSpec("bevel_box", (0.0, 0.45, -0.04), (0.42, 0.34, 0.46), "ArmorBlue", top_scale=0.86),
        PartSpec("bevel_box", (-0.24, 0.46, -0.02), (0.10, 0.28, 0.38), "ChassisMetal"),
        PartSpec("bevel_box", (0.24, 0.46, -0.02), (0.10, 0.28, 0.38), "ChassisMetal"),
        PartSpec("bevel_box", (0.0, 0.44, -0.29), (0.28, 0.22, 0.09), "ChassisMetal"),
        # Top sensor cupola + optics hood
        PartSpec("bevel_box", (0.0, 0.66, -0.08), (0.28, 0.11, 0.30), "ChassisMetal", top_scale=0.82),
        PartSpec("cylinder", (0.0, 0.74, -0.10), (0.07, 0.06, 0.07), "ArmorBlue", segments=10),
        # Twin railgun cylindrical barrels + cooling clamp collars pointing +Z
        PartSpec("cylinder", (-0.105, 0.48, 0.25), (0.044, 0.44, 0.044), "ChassisMetal",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("cylinder", (0.105, 0.48, 0.25), (0.044, 0.44, 0.044), "ChassisMetal",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("bevel_box", (0.0, 0.48, 0.26), (0.29, 0.13, 0.08), "ArmorBlue"),
        PartSpec("bevel_box", (0.0, 0.48, 0.42), (0.30, 0.13, 0.07), "ArmorBlue"),
        # Emissive central accelerator rail, visor & muzzle cores
        PartSpec("box", (0.0, 0.48, 0.27), (0.075, 0.058, 0.36), "GlowBlue"),
        PartSpec("box", (0.0, 0.64, 0.10), (0.18, 0.055, 0.08), "GlowBlue"),
        PartSpec("cylinder", (-0.105, 0.48, 0.48), (0.032, 0.04, 0.032), "GlowBlue",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=8),
        PartSpec("cylinder", (0.105, 0.48, 0.48), (0.032, 0.04, 0.032), "GlowBlue",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=8),
    ]
    return mats, parts


def build_tower_fan():
    mats = [
        MatSpec("ArmorOrange", (0.88, 0.48, 0.16), metallic=0.18, roughness=0.52,
                surface="armor_plate", normal_scale=1.0, seed=21),
        MatSpec("FrameSteel", (0.32, 0.34, 0.39), metallic=0.88, roughness=0.26,
                surface="brushed_metal", normal_scale=1.0, seed=22),
        MatSpec("GlowAmber", (1.00, 0.70, 0.22), metallic=0.10, roughness=0.18,
                emission=(1.00, 0.56, 0.14), emission_strength=3.5,
                surface="emissive_circuit", normal_scale=0.85, seed=23),
    ]
    parts = [
        # High-ground armored hexagonal base + pedestal (Y=0..0.28)
        PartSpec("cylinder", (0.0, 0.06, 0.0), (0.36, 0.12, 0.36), "FrameSteel", segments=12, top_scale=0.86),
        PartSpec("bevel_box", (-0.24, 0.05, 0.22), (0.12, 0.10, 0.12), "FrameSteel"),
        PartSpec("bevel_box", (0.24, 0.05, 0.22), (0.12, 0.10, 0.12), "FrameSteel"),
        PartSpec("bevel_box", (0.0, 0.05, -0.28), (0.16, 0.10, 0.14), "FrameSteel"),
        PartSpec("cylinder", (0.0, 0.21, 0.0), (0.24, 0.20, 0.24), "ArmorOrange", segments=10, top_scale=0.82),
        # Central beveled reactor turret + glowing plasma core dome
        PartSpec("bevel_box", (0.0, 0.44, -0.06), (0.44, 0.26, 0.36), "ArmorOrange", top_scale=0.88),
        PartSpec("cylinder", (0.0, 0.61, -0.06), (0.145, 0.13, 0.145), "GlowAmber", segments=12),
        PartSpec("cylinder", (0.0, 0.69, -0.06), (0.11, 0.04, 0.11), "FrameSteel", segments=12),
        # Wide fan-shaped emitter yoke pointing +Z
        PartSpec("bevel_box", (0.0, 0.46, 0.14), (0.60, 0.15, 0.16), "FrameSteel"),
        # Center barrel + muzzle collar (+Z)
        PartSpec("cylinder", (0.0, 0.47, 0.28), (0.056, 0.27, 0.056), "FrameSteel",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("bevel_box", (0.0, 0.47, 0.34), (0.13, 0.13, 0.06), "ArmorOrange"),
        PartSpec("cylinder", (0.0, 0.47, 0.43), (0.044, 0.05, 0.044), "GlowAmber",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        # Left splayed barrel (-26 deg)
        PartSpec("cylinder", (-0.24, 0.47, 0.25), (0.050, 0.25, 0.050), "FrameSteel",
                 rotation=(math.pi * 0.5, -0.46, 0.0), segments=10),
        PartSpec("box", (-0.31, 0.47, 0.37), (0.075, 0.075, 0.05), "GlowAmber", rotation=(0.0, -0.46, 0.0)),
        # Right splayed barrel (+26 deg)
        PartSpec("cylinder", (0.24, 0.47, 0.25), (0.050, 0.25, 0.050), "FrameSteel",
                 rotation=(math.pi * 0.5, 0.46, 0.0), segments=10),
        PartSpec("box", (0.31, 0.47, 0.37), (0.075, 0.075, 0.05), "GlowAmber", rotation=(0.0, 0.46, 0.0)),
        # Side beveled radiator fins
        PartSpec("bevel_box", (-0.28, 0.45, -0.05), (0.09, 0.22, 0.30), "ArmorOrange"),
        PartSpec("bevel_box", (0.28, 0.45, -0.05), (0.09, 0.22, 0.30), "ArmorOrange"),
    ]
    return mats, parts


def build_tower_pusher():
    mats = [
        MatSpec("ArmorCrimson", (0.80, 0.24, 0.20), metallic=0.16, roughness=0.56,
                surface="armor_plate", normal_scale=1.0, seed=31),
        MatSpec("HydraulicMetal", (0.32, 0.36, 0.42), metallic=0.88, roughness=0.26,
                surface="brushed_metal", normal_scale=1.0, seed=32),
        MatSpec("HazardGlow", (1.00, 0.84, 0.24), metallic=0.10, roughness=0.20,
                emission=(1.00, 0.74, 0.16), emission_strength=3.2,
                surface="emissive_circuit", normal_scale=0.85, seed=33),
        MatSpec("CautionPlate", (0.92, 0.78, 0.26), metallic=0.20, roughness=0.52,
                surface="hazard_stripe", normal_scale=0.95, seed=34),
    ]
    parts = [
        # Heavy wide hydraulic armored chassis (Y=0..0.30)
        PartSpec("bevel_box", (0.0, 0.09, -0.02), (0.64, 0.18, 0.60), "HydraulicMetal", top_scale=0.94),
        PartSpec("bevel_box", (0.0, 0.31, -0.10), (0.52, 0.28, 0.42), "ArmorCrimson", top_scale=0.88),
        # Rear dual hydraulic accumulator tanks + end caps
        PartSpec("cylinder", (-0.17, 0.47, -0.22), (0.085, 0.24, 0.085), "HydraulicMetal", segments=12),
        PartSpec("cylinder", (0.17, 0.47, -0.22), (0.085, 0.24, 0.085), "HydraulicMetal", segments=12),
        PartSpec("cylinder", (-0.17, 0.60, -0.22), (0.068, 0.04, 0.068), "ArmorCrimson", segments=12),
        PartSpec("cylinder", (0.17, 0.60, -0.22), (0.068, 0.04, 0.068), "ArmorCrimson", segments=12),
        # Twin cylindrical hydraulic piston rods pushing toward +Z
        PartSpec("cylinder", (-0.17, 0.32, 0.16), (0.046, 0.28, 0.046), "HydraulicMetal",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("cylinder", (0.17, 0.32, 0.16), (0.046, 0.28, 0.046), "HydraulicMetal",
                 rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        # Wide heavy beveled ramming push-plate facing +Z with hazard trim bumper
        PartSpec("bevel_box", (0.0, 0.34, 0.32), (0.68, 0.44, 0.12), "ArmorCrimson"),
        PartSpec("bevel_box", (0.0, 0.34, 0.39), (0.58, 0.30, 0.05), "HydraulicMetal"),
        PartSpec("box", (0.0, 0.15, 0.39), (0.64, 0.075, 0.045), "CautionPlate", uv_scale=1.5),
        # Emissive warning light bars + top strobe beacon
        PartSpec("box", (-0.22, 0.46, 0.42), (0.15, 0.055, 0.035), "HazardGlow"),
        PartSpec("box", (0.22, 0.46, 0.42), (0.15, 0.055, 0.035), "HazardGlow"),
        PartSpec("bevel_box", (0.0, 0.50, -0.04), (0.20, 0.09, 0.12), "HazardGlow"),
    ]
    return mats, parts


def build_tower_puller():
    mats = [
        MatSpec("ArmorViolet", (0.50, 0.32, 0.78), metallic=0.20, roughness=0.54,
                surface="armor_plate", normal_scale=1.0, seed=41),
        MatSpec("WinchMetal", (0.30, 0.34, 0.40), metallic=0.88, roughness=0.24,
                surface="brushed_metal", normal_scale=1.0, seed=42),
        MatSpec("CoilGlow", (0.66, 0.46, 1.00), metallic=0.10, roughness=0.18,
                emission=(0.56, 0.38, 1.00), emission_strength=3.5,
                surface="emissive_circuit", normal_scale=0.85, seed=43),
    ]
    parts = [
        # Compact anchored octagonal base + side anchor lugs (Y=0..0.18)
        PartSpec("cylinder", (0.0, 0.09, 0.0), (0.37, 0.18, 0.37), "WinchMetal", segments=12, top_scale=0.88),
        PartSpec("bevel_box", (-0.28, 0.05, 0.0), (0.14, 0.10, 0.24), "WinchMetal"),
        PartSpec("bevel_box", (0.28, 0.05, 0.0), (0.14, 0.10, 0.24), "WinchMetal"),
        # Beveled armored winch housing + side brackets
        PartSpec("bevel_box", (0.0, 0.34, -0.06), (0.46, 0.34, 0.44), "ArmorViolet", top_scale=0.90),
        PartSpec("bevel_box", (-0.21, 0.55, -0.08), (0.06, 0.18, 0.22), "WinchMetal"),
        PartSpec("bevel_box", (0.21, 0.55, -0.08), (0.06, 0.18, 0.22), "WinchMetal"),
        # Top cable winch drum (horizontal cylinder along X) + dual induction coil rings
        PartSpec("cylinder", (0.0, 0.57, -0.08), (0.115, 0.36, 0.115), "WinchMetal",
                 rotation=(0.0, 0.0, math.pi * 0.5), segments=14),
        PartSpec("cylinder", (-0.08, 0.57, -0.08), (0.130, 0.055, 0.130), "CoilGlow",
                 rotation=(0.0, 0.0, math.pi * 0.5), segments=14),
        PartSpec("cylinder", (0.08, 0.57, -0.08), (0.130, 0.055, 0.130), "CoilGlow",
                 rotation=(0.0, 0.0, math.pi * 0.5), segments=14),
        # Front magnetic aperture core
        PartSpec("bevel_box", (0.0, 0.36, 0.18), (0.24, 0.18, 0.10), "CoilGlow"),
        # Electromagnetic claw / grapple forks pointing +Z
        PartSpec("bevel_box", (-0.18, 0.36, 0.29), (0.085, 0.13, 0.28), "WinchMetal", rotation=(0.0, 0.18, 0.0)),
        PartSpec("bevel_box", (0.18, 0.36, 0.29), (0.085, 0.13, 0.28), "WinchMetal", rotation=(0.0, -0.18, 0.0)),
        PartSpec("box", (-0.13, 0.36, 0.42), (0.055, 0.075, 0.085), "CoilGlow", rotation=(0.0, -0.45, 0.0)),
        PartSpec("box", (0.13, 0.36, 0.42), (0.055, 0.075, 0.085), "CoilGlow", rotation=(0.0, 0.45, 0.0)),
    ]
    return mats, parts


def build_route_box():
    mats = [
        MatSpec("CrateBody", (0.24, 0.48, 0.46), metallic=0.10, roughness=0.72,
                surface="armor_plate", normal_scale=1.0, seed=51),
        MatSpec("FrameMetal", (0.32, 0.36, 0.42), metallic=0.86, roughness=0.30,
                surface="brushed_metal", normal_scale=1.0, seed=52),
        MatSpec("HazardTrim", (0.90, 0.78, 0.30), metallic=0.16, roughness=0.56,
                surface="hazard_stripe", normal_scale=0.95, seed=53),
    ]
    parts = [
        # Main beveled armored cargo crate (Y=0..0.50)
        PartSpec("bevel_box", (0.0, 0.25, 0.0), (0.72, 0.50, 0.72), "CrateBody"),
        # 4 reinforced metallic corner posts
        PartSpec("bevel_box", (-0.34, 0.26, -0.34), (0.11, 0.52, 0.11), "FrameMetal"),
        PartSpec("bevel_box", (0.34, 0.26, -0.34), (0.11, 0.52, 0.11), "FrameMetal"),
        PartSpec("bevel_box", (-0.34, 0.26, 0.34), (0.11, 0.52, 0.11), "FrameMetal"),
        PartSpec("bevel_box", (0.34, 0.26, 0.34), (0.11, 0.52, 0.11), "FrameMetal"),
        # Top & bottom steel rim frames
        PartSpec("bevel_box", (0.0, 0.032, 0.0), (0.79, 0.064, 0.79), "FrameMetal"),
        PartSpec("bevel_box", (0.0, 0.492, 0.0), (0.79, 0.064, 0.79), "FrameMetal"),
        # Diagonal steel cross braces on all 4 sides
        PartSpec("box", (0.0, 0.26, 0.368), (0.58, 0.072, 0.04), "FrameMetal", rotation=(0.0, 0.0, 0.48)),
        PartSpec("box", (0.0, 0.26, -0.368), (0.58, 0.072, 0.04), "FrameMetal", rotation=(0.0, 0.0, -0.48)),
        PartSpec("box", (0.368, 0.26, 0.0), (0.04, 0.072, 0.58), "FrameMetal", rotation=(0.48, 0.0, 0.0)),
        PartSpec("box", (-0.368, 0.26, 0.0), (0.04, 0.072, 0.58), "FrameMetal", rotation=(-0.48, 0.0, 0.0)),
        # Top tactical hazard tie-down straps + central lock latch
        PartSpec("box", (-0.20, 0.530, 0.0), (0.095, 0.030, 0.76), "HazardTrim", uv_scale=1.4),
        PartSpec("box", (0.20, 0.530, 0.0), (0.095, 0.030, 0.76), "HazardTrim", uv_scale=1.4),
        PartSpec("bevel_box", (0.0, 0.535, 0.0), (0.18, 0.04, 0.22), "FrameMetal"),
    ]
    return mats, parts


def build_pillar():
    mats = [
        MatSpec("WeatheredStone", (0.46, 0.39, 0.32), metallic=0.0, roughness=0.86,
                surface="natural_stone", seed=61),
        MatSpec("CarvedBand", (0.27, 0.252, 0.230), metallic=0.0, roughness=0.83,
                surface="natural_stone", seed=62),
        MatSpec("IronClamp", (0.18, 0.19, 0.198), metallic=0.77, roughness=0.54,
                surface="satin_clamp", seed=63),
    ]
    parts = [
        # Stepped beveled stone plinth base (Y=0..0.26)
        PartSpec("bevel_box", (0.0, 0.075, 0.0), (0.46, 0.15, 0.46), "CarvedBand", top_scale=0.92),
        PartSpec("cylinder", (0.0, 0.20, 0.0), (0.22, 0.11, 0.22), "WeatheredStone", segments=12, top_scale=0.88),
        # Fluted/segmented 12-sided stone shaft (Y=0.25..1.58)
        PartSpec("cylinder", (0.0, 0.56, 0.0), (0.182, 0.62, 0.182), "WeatheredStone", segments=12, top_scale=0.96, uv_scale=1.4),
        PartSpec("cylinder", (0.0, 1.22, 0.0), (0.175, 0.70, 0.175), "WeatheredStone", segments=12, top_scale=0.94, uv_scale=1.4),
        # Lower carved band + bolted iron tension clamp
        PartSpec("cylinder", (0.0, 0.62, 0.0), (0.205, 0.095, 0.205), "CarvedBand", segments=12),
        PartSpec("cylinder", (0.0, 0.62, 0.0), (0.216, 0.036, 0.216), "IronClamp", segments=12),
        PartSpec("box", (0.215, 0.62, 0.0), (0.04, 0.06, 0.07), "IronClamp"),
        PartSpec("box", (-0.215, 0.62, 0.0), (0.04, 0.06, 0.07), "IronClamp"),
        # Upper carved band + bolted iron tension clamp
        PartSpec("cylinder", (0.0, 1.18, 0.0), (0.200, 0.095, 0.200), "CarvedBand", segments=12),
        PartSpec("cylinder", (0.0, 1.18, 0.0), (0.210, 0.036, 0.210), "IronClamp", segments=12),
        PartSpec("box", (0.0, 1.18, 0.210), (0.07, 0.06, 0.04), "IronClamp"),
        PartSpec("box", (0.0, 1.18, -0.210), (0.07, 0.06, 0.04), "IronClamp"),
        # Stepped capital top (Y=1.56..1.80)
        PartSpec("cylinder", (0.0, 1.62, 0.0), (0.215, 0.11, 0.215), "WeatheredStone", segments=12, top_scale=1.14),
        PartSpec("bevel_box", (0.0, 1.74, 0.0), (0.46, 0.12, 0.46), "CarvedBand"),
    ]
    return mats, parts


def build_rubble():
    mats = [
        MatSpec("RockWarm", (0.60, 0.49, 0.39), metallic=0.02, roughness=0.90,
                surface="carved_stone", normal_scale=1.20, seed=71),
        MatSpec("RockSlate", (0.46, 0.43, 0.40), metallic=0.04, roughness=0.86,
                surface="carved_stone", normal_scale=1.15, seed=72),
        MatSpec("DebrisMetal", (0.34, 0.37, 0.41), metallic=0.78, roughness=0.40,
                surface="brushed_metal", normal_scale=1.0, seed=73),
    ]
    parts = [
        # Fractured jagged masonry chunks & fallen pillar drum segments
        PartSpec("cylinder", (-0.06, 0.21, -0.02), (0.24, 0.40, 0.21), "RockWarm",
                 rotation=(0.12, 0.35, -0.14), segments=8, top_scale=0.62),
        PartSpec("cylinder", (0.16, 0.16, 0.10), (0.18, 0.30, 0.16), "RockSlate",
                 rotation=(-0.15, 0.90, 0.18), segments=7, top_scale=0.58),
        PartSpec("bevel_box", (-0.18, 0.12, 0.16), (0.24, 0.20, 0.20), "RockSlate",
                 rotation=(0.10, 0.52, -0.12), top_scale=0.74),
        PartSpec("bevel_box", (0.14, 0.11, -0.18), (0.25, 0.18, 0.21), "RockWarm",
                 rotation=(-0.08, -0.44, 0.10), top_scale=0.70),
        PartSpec("cylinder", (0.02, 0.09, 0.25), (0.13, 0.15, 0.12), "RockWarm",
                 rotation=(0.06, 0.20, 0.08), segments=7, top_scale=0.68),
        PartSpec("bevel_box", (-0.23, 0.08, -0.16), (0.17, 0.13, 0.16), "RockSlate",
                 rotation=(0.0, 0.85, 0.0), top_scale=0.76),
        PartSpec("bevel_box", (0.25, 0.07, -0.02), (0.14, 0.11, 0.15), "RockSlate",
                 rotation=(0.05, -0.60, 0.08), top_scale=0.72),
        # Broken iron pillar band & rebar embedded in rubble
        PartSpec("bevel_box", (0.04, 0.26, 0.06), (0.26, 0.045, 0.075), "DebrisMetal",
                 rotation=(0.25, 0.60, -0.35)),
        PartSpec("cylinder", (-0.10, 0.22, 0.18), (0.018, 0.24, 0.018), "DebrisMetal",
                 rotation=(0.95, 0.40, 0.30), segments=6),
    ]
    return mats, parts


def build_float_pad():
    mats = [
        MatSpec("PontoonTeal", (0.30, 0.355, 0.33), metallic=0.09, roughness=0.83,
                surface="matte_trim", seed=81),
        MatSpec("DeckGrate", (0.236, 0.23, 0.22), metallic=0.16, roughness=0.73,
                surface="matte_deck", seed=82),
        MatSpec("DeckStrip", (0.38, 0.43, 0.42), metallic=0.28, roughness=0.66,
                surface="matte_trim", seed=83),
    ]
    # Strictly grounded at Y = 0.0, top deck alignment rails flush at Y = 0.13 (matches kPadThickness)
    parts = [
        # Four corner buoyant pontoons (Y = 0.0 .. 0.094)
        PartSpec("cylinder", (-0.31, 0.047, -0.31), (0.115, 0.094, 0.115), "PontoonTeal", segments=12),
        PartSpec("cylinder", (0.31, 0.047, -0.31), (0.115, 0.094, 0.115), "PontoonTeal", segments=12),
        PartSpec("cylinder", (-0.31, 0.047, 0.31), (0.115, 0.094, 0.115), "PontoonTeal", segments=12),
        PartSpec("cylinder", (0.31, 0.047, 0.31), (0.115, 0.094, 0.115), "PontoonTeal", segments=12),
        # Perimeter beveled buoyancy bumpers (Y = 0.025 .. 0.105)
        PartSpec("bevel_box", (0.0, 0.065, -0.34), (0.64, 0.08, 0.095), "PontoonTeal"),
        PartSpec("bevel_box", (0.0, 0.065, 0.34), (0.64, 0.08, 0.095), "PontoonTeal"),
        PartSpec("bevel_box", (-0.34, 0.065, 0.0), (0.095, 0.08, 0.64), "PontoonTeal"),
        PartSpec("bevel_box", (0.34, 0.065, 0.0), (0.095, 0.08, 0.64), "PontoonTeal"),
        # Matte deck with shallow drainage grooves (Y = 0.076 .. 0.124)
        PartSpec("bevel_box", (0.0, 0.100, 0.0), (0.76, 0.048, 0.76), "DeckGrate"),
        # Three raised alignment rails flush to Y = 0.130
        PartSpec("box", (-0.23, 0.122, 0.0), (0.075, 0.016, 0.70), "DeckStrip"),
        PartSpec("box", (0.0, 0.122, 0.0), (0.075, 0.016, 0.70), "DeckStrip"),
        PartSpec("box", (0.23, 0.122, 0.0), (0.075, 0.016, 0.70), "DeckStrip"),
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
    selected = args[1:] or list(ASSETS)
    unknown = [filename for filename in selected if filename not in ASSETS]
    if unknown:
        raise SystemExit("Unknown asset(s): " + ", ".join(unknown))
    print(f"Generating {len(selected)} hard-surface PBR GLB assets (256x256 PNGs) into '{out_dir}' ({mode})...")
    for filename in selected:
        builder = ASSETS[filename]
        mats, parts = builder()
        out_path = os.path.join(out_dir, filename)
        verts, tris, imgs, min_y, max_y = exporter(out_path, mats, parts)
        print(
            f"  [OK] {out_path} ({os.path.getsize(out_path)} bytes | "
            f"{verts} verts, {tris} tris, {len(mats)} mats, {imgs} PNGs | "
            f"Y=[{min_y:.4f}, {max_y:.4f}])"
        )


if __name__ == "__main__":
    main()
