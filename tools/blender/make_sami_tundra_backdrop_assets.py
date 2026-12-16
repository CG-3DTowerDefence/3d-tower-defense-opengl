"""Generate 17 modular Sami Tundra ('Sentinel / 哨兵' · Precursor Stargate × Cresson Singularity × Polar Purple Flower Sea × Research Outpost Wreckage) PBR glTF (.glb) backdrop assets.

Aesthetic Palette (Arknights 'Sentinel / 哨兵' × 'Expeditioner's Joklumarkar' × 'Endless Echo Cresson'):
  - Monumental silver-white / cold-titanium Precursor Stargate mega-ring with luminous ice-blue energy track
  - Abyssal cracked black-ice mirror expanse (frozen_ice, zero exposed rectangular borders)
  - Knife-carved wind-sculpted pure Arctic snowdrifts & cleaved dark polar slate cliffs (ZERO boxy tofu bricks)
  - Vivid magenta / rose-purple / deep amaranth-violet 5-petal polar flower sea (512x512 alpha-masked lush cushions)
  - Half-buried light-grey / cold-steel Precursor research outpost cryo-tanks, tilted hull & broken trusses with icicles
  - Distant slender silver-white shattered Precursor mega-ring arcs erupting from the tundra horizon
  - Sparse sub-arctic silver-frost conifers (512x512 alpha-masked) & flowing polar cloud / aurora veils

Conventions:
  - 1 tile = 1.0 world unit; +Y up, -Z forward; origin at bottom center (min Y == 0.0)
  - Ordinary architecture / rock / snow / wreckage / ice / veil PNGs strictly 256x256 opaque
  - Polar flower sea & silver-frost fir canopy PNGs strictly 512x512 with crisp alpha cutout (alphaMode=MASK),
    8-pass RGB edge-bleed padding (zero dark mip halos), CLAMP_TO_EDGE sampler, and Spherical Normal Transfer cards.

Usage (Blender 4.5 LTS headless):
  blender --background --python tools/blender/make_sami_tundra_backdrop_assets.py -- assets/models/backdrops/sami_tundra

Usage (Pure Python 3 stdlib standalone, zero third-party deps):
  python tools/blender/make_sami_tundra_backdrop_assets.py -- assets/models/backdrops/sami_tundra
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

# Shared Stargate tilt (degrees upward toward -Z) and geometry constants so
# stargate_mega_ring.glb and stargate_singularity_disc.glb lock together seamlessly.
STARGATE_TILT_DEG = 7.5
STARGATE_INNER_R = 7.40
STARGATE_OUTER_R = 8.45
STARGATE_DISC_R = 7.48
STARGATE_RING_GROUND_Y = -1.55


@dataclass
class MatSpec:
    name: str
    base_color: tuple
    metallic: float = 0.04
    roughness: float = 0.78
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "frozen_slate"
    normal_scale: float = 1.0
    seed: int = 1
    tex_size: int = TEX_SIZE
    alpha_cutoff: float = -1.0
    double_sided: bool = False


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


def _dilate_rgba_edge_bleed(px_r, px_g, px_b, px_a, n: int, passes: int = 8, fallback=(0.30, 0.14, 0.28)):
    dil_r = list(px_r)
    dil_g = list(px_g)
    dil_b = list(px_b)
    valid = [a > 0.08 for a in px_a]
    for _ in range(passes):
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
    for i in range(n * n):
        if not valid[i]:
            dil_r[i], dil_g[i], dil_b[i] = fallback
    return dil_r, dil_g, dil_b


# ---------------------------------------------------------------------------
# High-Resolution 512x512 Botanical Rasterizers (Polar Flower Sea & Silver Fir)
# ---------------------------------------------------------------------------

_TEX_CACHE = {}


def _draw_tapered_stroke_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                             x0, y0, x1, y1, r0, r1, col0, col1,
                             h_val, rough_val, alpha_boost=1.0):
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
    c0r, c0g, c0b = col0
    c1r, c1g, c1b = col1
    for y in range(min_y, max_y + 1):
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            t = _clamp01(((x - x0) * dx + (y - y0) * dy) * inv_len2)
            cx = x0 + dx * t
            cy = y0 + dy * t
            dist = math.hypot(x - cx, y - cy)
            rad = r0 + (r1 - r0) * t
            if dist <= rad + 1.1:
                cov = _clamp01(((rad + 0.55 - dist) / 1.15) * alpha_boost)
                if cov <= 0.02:
                    continue
                idx = row_off + x
                ridge = 1.0 - min(1.0, dist / max(0.45, rad))
                shade = 0.80 + 0.22 * ridge
                cr = _lerp(c0r, c1r, t) * shade
                cg = _lerp(c0g, c1g, t) * shade
                cb = _lerp(c0b, c1b, t) * shade
                a_old = px_a[idx]
                a_new = cov + a_old * (1.0 - cov)
                if a_new > 1e-5:
                    w = cov / a_new
                    px_r[idx] = _lerp(px_r[idx], cr, w)
                    px_g[idx] = _lerp(px_g[idx], cg, w)
                    px_b[idx] = _lerp(px_b[idx], cb, w)
                    px_a[idx] = a_new
                if cov > 0.38:
                    nh = h_val + 0.12 * ridge
                    if nh > h_row[x]:
                        h_row[x] = nh
                    mr_r[idx] = rough_val


def _draw_polar_leaf_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                         cx, cy, length, width, angle, col_base, col_tip, h_val):
    """Draw a slender frost-rimmed sub-arctic polar leaf blade."""
    ca = math.cos(angle)
    sa = math.sin(angle)
    pad = max(length, width) + 3.0
    min_x = max(0, int(cx - pad))
    max_x = min(n - 1, int(cx + pad))
    min_y = max(0, int(cy - pad))
    max_y = min(n - 1, int(cy + pad))
    inv_l = 1.0 / max(1.0, length)
    inv_w = 1.0 / max(1.0, width)
    for y in range(min_y, max_y + 1):
        dy = y - cy
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            dx = x - cx
            lx = (dx * ca + dy * sa) * inv_l  # 0..1 along leaf
            ly = (-dx * sa + dy * ca) * inv_w
            if lx < -0.05 or lx > 1.05:
                continue
            profile = math.sin(_clamp01(lx) * math.pi) ** 0.72
            if profile < 1e-4:
                continue
            d = abs(ly) / profile
            if d > 1.15:
                continue
            cov = _clamp01((1.04 - d) / 0.18) * _clamp01(lx * 14.0) * _clamp01((1.0 - lx) * 14.0)
            if cov <= 0.02:
                continue
            idx = row_off + x
            vein = 1.0 - min(1.0, d)
            frost_edge = _smoothstep(0.68, 0.98, d) * 0.35
            cr = _lerp(col_base[0], col_tip[0], lx) * (0.86 + 0.16 * vein) + frost_edge * 0.55
            cg = _lerp(col_base[1], col_tip[1], lx) * (0.86 + 0.16 * vein) + frost_edge * 0.62
            cb = _lerp(col_base[2], col_tip[2], lx) * (0.86 + 0.16 * vein) + frost_edge * 0.72
            a_old = px_a[idx]
            a_new = cov + a_old * (1.0 - cov)
            if a_new > 1e-5:
                w = cov / a_new
                px_r[idx] = _lerp(px_r[idx], cr, w)
                px_g[idx] = _lerp(px_g[idx], cg, w)
                px_b[idx] = _lerp(px_b[idx], cb, w)
                px_a[idx] = a_new
            if cov > 0.38:
                nh = h_val + 0.12 * vein
                if nh > h_row[x]:
                    h_row[x] = nh
                mr_r[idx] = 0.66


def _draw_five_petal_blossom_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                                 cx, cy, radius, angle, col_deep, col_mid, col_tip,
                                 col_stamen, h_val, seed):
    """Draw a sharp, vivid 5-petal polar saxifrage/heather blossom with sculpted petal relief & bright stamen."""
    pad = radius * 1.18 + 3.0
    min_x = max(0, int(cx - pad))
    max_x = min(n - 1, int(cx + pad))
    min_y = max(0, int(cy - pad))
    max_y = min(n - 1, int(cy + pad))
    inv_r = 1.0 / max(1.0, radius)
    # Slight organic elliptical foreshortening so blossoms look naturally tilted in 3D space
    squash = 0.80 + 0.20 * _rand1(1, seed)
    ca = math.cos(angle)
    sa = math.sin(angle)
    inv_sq = 1.0 / squash

    for y in range(min_y, max_y + 1):
        dy = y - cy
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            dx = x - cx
            lx = (dx * ca + dy * sa) * inv_r
            ly = (-dx * sa + dy * ca) * inv_r * inv_sq
            r = math.hypot(lx, ly)
            if r > 1.12:
                continue
            ang = math.atan2(ly, lx)
            # Crisp 5-petal corolla contour with deep inter-petal clefts and gently rounded petal tips
            petal_wave = abs(math.cos(ang * 2.5))
            petal_lobe = 0.28 + 0.72 * (petal_wave ** 0.56)
            # Subtle central petal dimple at tip for realistic botanical silhouette
            tip_notch = 1.0 - 0.06 * (abs(math.sin(ang * 5.0)) ** 3.0)
            petal_r = petal_lobe * tip_notch
            d = r / max(0.18, petal_r)
            if d > 1.08:
                continue
            cov = _clamp01((1.03 - d) / 0.11)
            if cov <= 0.02:
                continue
            idx = row_off + x
            # Petal radial shading: rich deep amaranth base -> vivid magenta body -> luminous rose-orchid tip
            t_rad = _clamp01(r / max(0.20, petal_r))
            if t_rad < 0.45:
                st = t_rad / 0.45
                cr = _lerp(col_deep[0], col_mid[0], st)
                cg = _lerp(col_deep[1], col_mid[1], st)
                cb = _lerp(col_deep[2], col_mid[2], st)
            else:
                st = (t_rad - 0.45) / 0.55
                cr = _lerp(col_mid[0], col_tip[0], st)
                cg = _lerp(col_mid[1], col_tip[1], st)
                cb = _lerp(col_mid[2], col_tip[2], st)

            # Fine radial petal vein modulation + delicate frost sheen on upper petal edge
            vein = 0.90 + 0.14 * (petal_wave ** 1.6)
            cr *= vein; cg *= vein; cb *= vein

            # Luminous pale-lavender / soft rose-gold stamen center
            stamen = _smoothstep(0.28, 0.07, r)
            stamen_dot = _smoothstep(0.23, 0.14, r) * (0.5 + 0.5 * math.cos(ang * 7.0 + seed))
            eye_mix = _clamp01(stamen * 0.85 + stamen_dot * 0.28)
            cr = _lerp(cr, col_stamen[0], eye_mix)
            cg = _lerp(cg, col_stamen[1], eye_mix)
            cb = _lerp(cb, col_stamen[2], eye_mix)

            a_old = px_a[idx]
            a_new = cov + a_old * (1.0 - cov)
            if a_new > 1e-5:
                w = cov / a_new
                px_r[idx] = _lerp(px_r[idx], cr, w)
                px_g[idx] = _lerp(px_g[idx], cg, w)
                px_b[idx] = _lerp(px_b[idx], cb, w)
                px_a[idx] = a_new
            if cov > 0.35:
                cup = math.sin(t_rad * math.pi) * 0.18 + eye_mix * 0.10
                nh = h_val + cup
                if nh > h_row[x]:
                    h_row[x] = nh
                mr_r[idx] = _lerp(0.56, 0.44, t_rad)


def _generate_polar_flower_512(seed: int, variant: str = "magenta") -> dict:
    """512x512 alpha-masked lush cluster of 5-petal polar magenta/rose-purple/deep-violet blossoms & frost leaves."""
    key = ("polar_flower_512", seed, variant)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = FOLIAGE_TEX_SIZE
    total = n * n
    px_r = [0.0] * total
    px_g = [0.0] * total
    px_b = [0.0] * total
    px_a = [0.0] * total
    mr_r = [0.58] * total
    h_map = [[0.30] * n for _ in range(n)]

    # 1) Delicate frosted dark-plum & silver-sage stems fanning from base-center (256, 16 -> uv.y = 0)
    #    upward/outward toward blossom canopy (y = 140..465 -> uv.y = 0.27..0.91).
    stem_col0 = (0.14, 0.10, 0.18)
    stem_col1 = (0.28, 0.22, 0.34)
    leaf_base = (0.14, 0.16, 0.22)
    leaf_tip = (0.34, 0.36, 0.46)

    stem_targets = [
        (110, 210), (165, 290), (215, 365), (256, 445),
        (305, 370), (355, 295), (402, 218),
        (145, 380), (368, 376), (256, 310),
        (96, 315), (416, 318),
    ]
    for idx_s, (tx, ty) in enumerate(stem_targets):
        jx = (_rand1(idx_s * 5 + 1, seed) - 0.5) * 20.0
        jy = (_rand1(idx_s * 5 + 2, seed) - 0.5) * 16.0
        mx = _lerp(256.0, tx + jx, 0.52) + (_rand1(idx_s * 5 + 3, seed) - 0.5) * 18.0
        my = _lerp(20.0, ty + jy, 0.48)
        _draw_tapered_stroke_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                                 256.0, 20.0, mx, my, 3.8, 2.5, stem_col0, stem_col1, 0.36, 0.74)
        _draw_tapered_stroke_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                                 mx, my, tx + jx, ty + jy, 2.5, 1.4, stem_col1, (0.36, 0.24, 0.42), 0.38, 0.70)

    # 2) Basal slender frost-kissed dark-violet/slate polar leaves framing the flower clusters
    for k in range(26):
        t_pos = 0.16 + 0.54 * _rand1(k * 7 + 1, seed + 19)
        lx = 256.0 + (_rand1(k * 7 + 2, seed + 19) - 0.5) * (160.0 + 200.0 * t_pos)
        ly = 48.0 + t_pos * 280.0
        llen = 40.0 + 38.0 * _rand1(k * 7 + 3, seed + 19)
        lw = 10.0 + 8.0 * _rand1(k * 7 + 4, seed + 19)
        ang = math.atan2(ly - 20.0, lx - 256.0) + (_rand1(k * 7 + 5, seed + 19) - 0.5) * 0.95
        _draw_polar_leaf_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                             lx, ly, llen, lw, ang, leaf_base, leaf_tip, 0.42)

    # 3) Rich multi-layered 5-petal polar blossoms (28 blossoms per 512x512 card!)
    if variant == "magenta":
        palettes = [
            # Vivid hero magenta-rose (品红 / 玫红)
            ((0.36, 0.04, 0.22), (0.86, 0.14, 0.52), (0.98, 0.48, 0.76), (0.99, 0.86, 0.94)),
            # Rich rose-purple (玫紫)
            ((0.28, 0.05, 0.30), (0.74, 0.16, 0.64), (0.94, 0.50, 0.86), (0.96, 0.84, 0.98)),
            # Luminous crimson-orchid (绯红玫紫)
            ((0.40, 0.05, 0.20), (0.90, 0.18, 0.44), (0.99, 0.56, 0.72), (1.00, 0.88, 0.90)),
        ]
        fallback_col = (0.64, 0.16, 0.46)
    else:
        palettes = [
            # Deep royal amaranth-violet (绛紫)
            ((0.20, 0.04, 0.32), (0.58, 0.14, 0.72), (0.84, 0.46, 0.94), (0.94, 0.82, 1.00)),
            # Cool polar orchid-magenta (寒霜紫红)
            ((0.28, 0.06, 0.34), (0.72, 0.18, 0.66), (0.92, 0.52, 0.88), (0.96, 0.86, 0.98)),
            # Deep plum-berry blossom (暗绛紫)
            ((0.24, 0.03, 0.24), (0.64, 0.10, 0.48), (0.88, 0.38, 0.72), (0.96, 0.80, 0.92)),
        ]
        fallback_col = (0.48, 0.14, 0.56)

    # Back-to-front layered blossom bouquet filling an organic fanned dome silhouette
    blossom_specs = [
        # (cx, cy, radius, layer_h)
        # Outer & lower bouquet halo
        (112, 198, 31, 0.48), (168, 166, 30, 0.48), (344, 170, 30, 0.48), (400, 204, 31, 0.48),
        ( 86, 276, 32, 0.50), (426, 280, 32, 0.50), (108, 356, 31, 0.52), (404, 358, 31, 0.52),
        (166, 424, 30, 0.54), (348, 422, 30, 0.54), (256, 456, 33, 0.56),
        # Mid dense flower body
        (146, 248, 36, 0.58), (206, 218, 35, 0.58), (308, 222, 35, 0.58), (366, 252, 36, 0.58),
        (142, 324, 37, 0.60), (370, 326, 37, 0.60), (202, 388, 36, 0.62), (312, 386, 36, 0.62),
        (256, 174, 32, 0.56),
        # Front hero full-bloom cluster
        (208, 286, 41, 0.68), (304, 288, 41, 0.68), (256, 246, 39, 0.66),
        (256, 338, 42, 0.72), (186, 354, 35, 0.70), (328, 352, 35, 0.70),
        (256, 404, 38, 0.74), (222, 428, 30, 0.70), (292, 428, 30, 0.70),
    ]

    for bi, (bx, by, brad, bh) in enumerate(blossom_specs):
        jx = (_rand1(bi * 11 + 1, seed + 77) - 0.5) * 16.0
        jy = (_rand1(bi * 11 + 2, seed + 77) - 0.5) * 14.0
        r_jit = brad * (0.88 + 0.24 * _rand1(bi * 11 + 3, seed + 77))
        ang = _rand1(bi * 11 + 4, seed + 77) * 2.0 * math.pi
        pal = palettes[(bi + seed) % len(palettes)]
        _draw_five_petal_blossom_512(
            px_r, px_g, px_b, px_a, h_map, mr_r, n,
            bx + jx, by + jy, r_jit, ang,
            pal[0], pal[1], pal[2], pal[3],
            bh, seed + bi * 23,
        )

    dil_r, dil_g, dil_b = _dilate_rgba_edge_bleed(px_r, px_g, px_b, px_a, n, passes=8, fallback=fallback_col)

    bc_rows = []
    mr_rows = []
    for y in range(n):
        ro = y * n
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        for x in range(n):
            idx = ro + x
            o = x * 4
            bc_row[o] = _byte_srgb(dil_r[idx])
            bc_row[o + 1] = _byte_srgb(dil_g[idx])
            bc_row[o + 2] = _byte_srgb(dil_b[idx])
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
        "normal": _height_to_normal_png(h_map, strength=3.0, wrap=False),
    }
    _TEX_CACHE[key] = result
    return result


def _draw_frost_tuft_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                         cx, cy, rx, ry, angle, col_core, col_edge, h_val, seed):
    ca = math.cos(angle)
    sa = math.sin(angle)
    pad = max(rx, ry) * 1.25 + 3.0
    min_x = max(0, int(cx - pad))
    max_x = min(n - 1, int(cx + pad))
    min_y = max(0, int(cy - pad))
    max_y = min(n - 1, int(cy + pad))
    inv_rx = 1.0 / max(1.0, rx)
    inv_ry = 1.0 / max(1.0, ry)
    p0 = (seed % 29) * 0.27
    for y in range(min_y, max_y + 1):
        dy = y - cy
        row_off = y * n
        h_row = h_map[y]
        for x in range(min_x, max_x + 1):
            dx = x - cx
            lx = (dx * ca + dy * sa) * inv_rx
            ly = (-dx * sa + dy * ca) * inv_ry
            r2 = lx * lx + ly * ly
            if r2 > 1.35:
                continue
            ang = math.atan2(ly, lx)
            ruffle = 1.0 + 0.18 * math.sin(ang * 5.0 + p0) + 0.11 * math.cos(ang * 9.0 - p0 * 1.3)
            d = math.sqrt(r2) / ruffle
            if d > 1.12:
                continue
            cov = _clamp01((1.05 - d) / 0.24)
            if cov <= 0.02:
                continue
            idx = row_off + x
            dome = _clamp01(1.0 - d * d)
            cr = _lerp(col_edge[0], col_core[0], dome)
            cg = _lerp(col_edge[1], col_core[1], dome)
            cb = _lerp(col_edge[2], col_core[2], dome)
            a_old = px_a[idx]
            a_new = cov + a_old * (1.0 - cov)
            if a_new > 1e-5:
                w = cov / a_new
                px_r[idx] = _lerp(px_r[idx], cr, w)
                px_g[idx] = _lerp(px_g[idx], cg, w)
                px_b[idx] = _lerp(px_b[idx], cb, w)
                px_a[idx] = a_new
            if cov > 0.35:
                nh = h_val + 0.18 * dome
                if nh > h_row[x]:
                    h_row[x] = nh
                mr_r[idx] = _lerp(0.68, 0.52, dome)


def _rasterize_fir_shoot_512(px_r, px_g, px_b, px_a, h_map, mr_r, n,
                             x0, y0, x1, y1, needle_len, needle_count,
                             frost_density, height_layer, seed):
    dx = x1 - x0
    dy = y1 - y0
    seg_len = math.hypot(dx, dy)
    if seg_len < 2.0:
        return
    ux, uy = dx / seg_len, dy / seg_len
    px, py = -uy, ux

    dark_pine_base = (0.042, 0.105, 0.095)
    deep_pine_tip = (0.095, 0.215, 0.185)
    rime_needle_base = (0.14, 0.28, 0.27)
    rime_needle_tip = (0.76, 0.88, 0.96)
    twig_col0 = (0.11, 0.085, 0.080)
    twig_col1 = (0.18, 0.155, 0.150)

    for i in range(needle_count):
        t = (i + 0.5) / needle_count
        bx = x0 + dx * t
        by = y0 + dy * t
        taper = 0.55 + 0.55 * math.sin(math.pi * _clamp01(t * 0.92 + 0.04))
        for side in (-1.0, 1.0):
            j_ang = (_rand1(i * 11 + int(side > 0) * 3 + 1, seed) - 0.5) * 0.32
            spread = 0.72 + 0.26 * (1.0 - t) + j_ang
            fwd = 0.58 + 0.28 * t
            ndir_x = ux * fwd + px * side * spread
            ndir_y = uy * fwd + py * side * spread
            nl = math.hypot(ndir_x, ndir_y)
            ndir_x /= nl
            ndir_y /= nl
            nlen = needle_len * taper * (0.82 + 0.36 * _rand1(i * 11 + int(side > 0) * 3 + 2, seed))
            ex = bx + ndir_x * nlen
            ey = by + ndir_y * nlen
            frosted = _rand1(i * 13 + int(side > 0) * 5, seed) < frost_density
            c0 = rime_needle_base if frosted else dark_pine_base
            c1 = rime_needle_tip if frosted else deep_pine_tip
            _draw_tapered_stroke_512(
                px_r, px_g, px_b, px_a, h_map, mr_r, n,
                bx, by, ex, ey,
                2.5, 1.15, c0, c1,
                height_layer + (0.04 if frosted else 0.0),
                0.62 if frosted else 0.74,
            )

    _draw_tapered_stroke_512(
        px_r, px_g, px_b, px_a, h_map, mr_r, n,
        x0, y0, x1, y1,
        3.4, 1.5, twig_col0, twig_col1,
        height_layer + 0.05, 0.80,
    )

    frost_needles = max(6, int(needle_count * 0.55))
    for i in range(frost_needles):
        t = (i + 0.5) / frost_needles
        bx = x0 + dx * t
        by = y0 + dy * t
        taper = 0.48 + 0.52 * math.sin(math.pi * _clamp01(t * 0.90 + 0.05))
        for side in (-1.0, 1.0):
            if _rand1(i * 17 + int(side > 0) * 7, seed + 53) > frost_density + 0.12:
                continue
            spread = 0.56 + 0.25 * (1.0 - t)
            fwd = 0.68 + 0.24 * t
            ndir_x = ux * fwd + px * side * spread
            ndir_y = uy * fwd + py * side * spread
            nl = math.hypot(ndir_x, ndir_y)
            ndir_x /= nl
            ndir_y /= nl
            nlen = needle_len * 0.88 * taper * (0.85 + 0.30 * _rand1(i * 19 + int(side > 0), seed + 71))
            ex = bx + ndir_x * nlen
            ey = by + ndir_y * nlen
            _draw_tapered_stroke_512(
                px_r, px_g, px_b, px_a, h_map, mr_r, n,
                bx, by, ex, ey,
                2.2, 1.25, (0.34, 0.48, 0.52), (0.88, 0.94, 0.99),
                height_layer + 0.09, 0.58,
            )

    tuft_count = max(3, int(seg_len / 34.0))
    shoot_ang = math.atan2(dy, dx)
    for k in range(tuft_count):
        t = (k + 0.55) / (tuft_count + 0.15)
        if _rand1(k * 23 + 3, seed + 109) > frost_density + 0.22:
            continue
        tx = x0 + dx * t + px * (_rand1(k * 23 + 5, seed + 109) - 0.5) * 14.0
        ty = y0 + dy * t + py * (_rand1(k * 23 + 7, seed + 109) - 0.5) * 14.0
        rx = (12.0 + 11.0 * _rand1(k * 23 + 9, seed + 109)) * (0.70 + 0.35 * (1.0 - t))
        ry = rx * (0.48 + 0.20 * _rand1(k * 23 + 11, seed + 109))
        _draw_frost_tuft_512(
            px_r, px_g, px_b, px_a, h_map, mr_r, n,
            tx, ty, rx, ry, shoot_ang,
            (0.92, 0.96, 1.00), (0.64, 0.77, 0.87),
            height_layer + 0.14, seed + k * 37,
        )


def _generate_silver_fir_foliage_512(seed: int) -> dict:
    """512x512 alpha-masked Boreal Silver-Frost Conifer (银凇冷杉针叶雾凇枝簇)."""
    key = ("silver_fir_foliage_512", seed)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = FOLIAGE_TEX_SIZE
    total = n * n
    px_r = [0.0] * total
    px_g = [0.0] * total
    px_b = [0.0] * total
    px_a = [0.0] * total
    mr_r = [0.64] * total
    h_map = [[0.35] * n for _ in range(n)]

    shoots = [
        (256.0,  78.0, 108.0, 148.0, 34.0, 22, 0.42, 0.42),
        (256.0,  86.0, 404.0, 156.0, 34.0, 22, 0.44, 0.42),
        (256.0, 164.0,  74.0, 266.0, 36.0, 24, 0.52, 0.46),
        (256.0, 174.0, 438.0, 274.0, 36.0, 24, 0.50, 0.46),
        (256.0, 248.0, 104.0, 378.0, 34.0, 22, 0.62, 0.54),
        (256.0, 256.0, 408.0, 384.0, 34.0, 22, 0.60, 0.54),
        (256.0, 326.0, 162.0, 452.0, 30.0, 18, 0.70, 0.60),
        (256.0, 332.0, 350.0, 456.0, 30.0, 18, 0.70, 0.60),
        (256.0,  16.0, 256.0, 474.0, 38.0, 36, 0.72, 0.64),
    ]

    for idx_s, sh in enumerate(shoots):
        x0, y0, x1, y1, nlen, ncnt, fden, hl = sh
        jx = (_rand1(idx_s * 7 + 1, seed) - 0.5) * 14.0
        jy = (_rand1(idx_s * 7 + 2, seed) - 0.5) * 10.0
        _rasterize_fir_shoot_512(
            px_r, px_g, px_b, px_a, h_map, mr_r, n,
            x0, y0, x1 + jx, y1 + jy, nlen, ncnt, fden, hl, seed + idx_s * 29,
        )

    dil_r, dil_g, dil_b = _dilate_rgba_edge_bleed(px_r, px_g, px_b, px_a, n, passes=8, fallback=(0.24, 0.36, 0.38))

    bc_rows = []
    mr_rows = []
    for y in range(n):
        ro = y * n
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        for x in range(n):
            idx = ro + x
            o = x * 4
            bc_row[o] = _byte_srgb(dil_r[idx])
            bc_row[o + 1] = _byte_srgb(dil_g[idx])
            bc_row[o + 2] = _byte_srgb(dil_b[idx])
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
        "normal": _height_to_normal_png(h_map, strength=2.8, wrap=False),
    }
    _TEX_CACHE[key] = result
    return result


# ---------------------------------------------------------------------------
# Procedural 256x256 Sentinel / Precursor / Snow / Wreckage PBR Textures
# ---------------------------------------------------------------------------

def _generate_material_textures(mat: MatSpec) -> dict:
    if mat.surface == "silver_fir_foliage":
        return _generate_silver_fir_foliage_512(mat.seed)
    if mat.surface == "polar_flower_magenta":
        return _generate_polar_flower_512(mat.seed, "magenta")
    if mat.surface == "polar_flower_violet":
        return _generate_polar_flower_512(mat.seed, "violet")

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
            rough = base_r + (fbm - 0.5) * 0.10
            metal = base_m
            em_r = em_g = em_b = 0.0

            if surf == "precursor_alloy":
                # Sleek silver-white / cool-titanium Precursor Stargate stepped armor plating
                su = abs(((u * 4.0) % 1.0) - 0.5)
                sv = abs(((v * 4.0) % 1.0) - 0.5)
                seam = max(_smoothstep(0.025, 0.006, 0.5 - su), _smoothstep(0.025, 0.006, 0.5 - sv))
                brush = math.sin((u * 48.0 + n8 * 1.4) * math.pi) * 0.03
                frost = _smoothstep(0.72, 0.94, n8 * 0.55 + n16 * 0.45) * 0.14
                tone = 0.86 + 0.10 * fbm + brush - 0.30 * seam
                r = tone * 0.94 + frost * 0.20
                g = tone * 0.97 + frost * 0.24
                b = tone * 1.03 + frost * 0.28
                h = 0.58 - 0.36 * seam + (n16 - 0.5) * 0.06
                rough = 0.32 + 0.24 * seam + frost * 0.35 + (n32 - 0.5) * 0.06
                metal = 0.62 - 0.28 * seam - frost * 0.35
                normal_strength = 3.2

            elif surf == "precursor_dark_frame":
                # Deep gunmetal-slate Precursor mechanical ribs & inner structural truss
                rib = abs(math.sin((u * 8.0) * math.pi))
                groove = _smoothstep(0.14, 0.03, rib)
                tone = 0.62 + 0.22 * fbm - 0.24 * groove
                r, g, b = tone * 0.88, tone * 0.94, tone * 1.06
                h = 0.54 - 0.32 * groove + (n16 - 0.5) * 0.08
                rough = 0.40 + 0.18 * groove + (n32 - 0.5) * 0.08
                metal = 0.72 - 0.18 * groove
                normal_strength = 3.4

            elif surf == "stargate_energy_rim":
                # Luminous crisp ice-blue / sky-cyan Precursor inner aperture energy conduit
                band = _smoothstep(0.38, 0.10, abs(v - 0.5))
                tick = 0.78 + 0.22 * math.sin(u * 24.0 * math.pi)
                energy = _clamp01(band * tick * (0.85 + 0.15 * n16))
                r = 0.24 + 0.72 * energy
                g = 0.64 + 0.36 * energy
                b = 0.88 + 0.12 * energy
                h = 0.48 + 0.22 * energy
                rough = 0.22
                metal = 0.18
                em_r = 0.32 * energy
                em_g = 0.88 * energy
                em_b = 1.00 * energy
                normal_strength = 1.6

            elif surf == "stargate_disc_base":
                tone = 0.18 + 0.10 * fbm
                r, g, b = tone * 0.5, tone * 0.7, tone * 1.1
                h = 0.5
                rough = 0.25
                metal = 0.0
                normal_strength = 0.5

            elif surf == "glacier_snow":
                # Pure crisp wind-sculpted Arctic sastrugi snowpack (clean snow white + soft ice-blue trough tint)
                sastrugi = 0.5 + 0.5 * math.sin((u * 4.0 + v * 2.0 + n4 * 1.7) * 2.0 * math.pi)
                sparkle = _smoothstep(0.86, 0.99, n32) * 0.08
                tone = 0.88 + 0.10 * sastrugi + (n16 - 0.5) * 0.05 + sparkle
                r = tone * 0.95
                g = tone * 0.98
                b = tone * 1.02
                h = 0.40 + 0.32 * sastrugi + (n16 - 0.5) * 0.10
                rough = 0.74 - sparkle * 1.2 + (1.0 - sastrugi) * 0.08
                normal_strength = 2.0

            elif surf == "frozen_slate":
                # Sharp cleaved dark polar slate / basalt strata with frost powder in fissures
                cleave = abs(math.sin((u * 6.0 + n4 * 1.55) * math.pi))
                strata = 0.5 + 0.5 * math.sin((v * 9.0 + n8 * 1.3) * 2.0 * math.pi)
                frost = _smoothstep(0.66, 0.92, n8 * 0.55 + n16 * 0.45) * 0.28
                tone = 0.48 + 0.36 * cleave + 0.14 * strata + (n32 - 0.5) * 0.10
                r = tone * 0.90 + frost * 0.74
                g = tone * 0.96 + frost * 0.82
                b = tone * 1.08 + frost * 0.92
                h = 0.24 + 0.52 * cleave + 0.16 * strata
                rough = 0.82 + (1.0 - cleave) * 0.10 - frost * 0.14
                normal_strength = 3.8

            elif surf == "glacial_ice":
                vein = 1.0 - abs(math.sin((u * 7.0 - v * 5.0 + n4 * 2.1) * math.pi))
                facet = _smoothstep(0.35, 0.75, n8 * 0.6 + n16 * 0.4)
                tone = 0.76 + 0.18 * facet + 0.12 * (vein ** 3)
                r, g, b = tone * 0.82, tone * 0.96, tone * 1.06
                h = 0.42 + 0.28 * facet + 0.16 * (vein ** 2)
                rough = 0.14 + (1.0 - facet) * 0.14
                normal_strength = 2.6

            elif surf == "outpost_hull":
                # Weathered chalk-grey / cold-steel research station hull plating with seams & frost streaks
                su = abs(((u * 3.0) % 1.0) - 0.5)
                sv = abs(((v * 3.0) % 1.0) - 0.5)
                seam = max(_smoothstep(0.022, 0.005, 0.5 - su), _smoothstep(0.022, 0.005, 0.5 - sv))
                stripe = _smoothstep(0.04, 0.01, abs(v - 0.76))
                weather = _smoothstep(0.62, 0.90, n8 * 0.6 + n16 * 0.4) * 0.22
                tone = 0.78 + 0.14 * fbm - 0.28 * seam
                r = tone * (0.92 - 0.22 * stripe) + weather * 0.26
                g = tone * (0.95 - 0.12 * stripe) + weather * 0.28
                b = tone * (1.00 + 0.04 * stripe) + weather * 0.32
                h = 0.56 - 0.34 * seam + (n16 - 0.5) * 0.08
                rough = 0.52 + 0.22 * seam + weather * 0.26
                metal = 0.34 - 0.16 * weather
                normal_strength = 3.0

            elif surf == "cryo_tank_metal":
                # Brushed pale-silver cryo cylinder alloy with weld rings & frost condensation
                weld = _smoothstep(0.028, 0.007, abs(((v * 4.0) % 1.0) - 0.5))
                band = _smoothstep(0.07, 0.02, abs(v - 0.5))
                frost = _smoothstep(0.64, 0.90, n4 * 0.5 + n16 * 0.5) * 0.24
                tone = 0.80 + 0.14 * fbm - 0.18 * weld
                r = tone * (0.92 - 0.16 * band) + frost * 0.24
                g = tone * (0.96 - 0.06 * band) + frost * 0.28
                b = tone * (1.02 + 0.04 * band) + frost * 0.32
                h = 0.52 + 0.24 * weld + (n32 - 0.5) * 0.06
                rough = 0.38 + 0.24 * frost + 0.12 * weld
                metal = 0.58 - 0.30 * frost
                normal_strength = 2.6

            elif surf == "truss_steel":
                # Frosted cold dark structural steel
                frost = _smoothstep(0.68, 0.92, n8 * 0.6 + n16 * 0.4) * 0.26
                tone = 0.58 + 0.24 * fbm
                r = tone * 0.88 + frost * 0.45
                g = tone * 0.93 + frost * 0.50
                b = tone * 1.02 + frost * 0.58
                h = 0.46 + (n16 - 0.5) * 0.18
                rough = 0.46 + frost * 0.28
                metal = 0.68 - frost * 0.36
                normal_strength = 2.8

            elif surf == "frozen_ice_base":
                crack = _smoothstep(0.86, 0.98, abs(math.sin((u * 4.0 + v * 3.0 + n4 * 1.9) * math.pi)))
                tone = 0.68 + 0.18 * fbm + 0.22 * crack
                r, g, b = tone * 0.46, tone * 0.68, tone * 0.92
                h = 0.50 + 0.05 * crack
                rough = 0.06 + 0.04 * crack
                normal_strength = 1.0

            elif surf == "conifer_bark":
                fissure = math.sin((u * 14.0 + n4 * 1.7 + n8 * 0.9) * 2.0 * math.pi)
                ridge = _smoothstep(-0.30, 0.48, fissure)
                rime = _smoothstep(0.66, 0.92, n8 * 0.55 + n16 * 0.45) * ridge * 0.35
                tone = 0.54 + 0.38 * ridge + (n32 - 0.5) * 0.10
                r = tone * 0.88 + rime * 0.72
                g = tone * 0.88 + rime * 0.80
                b = tone * 0.94 + rime * 0.88
                h = 0.22 + 0.54 * ridge + (n16 - 0.5) * 0.10
                rough = 0.86 - rime * 0.14
                normal_strength = 4.0

            elif surf == "glacier_peak":
                # Smooth windswept alpine glacier rock & snow-dusted strata (zero harsh vertical zebra stripes)
                strata = 0.5 + 0.5 * math.sin((v * 2.2 + n4 * 1.4 + n8 * 0.6) * math.pi)
                flank = 0.55 * n4 + 0.30 * n8 + 0.15 * n16
                snow_mask = _smoothstep(0.34, 0.78, flank * 0.68 + strata * 0.32)
                rock_t = 0.24 + 0.14 * flank + (n16 - 0.5) * 0.06
                snow_t = 0.74 + 0.16 * n8 + (n32 - 0.5) * 0.04
                r = _lerp(rock_t * 0.78, snow_t * 0.88, snow_mask)
                g = _lerp(rock_t * 0.90, snow_t * 0.95, snow_mask)
                b = _lerp(rock_t * 1.12, snow_t * 1.04, snow_mask)
                h = 0.28 + 0.36 * flank + 0.16 * snow_mask
                rough = _lerp(0.88, 0.76, snow_mask)
                normal_strength = 2.8

            elif surf in ("snow_veil", "aurora_veil"):
                wisp = 0.78 + 0.22 * fbm
                if surf == "aurora_veil":
                    r, g, b = wisp * 0.62, wisp * 0.96, wisp * 0.98
                else:
                    r, g, b = wisp * 0.90, wisp * 0.95, wisp * 1.00
                h = 0.5 + (fbm - 0.5) * 0.08
                rough = 0.90
                normal_strength = 0.8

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
# Procedural Geometry Builder
# ---------------------------------------------------------------------------

class MeshBuilder:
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

    def _compute_smooth_normals(self, verts: list, indices: list, fallback=(0.0, 1.0, 0.0)):
        acc = [[0.0, 0.0, 0.0] for _ in range(len(verts))]
        for k in range(0, len(indices), 3):
            a, b, c = indices[k], indices[k + 1], indices[k + 2]
            fn = _v_cross(_v_sub(verts[b], verts[a]), _v_sub(verts[c], verts[a]))
            for vi in (a, b, c):
                acc[vi][0] += fn[0]
                acc[vi][1] += fn[1]
                acc[vi][2] += fn[2]
        return [_v_norm(tuple(n), fallback) for n in acc]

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

        ref = (1.0, 0.0, 0.0) if abs(tangents[0][0]) < 0.85 else (0.0, 0.0, 1.0)
        side = _v_norm(_v_cross(tangents[0], ref))
        up = _v_norm(_v_cross(side, tangents[0]))

        acc_len = 0.0
        for i in range(n_pts):
            if i > 0:
                acc_len += _v_len(_v_sub(points[i], points[i - 1]))
                t = tangents[i]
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

        tip_c = len(verts)
        verts.append(points[-1])
        norms.append(tangents[-1])
        uvs.append((0.5, 0.5))
        last_ring = (n_pts - 1) * stride
        for s in range(segments):
            indices.extend([tip_c, last_ring + s, last_ring + s + 1])

        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_curved_leaf_card(self, mat_name: str, pivot, forward, right, width: float, length: float,
                             arch: float, cluster_center, color_rgb, normal_up_bias: float = 0.36):
        """3x3 gently arched foliage/flower card with Spherical Normal Transfer.

        UV convention: uv.y = 0 at stem pivot (wind-anchored), uv.y = 1 at outer blossom/needle tip.
        """
        fwd = _v_norm(forward)
        rgt = _v_norm(_v_sub(right, _v_mul(fwd, _v_dot(right, fwd))), (1.0, 0.0, 0.0))
        up = _v_norm(_v_cross(rgt, fwd), (0.0, 1.0, 0.0))

        verts, norms, uvs, indices, colors = [], [], [], [], []
        for iv in range(3):
            v = iv * 0.5
            z_off = length * v
            arch_y = math.sin(v * math.pi) * arch - (v * v) * arch * 0.55
            for iu in range(3):
                u = iu * 0.5
                x_off = (u - 0.5) * width
                cup_y = -((u - 0.5) * 2.0) ** 2 * arch * 0.40
                pos = _v_add(pivot, _v_add(_v_mul(fwd, z_off),
                             _v_add(_v_mul(rgt, x_off), _v_mul(up, arch_y + cup_y))))
                to_out = _v_sub(pos, cluster_center)
                sph_n = _v_norm((to_out[0], to_out[1] + normal_up_bias, to_out[2]), (0.0, 1.0, 0.0))
                nrm = _v_norm(_v_add(_v_mul(sph_n, 0.78), _v_mul((0.0, 1.0, 0.0), 0.22)), sph_n)
                verts.append(pos)
                norms.append(nrm)
                uvs.append((u, v))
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

    def add_revolved_profile_ring(self, mat_name: str, center, profile_ry: list,
                                  ang_start: float, ang_end: float, segs: int = 64,
                                  tilt_x_rad: float = 0.0, closed: bool = True,
                                  uv_u_scale: float = 12.0, uv_v_scale: float = 1.5,
                                  cap_ends: bool = False):
        """Sweep a 2D (radius, height_y) cross-section profile around Y in XZ plane, tilted around +X."""
        nc = len(profile_ry)
        verts, uvs, indices = [], [], []
        ct, st = math.cos(tilt_x_rad), math.sin(tilt_x_rad)

        def xform(x, y, z):
            # Tilt around +X so -Z (north) rises by +z_north * sin(tilt) and +Z (south) dips
            yt = y * ct - z * st
            zt = y * st + z * ct
            return (center[0] + x, center[1] + yt, center[2] + zt)

        for i in range(segs + 1):
            t = i / segs
            ang = _lerp(ang_start, ang_end, t)
            ca, sa = math.cos(ang), math.sin(ang)
            for j in range(nc + 1):
                pr, py = profile_ry[j % nc]
                verts.append(xform(ca * pr, py, sa * pr))
                uvs.append((t * uv_u_scale, (j / nc) * uv_v_scale))

        stride = nc + 1
        for i in range(segs):
            r0 = i * stride
            r1 = (i + 1) * stride
            for j in range(nc):
                indices.extend([r0 + j, r0 + j + 1, r1 + j + 1, r0 + j, r1 + j + 1, r1 + j])

        if cap_ends and not closed:
            avg_r = sum(p[0] for p in profile_ry) / nc
            avg_y = sum(p[1] for p in profile_ry) / nc
            for end_i, flip in ((0, True), (segs, False)):
                ang = ang_start if end_i == 0 else ang_end
                ca, sa = math.cos(ang), math.sin(ang)
                c_idx = len(verts)
                verts.append(xform(ca * avg_r, avg_y, sa * avg_r))
                uvs.append((0.5, 0.5))
                rb = end_i * stride
                for j in range(nc):
                    if flip:
                        indices.extend([c_idx, rb + j + 1, rb + j])
                    else:
                        indices.extend([c_idx, rb + j, rb + j + 1])

        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_tilted_disc(self, mat_name: str, center, radius: float,
                        tilt_x_rad: float = 0.0, ang_segs: int = 64, rad_segs: int = 16):
        """Smooth polar-grid circular disc tilted around +X with exact [0, 1] UV mapping."""
        ct, st = math.cos(tilt_x_rad), math.sin(tilt_x_rad)

        def xform(x, y, z):
            yt = y * ct - z * st
            zt = y * st + z * ct
            return (center[0] + x, center[1] + yt, center[2] + zt)

        # Up normal tilted around +X: (0, cos(t), sin(t))
        nrm = _v_norm((0.0, ct, st))
        verts, norms, uvs, indices = [], [], [], []
        verts.append(xform(0.0, 0.0, 0.0))
        norms.append(nrm)
        uvs.append((0.5, 0.5))

        for ir in range(1, rad_segs + 1):
            fr = ir / rad_segs
            r = radius * fr
            for ia in range(ang_segs + 1):
                ang = (ia / ang_segs) * 2.0 * math.pi
                ca, sa = math.cos(ang), math.sin(ang)
                verts.append(xform(ca * r, 0.0, sa * r))
                norms.append(nrm)
                uvs.append((0.5 + 0.5 * fr * ca, 0.5 + 0.5 * fr * sa))

        stride = ang_segs + 1
        # Inner fan around center vertex 0
        for ia in range(ang_segs):
            indices.extend([0, 1 + ia + 1, 1 + ia])
        # Concentric quads
        for ir in range(1, rad_segs):
            r0 = 1 + (ir - 1) * stride
            r1 = 1 + ir * stride
            for ia in range(ang_segs):
                indices.extend([r0 + ia, r0 + ia + 1, r1 + ia + 1, r0 + ia, r1 + ia + 1, r1 + ia])

        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_snow_drift_mesh(self, mat_name: str, center, rx: float, rz: float, peak_h: float,
                            seed: int, rings: int = 12, segs: int = 24,
                            crest_shift=(0.18, -0.14), ridge_sharpness: float = 1.45):
        """Asymmetric wind-carved Arctic snowdrift ridge tapering cleanly to Y = 0 around an organic perimeter."""
        cx, cy, cz = center
        verts, uvs, indices = [], [], []
        # Center apex vertex
        ax = cx + crest_shift[0] * rx
        az = cz + crest_shift[1] * rz
        verts.append((ax, cy + peak_h, az))
        uvs.append((0.5, 0.5))

        for ir in range(1, rings + 1):
            fr = ir / rings
            for iseg in range(segs + 1):
                u = iseg / segs
                ang = u * 2.0 * math.pi
                ca, sa = math.cos(ang), math.sin(ang)
                # Irregular organic shoreline silhouette (zero rectangular edges!)
                lobe = (1.0
                        + 0.24 * math.sin(ang * 2.0 + seed * 0.7)
                        + 0.16 * math.cos(ang * 3.0 - seed * 1.1)
                        + 0.10 * math.sin(ang * 5.0 + seed * 1.9))
                px = cx + _lerp(crest_shift[0] * rx, ca * rx * lobe, fr)
                pz = cz + _lerp(crest_shift[1] * rz, sa * rz * lobe, fr)

                # Asymmetric knife-edged wind ridge: steeper windward face, sweeping sastrugi leeward slope
                ridge_spine = 0.65 + 0.35 * (abs(math.cos(ang - 0.45 + seed * 0.2)) ** ridge_sharpness)
                sastrugi = 0.06 * math.sin(ang * 4.0 + fr * 5.5 + seed) * (1.0 - fr) * fr * 4.0
                falloff = ((1.0 - fr) ** 1.38) * (1.0 + 0.38 * fr)
                h = max(0.0, peak_h * falloff * ridge_spine + peak_h * sastrugi)
                if ir == rings:
                    h = 0.0
                verts.append((px, cy + h, pz))
                uvs.append((0.5 + 0.5 * fr * ca * 1.8, 0.5 + 0.5 * fr * sa * 1.8))

        stride = segs + 1
        for iseg in range(segs):
            indices.extend([0, 1 + iseg + 1, 1 + iseg])
        for ir in range(1, rings):
            r0 = 1 + (ir - 1) * stride
            r1 = 1 + ir * stride
            for iseg in range(segs):
                indices.extend([r0 + iseg, r0 + iseg + 1, r1 + iseg + 1, r0 + iseg, r1 + iseg + 1, r1 + iseg])

        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_sculpted_rock(self, mat_name: str, center, size, seed: int, rings: int = 7, segs: int = 10,
                          sharpness: float = 0.30, flat_top: float = 0.0):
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
                n1 = math.sin(th * 3.0 + seed * 0.7) * math.cos(phi * 2.0 + seed * 0.4)
                n2 = math.sin(th * 5.0 - phi * 3.0 + seed * 1.3) * 0.55
                n3 = math.cos(th * 2.0 + phi * 4.0 - seed * 0.9) * 0.35
                disp = 1.0 + sharpness * (0.55 * n1 + 0.30 * n2 + 0.15 * n3)
                y_val = dy * ry * disp
                if dy < -0.55:
                    y_val = max(y_val, -ry * 0.80)
                if flat_top > 0.0 and dy > flat_top:
                    y_val = min(y_val, ry * (flat_top + 0.18))
                verts.append((cx + dx * rx * disp, cy + y_val, cz + dz * rz * disp))
                uvs.append((u * 2.0, v * 2.0))
        stride = segs + 1
        for ir in range(rings):
            r0 = ir * stride
            r1 = (ir + 1) * stride
            for iseg in range(segs):
                indices.extend([r0 + iseg, r1 + iseg, r1 + iseg + 1, r0 + iseg, r1 + iseg + 1, r0 + iseg + 1])
        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_chiseled_slab(self, mat_name: str, base_center, bot_w: float, bot_d: float,
                          top_w: float, top_d: float, height: float,
                          tilt=(0.0, 0.0, 0.0), bevel: float = 0.24, shear_top: float = 0.0,
                          uv_scale: float = 1.0):
        rx, ry, rz = tilt
        b = 1.0 - bevel
        profile = [
            (-b,  1.0), ( b,  1.0),
            ( 1.0,  b), ( 1.0, -b),
            ( b, -1.0), (-b, -1.0),
            (-1.0, -b), (-1.0,  b),
        ]
        rings = 5
        verts, uvs, indices = [], [], []
        n_prof = len(profile)
        for ir in range(rings + 1):
            t = ir / rings
            cw = _lerp(bot_w * 0.5, top_w * 0.5, t)
            cd = _lerp(bot_d * 0.5, top_d * 0.5, t)
            for ip in range(n_prof + 1):
                px, pz = profile[ip % n_prof]
                lx = px * cw
                lz = pz * cd
                ly = t * height
                if t > 0.55 and shear_top != 0.0:
                    ly += ((t - 0.55) / 0.45) * shear_top * px
                p = _v_add(base_center, _rot_xyz((lx, ly, lz), rx, ry, rz))
                verts.append(p)
                uvs.append(((ip / n_prof) * 2.0 * uv_scale, (1.0 - t) * height * 0.35 * uv_scale))
        stride = n_prof + 1
        for ir in range(rings):
            r0 = ir * stride
            r1 = (ir + 1) * stride
            for ip in range(n_prof):
                indices.extend([r0 + ip, r0 + ip + 1, r1 + ip + 1, r0 + ip, r1 + ip + 1, r1 + ip])

        tc = len(verts)
        verts.append(_v_add(base_center, _rot_xyz((0.0, height, 0.0), rx, ry, rz)))
        uvs.append((0.5, 0.5))
        last_r = rings * stride
        for ip in range(n_prof):
            indices.extend([tc, last_r + ip, last_r + ip + 1])

        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_ring_arc_xy(self, mat_name: str, center, major_r: float, profile_rz: list,
                        ang_start: float, ang_end: float, segs: int = 28,
                        rotation=(0.0, 0.0, 0.0), uv_scale: float = 2.0, taper_end: bool = True):
        """Swept mechanical arc in XY plane rotated by Euler angles (for soaring distant broken Precursor rings)."""
        rx, ry, rz = rotation
        nc = len(profile_rz)
        verts, uvs, indices = [], [], []
        for i in range(segs + 1):
            t = i / segs
            ang = _lerp(ang_start, ang_end, t)
            end_s = 0.62 if (taper_end and i == segs) else 1.0
            ca, sa = math.cos(ang), math.sin(ang)
            for j in range(nc + 1):
                dr, dz = profile_rz[j % nc]
                r_cur = major_r + dr * end_s
                z_cur = dz * end_s
                loc = (ca * r_cur, sa * r_cur, z_cur)
                verts.append(_v_add(center, _rot_xyz(loc, rx, ry, rz)))
                uvs.append((t * uv_scale * 4.0, (j / nc) * uv_scale))
        stride = nc + 1
        for i in range(segs):
            r0 = i * stride
            r1 = (i + 1) * stride
            for j in range(nc):
                indices.extend([r0 + j, r1 + j, r1 + j + 1, r0 + j, r1 + j + 1, r0 + j + 1])

        for end_i, flip in ((0, True), (segs, False)):
            ang = ang_start if end_i == 0 else ang_end
            ca, sa = math.cos(ang), math.sin(ang)
            c_idx = len(verts)
            verts.append(_v_add(center, _rot_xyz((ca * major_r, sa * major_r, 0.0), rx, ry, rz)))
            uvs.append((0.5, 0.5))
            rb = end_i * stride
            for j in range(nc):
                if flip:
                    indices.extend([c_idx, rb + j + 1, rb + j])
                else:
                    indices.extend([c_idx, rb + j, rb + j + 1])

        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_glacier_peak(self, mat_name: str, center, radius_x: float, height: float, radius_z: float,
                         seed: int, rings: int = 14, segs: int = 16, lean_x: float = 0.0, lean_z: float = 0.0):
        cx, cy, cz = center
        verts, uvs, indices = [], [], []
        for ir in range(rings + 1):
            t = ir / rings
            taper = ((1.0 - t) ** 0.78) * (1.0 - 0.08 * math.sin(t * math.pi))
            if t > 0.86:
                taper *= 1.0 - 0.62 * ((t - 0.86) / 0.14)
            lx = lean_x * (t ** 1.55)
            lz = lean_z * (t ** 1.55)
            y = cy + t * height
            for iseg in range(segs + 1):
                u = iseg / segs
                ang = u * 2.0 * math.pi
                r1 = abs(math.cos(ang * 2.0 + seed * 0.6 + t * 0.25))
                r2 = math.sin(ang * 4.0 - seed * 1.1 + t * 0.85)
                r3 = math.cos(ang * 7.0 + seed * 1.9 - t * 1.5)
                flute = 0.74 + 0.38 * (r1 ** 0.72) + 0.14 * r2 + 0.05 * r3
                rad_x = max(0.08, radius_x * taper * flute)
                rad_z = max(0.08, radius_z * taper * flute)
                verts.append((cx + lx + math.cos(ang) * rad_x, y, cz + lz + math.sin(ang) * rad_z))
                uvs.append((u * 3.0, (1.0 - t) * 3.5))
        stride = segs + 1
        for ir in range(rings):
            r0 = ir * stride
            r1 = (ir + 1) * stride
            for iseg in range(segs):
                indices.extend([r0 + iseg, r0 + iseg + 1, r1 + iseg + 1, r0 + iseg, r1 + iseg + 1, r1 + iseg])
        norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_subdivided_plane(self, mat_name: str, center, width: float, depth: float,
                             nx: int, nz: int, wave_fn=None):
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
            norms = self._compute_smooth_normals(verts, indices)
        self.add_mesh(mat_name, verts, norms, uvs, indices)

    def add_aurora_ribbon(self, mat_name: str, center, span_x: float, height: float,
                          arc_depth: float, wave_amp: float, wave_freq: float,
                          phase: float, nu: int = 44, nv: int = 12):
        cx, cy, cz = center
        verts, uvs, indices = [], [], []
        for iv in range(nv + 1):
            v = iv / nv
            y = cy + v * height
            flare_z = -height * 0.14 * (v ** 1.6)
            for iu in range(nu + 1):
                u = iu / nu
                x = cx + (u - 0.5) * span_x
                arch_z = arc_depth * ((u - 0.5) * 2.0) ** 2
                fold_z = wave_amp * math.sin(u * wave_freq * math.pi + phase) * (0.45 + 0.55 * v)
                fold_z += wave_amp * 0.35 * math.cos(u * wave_freq * 1.85 * math.pi - phase * 0.7)
                z = cz + arch_z + fold_z + flare_z
                verts.append((x, y, z))
                uvs.append((u, v))
        stride = nu + 1
        for iv in range(nv):
            r0 = iv * stride
            r1 = (iv + 1) * stride
            for iu in range(nu):
                indices.extend([r0 + iu, r0 + iu + 1, r1 + iu + 1, r0 + iu, r1 + iu + 1, r1 + iu])
        norms = self._compute_smooth_normals(verts, indices, fallback=(0.0, 0.0, 1.0))
        self.add_mesh(mat_name, verts, norms, uvs, indices)


# ---------------------------------------------------------------------------
# Reusable Material Factory Helpers
# ---------------------------------------------------------------------------

def _m_precursor_alloy(name, col=(0.86, 0.90, 0.96), seed=1):
    return MatSpec(name, col, metallic=0.62, roughness=0.34, surface="precursor_alloy", normal_scale=1.05, seed=seed)


def _m_precursor_frame(name, col=(0.24, 0.28, 0.36), seed=2):
    return MatSpec(name, col, metallic=0.72, roughness=0.42, surface="precursor_dark_frame", normal_scale=1.10, seed=seed)


def _m_stargate_energy(name, strength=2.6, seed=3):
    return MatSpec(name, (0.42, 0.86, 1.00), metallic=0.18, roughness=0.22,
                   emission=(0.34, 0.88, 1.00), emission_strength=strength,
                   surface="stargate_energy_rim", normal_scale=0.60, seed=seed)


def _m_stargate_disc(name, seed=4):
    return MatSpec(name, (0.04, 0.06, 0.14), metallic=0.0, roughness=0.22,
                   surface="stargate_disc_base", normal_scale=0.20, seed=seed)


def _m_snow(name, col=(0.90, 0.94, 0.99), seed=5):
    return MatSpec(name, col, metallic=0.0, roughness=0.76, surface="glacier_snow", normal_scale=0.75, seed=seed)


def _m_slate(name, col=(0.14, 0.17, 0.23), seed=6):
    return MatSpec(name, col, metallic=0.04, roughness=0.84, surface="frozen_slate", normal_scale=1.15, seed=seed)


def _m_ice(name, col=(0.68, 0.88, 0.98), seed=7):
    return MatSpec(name, col, metallic=0.04, roughness=0.16, surface="glacial_ice", normal_scale=0.90, seed=seed)


def _m_frozen_ice_base(name, seed=8):
    return MatSpec(name, (0.14, 0.22, 0.34), metallic=0.06, roughness=0.06,
                   surface="frozen_ice_base", normal_scale=0.25, seed=seed)


def _m_outpost_hull(name, col=(0.74, 0.78, 0.84), seed=9):
    return MatSpec(name, col, metallic=0.34, roughness=0.54, surface="outpost_hull", normal_scale=1.05, seed=seed)


def _m_cryo_tank(name, col=(0.78, 0.82, 0.88), seed=10):
    return MatSpec(name, col, metallic=0.58, roughness=0.40, surface="cryo_tank_metal", normal_scale=0.95, seed=seed)


def _m_truss_steel(name, col=(0.30, 0.34, 0.40), seed=11):
    return MatSpec(name, col, metallic=0.68, roughness=0.48, surface="truss_steel", normal_scale=1.05, seed=seed)


def _m_bark(name, seed=12):
    return MatSpec(name, (0.14, 0.12, 0.13), metallic=0.0, roughness=0.88, surface="conifer_bark", normal_scale=1.25, seed=seed)


def _m_silver_fir_leaf(name, seed=13):
    return MatSpec(name, (1.0, 1.0, 1.0), metallic=0.0, roughness=0.64, surface="silver_fir_foliage",
                   normal_scale=1.00, seed=seed, tex_size=FOLIAGE_TEX_SIZE, alpha_cutoff=0.45, double_sided=True)


def _m_polar_flower_magenta(name, seed=14):
    return MatSpec(name, (1.0, 1.0, 1.0), metallic=0.0, roughness=0.56, surface="polar_flower_magenta",
                   normal_scale=1.05, seed=seed, tex_size=FOLIAGE_TEX_SIZE, alpha_cutoff=0.42, double_sided=True)


def _m_polar_flower_violet(name, seed=15):
    return MatSpec(name, (1.0, 1.0, 1.0), metallic=0.0, roughness=0.58, surface="polar_flower_violet",
                   normal_scale=1.05, seed=seed, tex_size=FOLIAGE_TEX_SIZE, alpha_cutoff=0.42, double_sided=True)


def _m_glacier_peak(name, col=(0.60, 0.68, 0.78), seed=16):
    return MatSpec(name, col, metallic=0.02, roughness=0.80, surface="glacier_peak", normal_scale=1.25, seed=seed)


def _m_snow_veil(name, col=(0.86, 0.91, 0.97), seed=17):
    return MatSpec(name, col, metallic=0.0, roughness=0.90, surface="snow_veil", normal_scale=0.30, seed=seed)


def _m_aurora_veil(name, col=(0.45, 0.92, 0.94), seed=18):
    return MatSpec(name, col, metallic=0.0, roughness=0.90, surface="aurora_veil", normal_scale=0.25, seed=seed)


# ---------------------------------------------------------------------------
# 1) Core Wonder: Precursor Stargate Suite (星门巨环 × 奇点圆盘 × 远景残破孤弧)
# ---------------------------------------------------------------------------

def build_stargate_mega_ring():
    """Hero #1: Monumental Silver-White Precursor Stepped Mechanical Stargate Ring (前文明巨型星门外环)."""
    mats = [
        _m_precursor_alloy("sg_armor_white", (0.88, 0.92, 0.98), seed=301),
        _m_precursor_frame("sg_frame_dark", (0.22, 0.26, 0.34), seed=302),
        _m_stargate_energy("sg_energy_rim", strength=2.6, seed=303),
    ]
    mb = MeshBuilder(mats)
    tilt = math.radians(STARGATE_TILT_DEG)
    ct, st = math.cos(tilt), math.sin(tilt)
    r_in = STARGATE_INNER_R
    r_out = STARGATE_OUTER_R

    # 1) Main stepped Precursor titanium armor shell (64 smooth segments, chamfered stepped profile)
    armor_profile = [
        (r_in + 0.04,  0.14),
        (r_in + 0.22,  0.22),
        (r_in + 0.42,  0.22),
        (r_in + 0.50,  0.34),
        (r_out - 0.14, 0.34),
        (r_out,        0.20),
        (r_out,       -0.18),
        (r_out - 0.16,-0.32),
        (r_in + 0.14, -0.28),
        (r_in + 0.04, -0.14),
    ]
    mb.add_revolved_profile_ring("sg_armor_white", (0.0, 0.0, 0.0), armor_profile,
                                 0.0, 2.0 * math.pi, segs=64, tilt_x_rad=tilt,
                                 uv_u_scale=18.0, uv_v_scale=1.6)

    # 2) Recessed dark gunmetal inner structural spine & under-chassis collar
    frame_profile = [
        (r_in - 0.02,  0.10),
        (r_in + 0.18,  0.16),
        (r_in + 0.46,  0.26),
        (r_in + 0.46, -0.24),
        (r_in + 0.12, -0.34),
        (r_in - 0.02, -0.16),
    ]
    mb.add_revolved_profile_ring("sg_frame_dark", (0.0, 0.0, 0.0), frame_profile,
                                 0.0, 2.0 * math.pi, segs=64, tilt_x_rad=tilt,
                                 uv_u_scale=20.0, uv_v_scale=1.4)

    # 3) Crisp luminous ice-blue / sky-cyan inner aperture energy rim (emissiveTexture)
    energy_profile = [
        (r_in - 0.08,  0.05),
        (r_in + 0.05,  0.09),
        (r_in + 0.05, -0.09),
        (r_in - 0.08, -0.05),
    ]
    mb.add_revolved_profile_ring("sg_energy_rim", (0.0, 0.0, 0.0), energy_profile,
                                 0.0, 2.0 * math.pi, segs=64, tilt_x_rad=tilt,
                                 uv_u_scale=24.0, uv_v_scale=1.0)

    # 4) 24 precision segmented Precursor radial armor clamp ribs & stepped outer fins
    rib_count = 24
    for k in range(rib_count):
        ang = k * (2.0 * math.pi / rib_count)
        ca, sa = math.cos(ang), math.sin(ang)
        is_major = (k % 3 == 0)
        r_mid = (r_in + r_out) * 0.5 + (0.08 if is_major else 0.04)
        lx, lz = ca * r_mid, sa * r_mid
        ly = 0.06
        wx = lx
        wy = ly * ct - lz * st
        wz = ly * st + lz * ct
        rw = 1.24 if is_major else 1.04
        rh = 0.56 if is_major else 0.44
        rd = 0.48 if is_major else 0.30
        mb.add_box("sg_armor_white" if is_major else "sg_frame_dark",
                   (wx, wy, wz), (rw, rh, rd),
                   rotation=(tilt, -ang, 0.0), uv_scale=1.2)
        if is_major:
            # Raised outer stepped crown cleat on major structural ribs
            lx2, lz2 = ca * (r_out + 0.22), sa * (r_out + 0.22)
            wy2 = 0.14 * ct - lz2 * st
            wz2 = 0.14 * st + lz2 * ct
            mb.add_box("sg_armor_white", (lx2, wy2, wz2), (0.58, 0.42, 0.62),
                       rotation=(tilt, -ang, 0.0), uv_scale=1.0)

    # 5) 6 grounded Precursor structural support piers descending cleanly into the ice at Y = STARGATE_RING_GROUND_Y
    for deg in (25, 65, 115, 155, 215, 325):
        ang = math.radians(deg)
        ca, sa = math.cos(ang), math.sin(ang)
        r_pier = r_out - 0.25
        lx, lz = ca * r_pier, sa * r_pier
        y_top = -lz * st - 0.10
        y_bot = STARGATE_RING_GROUND_Y
        if y_top > y_bot + 0.15:
            h_pier = y_top - y_bot
            mb.add_chiseled_slab("sg_frame_dark", (lx, y_bot, lz),
                                 bot_w=1.15, bot_d=1.35, top_w=0.76, top_d=0.92,
                                 height=h_pier, tilt=(0.0, -ang, 0.0), bevel=0.22, uv_scale=1.2)
            mb.add_chiseled_slab("sg_armor_white", (lx * 1.02, y_bot, lz * 1.02),
                                 bot_w=0.68, bot_d=1.42, top_w=0.46, top_d=0.98,
                                 height=h_pier * 0.92, tilt=(0.0, -ang, 0.0), bevel=0.20, uv_scale=1.2)
    return mats, mb


def build_stargate_singularity_disc():
    """Hero #2: Smooth Circular Cosmic Singularity Disc matching Stargate inner aperture (stargateSurface=true)."""
    mats = [
        _m_stargate_disc("sg_singularity_core", seed=311),
        _m_precursor_frame("sg_singularity_trim", (0.18, 0.22, 0.30), seed=312),
        _m_stargate_energy("sg_singularity_edge", strength=2.0, seed=313),
    ]
    mb = MeshBuilder(mats)
    tilt = math.radians(STARGATE_TILT_DEG)
    # Part 0: Smooth tilted circular portal disc (r = 7.48m, tucks neatly into r_in = 7.40m ring lip)
    mb.add_tilted_disc("sg_singularity_core", (0.0, 0.0, 0.0),
                       radius=STARGATE_DISC_R, tilt_x_rad=tilt, ang_segs=64, rad_segs=16)
    return mats, mb


def build_distant_broken_ring_arc():
    """Hero #3: Soaring Shattered Silver-White Precursor Mega-Ring Arc erupting from distant ice (远景残破巨环孤弧)."""
    mats = [
        _m_precursor_alloy("arc_armor_white", (0.86, 0.91, 0.98), seed=321),
        _m_precursor_frame("arc_frame_dark", (0.22, 0.26, 0.35), seed=322),
        _m_stargate_energy("arc_energy_trace", strength=1.8, seed=323),
    ]
    mb = MeshBuilder(mats)
    major_r = 21.0
    center = (-15.5, -2.5, 0.0)
    rot = (0.08, 0.14, -0.10)

    # Main slender silver-white stepped Precursor arc soaring from ground up to ~19m
    outer_prof = [
        ( 0.58,  0.00),
        ( 0.42,  0.46),
        (-0.24,  0.46),
        (-0.48,  0.18),
        (-0.48, -0.18),
        (-0.24, -0.46),
        ( 0.42, -0.46),
    ]
    mb.add_ring_arc_xy("arc_armor_white", center, major_r=major_r, profile_rz=outer_prof,
                       ang_start=0.06, ang_end=1.34, segs=32, rotation=rot, uv_scale=2.2, taper_end=True)

    # Inner dark mechanical spine nestled inside the broken arc
    inner_prof = [
        ( 0.18,  0.22),
        (-0.26,  0.26),
        (-0.34,  0.00),
        (-0.26, -0.26),
        ( 0.18, -0.22),
    ]
    mb.add_ring_arc_xy("arc_frame_dark", center, major_r=major_r - 0.68, profile_rz=inner_prof,
                       ang_start=0.08, ang_end=1.26, segs=26, rotation=rot, uv_scale=2.0, taper_end=True)

    # Faint luminous ice-cyan energy trace along inner curve
    em_prof = [
        ( 0.08,  0.09),
        (-0.08,  0.09),
        (-0.08, -0.09),
        ( 0.08, -0.09),
    ]
    mb.add_ring_arc_xy("arc_energy_trace", center, major_r=major_r - 0.98, profile_rz=em_prof,
                       ang_start=0.14, ang_end=1.18, segs=24, rotation=rot, uv_scale=2.4, taper_end=True)

    # Floating broken armor shard suspended just beyond the sheared tip
    mb.add_ring_arc_xy("arc_armor_white", center, major_r=major_r + 0.15, profile_rz=outer_prof,
                       ang_start=1.41, ang_end=1.52, segs=6, rotation=(0.12, 0.20, -0.08),
                       uv_scale=1.2, taper_end=True)
    return mats, mb


# ---------------------------------------------------------------------------
# 2) Atmosphere Soul: Polar Magenta/Purple Flower Sea (512x512 Foliage)
# ---------------------------------------------------------------------------

def _populate_polar_flower_cushion(mb: MeshBuilder, mat_primary: str, mat_secondary: str,
                                   rx: float, rz: float, card_count: int, seed: int,
                                   scale_range=(0.56, 0.92)):
    """Populate a lush ground-hugging hemispherical cushion of crossed arched 512x512 flower cards.

    Cards are inclined at 22..64 degrees from horizontal so the blossoms read as a dense,
    organic 3D flower carpet from both 60-degree overhead RTS camera and low scenic orbit views.
    """
    cluster_c = (0.0, -0.35, 0.0)
    for i in range(card_count):
        # Golden-angle phyllotaxis spiral distribution for organic non-grid cluster coverage
        t = (i + 0.5) / card_count
        r_frac = math.sqrt(t)
        ang = i * 2.3999632 + seed * 0.41
        ca, sa = math.cos(ang), math.sin(ang)
        px = ca * rx * r_frac * (0.86 + 0.24 * _rand1(i * 9 + 1, seed))
        pz = sa * rz * r_frac * (0.86 + 0.24 * _rand1(i * 9 + 2, seed))
        # Subtle undulating ground-hugging cushion elevation
        py = 0.04 + 0.11 * (1.0 - r_frac * r_frac) + 0.04 * _rand1(i * 9 + 3, seed)

        # Outward & upward fanned orientation (24..62 deg elevation above ground)
        yaw = ang + (_rand1(i * 9 + 4, seed) - 0.5) * 1.45
        pitch = 0.42 + 0.64 * (1.0 - r_frac * 0.65) + (_rand1(i * 9 + 5, seed) - 0.5) * 0.28
        fwd = _v_norm((math.cos(yaw) * math.cos(pitch), math.sin(pitch), math.sin(yaw) * math.cos(pitch)))
        base_rgt = _v_norm(_v_cross(fwd, (0.0, 1.0, 0.0)), (1.0, 0.0, 0.0))
        base_up = _v_norm(_v_cross(base_rgt, fwd), (0.0, 1.0, 0.0))
        roll = (_rand1(i * 9 + 6, seed) - 0.5) * 0.72
        rgt = _v_norm(_v_add(_v_mul(base_rgt, math.cos(roll)), _v_mul(base_up, math.sin(roll))))

        s = _lerp(scale_range[0], scale_range[1], _rand1(i * 9 + 7, seed)) * (1.08 - 0.22 * r_frac)
        w = 0.68 * s
        l = 0.72 * s
        arch = l * (0.22 + 0.10 * _rand1(i * 9 + 8, seed))

        # Vertex color depth gradient: richer shaded plum interior -> luminous outer blooms
        crown = _clamp01(0.66 + 0.34 * (1.0 - r_frac * 0.55) + (_rand1(i * 9 + 9, seed) - 0.5) * 0.12)
        col = (min(1.0, crown * 1.04), crown * 0.94, min(1.0, crown * 1.02))
        mat = mat_primary if (i % 3 != 0) else mat_secondary
        mb.add_curved_leaf_card(mat, (px, py, pz), fwd, rgt, w, l, arch, cluster_c, col, normal_up_bias=0.65)


def build_polar_flower_patch_dense():
    """Lush, dense Polar Magenta/Purple 5-Petal Flower Sea Drift (繁茂紫红极地花海集群, 512x512 alpha)."""
    mats = [
        _m_slate("flower_dense_mound", (0.20, 0.16, 0.28), seed=331),
        _m_polar_flower_magenta("flower_dense_magenta", seed=332),
        _m_polar_flower_violet("flower_dense_violet", seed=333),
    ]
    mb = MeshBuilder(mats)
    # Subtle dark-frosted tundra root cushion tucked strictly beneath the overhanging flower canopy (zero exposed white polygon edges)
    mb.add_snow_drift_mesh("flower_dense_mound", (0.0, 0.0, 0.0), rx=1.02, rz=0.86, peak_h=0.09,
                           seed=334, rings=5, segs=12, crest_shift=(0.04, -0.03))
    _populate_polar_flower_cushion(mb, "flower_dense_magenta", "flower_dense_violet",
                                   rx=1.35, rz=1.12, card_count=68, seed=335, scale_range=(0.64, 0.96))
    return mats, mb


def build_polar_flower_patch_scatter():
    """Organic scattered Polar Purple/Magenta Flower Tufts for shore & rock edges (散落紫红极地花簇, 512x512 alpha)."""
    mats = [
        _m_slate("flower_scat_mound", (0.20, 0.16, 0.28), seed=341),
        _m_polar_flower_magenta("flower_scat_magenta", seed=342),
        _m_polar_flower_violet("flower_scat_violet", seed=343),
    ]
    mb = MeshBuilder(mats)
    mb.add_snow_drift_mesh("flower_scat_mound", (0.0, 0.0, 0.0), rx=0.76, rz=0.64, peak_h=0.07,
                           seed=344, rings=4, segs=10, crest_shift=(-0.04, 0.04))
    _populate_polar_flower_cushion(mb, "flower_scat_magenta", "flower_scat_violet",
                                   rx=1.10, rz=0.90, card_count=40, seed=345, scale_range=(0.50, 0.82))
    return mats, mb


# ---------------------------------------------------------------------------
# 3) Retained Silver-Frost Conifers (银凇冷杉, 512x512 alpha, sparse accents)
# ---------------------------------------------------------------------------

def _populate_fir_whorl(mb: MeshBuilder, mat_name: str, tier_center, tier_radius: float,
                        card_count: int, card_w: float, card_l: float,
                        droop_pitch: float, seed: int, crown_factor: float, lean_dir=(0.0, 0.0)):
    cx, cy, cz = tier_center
    lx, lz = lean_dir
    for i in range(card_count):
        base_ang = (i / card_count) * 2.0 * math.pi + seed * 0.73
        ang = base_ang + (_rand1(i * 7 + 1, seed) - 0.5) * 0.34
        ca, sa = math.cos(ang), math.sin(ang)
        r_piv = tier_radius * (0.12 + 0.24 * _rand1(i * 7 + 2, seed))
        py_jit = (_rand1(i * 7 + 3, seed) - 0.5) * 0.28
        pivot = (cx + ca * r_piv + lx * 0.15, cy + py_jit, cz + sa * r_piv + lz * 0.15)

        pitch = droop_pitch + (_rand1(i * 7 + 4, seed) - 0.5) * 0.24
        fwd = _v_norm((ca + lx * 0.35, pitch, sa + lz * 0.35))
        base_rgt = _v_norm(_v_cross(fwd, (0.0, 1.0, 0.0)))
        base_up = _v_norm(_v_cross(base_rgt, fwd))
        roll = (_rand1(i * 7 + 5, seed) - 0.5) * 0.58
        rgt = _v_norm(_v_add(_v_mul(base_rgt, math.cos(roll)), _v_mul(base_up, math.sin(roll))))

        s_jit = 0.84 + 0.32 * _rand1(i * 7 + 6, seed)
        w = card_w * s_jit
        l = card_l * s_jit
        arch = l * (0.16 + 0.08 * _rand1(i * 7 + 7, seed))

        shade = _clamp01(0.54 + 0.44 * crown_factor + (_rand1(i * 7 + 8, seed) - 0.5) * 0.10)
        col = (shade * 0.94, shade * 0.98, min(1.0, shade * 1.03))
        mb.add_curved_leaf_card(mat_name, pivot, fwd, rgt, w, l, arch, (cx, cy - 0.25, cz), col)


def build_silver_fir_tall():
    """Tall Slender Sub-Arctic Silver-Frost Fir (挺拔银凇古冷杉, 512x512 alpha canopy)."""
    mats = [
        _m_bark("fir_tall_bark", seed=141),
        _m_snow("fir_tall_snow", seed=142),
        _m_silver_fir_leaf("fir_tall_canopy", seed=143),
    ]
    mb = MeshBuilder(mats)
    mb.add_snow_drift_mesh("fir_tall_snow", (0.0, 0.0, 0.0), rx=0.95, rz=0.90, peak_h=0.28, seed=144, rings=5, segs=10)
    mb.add_tube("fir_tall_bark",
                [(0.0, 0.0, 0.0), (0.05, 1.35, -0.02), (-0.03, 2.95, 0.04),
                 (0.04, 4.65, -0.02), (0.0, 6.25, 0.0)],
                [0.28, 0.22, 0.16, 0.10, 0.035], segments=9)
    for k in range(5):
        a = k * 1.26 + 0.2
        ca, sa = math.cos(a), math.sin(a)
        mb.add_tube("fir_tall_bark",
                    [(0.0, 1.75 + (k % 2) * 0.25, 0.0),
                     (ca * 0.72, 1.55 + (k % 2) * 0.22, sa * 0.72),
                     (ca * 1.28, 1.38 + (k % 2) * 0.18, sa * 1.28)],
                    [0.065, 0.042, 0.020], segments=5)
    tiers = [
        (1.65, 1.42, 20, 1.15, 1.48, -0.44, 0.18, 2101),
        (2.42, 1.28, 18, 1.08, 1.38, -0.40, 0.32, 2102),
        (3.18, 1.12, 18, 1.00, 1.26, -0.36, 0.46, 2103),
        (3.92, 0.94, 16, 0.92, 1.14, -0.30, 0.62, 2104),
        (4.62, 0.76, 14, 0.82, 1.02, -0.24, 0.76, 2105),
        (5.28, 0.56, 12, 0.72, 0.90, -0.14, 0.88, 2106),
        (5.88, 0.34,  8, 0.62, 0.78,  0.14, 0.98, 2107),
    ]
    for ty, trad, cnt, cw, cl, dp, cf, sd in tiers:
        _populate_fir_whorl(mb, "fir_tall_canopy", (0.0, ty, 0.0), trad, cnt, cw, cl, dp, sd, cf)
    for k in range(4):
        ang = k * (math.pi * 0.5) + 0.3
        fwd = _v_norm((math.cos(ang) * 0.22, 0.96, math.sin(ang) * 0.22))
        rgt = _v_norm((-math.sin(ang), 0.0, math.cos(ang)))
        mb.add_curved_leaf_card("fir_tall_canopy", (0.0, 5.95, 0.0), fwd, rgt, 0.56, 0.88, 0.08,
                                (0.0, 5.90, 0.0), (0.94, 0.98, 1.00))
    return mats, mb


def build_silver_fir_windswept():
    """Windswept Gnarled Tundra Silver Fir (迎风斜立银凇, 512x512 alpha canopy)."""
    mats = [
        _m_bark("fir_wind_bark", seed=151),
        _m_slate("fir_wind_rock", (0.14, 0.17, 0.22), seed=152),
        _m_silver_fir_leaf("fir_wind_canopy", seed=153),
    ]
    mb = MeshBuilder(mats)
    mb.add_sculpted_rock("fir_wind_rock", (-0.36, 0.22, 0.14), (1.18, 0.48, 0.96), seed=154, rings=5, segs=8, sharpness=0.30)
    mb.add_tube("fir_wind_bark",
                [(-0.22, 0.0, 0.0), (0.04, 1.05, 0.06), (0.42, 2.25, 0.02),
                 (0.84, 3.55, -0.04), (1.18, 4.78, -0.06)],
                [0.24, 0.19, 0.14, 0.09, 0.035], segments=8)
    mb.add_tube("fir_wind_bark",
                [(0.12, 1.42, 0.05), (-0.42, 1.65, 0.22), (-0.82, 1.72, 0.28)],
                [0.055, 0.032, 0.014], segments=5)
    mb.add_tube("fir_wind_bark",
                [(0.52, 2.65, 0.00), (-0.12, 2.88, -0.24), (-0.48, 2.96, -0.32)],
                [0.045, 0.028, 0.012], segments=5)
    tiers = [
        ((0.28, 1.55, 0.04), 1.24, 18, 1.08, 1.38, -0.40, 0.20, 2201),
        ((0.52, 2.28, 0.02), 1.12, 16, 1.00, 1.28, -0.36, 0.36, 2202),
        ((0.72, 2.98, 0.00), 0.96, 16, 0.92, 1.16, -0.30, 0.54, 2203),
        ((0.92, 3.64, -0.02), 0.78, 14, 0.84, 1.04, -0.22, 0.72, 2204),
        ((1.08, 4.24, -0.04), 0.56, 12, 0.72, 0.90, -0.10, 0.86, 2205),
        ((1.20, 4.74, -0.06), 0.34,  8, 0.58, 0.76,  0.16, 0.96, 2206),
    ]
    for tc, trad, cnt, cw, cl, dp, cf, sd in tiers:
        _populate_fir_whorl(mb, "fir_wind_canopy", tc, trad, cnt, cw, cl, dp, sd, cf, lean_dir=(0.42, -0.08))
    return mats, mb


# ---------------------------------------------------------------------------
# 4) Endless Cracked Black-Ice Lake + Wind-Carved Snowdrifts & Cliffs
# ---------------------------------------------------------------------------

def build_frozen_ice_expanse():
    """Seamless 32x32m Strictly Flat Cracked Black-Ice Mirror Expanse (waterSurface=true, waterStyle=frozen_ice)."""
    mats = [
        _m_frozen_ice_base("ice_expanse_surface", seed=351),
        _m_slate("ice_expanse_bed", (0.05, 0.08, 0.14), seed=352),
        _m_ice("ice_expanse_sub", (0.16, 0.30, 0.46), seed=353),
    ]
    mb = MeshBuilder(mats)
    # Part 0: strictly flat 32x32m seamless surface at Y = 0.30 (32x32 quads = 2048 tris)
    mb.add_subdivided_plane("ice_expanse_surface", (0.0, 0.30, 0.0), width=32.0, depth=32.0, nx=32, nz=32, wave_fn=None)
    # Grounding sub-plates (DrawOcean draws Part 0 only; keeps GLB grounded cleanly at Y = 0)
    mb.add_box("ice_expanse_bed", (0.0, 0.05, 0.0), (28.0, 0.10, 28.0), uv_scale=2.0)
    mb.add_box("ice_expanse_sub", (0.0, 0.14, 0.0), (26.0, 0.06, 26.0), uv_scale=2.0)
    return mats, mb


def build_snow_drift_ridge_large():
    """Organic Asymmetric Knife-Edged Arctic Snowdrift Ridge with Exposed Dark Slate Ribs (自然起伏冰川雪坡)."""
    mats = [
        _m_snow("drift_snow_main", (0.91, 0.95, 1.00), seed=361),
        _m_slate("drift_slate_rib", (0.14, 0.18, 0.24), seed=362),
        _m_ice("drift_ice_lip", (0.64, 0.86, 0.96), seed=363),
    ]
    mb = MeshBuilder(mats)
    # Primary sweeping wind-carved snow ridge tapering smoothly to Y = 0 on all sides (ZERO box walls!)
    mb.add_snow_drift_mesh("drift_snow_main", (0.0, 0.0, 0.0), rx=5.20, rz=3.20, peak_h=1.55,
                           seed=364, rings=12, segs=24, crest_shift=(0.18, -0.15), ridge_sharpness=1.55)
    # Secondary overlapping sastrugi snow shoulder for natural irregular silhouette
    mb.add_snow_drift_mesh("drift_snow_main", (-2.60, 0.0, 0.85), rx=3.10, rz=2.15, peak_h=0.92,
                           seed=365, rings=9, segs=18, crest_shift=(-0.12, 0.10), ridge_sharpness=1.35)
    mb.add_snow_drift_mesh("drift_snow_main", (2.85, 0.0, -0.65), rx=2.85, rz=2.05, peak_h=1.08,
                           seed=366, rings=9, segs=18, crest_shift=(0.15, -0.08), ridge_sharpness=1.40)
    # Exposed wind-scoured cleaved dark-slate rock strata piercing the steep leeward slope
    mb.add_chiseled_slab("drift_slate_rib", (0.95, 0.0, -0.55), 1.85, 1.15, 0.72, 0.55, 1.38,
                         tilt=(0.14, 0.35, -0.22), bevel=0.28, shear_top=0.42, uv_scale=1.2)
    mb.add_chiseled_slab("drift_slate_rib", (-0.85, 0.0, -0.20), 1.40, 0.95, 0.55, 0.44, 1.05,
                         tilt=(-0.10, -0.42, 0.18), bevel=0.26, shear_top=-0.34, uv_scale=1.1)
    # Crystalline blue-white glacial ice pressure ridge jutting from snow apron
    mb.add_chiseled_slab("drift_ice_lip", (1.95, 0.0, 0.85), 0.72, 0.48, 0.18, 0.16, 0.76,
                         tilt=(0.16, 0.52, -0.28), bevel=0.32, shear_top=0.26, uv_scale=1.0)
    return mats, mb


def build_snow_cliff_outcrop():
    """Sharp Wind-Eroded Glacial Snow-Capped Cliff & Slanted Slate Outcrop (凌厉雪崖岩块)."""
    mats = [
        _m_slate("cliff_slate_core", (0.13, 0.16, 0.22), seed=371),
        _m_snow("cliff_snow_cap", (0.90, 0.94, 0.99), seed=372),
        _m_ice("cliff_ice_vein", (0.64, 0.86, 0.97), seed=373),
    ]
    mb = MeshBuilder(mats)
    # Tapering snow skirt melting naturally into the black ice mirror
    mb.add_snow_drift_mesh("cliff_snow_cap", (0.0, 0.0, 0.0), rx=2.90, rz=2.25, peak_h=0.92,
                           seed=374, rings=10, segs=20, crest_shift=(-0.14, 0.10), ridge_sharpness=1.45)
    # Dramatic slanted wind-carved dark slate cliff blades
    mb.add_chiseled_slab("cliff_slate_core", (-0.32, 0.0, -0.15), 2.15, 1.55, 0.92, 0.68, 2.08,
                         tilt=(0.10, 0.24, -0.18), bevel=0.26, shear_top=0.68, uv_scale=1.2)
    mb.add_chiseled_slab("cliff_slate_core", (0.88, 0.0, 0.22), 1.55, 1.22, 0.62, 0.50, 1.48,
                         tilt=(-0.12, -0.38, 0.22), bevel=0.28, shear_top=-0.46, uv_scale=1.1)
    # Grounded wind-packed snowbank banked cleanly up the leeward flank of the dark slate crag (zero floating cap)
    mb.add_snow_drift_mesh("cliff_snow_cap", (-0.62, 0.0, -0.22), rx=1.65, rz=1.28, peak_h=1.18,
                           seed=375, rings=7, segs=14, crest_shift=(0.20, 0.08), ridge_sharpness=1.55)
    # Sharp glacier ice shard wedged between the two slate crags
    mb.add_chiseled_slab("cliff_ice_vein", (0.34, 0.10, 0.05), 0.56, 0.42, 0.14, 0.14, 1.52,
                         tilt=(0.08, 0.30, -0.24), bevel=0.32, shear_top=0.32, uv_scale=1.0)
    return mats, mb


# ---------------------------------------------------------------------------
# 5) Half-Buried Research Outpost / Precursor Industrial Wreckage (科考残骸)
# ---------------------------------------------------------------------------

def build_ruined_cryo_tanks():
    """Half-Buried Triple Horizontal Cryo-Storage Tanks with Overhead Manifold Pipes & Icicles (半埋科考储罐残骸)."""
    mats = [
        _m_cryo_tank("cryo_tank_shell", (0.78, 0.82, 0.88), seed=381),
        _m_truss_steel("cryo_tank_frame", (0.28, 0.32, 0.38), seed=382),
        _m_snow("cryo_tank_snow", (0.90, 0.94, 0.99), seed=383),
        _m_ice("cryo_tank_icicle", (0.72, 0.90, 0.99), seed=384),
    ]
    mb = MeshBuilder(mats)
    # Asymmetric wind-drifted snowbank partially burying the lower tank cradles
    mb.add_snow_drift_mesh("cryo_tank_snow", (0.0, 0.0, 0.10), rx=2.65, rz=1.95, peak_h=0.72,
                           seed=385, rings=9, segs=18, crest_shift=(-0.12, 0.14))

    # 3 parallel horizontal cylindrical cryo tanks (slightly settled at organic tilt angles)
    tank_specs = [
        # (center, radius, length, tilt_euler)
        ((-0.10, 0.68, -0.58), 0.46, 2.95, (0.06, 0.04, 1.5708 + 0.06)),
        (( 0.12, 0.58,  0.34), 0.44, 2.72, (-0.04, -0.05, 1.5708 - 0.05)),
        ((-0.24, 1.06, -0.10), 0.34, 2.28, (0.03, 0.08, 1.5708 + 0.09)),
    ]
    for tc, trad, tlen, trot in tank_specs:
        mb.add_cylinder("cryo_tank_shell", tc, trad, trad, tlen, segments=14, rotation=trot, uv_scale=1.6)
        # End hemispherical cap collars & reinforcing dark steel cradle rings
        for off in (-0.85, 0.0, 0.85):
            px = tc[0] + off * (tlen * 0.42)
            py = tc[1] - off * 0.05
            mb.add_cylinder("cryo_tank_frame", (px, py, tc[2]), trad + 0.045, trad + 0.045, 0.14,
                            segments=14, rotation=trot, uv_scale=1.2)
            # Steel support saddle descending into snowbank
            mb.add_box("cryo_tank_frame", (px, max(0.24, py - trad * 0.72), tc[2]),
                       (0.18, 0.55, trad * 1.65), uv_scale=1.0)

    # Overhead broken cryo manifold pipes & valve box
    mb.add_tube("cryo_tank_frame",
                [(-1.25, 1.15, -0.52), (-0.45, 1.48, -0.44), (0.55, 1.52, -0.15), (1.35, 1.24, 0.22)],
                [0.075, 0.075, 0.070, 0.055], segments=8)
    mb.add_tube("cryo_tank_frame",
                [(-0.75, 1.02, 0.36), (-0.15, 1.38, 0.24), (0.65, 1.34, 0.38)],
                [0.060, 0.058, 0.045], segments=7)
    mb.add_box("cryo_tank_shell", (0.52, 1.46, -0.14), (0.34, 0.26, 0.28), rotation=(0.08, 0.22, -0.06))

    # Drifted snow pillow resting atop the upper tank
    mb.add_snow_drift_mesh("cryo_tank_snow", (-0.35, 1.32, -0.12), rx=0.88, rz=0.38, peak_h=0.18,
                           seed=386, rings=5, segs=10)

    # Hanging fine white glacier icicles beneath the tank undersides & overhead pipes
    icicle_pts = [
        (-1.02, 0.76, -0.96, 0.36, 0.032), (-0.52, 0.72, -0.98, 0.44, 0.036),
        ( 0.08, 0.74, -0.96, 0.32, 0.028), ( 0.68, 0.70, -0.95, 0.40, 0.034),
        (-0.88, 0.64,  0.76, 0.34, 0.030), (-0.20, 0.62,  0.78, 0.42, 0.036),
        ( 0.44, 0.64,  0.74, 0.30, 0.028), ( 0.96, 0.60,  0.72, 0.38, 0.032),
        (-0.35, 1.42, -0.40, 0.38, 0.026), ( 0.22, 1.44, -0.22, 0.46, 0.030),
        ( 0.88, 1.32,  0.04, 0.34, 0.025),
    ]
    for ix, iy, iz, ilen, irad in icicle_pts:
        mb.add_cylinder("cryo_tank_icicle", (ix, iy - ilen * 0.5, iz),
                        radius_bot=0.005, radius_top=irad, height=ilen, segments=6, uv_scale=1.2)
    return mats, mb


def build_tilted_outpost_wreck():
    """Half-Capsized Low-Profile Research Outpost Hull with Exposed Steel Ribs & Snowdrift (半倾覆科考哨楼残骸)."""
    mats = [
        _m_outpost_hull("wreck_hull_grey", (0.74, 0.79, 0.86), seed=391),
        _m_truss_steel("wreck_steel_beam", (0.26, 0.30, 0.36), seed=392),
        _m_snow("wreck_snow_drift", (0.90, 0.94, 0.99), seed=393),
        _m_ice("wreck_icicle", (0.72, 0.90, 0.99), seed=394),
    ]
    mb = MeshBuilder(mats)
    # Tapered wind-carved snowbank burying the capsized lower flank
    mb.add_snow_drift_mesh("wreck_snow_drift", (0.10, 0.0, 0.12), rx=2.85, rz=2.15, peak_h=0.78,
                           seed=395, rings=10, segs=18, crest_shift=(0.24, -0.10))

    # Main tilted Precursor prefabricated outpost cabin (kept low-profile: max Y ~ 1.85m!)
    tilt = (0.20, 0.16, -0.28)
    mb.add_box("wreck_hull_grey", (-0.15, 0.72, 0.0), (2.85, 1.24, 1.78), rotation=tilt, uv_scale=1.2)
    # Beveled reinforced roof carapace plates
    mb.add_box("wreck_hull_grey", (-0.02, 1.38, -0.06), (2.48, 0.22, 1.92), rotation=tilt, uv_scale=1.1)
    # Recessed dark steel interior bulkhead & shattered viewport surround
    mb.add_box("wreck_steel_beam", (-0.22, 0.78, 0.88), (1.75, 0.56, 0.14), rotation=tilt, uv_scale=1.2)
    mb.add_box("wreck_steel_beam", (1.24, 0.52, -0.05), (0.36, 1.12, 1.56), rotation=tilt, uv_scale=1.3)

    # Exposed fractured dark-steel I-beam ribs & broken bulkhead struts jutting from sheared east end
    beam_specs = [
        ((1.58, 0.92, -0.58), (1.35, 0.12, 0.14), (0.12,  0.24, -0.34)),
        ((1.66, 0.80,  0.04), (1.52, 0.13, 0.14), (0.24,  0.08, -0.22)),
        ((1.52, 0.64,  0.56), (1.28, 0.11, 0.13), (0.18, -0.14, -0.40)),
        ((1.28, 0.42, -0.35), (0.14, 0.95, 0.14), (0.16,  0.12, -0.18)),
        ((1.36, 0.36,  0.42), (0.14, 0.88, 0.14), (0.22,  0.10, -0.25)),
    ]
    for bc, bs, br in beam_specs:
        mb.add_box("wreck_steel_beam", bc, bs, rotation=br, uv_scale=1.4)

    # Snow blanket drifted across the tilted roof
    mb.add_snow_drift_mesh("wreck_snow_drift", (-0.42, 1.32, 0.05), rx=1.25, rz=0.84, peak_h=0.28,
                           seed=396, rings=6, segs=12, crest_shift=(-0.15, 0.05))

    # Hanging fine white glacier icicles along sheared eaves & jutting girders
    for ix, iy, iz, ilen in (
        (-1.25, 1.48, 0.82, 0.42), (-0.62, 1.32, 0.86, 0.48), (0.04, 1.16, 0.88, 0.36),
        ( 0.68, 1.02, 0.84, 0.40), (1.42, 0.94, -0.48, 0.38), (1.72, 0.78, 0.06, 0.34),
    ):
        mb.add_cylinder("wreck_icicle", (ix, iy - ilen * 0.5, iz),
                        radius_bot=0.005, radius_top=0.032, height=ilen, segments=6)
    return mats, mb


def build_broken_truss_debris():
    """Half-Buried Fractured Cold-Steel Lattice Truss & Catwalk Bridge Debris with Icicles (断裂桁架残段)."""
    mats = [
        _m_truss_steel("debris_truss_steel", (0.28, 0.33, 0.40), seed=401),
        _m_outpost_hull("debris_deck_plate", (0.72, 0.77, 0.84), seed=402),
        _m_snow("debris_snow_bank", (0.90, 0.94, 0.99), seed=403),
        _m_ice("debris_icicle", (0.72, 0.90, 0.99), seed=404),
    ]
    mb = MeshBuilder(mats)
    mb.add_snow_drift_mesh("debris_snow_bank", (0.0, 0.0, 0.0), rx=2.25, rz=1.45, peak_h=0.52,
                           seed=405, rings=8, segs=16, crest_shift=(-0.22, 0.08))

    # Skewed broken steel lattice truss section emerging from snow
    tr_rot = (0.14, 0.12, -0.22)
    # 4 longitudinal truss chords
    for dy, dz in ((0.38, -0.46), (0.38, 0.46), (0.92, -0.46), (0.92, 0.46)):
        mb.add_box("debris_truss_steel", (0.12, dy, dz), (3.15, 0.085, 0.085), rotation=tr_rot)
    # Transverse ribs & diagonal X-braces
    for ox in (-1.20, -0.48, 0.24, 0.96, 1.48):
        y_off = -ox * 0.22
        mb.add_box("debris_truss_steel", (ox, 0.65 + y_off, -0.46), (0.075, 0.58, 0.075), rotation=tr_rot)
        mb.add_box("debris_truss_steel", (ox, 0.65 + y_off,  0.46), (0.075, 0.58, 0.075), rotation=tr_rot)
        mb.add_box("debris_truss_steel", (ox, 0.38 + y_off,  0.00), (0.080, 0.070, 0.94), rotation=tr_rot)
        if ox < 1.0:
            mb.add_box("debris_truss_steel", (ox + 0.36, 0.65 + y_off - 0.08, -0.46),
                       (0.84, 0.060, 0.060), rotation=(0.14, 0.12, 0.48))
            mb.add_box("debris_truss_steel", (ox + 0.36, 0.65 + y_off - 0.08,  0.46),
                       (0.84, 0.060, 0.060), rotation=(0.14, 0.12, -0.72))

    # Broken grey-white walkway deck plates clinging to lower chord
    mb.add_box("debris_deck_plate", (-0.42, 0.54, 0.0), (1.85, 0.07, 0.88), rotation=tr_rot, uv_scale=1.4)
    mb.add_box("debris_deck_plate", (0.92, 0.32, 0.06), (0.92, 0.07, 0.80), rotation=(0.24, 0.20, -0.34), uv_scale=1.4)

    # Fine hanging white icicles
    for ix, iy, iz, ilen in (
        (-0.98, 0.98, 0.46, 0.36), (-0.26, 0.84, 0.46, 0.42),
        ( 0.46, 0.68, 0.46, 0.32), (-0.64, 0.92, -0.46, 0.38), (0.14, 0.76, -0.46, 0.34),
    ):
        mb.add_cylinder("debris_icicle", (ix, iy - ilen * 0.5, iz),
                        radius_bot=0.005, radius_top=0.026, height=ilen, segments=6)
    return mats, mb


# ---------------------------------------------------------------------------
# 6) Distant Polar Glaciers & Flowing Cloud / Aurora Veils
# ---------------------------------------------------------------------------

def build_glacier_ridge_spire():
    """Dramatic Arctic Glacier Spire Peak (~24m tall)."""
    mats = [
        _m_glacier_peak("glac_spire_face", (0.58, 0.66, 0.78), seed=201),
        _m_slate("glac_spire_spine", (0.15, 0.19, 0.26), seed=202),
        _m_snow("glac_spire_crest", (0.90, 0.95, 1.00), seed=203),
    ]
    mb = MeshBuilder(mats)
    mb.add_glacier_peak("glac_spire_face", (0.0, 0.0, 0.0), radius_x=7.20, height=24.20, radius_z=5.60,
                        seed=201, rings=16, segs=16, lean_x=1.80, lean_z=-0.65)
    mb.add_glacier_peak("glac_spire_spine", (-3.80, 0.0, 1.35), radius_x=4.40, height=16.50, radius_z=3.60,
                        seed=202, rings=14, segs=14, lean_x=-1.10, lean_z=0.35)
    mb.add_glacier_peak("glac_spire_crest", (1.65, 16.40, -0.55), radius_x=2.45, height=8.10, radius_z=1.95,
                        seed=203, rings=8, segs=12, lean_x=0.55, lean_z=-0.20)
    return mats, mb


def build_glacier_range_broad():
    """Broad Sweeping Polar Snow Mountain Range Massif (~16.5m tall, ~28m wide)."""
    mats = [
        _m_glacier_peak("glac_range_main", (0.60, 0.68, 0.80), seed=211),
        _m_slate("glac_range_cliff", (0.16, 0.20, 0.27), seed=212),
        _m_snow("glac_range_drift", (0.90, 0.95, 1.00), seed=213),
    ]
    mb = MeshBuilder(mats)
    mb.add_glacier_peak("glac_range_main", (-6.80, 0.0, -0.40), radius_x=8.20, height=16.40, radius_z=5.60,
                        seed=211, rings=14, segs=16, lean_x=-1.20, lean_z=-0.30)
    mb.add_glacier_peak("glac_range_main", (6.40, 0.0, 0.55), radius_x=7.60, height=13.80, radius_z=5.20,
                        seed=212, rings=14, segs=16, lean_x=1.10, lean_z=0.25)
    mb.add_glacier_peak("glac_range_cliff", (-0.30, 0.0, 0.20), radius_x=8.40, height=9.40, radius_z=4.80,
                        seed=213, rings=12, segs=14, lean_x=0.20, lean_z=0.0)
    mb.add_glacier_peak("glac_range_drift", (-7.40, 11.20, -0.55), radius_x=2.60, height=5.40, radius_z=2.05,
                        seed=214, rings=8, segs=12, lean_x=-0.35, lean_z=-0.10)
    return mats, mb


def build_blowing_snow_veil():
    """Flowing Polar Mist / Aurora Dust Cloud Veil (cloudVeilSurface=true, veilStyle=cloud)."""
    mats = [
        _m_snow_veil("snow_veil_main", (0.86, 0.91, 0.98), seed=221),
        _m_snow_veil("snow_veil_soft", (0.78, 0.84, 0.96), seed=222),
        _m_snow_veil("snow_veil_wisp", (0.92, 0.95, 1.00), seed=223),
    ]
    mb = MeshBuilder(mats)

    def _wave(u: float, v: float) -> float:
        edge = math.sin(u * math.pi) * math.sin(v * math.pi)
        return edge * (0.24 + 0.14 * math.sin(u * 4.0 * math.pi + v * 2.0 * math.pi)
                       + 0.09 * math.cos(v * 5.0 * math.pi - u * 3.0 * math.pi))

    mb.add_subdivided_plane("snow_veil_main", (0.0, 0.0, 0.0), width=40.0, depth=24.0, nx=32, nz=20, wave_fn=_wave)
    mb.add_subdivided_plane("snow_veil_soft", (0.0, 0.18, 0.0), width=34.0, depth=20.0, nx=20, nz=14, wave_fn=_wave)
    mb.add_subdivided_plane("snow_veil_wisp", (0.0, 0.34, 0.0), width=26.0, depth=16.0, nx=16, nz=10, wave_fn=_wave)
    return mats, mb


def build_aurora_curtain_ribbon():
    """Sweeping Northern Aurora Sky Curtain Ribbon (cloudVeilSurface=true, veilStyle=aurora)."""
    mats = [
        _m_aurora_veil("aurora_band_primary", (0.36, 0.96, 0.92), seed=231),
        _m_aurora_veil("aurora_band_violet", (0.58, 0.44, 0.98), seed=232),
        _m_aurora_veil("aurora_band_halo", (0.42, 0.84, 0.98), seed=233),
    ]
    mb = MeshBuilder(mats)
    mb.add_aurora_ribbon("aurora_band_primary", (0.0, 0.0, 0.0), span_x=58.0, height=18.5,
                         arc_depth=7.5, wave_amp=3.4, wave_freq=2.6, phase=0.4, nu=44, nv=12)
    mb.add_aurora_ribbon("aurora_band_violet", (0.0, 1.4, -2.4), span_x=54.0, height=17.5,
                         arc_depth=8.2, wave_amp=4.0, wave_freq=2.2, phase=1.8, nu=36, nv=10)
    mb.add_aurora_ribbon("aurora_band_halo", (0.0, 2.2, 2.0), span_x=48.0, height=15.0,
                         arc_depth=6.8, wave_amp=2.8, wave_freq=3.1, phase=3.1, nu=28, nv=8)
    return mats, mb


ASSETS = [
    ("stargate_mega_ring.glb", build_stargate_mega_ring),
    ("stargate_singularity_disc.glb", build_stargate_singularity_disc),
    ("distant_broken_ring_arc.glb", build_distant_broken_ring_arc),
    ("polar_flower_patch_dense.glb", build_polar_flower_patch_dense),
    ("polar_flower_patch_scatter.glb", build_polar_flower_patch_scatter),
    ("silver_fir_tall.glb", build_silver_fir_tall),
    ("silver_fir_windswept.glb", build_silver_fir_windswept),
    ("frozen_ice_expanse.glb", build_frozen_ice_expanse),
    ("snow_drift_ridge_large.glb", build_snow_drift_ridge_large),
    ("snow_cliff_outcrop.glb", build_snow_cliff_outcrop),
    ("ruined_cryo_tanks.glb", build_ruined_cryo_tanks),
    ("tilted_outpost_wreck.glb", build_tilted_outpost_wreck),
    ("broken_truss_debris.glb", build_broken_truss_debris),
    ("glacier_ridge_spire.glb", build_glacier_ridge_spire),
    ("glacier_range_broad.glb", build_glacier_range_broad),
    ("blowing_snow_veil.glb", build_blowing_snow_veil),
    ("aurora_curtain_ribbon.glb", build_aurora_curtain_ribbon),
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


def _ground_buckets(mb: MeshBuilder) -> float:
    min_y = 1e9
    for bv, _, _, bi, _ in mb.buckets.values():
        if not bi:
            continue
        for p in bv:
            if p[1] < min_y:
                min_y = p[1]
    shift = 0.0
    if min_y < 1e8 and abs(min_y) > 1e-7:
        shift = -min_y
        for bv, _, _, bi, _ in mb.buckets.values():
            if not bi:
                continue
            for i, p in enumerate(bv):
                bv[i] = (p[0], p[1] + shift, p[2])
    return shift


def _export_glb_standalone(path: str, materials: list, mb: MeshBuilder):
    y_shift = _ground_buckets(mb)
    active_mats = [m for m in materials if mb.buckets[m.name][3]]
    mat_index = {m.name: idx for idx, m in enumerate(active_mats)}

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

    for m in active_mats:
        bv, bn, buv, bi, bc = mb.buckets[m.name]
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
    for m in active_mats:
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_sami_tundra_backdrop_assets.py"},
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

    return total_verts, total_tris, len(images), all_min_y, all_max_y, y_shift


def _export_glb_blender(path: str, materials: list, mb: MeshBuilder):
    _ = tempfile.gettempdir()
    return _export_glb_standalone(path, materials, mb)


def export_glb(path: str, materials: list, mb: MeshBuilder):
    if HAS_BPY:
        return _export_glb_blender(path, materials, mb)
    return _export_glb_standalone(path, materials, mb)


def parse_args(argv):
    only = None
    out_dir = os.path.join("assets", "models", "backdrops", "sami_tundra")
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
    print(f"[Sentinel / Sami Tundra Backdrop Generator] Mode: {mode} -> {out_dir}")
    total_v = 0
    total_t = 0
    total_img = 0
    for filename, builder in selected:
        mats, mb = builder()
        out_path = os.path.join(out_dir, filename)
        v, t, imgs, min_y, max_y, y_shift = export_glb(out_path, mats, mb)
        total_v += v
        total_t += t
        total_img += imgs
        size_kb = os.path.getsize(out_path) / 1024.0
        print(f"  {filename:32s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] shift={y_shift:+.4f} ({size_kb:.1f} KiB)")
    print(f"Done: {len(selected)} asset(s), {total_v} verts, {total_t} tris, {total_img} embedded PNGs.")


if __name__ == "__main__":
    main()
