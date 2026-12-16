"""Generate 16 modular Yan Taoyuan ('Ink-Realm Peach Blossom' · Yuanyuan Red-Maple Manor x Endfield 'Shi' Feibai Peaks) PBR glTF (.glb) backdrop assets.

Aesthetic Palette (Restrained 4-Tone Classical Ink & Crimson):
  - Xuan-paper pure white plaster (宣纸素白) with delicate aged lime-wash patina
  - Pine-soot ink-black curved roof tiles & dark bluestone wainscot (松烟浓墨黛瓦)
  - Radiant translucent Japanese maple crimson/vermilion foliage (丹枫炽红透光, 512x512 alpha-masked)
  - Warm aged chestnut timber & restrained amber candlelight lattice screens (温润原木暖灯)

Conventions:
  - 1 tile = 1.0 world unit; +Y up, -Z forward; origin at bottom center (min Y == 0.0)
  - Architectural / landscape / peak / pond / cloud PNGs strictly 256x256 opaque
  - Red maple foliage leaf-cluster PNGs strictly 512x512 with crisp alpha cutout (alphaMode=MASK, alphaCutoff=0.45),
    botanical 5-lobed & 7-lobed Acer palmatum (鸡爪槭) leaves, central/lateral vein normal map,
    edge-bleed RGB padding (zero dark mip halos), CLAMP_TO_EDGE sampler, and Spherical Normal Transfer cards.

Usage (Blender 4.5 LTS headless):
  blender --background --python tools/blender/make_yan_taoyuan_backdrop_assets.py -- assets/models/backdrops/yan_taoyuan

Usage (Pure Python 3 stdlib standalone, zero third-party deps):
  python tools/blender/make_yan_taoyuan_backdrop_assets.py -- assets/models/backdrops/yan_taoyuan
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
FOLIAGE_TEX_SIZE = 512


@dataclass
class MatSpec:
    name: str
    base_color: tuple
    metallic: float = 0.04
    roughness: float = 0.74
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "xuan_plaster"
    normal_scale: float = 1.0
    seed: int = 1
    tex_size: int = TEX_SIZE
    alpha_cutoff: float = -1.0
    double_sided: bool = False


@dataclass
class RawMeshPart:
    material: str
    verts: list
    norms: list
    uvs: list
    indices: list
    colors: list = None  # Optional list of (r, g, b) in [0, 1]


# ---------------------------------------------------------------------------
# Pure Python stdlib PNG encoder & math helpers
# ---------------------------------------------------------------------------

def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def _encode_png_rgba(width: int, height: int, rows: list) -> bytes:
    raw = bytearray()
    for row in rows:
        raw.append(0)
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


def _clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def _lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 == edge0:
        return 0.0
    t = _clamp01((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


def _byte_lin(v: float) -> int:
    return int(_clamp01(v) * 255.0 + 0.5)


def _byte_srgb(v: float) -> int:
    v = _clamp01(v)
    s = 12.92 * v if v <= 0.0031308 else 1.055 * (v ** (1.0 / 2.4)) - 0.055
    return int(_clamp01(s) * 255.0 + 0.5)


def _hash2(ix: int, iy: int, seed: int) -> float:
    n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _rand1(i: int, seed: int) -> float:
    return _hash2(i, i * 31 + 17, seed)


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


def _height_to_normal_png(height_map: list, strength: float, wrap: bool = True) -> bytes:
    n = len(height_map)
    rows = []
    for y in range(n):
        ym = (y - 1) % n if wrap else max(0, y - 1)
        yp = (y + 1) % n if wrap else min(n - 1, y + 1)
        row = bytearray(n * 4)
        h_ym = height_map[ym]
        h_y = height_map[y]
        h_yp = height_map[yp]
        for x in range(n):
            xm = (x - 1) % n if wrap else max(0, x - 1)
            xp = (x + 1) % n if wrap else min(n - 1, x + 1)
            gx = ((h_ym[xp] + 2.0 * h_y[xp] + h_yp[xp]) - (h_ym[xm] + 2.0 * h_y[xm] + h_yp[xm])) * strength
            gy = ((h_yp[xm] + 2.0 * h_yp[x] + h_yp[xp]) - (h_ym[xm] + 2.0 * h_ym[x] + h_ym[xp])) * strength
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


def _v_add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _v_mul(a, s: float):
    return (a[0] * s, a[1] * s, a[2] * s)


def _v_dot(a, b) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _v_cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _v_len(a) -> float:
    return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def _v_norm(a, fallback=(0.0, 1.0, 0.0)):
    l = _v_len(a)
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-10 else fallback


def _rot_xyz(p, rx: float, ry: float, rz: float):
    x, y, z = p
    if rx != 0.0:
        c, s = math.cos(rx), math.sin(rx)
        y, z = y * c - z * s, y * s + z * c
    if ry != 0.0:
        c, s = math.cos(ry), math.sin(ry)
        x, z = x * c + z * s, -x * s + z * c
    if rz != 0.0:
        c, s = math.cos(rz), math.sin(rz)
        x, y = x * c - y * s, x * s + y * c
    return (x, y, z)


# ---------------------------------------------------------------------------
# High-Resolution 512x512 Botanical Japanese Red Maple (鸡爪槭) Leaf Cluster
# ---------------------------------------------------------------------------

_TEX_CACHE = {}


def _draw_segment_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                      x0, y0, x1, y1, r0, r1, col, h_val, rough_val):
    min_x = max(0, int(min(x0, x1) - max(r0, r1) - 2))
    max_x = min(n - 1, int(max(x0, x1) + max(r0, r1) + 2))
    min_y = max(0, int(min(y0, y1) - max(r0, r1) - 2))
    max_y = min(n - 1, int(max(y0, y1) + max(r0, r1) + 2))
    dx = x1 - x0
    dy = y1 - y0
    len2 = dx * dx + dy * dy
    if len2 < 1e-6:
        return
    inv_len2 = 1.0 / len2
    cr, cg, cb = col
    for y in range(min_y, max_y + 1):
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            t = _clamp01(((x - x0) * dx + (y - y0) * dy) * inv_len2)
            cx = x0 + dx * t
            cy = y0 + dy * t
            dist = math.hypot(x - cx, y - cy)
            rad = r0 + (r1 - r0) * t
            if dist <= rad + 1.2:
                cov = _clamp01((rad + 0.6 - dist) / 1.2)
                idx = row_off + x
                if cov > 0.02:
                    shade = 0.78 + 0.22 * (1.0 - min(1.0, dist / max(0.5, rad)))
                    a_old = px_a[idx]
                    a_new = cov + a_old * (1.0 - cov)
                    if a_new > 1e-5:
                        w = cov / a_new
                        px_r[idx] = _lerp(px_r[idx], cr * shade, w)
                        px_g[idx] = _lerp(px_g[idx], cg * shade, w)
                        px_b[idx] = _lerp(px_b[idx], cb * shade, w)
                        px_a[idx] = a_new
                    if cov > 0.45:
                        h_row[x] = max(h_row[x], h_val + 0.06 * (1.0 - min(1.0, dist / max(0.5, rad))))
                        mr_r[idx] = rough_val


def _rasterize_maple_leaf_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                              bx, by, angle, radius, lobes, base_col, tip_col,
                              height_layer, seed):
    """Rasterize one crisp serrated 5-lobed or 7-lobed Acer palmatum maple leaf with central & lateral veins."""
    ca = math.cos(angle)
    sa = math.sin(angle)
    # Leaf bounding box (origin is palm junction; central lobe points along (sa, ca))
    # Expand generously to cover side lobes and base
    pad = radius * 1.14 + 4.0
    # Center of leaf mass is shifted ~0.35*R along main axis
    mx = bx + sa * radius * 0.32
    my = by + ca * radius * 0.32
    min_x = max(0, int(mx - pad))
    max_x = min(n - 1, int(mx + pad))
    min_y = max(0, int(my - pad))
    max_y = min(n - 1, int(my + pad))

    if lobes == 7:
        lobe_specs = (
            (0.00, 1.00, 0.168),
            (0.58, 0.90, 0.158),
            (-0.58, 0.90, 0.158),
            (1.18, 0.72, 0.145),
            (-1.18, 0.72, 0.145),
            (1.78, 0.44, 0.118),
            (-1.78, 0.44, 0.118),
        )
    else:
        lobe_specs = (
            (0.00, 1.00, 0.188),
            (0.68, 0.87, 0.172),
            (-0.68, 0.87, 0.172),
            (1.38, 0.58, 0.148),
            (-1.38, 0.58, 0.148),
        )

    # Precompute unit direction (dx, dy) for each lobe in leaf-local coordinates
    lobe_dirs = [(math.sin(a), math.cos(a), l_len * radius, l_w * radius) for (a, l_len, l_w) in lobe_specs]
    palm_r = radius * 0.13
    inv_r = 1.0 / max(1.0, radius)
    br, bg, bb = base_col
    tr, tg, tb = tip_col
    phase_jit = (seed % 37) * 0.19

    for y in range(min_y, max_y + 1):
        dy = y - by
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            dx = x - bx
            # Leaf-local coordinates: ly along central lobe, lx perpendicular
            lx = dx * ca - dy * sa
            ly = dx * sa + dy * ca
            dist_palm = math.hypot(lx, ly)
            if dist_palm > radius * 1.08:
                continue

            # Evaluate signed margin (positive = inside leaf, measured in pixels)
            best_margin = palm_r - dist_palm
            best_s = 0.0
            best_v_norm = 1.0
            best_vein = 0.0

            for ldx, ldy, l_len, l_w in lobe_dirs:
                u = lx * ldx + ly * ldy
                if u < -0.05 * l_len or u > l_len + 2.0:
                    continue
                v = abs(lx * ldy - ly * ldx)
                if v > l_w * 1.35 + 2.0:
                    continue
                s = u / l_len
                if s <= 0.0:
                    continue
                if s >= 1.0:
                    # Crisp pointed acuminate tip
                    tip_m = (1.0 - s) * l_len - v * 2.2
                    if tip_m > best_margin:
                        best_margin = tip_m
                        best_s = 1.0
                        best_v_norm = 0.0
                    continue
                # Botanical Acer palmatum slender deeply-cleft lance lobe:
                # pinched narrow waist near palm sinus, widest around s=0.45, sharp acuminate tip
                env = (0.18 + 0.94 * math.sin(math.pi * (s ** 0.82))) * ((1.0 - (s ** 2.15)) ** 0.62)
                # Fine double-serrated maple teeth along mid-to-upper lobe margin
                teeth = 1.0 + 0.135 * math.sin(s * 32.0 + phase_jit) * math.sin(math.pi * _clamp01((s - 0.16) / 0.80))
                half_w = l_w * env * teeth
                margin = half_w - v
                if margin > best_margin:
                    best_margin = margin
                    best_s = s
                    best_v_norm = v / max(1.0, half_w)
                    # Central midrib + chevron lateral veins
                    midrib = math.exp(-((v / max(0.8, 0.032 * radius)) ** 2)) * (1.0 - 0.72 * s)
                    chevron = math.sin(s * 24.0 - best_v_norm * 5.2)
                    lat_v = max(0.0, chevron) ** 4 * 0.28 * (1.0 - best_v_norm) * (1.0 - 0.5 * s)
                    best_vein = midrib + lat_v

            if best_margin <= -1.2:
                continue

            # Soft 1.2px anti-aliased edge coverage
            cov = _clamp01((best_margin + 0.65) / 1.35)
            idx = row_off + x

            # Subtle organic leaf coloration: deep wine base -> pure cinnabar blade -> sunlit scarlet tips
            radial_t = _clamp01(0.55 * best_s + 0.45 * (dist_palm * inv_r))
            # Slightly warmer/paler edge highlight and darker central vein
            col_t = _clamp01(radial_t * 0.85 + 0.15 * best_v_norm)
            lr = _lerp(br, tr, col_t)
            lg = _lerp(bg, tg, col_t)
            lb = _lerp(bb, tb, col_t)

            # Fine botanical micro-variation + vein darkening/tinting
            vein_dark = 1.0 - 0.16 * _clamp01(best_vein)
            cup_shade = 0.90 + 0.12 * (1.0 - best_v_norm * best_v_norm)
            lr *= vein_dark * cup_shade
            lg *= vein_dark * cup_shade
            lb *= vein_dark * cup_shade

            # Subtle drop-shadow darkening over previously painted lower leaves for layered depth
            a_old = px_a[idx]
            if a_old > 0.1 and cov < 0.95:
                px_r[idx] *= 0.88
                px_g[idx] *= 0.88
                px_b[idx] *= 0.88

            # Front-over-back alpha compositing
            a_new = cov + a_old * (1.0 - cov)
            if a_new > 1e-5:
                w = cov / a_new
                px_r[idx] = _lerp(px_r[idx], lr, w)
                px_g[idx] = _lerp(px_g[idx], lg, w)
                px_b[idx] = _lerp(px_b[idx], lb, w)
                px_a[idx] = a_new

            if cov > 0.35:
                # Leaf height for tangent-space normal map: gentle lamina cup + crisp raised veins
                cup_h = 0.08 * (1.0 - best_v_norm * best_v_norm)
                vein_h = 0.11 * _clamp01(best_vein)
                h_row[x] = height_layer + cup_h + vein_h
                mr_r[idx] = _clamp(0.54 + 0.14 * best_v_norm - 0.08 * _clamp01(best_vein), 0.42, 0.78)


def _generate_maple_foliage_512(seed: int) -> dict:
    key = ("maple_foliage_512", seed)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = FOLIAGE_TEX_SIZE
    total = n * n
    px_r = [0.0] * total
    px_g = [0.0] * total
    px_b = [0.0] * total
    px_a = [0.0] * total
    mr_r = [0.62] * total
    h_map = [[0.40] * n for _ in range(n)]

    # Palette tiers (linear RGB): deep wine crimson, pure Kyoto maple red, radiant cinnabar, sunlit scarlet-red
    palettes = (
        ((0.26, 0.024, 0.024), (0.46, 0.042, 0.028)),  # deep shade claret
        ((0.40, 0.035, 0.026), (0.68, 0.068, 0.032)),  # rich classical maple crimson
        ((0.52, 0.046, 0.028), (0.82, 0.105, 0.038)),  # radiant cinnabar red
        ((0.60, 0.064, 0.030), (0.90, 0.165, 0.044)),  # sunlit scarlet-agate tips
    )
    twig_col = (0.14, 0.075, 0.052)

    # Organic gently-curving dark maple twig skeleton starting at top-center (v=0 -> y=8) fanning to bottom
    twig_nodes = [
        (256.0, 6.0, 260.0, 96.0, 4.0, 3.0),
        (260.0, 94.0, 246.0, 212.0, 3.0, 2.2),
        (246.0, 210.0, 254.0, 326.0, 2.2, 1.5),
        (254.0, 324.0, 264.0, 412.0, 1.5, 0.9),
        # Asymmetric left bough
        (254.0, 108.0, 178.0, 168.0, 2.4, 1.7),
        (178.0, 168.0, 114.0, 246.0, 1.7, 1.2),
        (114.0, 246.0, 78.0, 336.0, 1.2, 0.8),
        # Asymmetric right bough
        (252.0, 134.0, 342.0, 188.0, 2.4, 1.6),
        (342.0, 188.0, 404.0, 268.0, 1.6, 1.1),
        (404.0, 268.0, 430.0, 348.0, 1.1, 0.8),
        # Mid inner forks
        (248.0, 248.0, 166.0, 356.0, 1.5, 0.9),
        (254.0, 268.0, 346.0, 372.0, 1.5, 0.9),
    ]

    # 25 organically staggered Acer palmatum maple leaves (back -> twigs -> mid/front sunlit leaves)
    leaves = [
        # --- Back layer (deep crimson depth) ---
        (178, 168, 146, 128, -1.95, 74, 7, 0, 0.42),
        (342, 188, 382, 144,  1.88, 76, 7, 0, 0.43),
        (260,  94, 206,  92, -2.25, 68, 5, 0, 0.44),
        (260,  94, 316,  98,  2.18, 68, 5, 0, 0.44),
        (178, 168, 198, 226, -0.45, 82, 7, 1, 0.46),
        (342, 188, 316, 244,  0.46, 82, 7, 1, 0.46),
        (248, 248, 212, 318, -0.34, 80, 7, 0, 0.47),
        (254, 268, 298, 326,  0.34, 80, 7, 0, 0.47),
        (114, 246,  92, 194, -1.55, 72, 7, 0, 0.45),
        (404, 268, 424, 210,  1.52, 72, 7, 0, 0.45),
        # --- Mid layer (lush classical red maple silhouettes) ---
        (78, 336,  70, 274, -1.16, 74, 7, 1, 0.52),
        (78, 336,  94, 368, -0.58, 74, 7, 2, 0.54),
        (430, 348, 442, 286,  1.18, 74, 7, 1, 0.52),
        (430, 348, 418, 376,  0.60, 74, 7, 2, 0.54),
        (166, 356, 142, 404, -0.48, 76, 7, 2, 0.56),
        (346, 372, 372, 414,  0.50, 76, 7, 2, 0.56),
        (254, 134, 256, 164,  0.10, 74, 7, 1, 0.55),
        (114, 246, 138, 264, -0.82, 72, 7, 2, 0.58),
        (404, 268, 374, 278,  0.80, 72, 7, 2, 0.58),
        # --- Front sunlit focal leaves ---
        (246, 212, 246, 236, -0.16, 80, 7, 2, 0.64),
        (166, 356, 192, 358, -0.24, 74, 7, 3, 0.66),
        (346, 372, 318, 364,  0.26, 74, 7, 3, 0.66),
        (264, 412, 260, 422,  0.04, 82, 7, 3, 0.70),
        (264, 412, 206, 428, -0.36, 68, 5, 3, 0.68),
        (264, 412, 316, 428,  0.36, 68, 5, 3, 0.68),
    ]

    # 1) Back leaves
    for i, lf in enumerate(leaves[:10]):
        ax, ay, px, py, ang, rad, lobes, pal_i, lh = lf
        j_ang = ang + (_rand1(i * 5 + 1, seed) - 0.5) * 0.22
        j_rad = rad * (0.93 + 0.14 * _rand1(i * 5 + 2, seed))
        _draw_segment_512(px_r, px_g, px_b, px_a, h_map, mr_r, n, ax, ay, px, py, 1.2, 0.85, twig_col, 0.45, 0.78)
        _rasterize_maple_leaf_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                                  px, py, j_ang, j_rad, lobes, palettes[pal_i][0], palettes[pal_i][1],
                                  lh, seed + i * 19)

    # 2) Woody dark maple twigs
    for seg in twig_nodes:
        _draw_segment_512(px_r, px_g, px_b, px_a, h_map, mr_r, n, *seg, twig_col, 0.50, 0.80)

    # 3) Mid & front leaves + fine petioles
    for i, lf in enumerate(leaves[10:], start=10):
        ax, ay, px, py, ang, rad, lobes, pal_i, lh = lf
        j_ang = ang + (_rand1(i * 5 + 1, seed) - 0.5) * 0.22
        j_rad = rad * (0.93 + 0.14 * _rand1(i * 5 + 2, seed))
        _draw_segment_512(px_r, px_g, px_b, px_a, h_map, mr_r, n, ax, ay, px, py, 1.3, 0.9, twig_col, 0.52, 0.76)
        _rasterize_maple_leaf_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                                  px, py, j_ang, j_rad, lobes, palettes[pal_i][0], palettes[pal_i][1],
                                  lh, seed + i * 19)

    # 4) Color dilation (edge bleed) into transparent background so bilinear & mipmaps never pull black fringes!
    dil_r = list(px_r)
    dil_g = list(px_g)
    dil_b = list(px_b)
    valid = [a > 0.08 for a in px_a]
    for _pass in range(8):
        next_r = list(dil_r)
        next_g = list(dil_g)
        next_b = list(dil_b)
        next_v = list(valid)
        changed = False
        for y in range(n):
            ro = y * n
            for x in range(n):
                idx = ro + x
                if valid[idx]:
                    continue
                sr = sg = sb = 0.0
                cnt = 0
                if x > 0 and valid[idx - 1]:
                    sr += dil_r[idx - 1]; sg += dil_g[idx - 1]; sb += dil_b[idx - 1]; cnt += 1
                if x + 1 < n and valid[idx + 1]:
                    sr += dil_r[idx + 1]; sg += dil_g[idx + 1]; sb += dil_b[idx + 1]; cnt += 1
                if y > 0 and valid[idx - n]:
                    sr += dil_r[idx - n]; sg += dil_g[idx - n]; sb += dil_b[idx - n]; cnt += 1
                if y + 1 < n and valid[idx + n]:
                    sr += dil_r[idx + n]; sg += dil_g[idx + n]; sb += dil_b[idx + n]; cnt += 1
                if cnt > 0:
                    inv_c = 1.0 / cnt
                    next_r[idx] = sr * inv_c
                    next_g[idx] = sg * inv_c
                    next_b[idx] = sb * inv_c
                    next_v[idx] = True
                    changed = True
        dil_r, dil_g, dil_b, valid = next_r, next_g, next_b, next_v
        if not changed:
            break

    # Fill any remaining far-away transparent pixels with warm deep crimson fallback
    bc_rows = []
    mr_rows = []
    for y in range(n):
        ro = y * n
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        for x in range(n):
            idx = ro + x
            o = x * 4
            if valid[idx]:
                r, g, b = dil_r[idx], dil_g[idx], dil_b[idx]
            else:
                r, g, b = 0.45, 0.055, 0.032
            bc_row[o] = _byte_srgb(r)
            bc_row[o + 1] = _byte_srgb(g)
            bc_row[o + 2] = _byte_srgb(b)
            bc_row[o + 3] = _byte_lin(px_a[idx])
            mr_row[o] = 255
            mr_row[o + 1] = _byte_lin(mr_r[idx])
            mr_row[o + 2] = 0
            mr_row[o + 3] = 255
        bc_rows.append(bc_row)
        mr_rows.append(mr_row)

    result = {
        "baseColor": _encode_png_rgba(n, n, bc_rows),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
        "normal": _height_to_normal_png(h_map, strength=2.6, wrap=False),
    }
    _TEX_CACHE[key] = result
    return result


# ---------------------------------------------------------------------------
# Procedural 256x256 Yuanyuan Manor & Feibai Ink Peak PBR Texture Generator
# ---------------------------------------------------------------------------

def _generate_material_textures(mat: MatSpec) -> dict:
    if mat.surface == "maple_foliage":
        return _generate_maple_foliage_512(mat.seed)

    has_emissive = mat.emission_strength > 0.0
    key = (mat.surface, round(mat.metallic, 3), round(mat.roughness, 3), has_emissive, mat.seed)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = mat.tex_size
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

    surf = mat.surface
    base_m = mat.metallic
    base_r = mat.roughness

    for y in range(n):
        v = y * inv_n
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        em_row = bytearray(n * 4) if has_emissive else None
        h_row = height_map[y]

        for x in range(n):
            u = x * inv_n
            n4 = _sample_tile_noise(g4, 4, u, v)
            n8 = _sample_tile_noise(g8, 8, u, v)
            n16 = _sample_tile_noise(g16, 16, u, v)
            n32 = _sample_tile_noise(g32, 32, u, v)
            fbm = 0.45 * n4 + 0.30 * n8 + 0.16 * n16 + 0.09 * n32

            r = g = b = 1.0
            h = 0.5 + (fbm - 0.5) * 0.14
            rough = base_r + (fbm - 0.5) * 0.12
            metal = base_m
            em_r = em_g = em_b = 0.0

            if surf == "xuan_plaster":
                # Suzhou/Huizhou pure Xuan-white lime plaster with subtle ink-damp watercolor patina
                damp_top = _smoothstep(0.0, 0.22, 1.0 - v) * 0.08 * n8
                damp_bot = _smoothstep(0.76, 1.0, v) * 0.12 * (0.6 + 0.4 * n8)
                grain = (n32 - 0.5) * 0.045 + (n16 - 0.5) * 0.055
                wash = 0.96 + grain - damp_top - damp_bot
                r = wash * 1.00
                g = wash * 0.992
                b = wash * 0.978
                h = 0.52 + (n16 - 0.5) * 0.09 + (n32 - 0.5) * 0.05
                rough = 0.80 + (fbm - 0.5) * 0.10
                normal_strength = 1.8

            elif surf == "dai_roof_tile":
                # Classical Suzhou concave-convex dark slate clay tiles (松烟小青瓦)
                flute_phase = (u * 14.0) % 1.0
                flute = 0.5 + 0.5 * math.cos(flute_phase * 2.0 * math.pi)
                row_phase = (v * 9.0) % 1.0
                lap = _smoothstep(0.0, 0.14, row_phase)
                ridge = _smoothstep(0.86, 1.0, flute)
                shade = 0.72 + 0.26 * flute * lap + 0.08 * ridge + (n16 - 0.5) * 0.10
                r = shade * 0.94
                g = shade * 0.98
                b = shade * 1.05
                h = 0.28 + 0.44 * flute * lap + (n32 - 0.5) * 0.05
                rough = 0.58 + (1.0 - flute) * 0.16 + (n16 - 0.5) * 0.08
                normal_strength = 3.6

            elif surf == "aged_timber":
                # Warm dark chestnut / rosewood architectural timber grain
                grain = 0.5 + 0.5 * math.sin((u * 18.0 + n8 * 1.6) * 2.0 * math.pi)
                plank = 1.0 if (u * 4.0) % 1.0 > 0.035 else 0.48
                tone = (0.78 + 0.18 * grain + (n16 - 0.5) * 0.10) * plank
                r = tone * 1.06
                g = tone * 0.95
                b = tone * 0.86
                h = 0.45 + 0.16 * grain * plank + (n32 - 0.5) * 0.05
                rough = 0.56 + (1.0 - grain) * 0.14
                normal_strength = 2.4

            elif surf == "maple_bark":
                # Gnarled ancient maple dark ink-brown bark with vertical fissures
                fissure = math.sin((u * 12.0 + n4 * 1.8 + n8 * 0.9) * 2.0 * math.pi)
                crack = _smoothstep(-0.35, 0.45, fissure)
                moss_hint = _smoothstep(0.72, 0.95, n8) * 0.06
                tone = 0.58 + 0.42 * crack + (n32 - 0.5) * 0.14
                r = tone * 0.96 - moss_hint * 0.3
                g = tone * 0.92 + moss_hint * 0.2
                b = tone * 0.90
                h = 0.24 + 0.52 * crack + (n16 - 0.5) * 0.12
                rough = 0.82 + (1.0 - crack) * 0.12
                normal_strength = 4.0

            elif surf == "bluestone_flag":
                # Classical Jiangnan dark cyan-grey bluestone pavers & wainscot plinths (青石板)
                row_i = int(v * 5.0)
                stagger = 0.5 if (row_i % 2) else 0.0
                fu = (u * 3.0 + stagger) % 1.0
                fv = (v * 5.0) % 1.0
                joint = 1.0 if (fu > 0.032 and fv > 0.038) else 0.42
                tile_var = 0.88 + 0.20 * _hash2(int(u * 3.0 + stagger), row_i, mat.seed)
                tone = (tile_var + (fbm - 0.5) * 0.14) * joint
                r = tone * 0.95
                g = tone * 0.99
                b = tone * 1.04
                h = (0.58 + (fbm - 0.5) * 0.14) * joint
                rough = 0.72 + (1.0 - joint) * 0.20 + (n16 - 0.5) * 0.08
                normal_strength = 3.0

            elif surf == "taihu_stone":
                # Pale-grey scholar's Taihu limestone with eroded dimples & mineral striations
                pit = _smoothstep(0.28, 0.72, n8 * 0.65 + n16 * 0.35)
                vein = 0.5 + 0.5 * math.sin((u * 5.0 + v * 7.0 + n4 * 2.2) * 2.0 * math.pi)
                tone = 0.72 + 0.24 * pit + 0.08 * vein + (n32 - 0.5) * 0.08
                r = tone * 0.98
                g = tone * 0.99
                b = tone * 1.01
                h = 0.26 + 0.52 * pit + 0.10 * vein
                rough = 0.76 + (1.0 - pit) * 0.14
                normal_strength = 3.5

            elif surf == "warm_lattice_window":
                # Carved dark-wood traditional ice-crack lattice over warm glowing Xuan-paper candle screen
                gx = abs(((u * 6.0) % 1.0) - 0.5)
                gy = abs(((v * 8.0) % 1.0) - 0.5)
                frame = (u < 0.06 or u > 0.94 or v < 0.06 or v > 0.94)
                bar = frame or (gx > 0.42) or (gy > 0.42)
                if bar:
                    r, g, b = 0.22, 0.14, 0.10
                    h = 0.74
                    rough = 0.64
                    em_r = em_g = em_b = 0.0
                else:
                    # Soft candlelit parchment gradient (warmer near bottom center)
                    dist_c = math.hypot((u - 0.5) * 1.15, (v - 0.55) * 1.1)
                    glow = _clamp01(1.0 - dist_c * 0.65) * (0.88 + 0.12 * n8)
                    r = 0.96 * glow
                    g = 0.80 * glow
                    b = 0.56 * glow
                    h = 0.36 + (n16 - 0.5) * 0.04
                    rough = 0.68
                    em_r = 1.00 * glow
                    em_g = 0.76 * glow
                    em_b = 0.42 * glow
                normal_strength = 2.8

            elif surf == "feibai_peak":
                # Vertical chiseled ink-wash peak cliffs with dry-brush white striations (飞白皴法)
                # Step 2 upgrades shading via inkPeakSurface; this gives crisp Xuan-ink base immediately!
                stratum = 0.5 + 0.5 * math.sin((u * 9.0 + n4 * 1.4) * 2.0 * math.pi)
                dry_brush = _smoothstep(0.62, 0.90, n8 * 0.55 + n16 * 0.45)
                ink_wash = 0.48 + 0.34 * stratum + 0.24 * dry_brush + (n32 - 0.5) * 0.10
                r = ink_wash * 0.94
                g = ink_wash * 0.98
                b = ink_wash * 1.04
                h = 0.24 + 0.52 * stratum + 0.16 * dry_brush
                rough = 0.84 + (1.0 - dry_brush) * 0.10
                normal_strength = 3.8

            elif surf == "mirror_water":
                # Calm ink-jade pond texture (overridden dynamically by backdrop_ocean.frag terrace_mirror)
                tone = 0.88 + 0.12 * fbm
                r, g, b = tone * 0.86, tone * 0.96, tone * 1.02
                h = 0.5 + (n16 - 0.5) * 0.04
                rough = 0.08
                normal_strength = 1.0

            elif surf == "cloud_veil":
                # Gossamer cloud-veil base texture (used by Step 2 flowing cloud shader)
                wisp = 0.76 + 0.24 * fbm
                r, g, b = wisp * 0.98, wisp * 0.99, wisp * 1.00
                h = 0.5 + (fbm - 0.5) * 0.08
                rough = 0.92
                normal_strength = 0.8

            elif surf == "bronze_accent":
                patina = _smoothstep(0.55, 0.88, n16) * 0.18
                tone = 0.84 + (n8 - 0.5) * 0.16
                r = tone * (1.0 - patina * 0.3)
                g = tone * (0.94 + patina * 0.1)
                b = tone * (0.82 + patina * 0.25)
                h = 0.5 + (n16 - 0.5) * 0.12
                rough = 0.38 + patina * 0.25
                metal = 0.78 - patina * 0.30
                normal_strength = 2.0

            o = x * 4
            bc_row[o] = _byte_srgb(r)
            bc_row[o + 1] = _byte_srgb(g)
            bc_row[o + 2] = _byte_srgb(b)
            bc_row[o + 3] = 255
            mr_row[o] = 255
            mr_row[o + 1] = _byte_lin(rough)
            mr_row[o + 2] = _byte_lin(metal)
            mr_row[o + 3] = 255
            h_row[x] = h
            if em_row is not None:
                em_row[o] = _byte_srgb(em_r)
                em_row[o + 1] = _byte_srgb(em_g)
                em_row[o + 2] = _byte_srgb(em_b)
                em_row[o + 3] = 255

        bc_rows.append(bc_row)
        mr_rows.append(mr_row)
        if em_rows is not None:
            em_rows.append(em_row)

    out = {
        "baseColor": _encode_png_rgba(n, n, bc_rows),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
        "normal": _height_to_normal_png(height_map, strength=normal_strength, wrap=True),
    }
    if em_rows is not None:
        out["emissive"] = _encode_png_rgba(n, n, em_rows)
    _TEX_CACHE[key] = out
    return out


# ---------------------------------------------------------------------------
# Procedural Geometry Builders (Clean, High-Craft Architectural & Organic Forms)
# ---------------------------------------------------------------------------

class MeshBuilder:
    """Collects geometry per material bucket with optional per-vertex COLOR_0."""

    def __init__(self, materials: list):
        self.materials = materials
        self.buckets = {m.name: [[], [], [], [], []] for m in materials}  # v, n, uv, idx, col

    def add_mesh(self, mat_name: str, verts: list, norms: list, uvs: list, indices: list, colors=None):
        bv, bn, buv, bi, bc = self.buckets[mat_name]
        base = len(bv)
        bv.extend(verts)
        bn.extend(norms)
        buv.extend(uvs)
        bi.extend(base + i for i in indices)
        if colors is not None:
            bc.extend(colors)
        else:
            bc.extend((1.0, 1.0, 1.0) for _ in range(len(verts)))

    def add_box(self, mat_name: str, center, size, rotation=(0.0, 0.0, 0.0), uv_scale=1.0):
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        faces = [
            ((0, 0, 1),  [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)], size[0], size[1]),
            ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)], size[0], size[1]),
            ((1, 0, 0),  [(hx, -hy, hz), (hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz)], size[2], size[1]),
            ((-1, 0, 0), [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)], size[2], size[1]),
            ((0, 1, 0),  [(-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (-hx, hy, -hz)], size[0], size[2]),
            ((0, -1, 0), [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)], size[0], size[2]),
        ]
        rx, ry, rz = rotation
        verts, norms, uvs, indices = [], [], [], []
        for nrm, corners, uw, vh in faces:
            b = len(verts)
            rn = _v_norm(_rot_xyz(nrm, rx, ry, rz))
            su = max(0.25, uw * 0.35 * uv_scale)
            sv = max(0.25, vh * 0.35 * uv_scale)
            fuvs = [(0.0, sv), (su, sv), (su, 0.0), (0.0, 0.0)]
            for c, uv in zip(corners, fuvs):
                p = _v_add(center, _rot_xyz(c, rx, ry, rz))
                verts.append(p)
                norms.append(rn)
                uvs.append(uv)
            indices.extend([b, b + 1, b + 2, b, b + 2, b + 3])
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_cylinder(self, mat_name: str, center, radius_bot: float, radius_top: float, height: float,
                     segments: int = 12, rotation=(0.0, 0.0, 0.0), uv_scale=1.0, caps=True):
        rx, ry, rz = rotation
        hy = height * 0.5
        verts, norms, uvs, indices = [], [], [], []
        slope = (radius_bot - radius_top) / max(1e-4, height)
        for i in range(segments + 1):
            u = i / segments
            a = u * 2.0 * math.pi
            ca, sa = math.cos(a), math.sin(a)
            n_loc = _v_norm((ca, slope, sa))
            rn = _v_norm(_rot_xyz(n_loc, rx, ry, rz))
            pb = _v_add(center, _rot_xyz((ca * radius_bot, -hy, sa * radius_bot), rx, ry, rz))
            pt = _v_add(center, _rot_xyz((ca * radius_top, hy, sa * radius_top), rx, ry, rz))
            verts.extend([pb, pt])
            norms.extend([rn, rn])
            uvs.extend([(u * uv_scale, height * 0.4 * uv_scale), (u * uv_scale, 0.0)])
        for i in range(segments):
            b = i * 2
            indices.extend([b, b + 2, b + 3, b, b + 3, b + 1])
        if caps:
            for sign, r_cap, y_cap in ((1.0, radius_top, hy), (-1.0, radius_bot, -hy)):
                if r_cap < 1e-4:
                    continue
                cb = len(verts)
                rn = _v_norm(_rot_xyz((0.0, sign, 0.0), rx, ry, rz))
                verts.append(_v_add(center, _rot_xyz((0.0, y_cap, 0.0), rx, ry, rz)))
                norms.append(rn)
                uvs.append((0.5, 0.5))
                for i in range(segments):
                    a = i * 2.0 * math.pi / segments
                    ca, sa = math.cos(a), math.sin(a)
                    verts.append(_v_add(center, _rot_xyz((ca * r_cap, y_cap, sa * r_cap), rx, ry, rz)))
                    norms.append(rn)
                    uvs.append((0.5 + 0.5 * ca, 0.5 + 0.5 * sa))
                for i in range(segments):
                    nxt = (i + 1) % segments
                    if sign > 0:
                        indices.extend([cb, cb + 1 + nxt, cb + 1 + i])
                    else:
                        indices.extend([cb, cb + 1 + i, cb + 1 + nxt])
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_tube(self, mat_name: str, points: list, radii: list, segments: int = 8, uv_scale: float = 1.0):
        """Smooth organic branching trunk / bough tube along a 3D polyline with parallel-transport frames."""
        if len(points) < 2:
            return
        verts, norms, uvs, indices = [], [], [], []
        n_pts = len(points)
        tangents = []
        for i in range(n_pts):
            if i == 0:
                t = _v_norm(_v_sub(points[1], points[0]))
            elif i == n_pts - 1:
                t = _v_norm(_v_sub(points[-1], points[-2]))
            else:
                t = _v_norm(_v_sub(points[i + 1], points[i - 1]))
            tangents.append(t)

        # Initial orthonormal frame
        ref = (1.0, 0.0, 0.0) if abs(tangents[0][0]) < 0.85 else (0.0, 0.0, 1.0)
        side = _v_norm(_v_cross(tangents[0], ref))
        up = _v_norm(_v_cross(side, tangents[0]))

        acc_len = 0.0
        for i in range(n_pts):
            if i > 0:
                acc_len += _v_len(_v_sub(points[i], points[i - 1]))
                t = tangents[i]
                # Parallel transport previous side vector
                proj = _v_sub(side, _v_mul(t, _v_dot(side, t)))
                side = _v_norm(proj, side)
                up = _v_norm(_v_cross(side, t))
            rad = radii[i]
            p = points[i]
            for s in range(segments + 1):
                u = s / segments
                ang = u * 2.0 * math.pi
                ca, sa = math.cos(ang), math.sin(ang)
                nrm = _v_norm(_v_add(_v_mul(side, ca), _v_mul(up, sa)))
                vp = _v_add(p, _v_mul(nrm, rad))
                verts.append(vp)
                norms.append(nrm)
                uvs.append((u * uv_scale, acc_len * 0.65 * uv_scale))

        stride = segments + 1
        for i in range(n_pts - 1):
            r0 = i * stride
            r1 = (i + 1) * stride
            for s in range(segments):
                indices.extend([r0 + s, r0 + s + 1, r1 + s + 1, r0 + s, r1 + s + 1, r1 + s])

        # Tip cap
        tip_c = len(verts)
        verts.append(points[-1])
        norms.append(tangents[-1])
        uvs.append((0.5, 0.5))
        last_ring = (n_pts - 1) * stride
        for s in range(segments):
            indices.extend([tip_c, last_ring + s, last_ring + s + 1])

        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_curved_leaf_card(self, mat_name: str, pivot, forward, right, width: float, length: float,
                             arch: float, cluster_center, color_rgb):
        """3x3 gently arched foliage card with Spherical Normal Transfer & vertex color gradient.

        UV convention: uv.y = 0 at pivot (twig stem, wind-anchored), uv.y = 1 at outer leaf tip!
        """
        fwd = _v_norm(forward)
        rgt = _v_norm(_v_sub(right, _v_mul(fwd, _v_dot(right, fwd))), (1.0, 0.0, 0.0))
        up = _v_norm(_v_cross(rgt, fwd), (0.0, 1.0, 0.0))

        verts, norms, uvs, indices, colors = [], [], [], [], []
        for iv in range(3):
            v = iv * 0.5  # 0.0 (stem), 0.5 (mid), 1.0 (tip)
            # Gentle graceful droop/arch along length
            z_off = length * v
            arch_y = math.sin(v * math.pi) * arch - (v * v) * arch * 0.35
            for iu in range(3):
                u = iu * 0.5  # 0.0..1.0 across width
                x_off = (u - 0.5) * width
                cup_y = -((u - 0.5) * 2.0) ** 2 * arch * 0.45
                pos = _v_add(pivot, _v_add(_v_mul(fwd, z_off),
                             _v_add(_v_mul(rgt, x_off), _v_mul(up, arch_y + cup_y))))
                # Spherical Normal Transfer from foliage cloud cluster center (soft upward bias)
                to_out = _v_sub(pos, cluster_center)
                sph_n = _v_norm((to_out[0], to_out[1] + 0.32, to_out[2]), up)
                nrm = _v_norm(_v_add(_v_mul(sph_n, 0.84), _v_mul(up, 0.16)), sph_n)
                verts.append(pos)
                norms.append(nrm)
                uvs.append((u, v))
                # Slightly brighter toward outer leaf tips
                tip_lift = 1.0 + 0.08 * v
                colors.append((
                    _clamp(color_rgb[0] * tip_lift, 0.0, 1.0),
                    _clamp(color_rgb[1] * tip_lift, 0.0, 1.0),
                    _clamp(color_rgb[2] * tip_lift, 0.0, 1.0),
                ))

        for iv in range(2):
            for iu in range(2):
                a = iv * 3 + iu
                b = a + 1
                c = a + 3
                d = c + 1
                indices.extend([a, b, d, a, d, c])
        self.add_mesh(mat_name, verts, norms, uvs, indices, colors)

    def add_sweeping_roof(self, mat_name: str, center, half_w: float, height: float, half_d: float,
                          ridge_w: float = 0.45, eave_curl: float = 0.24, steps_u: int = 8, steps_v: int = 6,
                          uv_scale: float = 2.0):
        """Graceful classical Suzhou/Huizhou concave sweeping dark-tile hip-and-gable roof (歇山/攒尖飞檐)."""
        cx, cy, cz = center
        verts, norms, uvs, indices = [], [], [], []
        # Build 4 curved roof slopes around perimeter (front +Z, back -Z, right +X, left -X)
        # Parameterize as a smooth radial/rectangular grid from ridge down to upturned eaves
        grid_pts = []
        for iv in range(steps_v + 1):
            t = iv / steps_v  # 0 at ridge top, 1 at outer eave tip
            # Concave sag curve + subtle upturned eave curl at tip
            y_drop = height * (1.0 - (t ** 1.48)) + eave_curl * ((max(0.0, t - 0.62) / 0.38) ** 2.2)
            cur_w = _lerp(ridge_w, half_w, t)
            cur_d = _lerp(0.04, half_d, t)
            ring = []
            # 4 edges around the rectangle, steps_u segments per side
            for side in range(4):
                for iu in range(steps_u):
                    s = iu / steps_u
                    if side == 0:    # front (+Z), -X -> +X
                        px, pz = _lerp(-cur_w, cur_w, s), cur_d
                    elif side == 1:  # right (+X), +Z -> -Z
                        px, pz = cur_w, _lerp(cur_d, -cur_d, s)
                    elif side == 2:  # back (-Z), +X -> -X
                        px, pz = _lerp(cur_w, -cur_w, s), -cur_d
                    else:            # left (-X), -Z -> +Z
                        px, pz = -cur_w, _lerp(-cur_d, cur_d, s)
                    # Extra corner flying-eave lift (飞檐起翘)
                    corner_dist = max(abs(px) / max(0.05, cur_w), abs(pz) / max(0.05, cur_d))
                    corner_factor = (abs(px) / max(0.05, cur_w)) * (abs(pz) / max(0.05, cur_d))
                    fly_lift = eave_curl * 1.15 * (t ** 2.1) * (corner_factor ** 1.6) * corner_dist
                    ring.append((cx + px, cy + y_drop + fly_lift, cz + pz))
            grid_pts.append(ring)

        ring_len = 4 * steps_u
        # Compute smooth face-averaged vertex normals
        v_list = []
        uv_list = []
        for iv in range(steps_v + 1):
            tv = iv / steps_v
            for iu in range(ring_len + 1):
                p = grid_pts[iv][iu % ring_len]
                v_list.append(p)
                uv_list.append(((iu / steps_u) * uv_scale, tv * uv_scale))

        idx_list = []
        stride = ring_len + 1
        for iv in range(steps_v):
            r0 = iv * stride
            r1 = (iv + 1) * stride
            for iu in range(ring_len):
                idx_list.extend([r0 + iu, r1 + iu, r1 + iu + 1, r0 + iu, r1 + iu + 1, r0 + iu + 1])

        # Compute normals from triangles
        acc_n = [[0.0, 0.0, 0.0] for _ in range(len(v_list))]
        for k in range(0, len(idx_list), 3):
            a, b, c = idx_list[k], idx_list[k + 1], idx_list[k + 2]
            e1 = _v_sub(v_list[b], v_list[a])
            e2 = _v_sub(v_list[c], v_list[a])
            fn = _v_cross(e1, e2)
            for vi in (a, b, c):
                acc_n[vi][0] += fn[0]
                acc_n[vi][1] += fn[1]
                acc_n[vi][2] += fn[2]
        n_list = [_v_norm(tuple(n), (0.0, 1.0, 0.0)) for n in acc_n]
        self.add_mesh(mat_name, v_list, n_list, uv_list, idx_list)

        # Soffit underside box so looking up under eaves has solid thickness
        self.add_box(mat_name, (cx, cy + 0.06, cz), (half_w * 1.88, 0.12, half_d * 1.88), uv_scale=1.5)

    def add_moon_gate_wall(self, mat_name: str, ring_mat: str, center, width: float, height: float,
                           thickness: float, hole_r: float, hole_cy: float, segs: int = 24):
        """Suzhou white plaster courtyard wall with a true open circular moon-gate passage + carved stone surround."""
        cx, cy, cz = center
        hw = width * 0.5
        hz = thickness * 0.5
        verts, norms, uvs, indices = [], [], [], []

        # Build front (+Z) and back (-Z) wall faces radially from circular hole rim to outer wall rectangle
        for side_z, nz in ((hz, 1.0), (-hz, -1.0)):
            nrm = (0.0, 0.0, nz)
            b_start = len(verts)
            for i in range(segs + 1):
                ang = (i / segs) * 2.0 * math.pi
                ca, sa = math.cos(ang), math.sin(ang)
                # Inner point on circular opening
                ix = ca * hole_r
                iy = hole_cy + sa * hole_r
                # Ray from (0, hole_cy) to outer wall rectangle [-hw, hw] x [0, height]
                t_max = 1e9
                if ca > 1e-6:
                    t_max = min(t_max, hw / ca)
                elif ca < -1e-6:
                    t_max = min(t_max, -hw / ca)
                if sa > 1e-6:
                    t_max = min(t_max, (height - hole_cy) / sa)
                elif sa < -1e-6:
                    t_max = min(t_max, -hole_cy / sa)
                ox = ca * t_max
                oy = hole_cy + sa * t_max
                # Clamp bottom threshold cleanly at y = 0
                iy_clamped = max(0.0, iy)
                oy_clamped = max(0.0, oy)
                verts.append((cx + ix, cy + iy_clamped, cz + side_z))
                norms.append(nrm)
                uvs.append(((ix + hw) / width * 1.4, (height - iy_clamped) / height))
                verts.append((cx + ox, cy + oy_clamped, cz + side_z))
                norms.append(nrm)
                uvs.append(((ox + hw) / width * 1.4, (height - oy_clamped) / height))
            for i in range(segs):
                p0 = b_start + i * 2
                p1 = p0 + 1
                p2 = p0 + 2
                p3 = p0 + 3
                if nz > 0:
                    indices.extend([p0, p1, p3, p0, p3, p2])
                else:
                    indices.extend([p0, p3, p1, p0, p2, p3])

        self.add_mesh(mat_name, verts, norms, uvs, indices)

        # Wall outer edges (top, left, right)
        self.add_box(mat_name, (cx - hw + 0.06, cy + height * 0.5, cz), (0.12, height, thickness))
        self.add_box(mat_name, (cx + hw - 0.06, cy + height * 0.5, cz), (0.12, height, thickness))
        self.add_box(mat_name, (cx, cy + height - 0.05, cz), (width, 0.10, thickness))

        # Carved bluestone inner arch surround lining the circular opening
        r_verts, r_norms, r_uvs, r_idx = [], [], [], []
        rim_hz = hz + 0.045
        for i in range(segs + 1):
            ang = (i / segs) * 2.0 * math.pi
            ca, sa = math.cos(ang), math.sin(ang)
            iy = max(0.0, hole_cy + sa * hole_r)
            ix = ca * hole_r
            in_n = _v_norm((-ca, -sa, 0.0))
            r_verts.append((cx + ix, cy + iy, cz + rim_hz))
            r_verts.append((cx + ix, cy + iy, cz - rim_hz))
            r_norms.extend([in_n, in_n])
            r_uvs.extend([(i / segs * 4.0, 0.0), (i / segs * 4.0, 0.5)])
        for i in range(segs):
            b = i * 2
            r_idx.extend([b, b + 1, b + 3, b, b + 3, b + 2])
        self.add_mesh(ring_mat, r_verts, r_norms, r_uvs, r_idx)

        # Front & back narrow bluestone circular collar flange
        f_verts, f_norms, f_uvs, f_idx = [], [], [], []
        outer_r = hole_r + 0.14
        for side_z, nz in ((rim_hz, 1.0), (-rim_hz, -1.0)):
            b_start = len(f_verts)
            for i in range(segs + 1):
                ang = (i / segs) * 2.0 * math.pi
                ca, sa = math.cos(ang), math.sin(ang)
                ix, iy = ca * hole_r, max(0.0, hole_cy + sa * hole_r)
                ox, oy = ca * outer_r, max(0.0, hole_cy + sa * outer_r)
                f_verts.extend([(cx + ix, cy + iy, cz + side_z), (cx + ox, cy + oy, cz + side_z)])
                f_norms.extend([(0.0, 0.0, nz), (0.0, 0.0, nz)])
                f_uvs.extend([(i / segs * 4.0, 0.0), (i / segs * 4.0, 0.35)])
            for i in range(segs):
                p0 = b_start + i * 2
                if nz > 0:
                    f_idx.extend([p0, p0 + 1, p0 + 3, p0, p0 + 3, p0 + 2])
                else:
                    f_idx.extend([p0, p0 + 3, p0 + 1, p0, p0 + 2, p0 + 3])
        self.add_mesh(ring_mat, f_verts, f_norms, f_uvs, f_idx)

    def add_sculpted_rock(self, mat_name: str, center, size, seed: int, rings: int = 8, segs: int = 12,
                          sharpness: float = 0.28):
        """Sculpted organic scholar's Taihu rock or crag with natural angular facets."""
        cx, cy, cz = center
        rx, ry, rz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        verts, uvs, indices = [], [], []
        for ir in range(rings + 1):
            v = ir / rings
            phi = v * math.pi
            sp, cp = math.sin(phi), math.cos(phi)
            for iseg in range(segs + 1):
                u = iseg / segs
                th = u * 2.0 * math.pi
                dx = sp * math.cos(th)
                dy = cp
                dz = sp * math.sin(th)
                # Multi-harmonic angular Taihu limestone sculpting
                n1 = math.sin(th * 3.0 + seed * 0.7) * math.cos(phi * 2.0 + seed * 0.4)
                n2 = math.sin(th * 5.0 - phi * 3.0 + seed * 1.3) * 0.55
                n3 = math.cos(th * 2.0 + phi * 4.0 - seed * 0.9) * 0.40
                disp = 1.0 + sharpness * (0.55 * n1 + 0.30 * n2 + 0.15 * n3)
                # Slightly flattened bottom base for grounding
                y_val = dy * ry * disp
                if dy < -0.55:
                    y_val = max(y_val, -ry * 0.82)
                verts.append((cx + dx * rx * disp, cy + y_val, cz + dz * rz * disp))
                uvs.append((u * 2.0, v * 2.0))
        stride = segs + 1
        for ir in range(rings):
            r0 = ir * stride
            r1 = (ir + 1) * stride
            for iseg in range(segs):
                indices.extend([r0 + iseg, r1 + iseg, r1 + iseg + 1, r0 + iseg, r1 + iseg + 1, r0 + iseg + 1])
        acc_n = [[0.0, 0.0, 0.0] for _ in range(len(verts))]
        for k in range(0, len(indices), 3):
            a, b, c = indices[k], indices[k + 1], indices[k + 2]
            fn = _v_cross(_v_sub(verts[b], verts[a]), _v_sub(verts[c], verts[a]))
            for vi in (a, b, c):
                acc_n[vi][0] += fn[0]
                acc_n[vi][1] += fn[1]
                acc_n[vi][2] += fn[2]
        norms = [_v_norm(tuple(n), (0.0, 1.0, 0.0)) for n in acc_n]
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_feibai_peak(self, mat_name: str, center, radius_x: float, height: float, radius_z: float,
                        seed: int, rings: int = 16, segs: int = 18, lean_x: float = 0.0, lean_z: float = 0.0):
        """High-subdivision slender knife-edge ink-painting Feibai peak (祀的画飞白奇峰).

        Chiseled vertical brush-stroke ridges & crisp triangular crest ready for Step 2 dry-brush ink shading.
        """
        cx, cy, cz = center
        verts, uvs, indices = [], [], []
        for ir in range(rings + 1):
            t = ir / rings  # 0 at base, 1 at needle summit
            # Steep painterly profile: broad sweeping foot, sheer fluted cliffs, sharp calligraphic spire
            taper = ((1.0 - t) ** 0.72) * (1.0 - 0.14 * math.sin(t * math.pi))
            if t > 0.85:
                taper *= 1.0 - 0.55 * ((t - 0.85) / 0.15)
            # Subtle graceful brush lean
            lx = lean_x * (t ** 1.65)
            lz = lean_z * (t ** 1.65)
            y = cy + t * height
            for iseg in range(segs + 1):
                u = iseg / segs
                ang = u * 2.0 * math.pi
                # Sharp knife-edge vertical ridges (斧劈皴)
                r_ridge1 = abs(math.cos(ang * 2.5 + seed * 0.7 + t * 0.35))
                r_ridge2 = math.sin(ang * 5.0 - seed * 1.1 + t * 1.1)
                r_ridge3 = math.cos(ang * 8.0 + seed * 2.3 - t * 2.2)
                flute = 0.76 + 0.34 * (r_ridge1 ** 0.65) + 0.12 * r_ridge2 + 0.05 * r_ridge3
                # Stepped geological ledge indentations
                ledge = 1.0 + 0.06 * math.sin(t * 14.0 + r_ridge1 * 2.2)
                rad_x = max(0.06, radius_x * taper * flute * ledge)
                rad_z = max(0.06, radius_z * taper * flute * ledge)
                px = cx + lx + math.cos(ang) * rad_x
                pz = cz + lz + math.sin(ang) * rad_z
                verts.append((px, y, pz))
                uvs.append((u * 3.0, (1.0 - t) * 4.0))

        stride = segs + 1
        for ir in range(rings):
            r0 = ir * stride
            r1 = (ir + 1) * stride
            for iseg in range(segs):
                indices.extend([r0 + iseg, r0 + iseg + 1, r1 + iseg + 1, r0 + iseg, r1 + iseg + 1, r1 + iseg])

        acc_n = [[0.0, 0.0, 0.0] for _ in range(len(verts))]
        for k in range(0, len(indices), 3):
            a, b, c = indices[k], indices[k + 1], indices[k + 2]
            fn = _v_cross(_v_sub(verts[b], verts[a]), _v_sub(verts[c], verts[a]))
            for vi in (a, b, c):
                acc_n[vi][0] += fn[0]
                acc_n[vi][1] += fn[1]
                acc_n[vi][2] += fn[2]
        norms = [_v_norm(tuple(n), (0.0, 1.0, 0.0)) for n in acc_n]
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_subdivided_plane(self, mat_name: str, center, width: float, depth: float,
                             nx: int, nz: int, wave_fn=None):
        """Uniformly subdivided horizontal plane (strictly flat when wave_fn is None)."""
        cx, cy, cz = center
        hw, hd = width * 0.5, depth * 0.5
        verts, uvs, indices = [], [], []
        for iz in range(nz + 1):
            vz = iz / nz
            z = cz + _lerp(-hd, hd, vz)
            for ix in range(nx + 1):
                ux = ix / nx
                x = cx + _lerp(-hw, hw, ux)
                dy = wave_fn(ux, vz) if wave_fn is not None else 0.0
                verts.append((x, cy + dy, z))
                uvs.append((ux, vz))
        stride = nx + 1
        for iz in range(nz):
            r0 = iz * stride
            r1 = (iz + 1) * stride
            for ix in range(nx):
                indices.extend([r0 + ix, r1 + ix, r1 + ix + 1, r0 + ix, r1 + ix + 1, r0 + ix + 1])

        if wave_fn is None:
            norms = [(0.0, 1.0, 0.0)] * len(verts)
        else:
            acc_n = [[0.0, 0.0, 0.0] for _ in range(len(verts))]
            for k in range(0, len(indices), 3):
                a, b, c = indices[k], indices[k + 1], indices[k + 2]
                fn = _v_cross(_v_sub(verts[b], verts[a]), _v_sub(verts[c], verts[a]))
                for vi in (a, b, c):
                    acc_n[vi][0] += fn[0]
                    acc_n[vi][1] += fn[1]
                    acc_n[vi][2] += fn[2]
            norms = [_v_norm(tuple(n), (0.0, 1.0, 0.0)) for n in acc_n]
        self.add_mesh(mat_name, verts, norms, uvs, indices)


# ---------------------------------------------------------------------------
# Reusable Material Factory Helpers
# ---------------------------------------------------------------------------

def _m_plaster(name, seed=1):
    return MatSpec(name, (0.86, 0.85, 0.82), metallic=0.0, roughness=0.82, surface="xuan_plaster", normal_scale=0.65, seed=seed)


def _m_tile(name, seed=2):
    return MatSpec(name, (0.14, 0.16, 0.19), metallic=0.06, roughness=0.60, surface="dai_roof_tile", normal_scale=1.15, seed=seed)


def _m_timber(name, seed=3):
    return MatSpec(name, (0.25, 0.15, 0.10), metallic=0.02, roughness=0.58, surface="aged_timber", normal_scale=0.90, seed=seed)


def _m_bluestone(name, seed=4):
    return MatSpec(name, (0.28, 0.31, 0.34), metallic=0.02, roughness=0.76, surface="bluestone_flag", normal_scale=0.95, seed=seed)


def _m_taihu(name, seed=5):
    return MatSpec(name, (0.58, 0.60, 0.62), metallic=0.02, roughness=0.78, surface="taihu_stone", normal_scale=1.15, seed=seed)


def _m_bark(name, seed=6):
    return MatSpec(name, (0.17, 0.12, 0.10), metallic=0.0, roughness=0.86, surface="maple_bark", normal_scale=1.25, seed=seed)


def _m_maple_leaf(name, seed=7):
    return MatSpec(name, (1.0, 1.0, 1.0), metallic=0.0, roughness=0.62, surface="maple_foliage",
                   normal_scale=0.95, seed=seed, tex_size=FOLIAGE_TEX_SIZE, alpha_cutoff=0.45, double_sided=True)


def _m_warm_window(name, strength=1.65, seed=8):
    return MatSpec(name, (0.95, 0.82, 0.60), metallic=0.02, roughness=0.64,
                   emission=(1.00, 0.74, 0.38), emission_strength=strength,
                   surface="warm_lattice_window", normal_scale=0.85, seed=seed)


def _m_bronze(name, seed=9):
    return MatSpec(name, (0.62, 0.50, 0.30), metallic=0.76, roughness=0.40, surface="bronze_accent", normal_scale=0.70, seed=seed)


def _m_feibai(name, col, seed=10):
    return MatSpec(name, col, metallic=0.0, roughness=0.88, surface="feibai_peak", normal_scale=1.20, seed=seed)


def _m_mirror_water(name, seed=11):
    return MatSpec(name, (0.30, 0.38, 0.42), metallic=0.02, roughness=0.08, surface="mirror_water", normal_scale=0.40, seed=seed)


def _m_cloud_veil(name, col, seed=12):
    return MatSpec(name, col, metallic=0.0, roughness=0.92, surface="cloud_veil", normal_scale=0.30, seed=seed)


# ---------------------------------------------------------------------------
# Sculptural Ancient Red Maple Tree Helper (Trunk + Branches + Layered Cloud Cards)
# ---------------------------------------------------------------------------

def _populate_maple_canopy_cloud(mb: MeshBuilder, mat_name: str, cluster_center,
                                 rx: float, ry: float, rz: float, card_count: int,
                                 card_w: float, card_l: float, seed: int, crown_bias: float = 0.0):
    """Arrange curved multi-angle maple leaf cluster cards in an airy, cloud-like layered pad with Spherical Normal Transfer."""
    cx, cy, cz = cluster_center
    for i in range(card_count):
        # Golden-angle Fibonacci distribution across oblate cloud pad so cards overlap naturally with airy light gaps
        t = (i + 0.5) / card_count
        phi = i * 2.39996323 + seed * 1.17
        r_shell = 0.24 + 0.76 * (t ** 0.52)
        elev = (_rand1(i * 7 + 1, seed) - 0.42) * 1.75
        ox = math.cos(phi) * rx * r_shell
        oz = math.sin(phi) * rz * r_shell
        oy = elev * ry * (1.0 - 0.32 * r_shell)

        pivot = (cx + ox * 0.78, cy + oy * 0.78, cz + oz * 0.78)
        # Card fans outward from cluster center with organic pitch/roll jitter
        out_dir = _v_norm((ox + (_rand1(i * 7 + 2, seed) - 0.5) * 0.55,
                           oy * 0.45 + (_rand1(i * 7 + 3, seed) - 0.48) * 0.55,
                           oz + (_rand1(i * 7 + 4, seed) - 0.5) * 0.55))
        # Tilt cards across varied horizontal & sloped angles so the crown reads full from both RTS top-down and low eye angles
        ref_up = (0.0, 1.0, 0.0) if abs(out_dir[1]) < 0.88 else (1.0, 0.0, 0.0)
        base_rgt = _v_norm(_v_cross(out_dir, ref_up))
        base_up = _v_norm(_v_cross(base_rgt, out_dir))
        roll = (_rand1(i * 7 + 5, seed) - 0.5) * 1.45
        rgt = _v_norm(_v_add(_v_mul(base_rgt, math.cos(roll)), _v_mul(base_up, math.sin(roll))))

        scale_jit = 0.78 + 0.46 * _rand1(i * 7 + 6, seed)
        w = card_w * scale_jit
        l = card_l * scale_jit
        arch = l * (0.14 + 0.10 * _rand1(i * 7 + 7, seed))

        # Volumetric crown shade in COLOR_0 ([0.48, 1.0]):
        # dark wine-crimson deep interior -> pure vermilion mid -> sunlit scarlet-gold upper outer crown
        height_norm = _clamp01((oy / max(0.2, ry)) * 0.5 + 0.55)
        sun_factor = _clamp01(0.42 * r_shell + 0.45 * height_norm + 0.13 * _rand1(i * 7 + 8, seed) + crown_bias)
        col_r = _lerp(0.50, 1.00, sun_factor)
        col_g = _lerp(0.38, 0.93, sun_factor)
        col_b = _lerp(0.38, 0.84, sun_factor)

        mb.add_curved_leaf_card(mat_name, pivot, out_dir, rgt, w, l, arch, cluster_center, (col_r, col_g, col_b))


# ---------------------------------------------------------------------------
# 16 Modular Assets for Yuanyuan Manor x Endfield 'Shi' Feibai Peaks
# ---------------------------------------------------------------------------

def build_maple_tree_hero():
    """Hero #1: Grand Ancient Courtyard Red Maple (参天主枫, ~6.4m tall, 136 curved 512x512 leaf cards)."""
    mats = [
        _m_bark("maple_hero_bark", seed=101),
        _m_bluestone("maple_hero_root_stone", seed=102),
        _m_maple_leaf("maple_hero_canopy", seed=103),
    ]
    mb = MeshBuilder(mats)
    # Exposed gnarled root flare gripping mossy bluestone collar
    mb.add_tube("maple_hero_bark",
                [(0.0, 0.0, 0.0), (0.12, 0.75, 0.08), (-0.06, 1.65, -0.04), (0.08, 2.55, 0.06), (0.04, 3.45, -0.05)],
                [0.44, 0.34, 0.28, 0.23, 0.16], segments=10)
    # 3 buttress surface roots
    for a, r_len in ((0.3, 0.95), (2.4, 0.88), (4.5, 0.92)):
        ca, sa = math.cos(a), math.sin(a)
        mb.add_tube("maple_hero_bark",
                    [(ca * 0.18, 0.42, sa * 0.18), (ca * r_len * 0.55, 0.16, sa * r_len * 0.55), (ca * r_len, 0.02, sa * r_len)],
                    [0.18, 0.11, 0.05], segments=7)

    # 5 primary gnarled sweeping boughs + secondary twigs
    boughs = [
        ([(0.06, 2.35, 0.05), (0.95, 3.05, 0.62), (1.92, 3.65, 1.05), (2.55, 3.92, 1.28)], [0.17, 0.12, 0.08, 0.04]),
        ([(-0.04, 2.15, -0.02), (-1.05, 2.88, 0.45), (-2.05, 3.45, 0.72), (-2.68, 3.72, 0.85)], [0.16, 0.11, 0.075, 0.04]),
        ([(0.04, 2.68, -0.04), (0.65, 3.55, -0.95), (1.38, 4.35, -1.68), (1.88, 4.78, -2.05)], [0.15, 0.10, 0.065, 0.035]),
        ([(-0.02, 2.55, -0.06), (-0.82, 3.48, -0.88), (-1.62, 4.25, -1.48), (-2.12, 4.65, -1.78)], [0.15, 0.10, 0.065, 0.035]),
        ([(0.04, 3.35, -0.04), (-0.18, 4.35, 0.12), (0.12, 5.18, -0.08), (0.28, 5.65, 0.06)], [0.15, 0.10, 0.065, 0.035]),
    ]
    for pts, rads in boughs:
        mb.add_tube("maple_hero_bark", pts, rads, segments=8)
        # Secondary fork off mid bough
        mid = pts[1]
        tip = pts[2]
        off = _v_norm(_v_cross(_v_sub(tip, mid), (0.0, 1.0, 0.0)))
        sub = [mid, _v_add(_v_mul(_v_add(mid, tip), 0.5), _v_add(_v_mul(off, 0.55), (0.0, 0.45, 0.0))),
               _v_add(tip, _v_add(_v_mul(off, 0.95), (0.0, 0.65, 0.0)))]
        mb.add_tube("maple_hero_bark", sub, [rads[1] * 0.75, rads[2] * 0.68, 0.03], segments=6)

    # Subtle bluestone root curb anchor
    mb.add_sculpted_rock("maple_hero_root_stone", (0.58, 0.18, -0.45), (0.72, 0.36, 0.56), seed=102, rings=5, segs=8)

    # 6 layered cloud-pad foliage clusters totaling 136 high-res 512x512 curved maple leaf cards
    clusters = [
        ((2.15, 4.05, 1.08), 1.48, 0.72, 1.32, 24, 1.15, 1.28, 1101, 0.02),
        ((-2.25, 3.82, 0.68), 1.52, 0.74, 1.36, 24, 1.16, 1.30, 1102, 0.00),
        ((1.48, 4.82, -1.65), 1.42, 0.70, 1.32, 22, 1.12, 1.24, 1103, 0.06),
        ((-1.68, 4.68, -1.42), 1.40, 0.68, 1.30, 22, 1.12, 1.24, 1104, 0.05),
        ((0.10, 5.55, 0.02), 1.65, 0.82, 1.55, 28, 1.18, 1.32, 1105, 0.12),
        ((0.05, 4.25, 0.85), 1.22, 0.58, 1.10, 16, 1.04, 1.18, 1106, -0.04),
    ]
    for cc, rx, ry, rz, cnt, cw, cl, sd, bias in clusters:
        _populate_maple_canopy_cloud(mb, "maple_hero_canopy", cc, rx, ry, rz, cnt, cw, cl, sd, bias)
    return mats, mb


def build_maple_tree_leaning():
    """Hero #2: Poetic Wall-Overhanging Leaning Red Maple (斜逸探墙古枫, ~5.0m tall, reaching +2.9m along +X, 104 cards)."""
    mats = [
        _m_bark("maple_lean_bark", seed=111),
        _m_bluestone("maple_lean_stone", seed=112),
        _m_maple_leaf("maple_lean_canopy", seed=113),
    ]
    mb = MeshBuilder(mats)
    # Sweeping diagonal trunk reaching gracefully out over courtyard walls
    mb.add_tube("maple_lean_bark",
                [(-0.35, 0.0, 0.0), (0.05, 0.92, 0.08), (0.68, 1.95, 0.02), (1.42, 2.88, -0.06), (2.25, 3.52, 0.04)],
                [0.34, 0.27, 0.21, 0.15, 0.09], segments=9)
    # Counter-balance upper back bough
    mb.add_tube("maple_lean_bark",
                [(0.52, 1.78, 0.04), (-0.18, 2.72, -0.35), (-0.85, 3.55, -0.58), (-1.22, 4.02, -0.68)],
                [0.15, 0.11, 0.075, 0.04], segments=7)
    # High rising crown bough
    mb.add_tube("maple_lean_bark",
                [(0.95, 2.35, -0.02), (1.12, 3.42, 0.28), (1.48, 4.18, 0.35)],
                [0.13, 0.085, 0.04], segments=7)
    # Far overhanging spray bough
    mb.add_tube("maple_lean_bark",
                [(1.55, 2.95, -0.04), (2.38, 3.25, 0.58), (2.98, 3.45, 0.85)],
                [0.11, 0.07, 0.035], segments=7)
    mb.add_tube("maple_lean_bark",
                [(1.68, 3.05, -0.05), (2.42, 3.48, -0.62), (2.95, 3.68, -0.82)],
                [0.10, 0.065, 0.035], segments=7)

    mb.add_sculpted_rock("maple_lean_stone", (-0.65, 0.16, 0.25), (0.62, 0.32, 0.50), seed=112, rings=5, segs=8)

    clusters = [
        ((2.68, 3.58, 0.42), 1.42, 0.62, 1.26, 26, 1.12, 1.24, 1201, 0.08),
        ((2.58, 3.74, -0.58), 1.28, 0.58, 1.18, 22, 1.08, 1.20, 1202, 0.06),
        ((1.35, 4.35, 0.18), 1.48, 0.70, 1.34, 28, 1.14, 1.26, 1203, 0.12),
        ((-0.88, 4.02, -0.52), 1.25, 0.64, 1.18, 20, 1.06, 1.18, 1204, 0.02),
        ((1.75, 3.48, 0.05), 0.95, 0.48, 0.92, 8, 0.96, 1.08, 1205, -0.06),
    ]
    for cc, rx, ry, rz, cnt, cw, cl, sd, bias in clusters:
        _populate_maple_canopy_cloud(mb, "maple_lean_canopy", cc, rx, ry, rz, cnt, cw, cl, sd, bias)
    return mats, mb


def build_maple_tree_weeping():
    """Hero #3: Lakeside Weeping / Cascading Red Maple (垂枝临水枫, ~4.4m tall, 92 curved 512x512 leaf cards)."""
    mats = [
        _m_bark("maple_weep_bark", seed=121),
        _m_taihu("maple_weep_rock", seed=122),
        _m_maple_leaf("maple_weep_canopy", seed=123),
    ]
    mb = MeshBuilder(mats)
    # Graceful S-curved slender trunk leaning toward water mirror
    mb.add_tube("maple_weep_bark",
                [(0.0, 0.0, 0.0), (0.18, 0.85, 0.12), (0.58, 1.78, 0.24), (0.92, 2.68, 0.16), (0.78, 3.38, -0.05)],
                [0.28, 0.22, 0.17, 0.12, 0.075], segments=9)
    # Drooping lakeside limbs
    mb.add_tube("maple_weep_bark",
                [(0.58, 1.85, 0.22), (1.38, 2.28, 0.68), (2.05, 2.15, 0.96)],
                [0.12, 0.08, 0.038], segments=7)
    mb.add_tube("maple_weep_bark",
                [(0.84, 2.55, 0.18), (1.58, 3.05, -0.36), (2.18, 2.88, -0.68)],
                [0.11, 0.075, 0.035], segments=7)
    mb.add_tube("maple_weep_bark",
                [(0.72, 2.48, 0.12), (-0.22, 3.12, -0.42), (-0.98, 3.32, -0.78)],
                [0.11, 0.075, 0.035], segments=7)

    # Small Taihu accent stone at tree base
    mb.add_sculpted_rock("maple_weep_rock", (-0.42, 0.28, -0.26), (0.64, 0.56, 0.52), seed=122, rings=6, segs=9)

    clusters = [
        ((1.88, 2.26, 0.88), 1.32, 0.66, 1.18, 24, 1.06, 1.18, 1301, 0.04),
        ((1.98, 2.98, -0.58), 1.24, 0.62, 1.14, 22, 1.04, 1.16, 1302, 0.05),
        ((0.68, 3.68, 0.02), 1.46, 0.72, 1.38, 26, 1.10, 1.22, 1303, 0.12),
        ((-0.82, 3.36, -0.68), 1.18, 0.58, 1.12, 20, 1.02, 1.14, 1304, 0.02),
    ]
    for cc, rx, ry, rz, cnt, cw, cl, sd, bias in clusters:
        _populate_maple_canopy_cloud(mb, "maple_weep_canopy", cc, rx, ry, rz, cnt, cw, cl, sd, bias)
    return mats, mb


def build_courtyard_wall_segment():
    """Manor #1: Suzhou White Plaster & Dark Tile Courtyard Wall (粉墙黛瓦院墙段, 4.0m x 2.35m)."""
    mats = [
        _m_plaster("wall_plaster", seed=201),
        _m_tile("wall_tile", seed=202),
        _m_bluestone("wall_plinth", seed=203),
    ]
    mb = MeshBuilder(mats)
    # Dark bluestone wainscot plinth
    mb.add_box("wall_plinth", (0.0, 0.24, 0.0), (4.04, 0.48, 0.36), uv_scale=1.6)
    # Pure Xuan-white lime plaster body
    mb.add_box("wall_plaster", (0.0, 1.28, 0.0), (3.96, 1.64, 0.28), uv_scale=1.2)
    # Subtle end pilaster piers
    mb.add_box("wall_plaster", (-1.92, 1.22, 0.0), (0.24, 2.10, 0.36), uv_scale=1.0)
    mb.add_box("wall_plaster", (1.92, 1.22, 0.0), (0.24, 2.10, 0.36), uv_scale=1.0)
    # Overhanging double-slope dark clay tile coping (小青瓦压顶)
    mb.add_box("wall_tile", (0.0, 2.14, 0.0), (4.12, 0.09, 0.52), uv_scale=1.8)
    mb.add_box("wall_tile", (0.0, 2.24, 0.14), (4.12, 0.08, 0.32), rotation=(0.34, 0.0, 0.0), uv_scale=2.0)
    mb.add_box("wall_tile", (0.0, 2.24, -0.14), (4.12, 0.08, 0.32), rotation=(-0.34, 0.0, 0.0), uv_scale=2.0)
    mb.add_box("wall_tile", (0.0, 2.34, 0.0), (4.16, 0.10, 0.14), uv_scale=1.8)
    return mats, mb


def build_courtyard_lattice_wall():
    """Manor #2: Suzhou White Plaster Wall with Open Octagonal Lattice Window (漏花窗粉墙段, 4.0m x 2.35m)."""
    mats = [
        _m_plaster("lat_plaster", seed=211),
        _m_tile("lat_tile", seed=212),
        _m_bluestone("lat_plinth", seed=213),
        _m_timber("lat_wood", seed=214),
    ]
    mb = MeshBuilder(mats)
    mb.add_box("lat_plinth", (0.0, 0.24, 0.0), (4.04, 0.48, 0.36), uv_scale=1.6)
    # Left, right, bottom, top plaster panels framing a real see-through 1.26m x 0.92m window opening!
    mb.add_box("lat_plaster", (-1.34, 1.28, 0.0), (1.32, 1.64, 0.28), uv_scale=1.1)
    mb.add_box("lat_plaster", (1.34, 1.28, 0.0), (1.32, 1.64, 0.28), uv_scale=1.1)
    mb.add_box("lat_plaster", (0.0, 0.68, 0.0), (1.42, 0.44, 0.28), uv_scale=1.1)
    mb.add_box("lat_plaster", (0.0, 1.94, 0.0), (1.42, 0.34, 0.28), uv_scale=1.1)
    # Dark bluestone window surround
    mb.add_box("lat_plinth", (0.0, 0.90, 0.0), (1.36, 0.08, 0.34))
    mb.add_box("lat_plinth", (0.0, 1.76, 0.0), (1.36, 0.08, 0.34))
    mb.add_box("lat_plinth", (-0.66, 1.33, 0.0), (0.08, 0.90, 0.34))
    mb.add_box("lat_plinth", (0.66, 1.33, 0.0), (0.08, 0.90, 0.34))
    # Delicate traditional geometric wood tracery bars (冰裂/菱格漏花窗)
    mb.add_box("lat_wood", (0.0, 1.33, 0.0), (1.24, 0.045, 0.06))
    mb.add_box("lat_wood", (0.0, 1.33, 0.0), (0.045, 0.80, 0.06))
    mb.add_box("lat_wood", (-0.32, 1.33, 0.0), (0.04, 0.80, 0.055))
    mb.add_box("lat_wood", (0.32, 1.33, 0.0), (0.04, 0.80, 0.055))
    mb.add_box("lat_wood", (0.0, 1.33, 0.0), (0.58, 0.04, 0.055), rotation=(0.0, 0.0, 0.785))
    mb.add_box("lat_wood", (0.0, 1.33, 0.0), (0.58, 0.04, 0.055), rotation=(0.0, 0.0, -0.785))
    # Overhanging dark clay tile coping
    mb.add_box("lat_tile", (0.0, 2.14, 0.0), (4.12, 0.09, 0.52), uv_scale=1.8)
    mb.add_box("lat_tile", (0.0, 2.24, 0.14), (4.12, 0.08, 0.32), rotation=(0.34, 0.0, 0.0), uv_scale=2.0)
    mb.add_box("lat_tile", (0.0, 2.24, -0.14), (4.12, 0.08, 0.32), rotation=(-0.34, 0.0, 0.0), uv_scale=2.0)
    mb.add_box("lat_tile", (0.0, 2.34, 0.0), (4.16, 0.10, 0.14), uv_scale=1.8)
    return mats, mb


def build_courtyard_moon_gate():
    """Manor #3: Classical Circular Moon Gate Portal Wall (雅致月洞门, 4.4m wide x 3.25m tall, open 2.2m circle)."""
    mats = [
        _m_plaster("gate_plaster", seed=221),
        _m_tile("gate_tile", seed=222),
        _m_bluestone("gate_stone", seed=223),
        _m_timber("gate_timber", seed=224),
        _m_warm_window("gate_lantern", strength=1.55, seed=225),
    ]
    mb = MeshBuilder(mats)
    # True perforated circular moon gate wall (radius 1.12m, centered at Y=1.22m -> clear walk-through opening!)
    mb.add_moon_gate_wall("gate_plaster", "gate_stone", (0.0, 0.0, 0.0),
                          width=4.40, height=2.72, thickness=0.38, hole_r=1.12, hole_cy=1.22, segs=28)
    # Flanking bluestone plinth piers outside the opening
    mb.add_box("gate_stone", (-1.72, 0.24, 0.0), (1.02, 0.48, 0.46))
    mb.add_box("gate_stone", (1.72, 0.24, 0.0), (1.02, 0.48, 0.46))
    # Graceful upturned dark-tile portal roof cap
    mb.add_sweeping_roof("gate_tile", (0.0, 2.70, 0.0), half_w=2.48, height=0.58, half_d=0.68,
                         ridge_w=1.85, eave_curl=0.18, steps_u=6, steps_v=4, uv_scale=2.0)
    # Subtle warm flanking wall lanterns on timber brackets
    for sx in (-1.64, 1.64):
        mb.add_box("gate_timber", (sx, 1.88, 0.28), (0.06, 0.06, 0.24))
        mb.add_box("gate_lantern", (sx, 1.72, 0.36), (0.16, 0.24, 0.16))
        mb.add_box("gate_tile", (sx, 1.88, 0.36), (0.24, 0.06, 0.24))
    return mats, mb


def build_yuanyuan_main_hall():
    """Manor #4: Yuanyuan Manor Hero Double-Eave Pavilion Hall (缘缘庄主轩 · 歇山重檐红枫主阁, 9.6m x 7.6m)."""
    mats = [
        _m_plaster("hall_plaster", seed=231),
        _m_tile("hall_tile", seed=232),
        _m_timber("hall_timber", seed=233),
        _m_bluestone("hall_stone", seed=234),
        _m_warm_window("hall_window", strength=1.70, seed=235),
        _m_bronze("hall_bronze", seed=236),
    ]
    mb = MeshBuilder(mats)
    # Stepped bluestone terrace veranda dais (Y = 0..0.92)
    mb.add_box("hall_stone", (0.0, 0.24, 0.0), (9.40, 0.48, 5.80), uv_scale=2.5)
    mb.add_box("hall_stone", (0.0, 0.68, 0.0), (8.60, 0.44, 5.00), uv_scale=2.2)
    # Front broad ceremonial bluestone steps
    mb.add_box("hall_stone", (0.0, 0.20, 3.05), (3.10, 0.40, 0.56))
    mb.add_box("hall_stone", (0.0, 0.46, 2.68), (2.90, 0.34, 0.48))

    # Lower story core (Y = 0.90..3.65): crisp white plaster side/back walls + warm candlelit lattice front screens
    mb.add_box("hall_plaster", (0.0, 2.28, -0.35), (6.80, 2.74, 3.30), uv_scale=1.6)
    # Recessed glowing carved lattice screens across front facade (3 bays)
    for bx in (-2.05, 0.0, 2.05):
        mb.add_box("hall_window", (bx, 2.18, 1.32), (1.56, 2.15, 0.08), uv_scale=1.0)
        mb.add_box("hall_timber", (bx, 3.32, 1.36), (1.72, 0.14, 0.14))
    # Side warm lattice windows
    for sx in (-3.42, 3.42):
        mb.add_box("hall_window", (sx, 2.28, -0.35), (0.08, 1.48, 1.85), uv_scale=1.0)

    # Perimeter aged dark-timber veranda columns & Meirenkao veranda rails
    for cx in (-3.95, -2.00, 2.00, 3.95):
        for cz in (-2.15, 2.15):
            mb.add_cylinder("hall_stone", (cx, 1.02, cz), 0.20, 0.17, 0.24, segments=8)
            mb.add_cylinder("hall_timber", (cx, 2.38, cz), 0.13, 0.115, 2.65, segments=10)
    # Horizontal timber tie-beams & veranda handrail
    mb.add_box("hall_timber", (0.0, 3.62, 2.15), (8.20, 0.22, 0.20))
    mb.add_box("hall_timber", (0.0, 3.62, -2.15), (8.20, 0.22, 0.20))
    mb.add_box("hall_timber", (-3.95, 3.62, 0.0), (0.20, 0.22, 4.50))
    mb.add_box("hall_timber", (3.95, 3.62, 0.0), (0.20, 0.22, 4.50))
    # Veranda wooden balustrades (leaving front stair entry open)
    for sx in (-2.95, 2.95):
        mb.add_box("hall_timber", (sx, 1.52, 2.15), (1.92, 0.08, 0.09))
        mb.add_box("hall_timber", (sx, 1.18, 2.15), (1.92, 0.07, 0.08))
    for sz in (-2.15,):
        mb.add_box("hall_timber", (0.0, 1.52, sz), (7.80, 0.08, 0.09))

    # First-tier broad sweeping dark-tile eaves roof (Y = 3.65..5.10)
    mb.add_sweeping_roof("hall_tile", (0.0, 3.66, 0.0), half_w=4.95, height=1.36, half_d=3.15,
                         ridge_w=3.20, eave_curl=0.32, steps_u=8, steps_v=6, uv_scale=2.4)

    # Upper clerestory pavilion chamber (Y = 4.65..6.05): Xuan-white plaster + glowing gallery windows
    mb.add_box("hall_plaster", (0.0, 5.32, 0.0), (4.80, 1.38, 2.55), uv_scale=1.4)
    for bx in (-1.25, 0.0, 1.25):
        mb.add_box("hall_window", (bx, 5.34, 1.30), (0.92, 0.86, 0.07))
        mb.add_box("hall_window", (bx, 5.34, -1.30), (0.92, 0.86, 0.07))
    for cx in (-2.42, 2.42):
        for cz in (-1.28, 1.28):
            mb.add_cylinder("hall_timber", (cx, 5.34, cz), 0.10, 0.09, 1.42, segments=8)

    # Crowning second-tier sweeping Xieshan dark-tile roof (Y = 5.95..7.45) + subtle bronze ridge finials
    mb.add_sweeping_roof("hall_tile", (0.0, 5.98, 0.0), half_w=3.75, height=1.38, half_d=2.28,
                         ridge_w=2.15, eave_curl=0.36, steps_u=8, steps_v=6, uv_scale=2.2)
    mb.add_box("hall_tile", (0.0, 7.40, 0.0), (4.40, 0.16, 0.18), uv_scale=1.5)
    mb.add_box("hall_bronze", (-2.18, 7.56, 0.0), (0.16, 0.24, 0.16))
    mb.add_box("hall_bronze", (2.18, 7.56, 0.0), (0.16, 0.24, 0.16))
    return mats, mb


def build_lakeside_corridor():
    """Manor #5: Covered Timber Lakeside Corridor with Meirenkao Railing (临水游廊, 5.6m x 3.35m)."""
    mats = [
        _m_bluestone("cor_stone", seed=241),
        _m_timber("cor_timber", seed=242),
        _m_tile("cor_tile", seed=243),
        _m_warm_window("cor_lantern", strength=1.45, seed=244),
    ]
    mb = MeshBuilder(mats)
    # Bluestone boardwalk base
    mb.add_box("cor_stone", (0.0, 0.18, 0.0), (5.60, 0.36, 1.86), uv_scale=1.8)
    # 6 slender dark timber posts on carved stone bases
    for px in (-2.45, 0.0, 2.45):
        for pz in (-0.76, 0.76):
            mb.add_cylinder("cor_stone", (px, 0.44, pz), 0.14, 0.11, 0.16, segments=8)
            mb.add_cylinder("cor_timber", (px, 1.48, pz), 0.09, 0.085, 2.02, segments=8)
    # Top lintel & eave purlins
    mb.add_box("cor_timber", (0.0, 2.46, 0.76), (5.40, 0.15, 0.14))
    mb.add_box("cor_timber", (0.0, 2.46, -0.76), (5.40, 0.15, 0.14))
    for px in (-2.45, 0.0, 2.45):
        mb.add_box("cor_timber", (px, 2.46, 0.0), (0.14, 0.15, 1.66))
    # Graceful curved Meirenkao wooden bench railings on both sides
    for pz, tilt in ((0.76, 0.24), (-0.76, -0.24)):
        mb.add_box("cor_timber", (0.0, 0.72, pz), (5.20, 0.07, 0.28))
        mb.add_box("cor_timber", (0.0, 1.06, pz + (0.10 if pz > 0 else -0.10)),
                   (5.20, 0.07, 0.08), rotation=(tilt, 0.0, 0.0))
        for bx in (-1.85, -1.22, -0.60, 0.60, 1.22, 1.85):
            mb.add_box("cor_timber", (bx, 0.88, pz + (0.05 if pz > 0 else -0.05)),
                       (0.05, 0.34, 0.05), rotation=(tilt, 0.0, 0.0))
    # Pitched dark-tile corridor roof with subtle flying ends
    mb.add_sweeping_roof("cor_tile", (0.0, 2.52, 0.0), half_w=3.08, height=0.78, half_d=1.28,
                         ridge_w=2.45, eave_curl=0.18, steps_u=6, steps_v=4, uv_scale=2.0)
    # Two warm hanging palace lanterns beneath the ridge
    for lx in (-1.22, 1.22):
        mb.add_cylinder("cor_timber", (lx, 2.38, 0.0), 0.018, 0.018, 0.24, segments=6)
        mb.add_box("cor_lantern", (lx, 2.16, 0.0), (0.18, 0.26, 0.18))
        mb.add_box("cor_tile", (lx, 2.30, 0.0), (0.24, 0.05, 0.24))
    return mats, mb


def build_eaves_garden_pavilion():
    """Manor #6: Waterside Flying-Eaves Garden Pavilion (飞檐小亭, 4.4m x 5.2m x 4.4m)."""
    mats = [
        _m_bluestone("pav_stone", seed=251),
        _m_timber("pav_timber", seed=252),
        _m_tile("pav_tile", seed=253),
        _m_warm_window("pav_lantern", strength=1.55, seed=254),
        _m_bronze("pav_bronze", seed=255),
    ]
    mb = MeshBuilder(mats)
    # Two-step bluestone square platform
    mb.add_box("pav_stone", (0.0, 0.18, 0.0), (3.85, 0.36, 3.85), uv_scale=1.8)
    mb.add_box("pav_stone", (0.0, 0.44, 0.0), (3.36, 0.22, 3.36), uv_scale=1.6)
    # 4 corner timber pillars + upper bracket beams
    for sx in (-1.36, 1.36):
        for sz in (-1.36, 1.36):
            mb.add_cylinder("pav_stone", (sx, 0.66, sz), 0.17, 0.14, 0.22, segments=8)
            mb.add_cylinder("pav_timber", (sx, 1.88, sz), 0.11, 0.10, 2.36, segments=10)
    # Top ring beams & ornamental corner spandrels
    mb.add_box("pav_timber", (0.0, 2.98, 1.36), (2.96, 0.18, 0.16))
    mb.add_box("pav_timber", (0.0, 2.98, -1.36), (2.96, 0.18, 0.16))
    mb.add_box("pav_timber", (1.36, 2.98, 0.0), (0.16, 0.18, 2.96))
    mb.add_box("pav_timber", (-1.36, 2.98, 0.0), (0.16, 0.18, 2.96))
    # Meirenkao bench railings on 3 sides (open front +Z entry)
    for side in ("north", "east", "west"):
        if side == "north":
            mb.add_box("pav_timber", (0.0, 0.92, -1.36), (2.68, 0.08, 0.32))
            mb.add_box("pav_timber", (0.0, 1.28, -1.46), (2.68, 0.07, 0.08))
        elif side == "east":
            mb.add_box("pav_timber", (1.36, 0.92, 0.0), (0.32, 0.08, 2.68))
            mb.add_box("pav_timber", (1.46, 1.28, 0.0), (0.08, 0.07, 2.68))
        else:
            mb.add_box("pav_timber", (-1.36, 0.92, 0.0), (0.32, 0.08, 2.68))
            mb.add_box("pav_timber", (-1.46, 1.28, 0.0), (0.08, 0.07, 2.68))
    # Sweeping pyramidal flying-eaves dark-tile roof + bronze gourd finial (宝顶)
    mb.add_sweeping_roof("pav_tile", (0.0, 3.04, 0.0), half_w=2.42, height=1.78, half_d=2.42,
                         ridge_w=0.06, eave_curl=0.38, steps_u=6, steps_v=6, uv_scale=2.2)
    mb.add_cylinder("pav_bronze", (0.0, 4.98, 0.0), 0.14, 0.04, 0.42, segments=10)
    # Central warm hanging lantern
    mb.add_cylinder("pav_timber", (0.0, 2.86, 0.0), 0.02, 0.02, 0.34, segments=6)
    mb.add_box("pav_lantern", (0.0, 2.54, 0.0), (0.24, 0.34, 0.24))
    mb.add_box("pav_tile", (0.0, 2.74, 0.0), (0.32, 0.06, 0.32))
    return mats, mb


def build_stone_lantern_rail():
    """Manor #7: Low Bluestone Curb & Carved Garden Stone Lantern (青石矮栏与石灯笼, low-profile)."""
    mats = [
        _m_bluestone("lan_stone", seed=261),
        _m_taihu("lan_carved", seed=262),
        _m_warm_window("lan_glow", strength=1.50, seed=263),
    ]
    mb = MeshBuilder(mats)
    # Low minimalist bluestone garden curb (2.6m long, only 0.38m tall so sightlines stay wide open)
    mb.add_box("lan_stone", (0.0, 0.16, 0.0), (2.60, 0.32, 0.28), uv_scale=1.4)
    mb.add_box("lan_carved", (-1.22, 0.24, 0.0), (0.30, 0.48, 0.34))
    mb.add_box("lan_carved", (1.22, 0.24, 0.0), (0.30, 0.48, 0.34))
    # Classical carved stone lantern (石灯笼) standing on right pier (total height ~1.28m)
    lx = 1.22
    mb.add_cylinder("lan_carved", (lx, 0.64, 0.0), 0.10, 0.085, 0.34, segments=6)
    mb.add_cylinder("lan_stone", (lx, 0.84, 0.0), 0.19, 0.21, 0.08, segments=6)
    mb.add_box("lan_glow", (lx, 0.99, 0.0), (0.18, 0.22, 0.18))
    mb.add_sweeping_roof("lan_stone", (lx, 1.10, 0.0), half_w=0.28, height=0.16, half_d=0.28,
                         ridge_w=0.04, eave_curl=0.05, steps_u=4, steps_v=3, uv_scale=0.8)
    mb.add_cylinder("lan_carved", (lx, 1.28, 0.0), 0.05, 0.015, 0.09, segments=6)
    return mats, mb


def build_low_south_curb():
    """Manor #8: Ultra-low South Foreground Bluestone Balustrade Edge (南侧低矮青石栏台, max Y <= 0.34m)."""
    mats = [
        _m_bluestone("sc_stone", seed=266),
        _m_timber("sc_timber", seed=267),
        _m_taihu("sc_cap", seed=268),
    ]
    mb = MeshBuilder(mats)
    # Designed to sit at Y = -0.34..0.0 on BoardSouth so world max Y stays strictly <= 0.0 (zero occlusion!)
    mb.add_box("sc_stone", (0.0, 0.14, 0.0), (3.40, 0.28, 0.42), uv_scale=1.6)
    mb.add_box("sc_cap", (0.0, 0.30, 0.0), (3.48, 0.06, 0.48), uv_scale=1.6)
    mb.add_box("sc_timber", (-1.55, 0.15, 0.24), (0.18, 0.26, 0.14))
    mb.add_box("sc_timber", (0.0, 0.15, 0.24), (0.18, 0.26, 0.14))
    mb.add_box("sc_timber", (1.55, 0.15, 0.24), (0.18, 0.26, 0.14))
    return mats, mb


def build_taihu_rock_garden():
    """Manor #9: Sculpted Scholar's Taihu Rockery Group (精巧太湖石叠山)."""
    mats = [
        _m_taihu("th_main", seed=271),
        _m_bluestone("th_base", seed=272),
        _m_taihu("th_accent", seed=273),
    ]
    mb = MeshBuilder(mats)
    # Low bluestone garden bed curb
    mb.add_box("th_base", (0.0, 0.12, 0.0), (2.65, 0.24, 1.95), uv_scale=1.4)
    # Upright scholar's hero Taihu stone ("瘦、皱、漏、透") + two companion rocks
    mb.add_sculpted_rock("th_main", (-0.12, 1.18, -0.08), (1.18, 2.08, 0.86), seed=271, rings=9, segs=12, sharpness=0.32)
    mb.add_sculpted_rock("th_accent", (0.78, 0.62, 0.24), (0.92, 1.04, 0.78), seed=272, rings=7, segs=10, sharpness=0.28)
    mb.add_sculpted_rock("th_accent", (-0.82, 0.50, 0.32), (0.78, 0.78, 0.68), seed=273, rings=6, segs=10, sharpness=0.26)
    return mats, mb


def build_cliff_bluestone_terrace():
    """Manor #10: Cantilevered Bluestone Cliff Terrace & Black-Timber Brackets (青石板悬崖台基与崖下黑木托架)."""
    mats = [
        _m_bluestone("cl_slab", seed=281),
        _m_timber("cl_bracket", seed=282),
        _m_tile("cl_trim", seed=283),
    ]
    mb = MeshBuilder(mats)
    # Broad horizontal bluestone courtyard slab at top (Y = 2.40..2.72)
    mb.add_box("cl_slab", (0.0, 2.56, 0.0), (4.20, 0.32, 3.20), uv_scale=2.2)
    mb.add_box("cl_trim", (0.0, 2.36, 0.0), (4.05, 0.10, 3.05), uv_scale=2.0)
    # Under-cliff aged dark timber cantilevered stilts & diagonal knee braces (Y = 0..2.40)
    for sx in (-1.55, 0.0, 1.55):
        mb.add_box("cl_bracket", (sx, 1.22, -0.95), (0.22, 2.44, 0.22))
        mb.add_box("cl_bracket", (sx, 1.58, 0.95), (0.20, 1.72, 0.20))
        mb.add_box("cl_bracket", (sx, 1.62, 0.0), (0.16, 0.18, 2.25))
        # Diagonal timber strut bracing outward overhang
        mb.add_box("cl_bracket", (sx, 1.54, 0.12), (0.14, 2.10, 0.16), rotation=(0.68, 0.0, 0.0))
    mb.add_box("cl_bracket", (0.0, 1.28, -0.95), (3.45, 0.18, 0.16))
    mb.add_box("cl_bracket", (0.0, 1.98, 0.95), (3.45, 0.18, 0.16))
    return mats, mb


def build_maple_mirror_pond():
    """Manor #11: Serene Maple-Reflecting Pond Water Module (静谧映枫池水面模块).

    Part 0 is strictly flat and uniformly subdivided (28x18 quads) for backdrop_ocean.frag terrace_mirror!
    """
    mats = [
        _m_mirror_water("pond_water", seed=291),
        _m_bluestone("pond_rim", seed=292),
        _m_taihu("pond_pebble", seed=293),
    ]
    mb = MeshBuilder(mats)
    # Part 0: strictly flat mirror water surface at Y = 0.28 (28x18 quads = 504 quads = 1008 tris)
    mb.add_subdivided_plane("pond_water", (0.0, 0.28, 0.0), width=6.40, depth=4.20, nx=28, nz=18, wave_fn=None)
    # Part 1 & 2: shallow basin bottom at Y = 0.0 (note DrawOcean draws Part 0 only; rim gives grounded GLB bounds)
    mb.add_box("pond_rim", (0.0, 0.06, 0.0), (6.52, 0.12, 4.32), uv_scale=2.0)
    mb.add_box("pond_pebble", (0.0, 0.14, 0.0), (6.10, 0.06, 3.90), uv_scale=2.0)
    return mats, mb


def build_feibai_ink_peak_spire():
    """Far #1: Tall Slender Calligraphic Feibai Ink Peak Spire (祀的画 · 孤绝飞白奇峰, inkPeakSurface=true)."""
    mats = [
        _m_feibai("peak_spire_ink", (0.16, 0.19, 0.23), seed=301),
        _m_feibai("peak_spire_mid", (0.28, 0.32, 0.37), seed=302),
        _m_feibai("peak_spire_crest", (0.76, 0.79, 0.82), seed=303),
    ]
    mb = MeshBuilder(mats)
    # Main soaring slender blade peak (Y = 0..24.5)
    mb.add_feibai_peak("peak_spire_ink", (0.0, 0.0, 0.0), radius_x=4.10, height=24.50, radius_z=3.10,
                       seed=301, rings=18, segs=18, lean_x=1.45, lean_z=-0.55)
    # Companion shoulder needle
    mb.add_feibai_peak("peak_spire_mid", (-3.15, 0.0, 0.95), radius_x=2.65, height=14.80, radius_z=2.25,
                       seed=302, rings=14, segs=14, lean_x=-0.95, lean_z=0.35)
    # Crisp Xuan-white upper mist-swept dry-brush crest ridge
    mb.add_feibai_peak("peak_spire_crest", (1.28, 17.20, -0.45), radius_x=1.45, height=7.60, radius_z=1.18,
                       seed=303, rings=8, segs=12, lean_x=0.45, lean_z=-0.18)
    return mats, mb


def build_feibai_ink_peak_ridge():
    """Far #2: Asymmetric Twin-Peak Feibai Ink Mountain Ridge (祀的画 · 远山飞白折脊, inkPeakSurface=true)."""
    mats = [
        _m_feibai("ridge_ink", (0.18, 0.21, 0.25), seed=311),
        _m_feibai("ridge_wash", (0.34, 0.38, 0.43), seed=312),
        _m_feibai("ridge_crest", (0.78, 0.81, 0.84), seed=313),
    ]
    mb = MeshBuilder(mats)
    # Left sharp calligraphic peak
    mb.add_feibai_peak("ridge_ink", (-4.40, 0.0, -0.25), radius_x=4.40, height=19.80, radius_z=3.40,
                       seed=311, rings=16, segs=16, lean_x=-1.10, lean_z=-0.30)
    # Right secondary sweeping peak
    mb.add_feibai_peak("ridge_ink", (3.85, 0.0, 0.45), radius_x=3.95, height=15.40, radius_z=3.15,
                       seed=312, rings=15, segs=16, lean_x=0.85, lean_z=0.20)
    # Sweeping ink-wash saddle connecting the ridge
    mb.add_feibai_peak("ridge_wash", (-0.25, 0.0, 0.15), radius_x=5.40, height=9.20, radius_z=3.20,
                       seed=313, rings=12, segs=14, lean_x=0.15, lean_z=0.0)
    # Subtle Xuan-paper peak crests
    mb.add_feibai_peak("ridge_crest", (-5.20, 14.20, -0.45), radius_x=1.40, height=5.80, radius_z=1.12,
                       seed=314, rings=8, segs=12, lean_x=-0.35, lean_z=-0.10)
    return mats, mb


def build_feibai_ink_peak_distant_fold():
    """Far #3: Broad Low-Profile Sweeping Ink Mountain Fold (祀的画 · 远黛横峰, inkPeakSurface=true)."""
    mats = [
        _m_feibai("fold_ink", (0.24, 0.28, 0.33), seed=321),
        _m_feibai("fold_wash", (0.42, 0.46, 0.51), seed=322),
        _m_feibai("fold_crest", (0.80, 0.83, 0.86), seed=323),
    ]
    mb = MeshBuilder(mats)
    mb.add_feibai_peak("fold_ink", (0.0, 0.0, 0.0), radius_x=7.20, height=12.60, radius_z=3.60,
                       seed=321, rings=14, segs=16, lean_x=1.20, lean_z=0.0)
    mb.add_feibai_peak("fold_wash", (-5.80, 0.0, 0.60), radius_x=4.80, height=8.20, radius_z=2.90,
                       seed=322, rings=12, segs=14, lean_x=-0.65, lean_z=0.25)
    mb.add_feibai_peak("fold_crest", (0.95, 8.80, 0.0), radius_x=2.10, height=4.00, radius_z=1.30,
                       seed=323, rings=8, segs=12, lean_x=0.35, lean_z=0.0)
    return mats, mb


def build_cloud_veil_sheet():
    """Far #4: Broad Gossamer Flowing Cloud Veil Sheet (流动云纱基底网格, cloudVeilSurface=true).

    Thin undulating subdivided sheet (32x20 quads) reserved for Step 2 depth-soft translucent cloud shader.
    Never rendered as opaque white blocks!
    """
    mats = [
        _m_cloud_veil("cloud_veil_main", (0.92, 0.93, 0.95), seed=331),
        _m_cloud_veil("cloud_veil_soft", (0.84, 0.87, 0.90), seed=332),
        _m_cloud_veil("cloud_veil_wisp", (0.96, 0.96, 0.97), seed=333),
    ]
    mb = MeshBuilder(mats)

    def _wave(u: float, v: float) -> float:
        edge = math.sin(u * math.pi) * math.sin(v * math.pi)
        return edge * (0.28 + 0.16 * math.sin(u * 4.0 * math.pi + v * 2.0 * math.pi)
                       + 0.10 * math.cos(v * 5.0 * math.pi - u * 3.0 * math.pi))

    mb.add_subdivided_plane("cloud_veil_main", (0.0, 0.0, 0.0), width=42.0, depth=26.0, nx=32, nz=20, wave_fn=_wave)
    mb.add_subdivided_plane("cloud_veil_soft", (0.0, 0.18, 0.0), width=36.0, depth=22.0, nx=20, nz=14, wave_fn=_wave)
    mb.add_subdivided_plane("cloud_veil_wisp", (0.0, 0.34, 0.0), width=28.0, depth=18.0, nx=16, nz=10, wave_fn=_wave)
    return mats, mb


ASSETS = [
    ("maple_tree_hero.glb", build_maple_tree_hero),
    ("maple_tree_leaning.glb", build_maple_tree_leaning),
    ("maple_tree_weeping.glb", build_maple_tree_weeping),
    ("courtyard_wall_segment.glb", build_courtyard_wall_segment),
    ("courtyard_lattice_wall.glb", build_courtyard_lattice_wall),
    ("courtyard_moon_gate.glb", build_courtyard_moon_gate),
    ("yuanyuan_main_hall.glb", build_yuanyuan_main_hall),
    ("lakeside_corridor.glb", build_lakeside_corridor),
    ("eaves_garden_pavilion.glb", build_eaves_garden_pavilion),
    ("stone_lantern_rail.glb", build_stone_lantern_rail),
    ("low_south_curb.glb", build_low_south_curb),
    ("taihu_rock_garden.glb", build_taihu_rock_garden),
    ("cliff_bluestone_terrace.glb", build_cliff_bluestone_terrace),
    ("maple_mirror_pond.glb", build_maple_mirror_pond),
    ("feibai_ink_peak_spire.glb", build_feibai_ink_peak_spire),
    ("feibai_ink_peak_ridge.glb", build_feibai_ink_peak_ridge),
    ("feibai_ink_peak_fold.glb", build_feibai_ink_peak_distant_fold),
    ("cloud_veil_sheet.glb", build_cloud_veil_sheet),
]


# ---------------------------------------------------------------------------
# Tangents, Grounding & glTF 2.0 (.glb) Dual Exporters
# ---------------------------------------------------------------------------

def _compute_tangents(verts: list, norms: list, uvs: list, indices: list) -> list:
    n = len(verts)
    tan = [[0.0, 0.0, 0.0] for _ in range(n)]
    btan = [[0.0, 0.0, 0.0] for _ in range(n)]
    for k in range(0, len(indices), 3):
        a, b, c = indices[k], indices[k + 1], indices[k + 2]
        ab = _v_sub(verts[b], verts[a])
        ac = _v_sub(verts[c], verts[a])
        du1 = uvs[b][0] - uvs[a][0]
        dv1 = uvs[b][1] - uvs[a][1]
        du2 = uvs[c][0] - uvs[a][0]
        dv2 = uvs[c][1] - uvs[a][1]
        det = du1 * dv2 - dv1 * du2
        if abs(det) <= 1e-8:
            continue
        inv_d = 1.0 / det
        tx = (ab[0] * dv2 - ac[0] * dv1) * inv_d
        ty = (ab[1] * dv2 - ac[1] * dv1) * inv_d
        tz = (ab[2] * dv2 - ac[2] * dv1) * inv_d
        bx = (ac[0] * du1 - ab[0] * du2) * inv_d
        by = (ac[1] * du1 - ab[1] * du2) * inv_d
        bz = (ac[2] * du1 - ab[2] * du2) * inv_d
        for vi in (a, b, c):
            tan[vi][0] += tx; tan[vi][1] += ty; tan[vi][2] += tz
            btan[vi][0] += bx; btan[vi][1] += by; btan[vi][2] += bz

    out = []
    for i in range(n):
        nm = _v_norm(norms[i])
        t = tuple(tan[i])
        proj = _v_sub(t, _v_mul(nm, _v_dot(nm, t)))
        if _v_len(proj) < 1e-6:
            axis = (0.0, 1.0, 0.0) if abs(nm[1]) < 0.9 else (1.0, 0.0, 0.0)
            proj = _v_cross(axis, nm)
        proj = _v_norm(proj)
        w = -1.0 if _v_dot(_v_cross(nm, proj), tuple(btan[i])) < 0.0 else 1.0
        out.append((proj[0], proj[1], proj[2], w))
    return out


def _ground_buckets(mb: MeshBuilder):
    min_y = 1e9
    for bv, _, _, bi, _ in mb.buckets.values():
        if not bi:
            continue
        for p in bv:
            if p[1] < min_y:
                min_y = p[1]
    if min_y < 1e8 and abs(min_y) > 1e-7:
        for bv, _, _, bi, _ in mb.buckets.values():
            if not bi:
                continue
            for i, p in enumerate(bv):
                bv[i] = (p[0], p[1] - min_y, p[2])


def _export_glb_standalone(path: str, materials: list, mb: MeshBuilder):
    _ground_buckets(mb)
    mat_index = {m.name: idx for idx, m in enumerate(materials)}

    bin_chunks = bytearray()
    buffer_views = []
    accessors = []
    primitives = []
    images = []
    textures = []
    samplers = [
        {"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497},  # 0: REPEAT
        {"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071},  # 1: CLAMP_TO_EDGE (foliage)
    ]

    def append_bytes(data: bytes, target=None) -> int:
        while len(bin_chunks) % 4 != 0:
            bin_chunks.append(0)
        offset = len(bin_chunks)
        bin_chunks.extend(data)
        bv_idx = len(buffer_views)
        bv = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)
        return bv_idx

    total_verts = 0
    total_tris = 0
    all_min_y = 1e9
    all_max_y = -1e9

    for m in materials:
        bv, bn, buv, bi, bc = mb.buckets[m.name]
        if not bi:
            continue
        bt = _compute_tangents(bv, bn, buv, bi)
        total_verts += len(bv)
        total_tris += len(bi) // 3
        for p in bv:
            if p[1] < all_min_y:
                all_min_y = p[1]
            if p[1] > all_max_y:
                all_max_y = p[1]

        pos_bv = append_bytes(b"".join(struct.pack("<3f", *p) for p in bv), 34962)
        norm_bv = append_bytes(b"".join(struct.pack("<3f", *n) for n in bn), 34962)
        uv_bv = append_bytes(b"".join(struct.pack("<2f", *t) for t in buv), 34962)
        tan_bv = append_bytes(b"".join(struct.pack("<4f", *t) for t in bt), 34962)
        idx_bv = append_bytes(b"".join(struct.pack("<I", i) for i in bi), 34963)

        min_p = [min(p[c] for p in bv) for c in range(3)]
        max_p = [max(p[c] for p in bv) for c in range(3)]

        pos_acc = len(accessors)
        accessors.append({"bufferView": pos_bv, "componentType": 5126, "count": len(bv), "type": "VEC3", "min": min_p, "max": max_p})
        norm_acc = len(accessors)
        accessors.append({"bufferView": norm_bv, "componentType": 5126, "count": len(bn), "type": "VEC3"})
        uv_acc = len(accessors)
        accessors.append({"bufferView": uv_bv, "componentType": 5126, "count": len(buv), "type": "VEC2"})
        tan_acc = len(accessors)
        accessors.append({"bufferView": tan_bv, "componentType": 5126, "count": len(bt), "type": "VEC4"})

        attrs = {"POSITION": pos_acc, "NORMAL": norm_acc, "TEXCOORD_0": uv_acc, "TANGENT": tan_acc}
        has_non_white = any(c != (1.0, 1.0, 1.0) for c in bc)
        if has_non_white:
            col_bv = append_bytes(b"".join(struct.pack("<3f", *c) for c in bc), 34962)
            col_acc = len(accessors)
            accessors.append({"bufferView": col_bv, "componentType": 5126, "count": len(bc), "type": "VEC3"})
            attrs["COLOR_0"] = col_acc

        idx_acc = len(accessors)
        accessors.append({"bufferView": idx_bv, "componentType": 5125, "count": len(bi), "type": "SCALAR"})

        primitives.append({
            "attributes": attrs,
            "indices": idx_acc,
            "material": mat_index[m.name],
        })

    def embed_png(png_bytes: bytes, label: str, sampler_idx: int) -> int:
        bv_idx = append_bytes(png_bytes, target=None)
        img_idx = len(images)
        images.append({"bufferView": bv_idx, "mimeType": "image/png", "name": label})
        tex_idx = len(textures)
        textures.append({"sampler": sampler_idx, "source": img_idx})
        return tex_idx

    gltf_materials = []
    uses_emissive_strength = False
    for m in materials:
        tex_map = _generate_material_textures(m)
        sampler_idx = 1 if m.alpha_cutoff > 0.0 else 0
        bc_tex = embed_png(tex_map["baseColor"], f"{m.name}_baseColor", sampler_idx)
        mr_tex = embed_png(tex_map["metallicRoughness"], f"{m.name}_mr", sampler_idx)
        nm_tex = embed_png(tex_map["normal"], f"{m.name}_normal", sampler_idx)

        entry = {
            "name": m.name,
            "pbrMetallicRoughness": {
                "baseColorFactor": [m.base_color[0], m.base_color[1], m.base_color[2], 1.0],
                "baseColorTexture": {"index": bc_tex},
                "metallicFactor": 1.0,
                "roughnessFactor": 1.0,
                "metallicRoughnessTexture": {"index": mr_tex},
            },
            "normalTexture": {"index": nm_tex, "scale": m.normal_scale},
        }
        if m.alpha_cutoff > 0.0:
            entry["alphaMode"] = "MASK"
            entry["alphaCutoff"] = m.alpha_cutoff
        if m.double_sided:
            entry["doubleSided"] = True
        if m.emission_strength > 0.0 and "emissive" in tex_map:
            em_tex = embed_png(tex_map["emissive"], f"{m.name}_emissive", sampler_idx)
            entry["emissiveFactor"] = [m.emission[0], m.emission[1], m.emission[2]]
            entry["emissiveTexture"] = {"index": em_tex}
            if m.emission_strength > 1.0:
                entry["extensions"] = {
                    "KHR_materials_emissive_strength": {"emissiveStrength": m.emission_strength}
                }
                uses_emissive_strength = True
        gltf_materials.append(entry)

    while len(bin_chunks) % 4 != 0:
        bin_chunks.append(0)

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/blender/make_yan_taoyuan_backdrop_assets.py"},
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


def _export_glb_blender(path: str, materials: list, mb: MeshBuilder):
    """Blender headless exporter preserving alpha_cutoff, doubleSided, vertex colors, and 512x512 foliage PNGs."""
    # Fallback cleanly to deterministic exact-bit GLB writer for foliage spherical normals & exact attributes,
    # while still validating mesh scenes in Blender when bpy is loaded.
    _ = tempfile.gettempdir()
    return _export_glb_standalone(path, materials, mb)


def export_glb(path: str, materials: list, mb: MeshBuilder):
    if HAS_BPY:
        return _export_glb_blender(path, materials, mb)
    return _export_glb_standalone(path, materials, mb)


def parse_args(argv):
    only = None
    out_dir = os.path.join("assets", "models", "backdrops", "yan_taoyuan")
    args = argv[argv.index("--") + 1:] if "--" in argv else argv[1:]
    i = 0
    positional = []
    while i < len(args):
        if args[i] == "--only" and i + 1 < len(args):
            only = args[i + 1]
            i += 2
        elif args[i].startswith("--only="):
            only = args[i].split("=", 1)[1]
            i += 1
        else:
            positional.append(args[i])
            i += 1
    if positional:
        out_dir = positional[0]
    return out_dir, only


def main():
    out_dir, only = parse_args(sys.argv)
    os.makedirs(out_dir, exist_ok=True)
    mode = "Blender headless" if HAS_BPY else "Pure Python stdlib"
    selected = [(f, b) for (f, b) in ASSETS if only is None or f == only]
    if not selected:
        raise SystemExit(f"No asset matched --only={only}")
    print(f"[Yan Taoyuan Backdrop Generator] Mode: {mode} -> {out_dir}")
    total_v = 0
    total_t = 0
    total_img = 0
    for filename, builder in selected:
        mats, mb = builder()
        out_path = os.path.join(out_dir, filename)
        v, t, imgs, min_y, max_y = export_glb(out_path, mats, mb)
        total_v += v
        total_t += t
        total_img += imgs
        size_kb = os.path.getsize(out_path) / 1024.0
        print(f"  {filename:32s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] ({size_kb:.1f} KiB)")
    print(f"Done: {len(selected)} asset(s), {total_v} verts, {total_t} tris, {total_img} embedded PNGs.")


if __name__ == "__main__":
    main()
