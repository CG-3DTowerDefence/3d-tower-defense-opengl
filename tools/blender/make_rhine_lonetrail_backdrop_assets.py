"""Generate 14 modular Rhine Lab · Trimount High-Altitude Research Dome & Space Elevator Base ('Lonetrail / 孤星') PBR glTF (.glb) backdrop assets.

Aesthetic Palette (Arknights 'Lonetrail / 孤星' · Rhine Lab Minimalist Swiss Aerospace Architecture):
  1. Matte Nano Ivory Porcelain-White Shell (roughness 0.28~0.38, architectural panel grooves, [////] dark-grey precision markings & micro-ticks)
  2. Brushed Titanium-Silver / Chrome-Steel Trusses & Hydraulic Struts (metallic 0.85~0.95, roughness 0.15~0.24, catches IBL & SSR)
  3. Carbon-Fiber Charcoal Seams + Restrained Lonetrail Aerospace Orange / Scientific Ice-Cyan / Pure-White Light Channels
  4. WBOIT Vacuum Optical Glass Curtains & Suspended Concentric Orbital Hologram Rings / RHINE LAB Telemetry Data Screens

Conventions:
  - 1 tile = 1.0 world unit; +Y up, -Z forward; origin at bottom center (min Y == 0.0)
  - All embedded PBR PNGs strictly 256x256 opaque RGBA (aligns with GpuDrivenRenderer::kTexSize == 256)
  - Every asset carries >= 3 PBR material parts with BaseColor, Normal, MetallicRoughness (+ Emissive where luminous)
  - Pure Python 3 stdlib standalone + Blender headless dual mode (zero third-party deps)

Usage (Blender 4.5 LTS headless):
  blender --background --python tools/blender/make_rhine_lonetrail_backdrop_assets.py -- assets/models/backdrops/rhine_lonetrail

Usage (Pure Python 3 stdlib standalone):
  python tools/blender/make_rhine_lonetrail_backdrop_assets.py -- assets/models/backdrops/rhine_lonetrail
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
    metallic: float = 0.05
    roughness: float = 0.34
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "nano_porcelain"
    normal_scale: float = 1.0
    seed: int = 1
    double_sided: bool = False


# ---------------------------------------------------------------------------
# Pure Python stdlib PNG encoder & vector math helpers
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
# Procedural 256x256 Rhine Lab Lonetrail PBR Texture Generator
# ---------------------------------------------------------------------------

_TEX_CACHE = {}


def _generate_material_textures(spec: MatSpec) -> dict:
    key = (spec.surface, spec.base_color, spec.metallic, spec.roughness, spec.emission, spec.emission_strength, spec.seed)
    if key in _TEX_CACHE:
        return _TEX_CACHE[key]

    n = TEX_SIZE
    g_lo = _tile_noise_grid(8, spec.seed * 17 + 3)
    g_mid = _tile_noise_grid(24, spec.seed * 31 + 11)
    g_hi = _tile_noise_grid(64, spec.seed * 53 + 29)

    bc_rows = []
    mr_rows = []
    em_rows = []
    h_map = [[0.5] * n for _ in range(n)]

    br, bg, bb = spec.base_color
    has_em = spec.emission_strength > 0.0
    surface = spec.surface

    for y in range(n):
        v = y / float(n)
        bc_row = bytearray(n * 4)
        mr_row = bytearray(n * 4)
        em_row = bytearray(n * 4) if has_em else None
        h_row = h_map[y]

        for x in range(n):
            u = x / float(n)
            n_lo = _sample_tile_noise(g_lo, 8, u, v)
            n_mid = _sample_tile_noise(g_mid, 24, u, v)
            n_hi = _sample_tile_noise(g_hi, 64, u, v)

            r, g, b = br, bg, bb
            met = spec.metallic
            rgh = spec.roughness
            h = 0.55
            em_mask = 0.0

            if surface == "nano_porcelain":
                # Matte retro-aerospace warm ceramic beige shell (Arknights Lonetrail palette)
                # with panel-to-panel tonal/roughness variation, deep charcoal structural seams,
                # recessed micro-rivets, Swiss ruler ticks, and Lonetrail vermilion/amber/azure tri-color band.
                panel_ix = int(u * 2.0)
                panel_iy = int(v * 2.0)
                panel_var = (_hash2(panel_ix, panel_iy, spec.seed * 7 + 5) - 0.5) * 0.045
                grain = (n_hi - 0.5) * 0.032 + (n_mid - 0.5) * 0.024 + (n_lo - 0.5) * 0.018
                r = br + grain + panel_var
                g = bg + grain * 0.96 + panel_var * 0.92
                b = bb + grain * 0.88 + panel_var * 0.80

                # Architectural panel grid seams (2x2 primary panels + fine secondary expansion groove).
                fu = (u * 2.0) % 1.0
                fv = (v * 2.0) % 1.0
                edge_u = min(fu, 1.0 - fu)
                edge_v = min(fv, 1.0 - fv)
                seam = 1.0 - _smoothstep(0.010, 0.026, min(edge_u, edge_v))
                bevel = _smoothstep(0.018, 0.036, min(edge_u, edge_v)) * (1.0 - _smoothstep(0.036, 0.062, min(edge_u, edge_v)))
                sub_seam = (1.0 - _smoothstep(0.005, 0.014, abs(fv - 0.50))) * 0.65

                # Corner recessed titanium micro-rivets inside each ceramic panel
                du_c = min(abs(fu - 0.075), abs(fu - 0.925))
                dv_c = min(abs(fv - 0.075), abs(fv - 0.925))
                rivet = 1.0 - _smoothstep(0.010, 0.018, math.hypot(du_c, dv_c))

                # Swiss precision markings: crisp charcoal [////] diagonal slashes
                slash_band = 0.0
                if 0.11 <= v <= 0.165 and 0.08 <= u <= 0.34:
                    diag = ((u * 28.0 + v * 28.0) % 1.0)
                    if diag < 0.42:
                        slash_band = 1.0
                    if u < 0.095 or u > 0.328:
                        slash_band = 1.0
                # Fine black telemetry index ruler ticks along v ~ 0.86
                tick = 0.0
                if 0.840 <= v <= 0.875 and 0.52 <= u <= 0.92:
                    tf = (u * 40.0) % 1.0
                    if tf < 0.26 and (v < 0.860 or int(u * 40.0) % 4 == 0):
                        tick = 0.92

                # Signature restrained Lonetrail retro tri-color registration stripe (vermilion, amber-gold, star-blue)
                tri_color = 0
                if 0.11 <= v <= 0.165:
                    if 0.365 <= u <= 0.425:
                        tri_color = 1  # Vermilion red-orange
                    elif 0.432 <= u <= 0.492:
                        tri_color = 2  # Amber gold
                    elif 0.499 <= u <= 0.559:
                        tri_color = 3  # Star-sea blue

                groove = max(seam, sub_seam)
                h = 0.64 - groove * 0.52 + bevel * 0.07 - rivet * 0.24 + (n_hi - 0.5) * 0.045
                # Deep charcoal seams & rivet recesses destroy plastic flatness under hard orbital sunlight
                shade = 1.0 - groove * 0.68 - rivet * 0.40
                r *= shade
                g *= shade
                b *= shade

                if slash_band > 0.0:
                    r = _lerp(r, 0.14, slash_band * 0.92)
                    g = _lerp(g, 0.15, slash_band * 0.92)
                    b = _lerp(b, 0.18, slash_band * 0.92)
                    rgh = _lerp(rgh, 0.52, slash_band)
                if tick > 0.0:
                    r = _lerp(r, 0.16, tick * 0.86)
                    g = _lerp(g, 0.17, tick * 0.86)
                    b = _lerp(b, 0.20, tick * 0.86)
                if tri_color == 1:
                    r, g, b = 0.96, 0.24, 0.12
                    rgh = 0.34
                elif tri_color == 2:
                    r, g, b = 0.98, 0.72, 0.18
                    rgh = 0.34
                elif tri_color == 3:
                    r, g, b = 0.16, 0.56, 0.98
                    rgh = 0.34

                # Matte ceramic roughness 0.34~0.48 with panel & micro-grain modulation (grooves slightly rougher)
                rgh_panel = (_hash2(panel_ix + 3, panel_iy + 5, spec.seed * 13 + 7) - 0.5) * 0.06
                rgh = _clamp(rgh + rgh_panel + groove * 0.16 + (n_mid - 0.5) * 0.07 + (n_hi - 0.5) * 0.03, 0.34, 0.62)
                met = _clamp(met + rivet * 0.58 + groove * 0.10, 0.02, 0.72)

            elif surface == "brushed_titanium":
                # High-gloss CNC brushed titanium / chrome steel: directional micro-streaks catch IBL & SSR cleanly!
                streak = _sample_tile_noise(g_hi, 64, u * 0.22, v * 3.0)
                fine_line = math.sin(v * 2.0 * math.pi * 48.0 + n_lo * 2.0) * 0.5 + 0.5
                fu = (u * 2.0) % 1.0
                fv = (v * 4.0) % 1.0
                seam = 1.0 - _smoothstep(0.008, 0.020, min(min(fu, 1.0 - fu), min(fv, 1.0 - fv)))
                tone = 0.93 + 0.10 * streak + 0.03 * fine_line - seam * 0.38
                r = br * tone
                g = bg * tone
                b = bb * tone
                h = 0.58 + (streak - 0.5) * 0.08 + (fine_line - 0.5) * 0.04 - seam * 0.36
                rgh = _clamp(spec.roughness + (0.5 - streak) * 0.07 + seam * 0.22, 0.12, 0.45)
                met = _clamp(spec.metallic - seam * 0.24, 0.55, 0.96)

            elif surface == "carbon_seam":
                # Woven charcoal carbon-fiber mechanical joint / thermal louver chassis
                wx = int(u * 48.0)
                wy = int(v * 48.0)
                weave = 1.0 if ((wx + wy) % 2 == 0) else 0.0
                louver = 1.0 - _smoothstep(0.04, 0.14, abs(((v * 12.0) % 1.0) - 0.5))
                tone = 0.84 + 0.18 * weave + 0.10 * (n_mid - 0.5) - louver * 0.22
                r = br * tone
                g = bg * tone
                b = bb * tone
                h = 0.50 + (weave - 0.5) * 0.14 - louver * 0.22
                rgh = _clamp(spec.roughness + (1.0 - weave) * 0.10 + louver * 0.08, 0.32, 0.68)
                met = _clamp(spec.metallic + weave * 0.12, 0.14, 0.45)

            elif surface == "lonetrail_orange":
                # Signature Lonetrail aerospace orange ceramic-enamel accent band with precision white/black micro-stripes
                fv = (v * 2.0) % 1.0
                stripe_white = 1.0 if (0.08 <= fv <= 0.14) else 0.0
                stripe_dark = 1.0 if (0.84 <= fv <= 0.92 and ((u * 20.0 + v * 20.0) % 1.0) < 0.48) else 0.0
                seam = 1.0 - _smoothstep(0.008, 0.022, min(fv, 1.0 - fv))
                r = br * (0.96 + 0.06 * n_mid)
                g = bg * (0.96 + 0.06 * n_mid)
                b = bb * (0.96 + 0.06 * n_mid)
                if stripe_white > 0.0:
                    r, g, b = 0.88, 0.82, 0.70
                if stripe_dark > 0.0:
                    r, g, b = 0.14, 0.15, 0.18
                r *= (1.0 - seam * 0.35)
                g *= (1.0 - seam * 0.35)
                b *= (1.0 - seam * 0.35)
                h = 0.56 - seam * 0.32 + (n_hi - 0.5) * 0.03
                rgh = _clamp(spec.roughness + seam * 0.16, 0.22, 0.52)
                if has_em:
                    em_mask = 1.0 - max(stripe_dark, seam * 0.8)

            elif surface == "light_channel":
                # Precision recessed architectural pure-white / ice-cyan LED strip with subtle housing divider ribs
                seg = (u * 12.0) % 1.0
                rib = 1.0 - _smoothstep(0.02, 0.06, min(seg, 1.0 - seg))
                edge = 1.0 - _smoothstep(0.08, 0.18, min(v, 1.0 - v))
                core = _clamp01(1.0 - rib * 0.72 - edge * 0.55)
                r = _lerp(0.26, br, core)
                g = _lerp(0.30, bg, core)
                b = _lerp(0.36, bb, core)
                h = 0.52 + core * 0.18 - rib * 0.25
                rgh = _lerp(0.42, 0.18, core)
                met = _lerp(0.65, 0.04, core)
                em_mask = core if has_em else 0.0

            elif surface == "vacuum_glass":
                # Clean optical vacuum glass with etched architectural mullion seams & anti-reflective cyan tint
                fu = (u * 4.0) % 1.0
                fv = (v * 2.0) % 1.0
                mullion = 1.0 - _smoothstep(0.010, 0.026, min(min(fu, 1.0 - fu), min(fv, 1.0 - fv)))
                etch_band = 1.0 if (0.04 <= v <= 0.08 or 0.92 <= v <= 0.96) else 0.0
                dot_grid = 1.0 if (etch_band > 0.0 and ((u * 48.0) % 1.0) < 0.35) else 0.0
                r = _lerp(br, 0.90, max(mullion * 0.65, dot_grid * 0.55))
                g = _lerp(bg, 0.95, max(mullion * 0.65, dot_grid * 0.55))
                b = _lerp(bb, 1.00, max(mullion * 0.65, dot_grid * 0.55))
                h = 0.52 + mullion * 0.20 + dot_grid * 0.08
                rgh = _lerp(0.08, 0.28, max(mullion, dot_grid))
                met = 0.10 + mullion * 0.35
                em_mask = max(mullion * 0.35, dot_grid * 0.45) if has_em else 0.0

            elif surface == "holo_ring":
                # Precision orbital hologram track: degree verniers, dashed orbit rails, coordinate ticks
                rail_top = 1.0 - _smoothstep(0.04, 0.11, abs(v - 0.14))
                rail_bot = 1.0 - _smoothstep(0.04, 0.11, abs(v - 0.86))
                dash_main = 1.0 if (0.34 <= v <= 0.66 and ((u * 16.0) % 1.0) < 0.62) else 0.0
                tick_fine = 1.0 if (0.18 <= v <= 0.32 and ((u * 64.0) % 1.0) < 0.28) else 0.0
                node_blk = 1.0 if (0.24 <= v <= 0.76 and ((u * 4.0) % 1.0) < 0.07) else 0.0
                pat = _clamp01(rail_top * 0.85 + rail_bot * 0.85 + dash_main * 0.65 + tick_fine * 0.55 + node_blk * 0.95)
                r = br * (0.32 + 0.68 * pat)
                g = bg * (0.32 + 0.68 * pat)
                b = bb * (0.32 + 0.68 * pat)
                h = 0.50 + pat * 0.22
                rgh = 0.16
                met = 0.05
                em_mask = pat if has_em else 0.0

            elif surface == "holo_screen":
                # RHINE LAB transparent floating telemetry UI screen: frame brackets, orbital chart, bar readouts, micro grid
                border_x = 1.0 - _smoothstep(0.015, 0.032, min(u, 1.0 - u))
                border_y = 1.0 - _smoothstep(0.020, 0.042, min(v, 1.0 - v))
                frame = max(border_x, border_y)
                header_bar = 1.0 if (0.86 <= v <= 0.93 and 0.05 <= u <= 0.95) else 0.0
                # Left orbital circle diagram
                dist_o = math.hypot((u - 0.28) * 1.45, v - 0.50)
                ring_a = 1.0 - _smoothstep(0.012, 0.025, abs(dist_o - 0.24))
                ring_b = 1.0 - _smoothstep(0.010, 0.022, abs(dist_o - 0.15))
                crosshair = 1.0 if ((abs(u - 0.28) < 0.008 and 0.24 <= v <= 0.76) or (abs(v - 0.50) < 0.009 and 0.10 <= u <= 0.46)) else 0.0
                # Right side telemetry data bars & waveform
                bars = 0.0
                if 0.54 <= u <= 0.91 and 0.22 <= v <= 0.76:
                    row_idx = int((v - 0.22) * 14.0)
                    row_f = ((v - 0.22) * 14.0) % 1.0
                    bar_len = 0.35 + 0.58 * _hash2(row_idx, 7, spec.seed)
                    if 0.22 <= row_f <= 0.72 and (u - 0.54) / 0.37 <= bar_len:
                        bars = 0.78
                # Subtle micro dot matrix
                grid = 0.18 if (((u * 24.0) % 1.0) < 0.08 or ((v * 16.0) % 1.0) < 0.08) else 0.0
                pat = _clamp01(frame * 0.95 + header_bar * 0.75 + ring_a * 0.92 + ring_b * 0.68 + crosshair * 0.45 + bars + grid)
                r = br * (0.25 + 0.75 * pat)
                g = bg * (0.25 + 0.75 * pat)
                b = bb * (0.25 + 0.75 * pat)
                # Orange accent on header right corner
                if 0.86 <= v <= 0.93 and 0.78 <= u <= 0.94:
                    r, g, b = 1.00, 0.48, 0.14
                    pat = 1.0
                h = 0.50 + pat * 0.18
                rgh = 0.15
                met = 0.04
                em_mask = pat if has_em else 0.0

            elif surface == "cloud_veil":
                # Silky stratospheric cloud-sea veil texture (consumed by backdrop_cloud_veil shader)
                c = 0.88 + 0.10 * n_lo + 0.04 * (n_mid - 0.5)
                r, g, b = br * c, bg * c, bb * c
                h = 0.50 + (n_mid - 0.5) * 0.12
                rgh = 0.88
                met = 0.0

            elif surface == "cosmic_void":
                # Opaque deep-space base surface for lonetrail_galaxy_expanse.glb (driven by backdrop_stargate.frag)
                c = 0.85 + 0.15 * n_mid
                r, g, b = br * c, bg * c, bb * c
                h = 0.50 + (n_lo - 0.5) * 0.04
                rgh = 0.95
                met = 0.0

            o = x * 4
            bc_row[o] = _byte_srgb(r)
            bc_row[o + 1] = _byte_srgb(g)
            bc_row[o + 2] = _byte_srgb(b)
            bc_row[o + 3] = 255

            mr_row[o] = 255
            mr_row[o + 1] = _byte_lin(rgh)
            mr_row[o + 2] = _byte_lin(met)
            mr_row[o + 3] = 255

            if em_row is not None:
                em_row[o] = _byte_srgb(spec.emission[0] * em_mask)
                em_row[o + 1] = _byte_srgb(spec.emission[1] * em_mask)
                em_row[o + 2] = _byte_srgb(spec.emission[2] * em_mask)
                em_row[o + 3] = 255

            h_row[x] = h

        bc_rows.append(bc_row)
        mr_rows.append(mr_row)
        if em_row is not None:
            em_rows.append(em_row)

    out = {
        "baseColor": _encode_png_rgba(n, n, bc_rows),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
        "normal": _height_to_normal_png(h_map, 2.4 * spec.normal_scale, wrap=True),
    }
    if has_em:
        out["emissive"] = _encode_png_rgba(n, n, em_rows)

    _TEX_CACHE[key] = out
    return out


# ---------------------------------------------------------------------------
# Material Palette Presets
# ---------------------------------------------------------------------------

def _m_porcelain(name: str, tint=(0.88, 0.82, 0.71), roughness=0.41, seed=1) -> MatSpec:
    # Retro Aerospace Warm Ceramic Beige (final linear ~ (0.77, 0.67, 0.50) => sRGB #E3D6BE ~ #D5C6AD)
    return MatSpec(name=name, base_color=tint, metallic=0.04, roughness=roughness,
                   surface="nano_porcelain", normal_scale=1.18, seed=seed)


def _m_titanium(name: str, tint=(0.52, 0.54, 0.59), metallic=0.89, roughness=0.22, seed=10) -> MatSpec:
    # Deep Brushed Titanium Grey / Charcoal Aerospace Steel (catches razor-sharp vacuum sunlight!)
    return MatSpec(name=name, base_color=tint, metallic=metallic, roughness=roughness,
                   surface="brushed_titanium", normal_scale=0.95, seed=seed)


def _m_carbon(name: str, tint=(0.22, 0.23, 0.26), metallic=0.24, roughness=0.48, seed=20) -> MatSpec:
    return MatSpec(name=name, base_color=tint, metallic=metallic, roughness=roughness,
                   surface="carbon_seam", normal_scale=1.15, seed=seed)


def _m_orange(name: str, emissive_strength=0.0, seed=30) -> MatSpec:
    em = (1.0, 0.36, 0.12) if emissive_strength > 0.0 else (0.0, 0.0, 0.0)
    return MatSpec(name=name, base_color=(0.94, 0.32, 0.11), metallic=0.08, roughness=0.35,
                   emission=em, emission_strength=emissive_strength,
                   surface="lonetrail_orange", normal_scale=0.85, seed=seed)


def _m_light(name: str, color=(1.00, 0.84, 0.52), strength=2.2, seed=40) -> MatSpec:
    return MatSpec(name=name, base_color=color, metallic=0.08, roughness=0.20,
                   emission=color, emission_strength=strength,
                   surface="light_channel", normal_scale=0.70, seed=seed)


def _m_glass(name: str, tint=(0.52, 0.72, 0.92), seed=50) -> MatSpec:
    return MatSpec(name=name, base_color=tint, metallic=0.14, roughness=0.09,
                   emission=(0.24, 0.56, 0.92), emission_strength=0.35,
                   surface="vacuum_glass", normal_scale=0.55, seed=seed, double_sided=True)


def _m_holo_ring(name: str, color=(1.00, 0.76, 0.28), strength=1.8, seed=60) -> MatSpec:
    return MatSpec(name=name, base_color=color, metallic=0.04, roughness=0.16,
                   emission=color, emission_strength=strength,
                   surface="holo_ring", normal_scale=0.40, seed=seed, double_sided=True)


def _m_holo_screen(name: str, color=(0.30, 0.76, 1.00), strength=1.9, seed=70) -> MatSpec:
    return MatSpec(name=name, base_color=color, metallic=0.04, roughness=0.15,
                   emission=color, emission_strength=strength,
                   surface="holo_screen", normal_scale=0.35, seed=seed, double_sided=True)


def _m_cloud(name: str, tint=(0.95, 0.97, 1.00), seed=80) -> MatSpec:
    return MatSpec(name=name, base_color=tint, metallic=0.0, roughness=0.90,
                   surface="cloud_veil", normal_scale=0.4, seed=seed, double_sided=True)


def _m_cosmic_void(name: str, tint=(0.04, 0.05, 0.09), seed=90) -> MatSpec:
    return MatSpec(name=name, base_color=tint, metallic=0.0, roughness=0.95,
                   surface="cosmic_void", normal_scale=0.2, seed=seed, double_sided=True)


# ---------------------------------------------------------------------------
# Procedural Architectural Geometry Builder
# ---------------------------------------------------------------------------

class MeshBuilder:
    def __init__(self, materials: list):
        self.buckets = {m.name: ([], [], [], [], []) for m in materials}

    def add_quad(self, mat: str, p0, p1, p2, p3, uv0=(0.0, 0.0), uv1=(1.0, 0.0), uv2=(1.0, 1.0), uv3=(0.0, 1.0),
                 normal=None, color=(1.0, 1.0, 1.0)):
        bv, bn, buv, bi, bc = self.buckets[mat]
        if normal is None:
            n = _v_norm(_v_cross(_v_sub(p1, p0), _v_sub(p2, p0)))
        else:
            n = _v_norm(normal)
        base = len(bv)
        for p, uv in ((p0, uv0), (p1, uv1), (p2, uv2), (p3, uv3)):
            bv.append(p)
            bn.append(n)
            buv.append(uv)
            bc.append(color)
        bi.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    def add_tri(self, mat: str, p0, p1, p2, uv0=(0.0, 0.0), uv1=(1.0, 0.0), uv2=(0.5, 1.0),
                normal=None, color=(1.0, 1.0, 1.0)):
        bv, bn, buv, bi, bc = self.buckets[mat]
        n = _v_norm(_v_cross(_v_sub(p1, p0), _v_sub(p2, p0))) if normal is None else _v_norm(normal)
        base = len(bv)
        for p, uv in ((p0, uv0), (p1, uv1), (p2, uv2)):
            bv.append(p)
            bn.append(n)
            buv.append(uv)
            bc.append(color)
        bi.extend([base, base + 1, base + 2])

    def add_box(self, mat: str, center, size, rot=(0.0, 0.0, 0.0), uv_scale=0.5, taper_top=(1.0, 1.0)):
        cx, cy, cz = center
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        tx, tz = taper_top
        rx, ry, rz = rot

        def xf(lx, ly, lz):
            p = _rot_xyz((lx, ly, lz), rx, ry, rz)
            return (p[0] + cx, p[1] + cy, p[2] + cz)

        v000 = xf(-hx, -hy, -hz)
        v100 = xf(hx, -hy, -hz)
        v101 = xf(hx, -hy, hz)
        v001 = xf(-hx, -hy, hz)
        v010 = xf(-hx * tx, hy, -hz * tz)
        v110 = xf(hx * tx, hy, -hz * tz)
        v111 = xf(hx * tx, hy, hz * tz)
        v011 = xf(-hx * tx, hy, hz * tz)

        ux = max(0.25, size[0] * uv_scale)
        uy = max(0.25, size[1] * uv_scale)
        uz = max(0.25, size[2] * uv_scale)

        self.add_quad(mat, v001, v101, v111, v011, (0, 0), (ux, 0), (ux, uy), (0, uy))  # +Z
        self.add_quad(mat, v100, v000, v010, v110, (0, 0), (ux, 0), (ux, uy), (0, uy))  # -Z
        self.add_quad(mat, v101, v100, v110, v111, (0, 0), (uz, 0), (uz, uy), (0, uy))  # +X
        self.add_quad(mat, v000, v001, v011, v010, (0, 0), (uz, 0), (uz, uy), (0, uy))  # -X
        self.add_quad(mat, v011, v111, v110, v010, (0, 0), (ux, 0), (ux, uz), (0, uz))  # +Y
        self.add_quad(mat, v000, v100, v101, v001, (0, 0), (ux, 0), (ux, uz), (0, uz))  # -Y

    def add_strut(self, mat: str, p0, p1, radius: float, segs: int = 8, cap: bool = True):
        """Cylindrical hydraulic strut / cable / pipe between arbitrary 3D endpoints p0 -> p1."""
        d = _v_sub(p1, p0)
        length = _v_len(d)
        if length < 1e-5:
            return
        axis = _v_mul(d, 1.0 / length)
        ref = (0.0, 1.0, 0.0) if abs(axis[1]) < 0.92 else (1.0, 0.0, 0.0)
        u_dir = _v_norm(_v_cross(ref, axis))
        v_dir = _v_norm(_v_cross(axis, u_dir))

        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        for i in range(segs + 1):
            ang = 2.0 * math.pi * i / segs
            ca, sa = math.cos(ang), math.sin(ang)
            radial = _v_add(_v_mul(u_dir, ca), _v_mul(v_dir, sa))
            off = _v_mul(radial, radius)
            u_tex = i / float(segs)
            bv.append(_v_add(p0, off))
            bn.append(radial)
            buv.append((u_tex, 0.0))
            bc.append((1.0, 1.0, 1.0))

            bv.append(_v_add(p1, off))
            bn.append(radial)
            buv.append((u_tex, length * 0.5))
            bc.append((1.0, 1.0, 1.0))

        for i in range(segs):
            a0 = base + i * 2
            a1 = a0 + 1
            b0 = a0 + 2
            b1 = a0 + 3
            bi.extend([a0, b0, b1, a0, b1, a1])

        if cap:
            c0_idx = len(bv)
            bv.append(p0); bn.append(_v_mul(axis, -1.0)); buv.append((0.5, 0.5)); bc.append((1.0, 1.0, 1.0))
            c1_idx = len(bv)
            bv.append(p1); bn.append(axis); buv.append((0.5, 0.5)); bc.append((1.0, 1.0, 1.0))
            for i in range(segs):
                a0 = math.cos(2.0 * math.pi * i / segs)
                s0 = math.sin(2.0 * math.pi * i / segs)
                a1 = math.cos(2.0 * math.pi * (i + 1) / segs)
                s1 = math.sin(2.0 * math.pi * (i + 1) / segs)
                r0 = _v_mul(_v_add(_v_mul(u_dir, a0), _v_mul(v_dir, s0)), radius)
                r1 = _v_mul(_v_add(_v_mul(u_dir, a1), _v_mul(v_dir, s1)), radius)
                self.add_tri(mat, p0, _v_add(p0, r1), _v_add(p0, r0), normal=_v_mul(axis, -1.0))
                self.add_tri(mat, p1, _v_add(p1, r0), _v_add(p1, r1), normal=axis)
            _ = (c0_idx, c1_idx)

    def add_cylinder(self, mat: str, base_center, r_bot: float, r_top: float, height: float,
                     segs: int = 16, cap_top: bool = True, cap_bot: bool = True, uv_v_scale: float = 0.4):
        cx, cy, cz = base_center
        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        slope = (r_bot - r_top) / max(height, 1e-4)
        for i in range(segs + 1):
            ang = 2.0 * math.pi * i / segs
            ca, sa = math.cos(ang), math.sin(ang)
            n = _v_norm((ca, slope, sa))
            u = i / float(segs)
            bv.append((cx + r_bot * ca, cy, cz + r_bot * sa))
            bn.append(n)
            buv.append((u * 2.0, 0.0))
            bc.append((1.0, 1.0, 1.0))

            bv.append((cx + r_top * ca, cy + height, cz + r_top * sa))
            bn.append(n)
            buv.append((u * 2.0, height * uv_v_scale))
            bc.append((1.0, 1.0, 1.0))

        for i in range(segs):
            a0 = base + i * 2
            a1 = a0 + 1
            b0 = a0 + 2
            b1 = a0 + 3
            bi.extend([a0, b0, b1, a0, b1, a1])

        if cap_top and r_top > 1e-4:
            for i in range(segs):
                a0 = 2.0 * math.pi * i / segs
                a1 = 2.0 * math.pi * (i + 1) / segs
                p0 = (cx, cy + height, cz)
                p1 = (cx + r_top * math.cos(a1), cy + height, cz + r_top * math.sin(a1))
                p2 = (cx + r_top * math.cos(a0), cy + height, cz + r_top * math.sin(a0))
                self.add_tri(mat, p0, p1, p2, normal=(0.0, 1.0, 0.0))
        if cap_bot and r_bot > 1e-4:
            for i in range(segs):
                a0 = 2.0 * math.pi * i / segs
                a1 = 2.0 * math.pi * (i + 1) / segs
                p0 = (cx, cy, cz)
                p1 = (cx + r_bot * math.cos(a0), cy, cz + r_bot * math.sin(a0))
                p2 = (cx + r_bot * math.cos(a1), cy, cz + r_bot * math.sin(a1))
                self.add_tri(mat, p0, p1, p2, normal=(0.0, -1.0, 0.0))

    def add_torus_ring(self, mat: str, center, major_r: float, minor_r: float,
                       major_segs: int = 36, minor_segs: int = 10,
                       rot=(0.0, 0.0, 0.0), arc_start: float = 0.0, arc_end: float = 2.0 * math.pi,
                       minor_scale_y: float = 1.0):
        """Swept solid torus or open orbital ring arc with smooth normals."""
        cx, cy, cz = center
        rx, ry, rz = rot
        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        for i in range(major_segs + 1):
            t_maj = i / float(major_segs)
            phi = _lerp(arc_start, arc_end, t_maj)
            cp, sp = math.cos(phi), math.sin(phi)
            for j in range(minor_segs + 1):
                t_min = j / float(minor_segs)
                theta = 2.0 * math.pi * t_min
                ct, st = math.cos(theta), math.sin(theta)
                rad = major_r + minor_r * ct
                lp = (rad * cp, minor_r * minor_scale_y * st, rad * sp)
                ln = _v_norm((ct * cp, st / max(minor_scale_y, 0.15), ct * sp))
                wp = _rot_xyz(lp, rx, ry, rz)
                wn = _v_norm(_rot_xyz(ln, rx, ry, rz))
                bv.append((wp[0] + cx, wp[1] + cy, wp[2] + cz))
                bn.append(wn)
                buv.append((t_maj * 4.0, t_min))
                bc.append((1.0, 1.0, 1.0))

        stride = minor_segs + 1
        for i in range(major_segs):
            for j in range(minor_segs):
                a = base + i * stride + j
                b = base + (i + 1) * stride + j
                c = b + 1
                d = a + 1
                bi.extend([a, b, c, a, c, d])

    def add_ribbon_ring(self, mat: str, center, inner_r: float, outer_r: float, height: float,
                        segs: int = 48, rot=(0.0, 0.0, 0.0),
                        arc_start: float = 0.0, arc_end: float = 2.0 * math.pi,
                        flat_band: bool = False):
        """Thin cylindrical or flat annular holographic orbital band with clean continuous UVs (U=azimuth, V=width)."""
        cx, cy, cz = center
        rx, ry, rz = rot
        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        for i in range(segs + 1):
            t = i / float(segs)
            phi = _lerp(arc_start, arc_end, t)
            cp, sp = math.cos(phi), math.sin(phi)
            if flat_band:
                p_a = (inner_r * cp, 0.0, inner_r * sp)
                p_b = (outer_r * cp, 0.0, outer_r * sp)
                n_loc = (0.0, 1.0, 0.0)
            else:
                r_mid = 0.5 * (inner_r + outer_r)
                p_a = (r_mid * cp, -height * 0.5, r_mid * sp)
                p_b = (r_mid * cp, height * 0.5, r_mid * sp)
                n_loc = (cp, 0.0, sp)
            wa = _rot_xyz(p_a, rx, ry, rz)
            wb = _rot_xyz(p_b, rx, ry, rz)
            wn = _v_norm(_rot_xyz(n_loc, rx, ry, rz))
            bv.append((wa[0] + cx, wa[1] + cy, wa[2] + cz))
            bn.append(wn)
            buv.append((t, 0.0))
            bc.append((1.0, 1.0, 1.0))

            bv.append((wb[0] + cx, wb[1] + cy, wb[2] + cz))
            bn.append(wn)
            buv.append((t, 1.0))
            bc.append((1.0, 1.0, 1.0))

        for i in range(segs):
            a0 = base + i * 2
            a1 = a0 + 1
            b0 = a0 + 2
            b1 = a0 + 3
            bi.extend([a0, b0, b1, a0, b1, a1])

    def add_dome_cap(self, mat: str, center, radius_x: float, radius_y: float, radius_z: float,
                     lat_start_deg: float = 0.0, lat_end_deg: float = 88.0,
                     rings: int = 12, segs: int = 28):
        """Streamlined ellipsoidal/spherical architectural dome shell."""
        cx, cy, cz = center
        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        for r_i in range(rings + 1):
            tv = r_i / float(rings)
            lat = math.radians(_lerp(lat_start_deg, lat_end_deg, tv))
            clat, slat = math.cos(lat), math.sin(lat)
            for s_i in range(segs + 1):
                tu = s_i / float(segs)
                lon = 2.0 * math.pi * tu
                clon, slon = math.cos(lon), math.sin(lon)
                px = cx + radius_x * clat * clon
                py = cy + radius_y * slat
                pz = cz + radius_z * clat * slon
                nx = clat * clon / max(radius_x, 0.1)
                ny = slat / max(radius_y, 0.1)
                nz = clat * slon / max(radius_z, 0.1)
                bv.append((px, py, pz))
                bn.append(_v_norm((nx, ny, nz)))
                buv.append((tu * 4.0, tv * 2.0))
                bc.append((1.0, 1.0, 1.0))

        stride = segs + 1
        for r_i in range(rings):
            for s_i in range(segs):
                a = base + r_i * stride + s_i
                b = base + (r_i + 1) * stride + s_i
                c = b + 1
                d = a + 1
                bi.extend([a, d, c, a, c, b])

    def add_extruded_profile_along_x(self, mat: str, profile_yz: list, x0: float, x1: float,
                                     uv_scale: float = 0.5, cap_ends: bool = True):
        """Extrude a closed 2D polygon [(y, z), ...] along X from x0 to x1 (for aerodynamic chamfered cantilevers)."""
        n_pts = len(profile_yz)
        length = x1 - x0
        # Perimeter side faces
        perim = 0.0
        for i in range(n_pts):
            y0, z0 = profile_yz[i]
            y1, z1 = profile_yz[(i + 1) % n_pts]
            seg_len = math.hypot(y1 - y0, z1 - z0)
            p00 = (x0, y0, z0)
            p10 = (x1, y0, z0)
            p11 = (x1, y1, z1)
            p01 = (x0, y1, z1)
            self.add_quad(mat, p00, p10, p11, p01,
                          (0.0, perim * uv_scale), (length * uv_scale, perim * uv_scale),
                          (length * uv_scale, (perim + seg_len) * uv_scale), (0.0, (perim + seg_len) * uv_scale))
            perim += seg_len

        if cap_ends and n_pts >= 3:
            cy = sum(p[0] for p in profile_yz) / n_pts
            cz = sum(p[1] for p in profile_yz) / n_pts
            for i in range(n_pts):
                y0, z0 = profile_yz[i]
                y1, z1 = profile_yz[(i + 1) % n_pts]
                self.add_tri(mat, (x0, cy, cz), (x0, y1, z1), (x0, y0, z0), normal=(-1.0, 0.0, 0.0))
                self.add_tri(mat, (x1, cy, cz), (x1, y0, z0), (x1, y1, z1), normal=(1.0, 0.0, 0.0))

    def add_arch_rib_blade(self, mat: str, x_pos: float, z_center: float, span_z: float,
                           height: float, thickness: float, depth_chord: float,
                           twist_rad: float = 0.0, lean_z: float = 0.0, segs: int = 16):
        """Sculpted aerodynamic parabolic arch fin blade for the signature parametric rib canopy."""
        ring_frames = []
        for i in range(segs + 1):
            t = i / float(segs)  # 0..1 from one foot over apex to opposite foot
            ang = math.pi * t
            # Graceful asymmetric parabolic arch curve
            local_z = -math.cos(ang) * (span_z * 0.5) + math.sin(ang) * lean_z
            local_y = math.sin(ang) * height
            # Tangent along arch in YZ plane
            dz = math.sin(ang) * (span_z * 0.5) + math.cos(ang) * lean_z
            dy = math.cos(ang) * height
            t_len = math.hypot(dy, dz)
            # Inward normal in YZ plane
            ny = -dz / max(t_len, 1e-5)
            nz = dy / max(t_len, 1e-5)

            # Blade tapers gracefully toward apex and thickens cleanly at footings
            chord = depth_chord * (0.72 + 0.36 * abs(math.cos(ang)))
            half_th = thickness * 0.5 * (0.85 + 0.30 * abs(math.cos(ang)))
            # Four corners of rectangular-beveled fin cross-section around centerline
            outer_y = local_y - ny * (chord * 0.5)
            outer_z = local_z - nz * (chord * 0.5)
            inner_y = local_y + ny * (chord * 0.5)
            inner_z = local_z + nz * (chord * 0.5)

            # Slight progressive twist around Y for parametric fluid sculpture look
            def xf(lx, ly, lz):
                p = _rot_xyz((lx, ly, lz), 0.0, twist_rad, 0.0)
                return (p[0] + x_pos, p[1], p[2] + z_center)

            ring_frames.append((
                xf(-half_th, outer_y, outer_z),
                xf(half_th, outer_y, outer_z),
                xf(half_th, inner_y, inner_z),
                xf(-half_th, inner_y, inner_z),
                t,
            ))

        for i in range(segs):
            a0, a1, a2, a3, ta = ring_frames[i]
            b0, b1, b2, b3, tb = ring_frames[i + 1]
            # Outward CCW winding so all 4 rib blade faces point outward and catch 58° overhead sunlight cleanly!
            self.add_quad(mat, a0, b0, b1, a1, (0.0, ta * 3.0), (0.0, tb * 3.0), (0.3, tb * 3.0), (0.3, ta * 3.0))  # outer ridge (+Y outward)
            self.add_quad(mat, a2, b2, b3, a3, (0.0, ta * 3.0), (0.0, tb * 3.0), (0.3, tb * 3.0), (0.3, ta * 3.0))  # inner soffit (-Y inward arch cavity)
            self.add_quad(mat, a1, b1, b2, a2, (0.0, ta * 3.0), (0.0, tb * 3.0), (0.8, tb * 3.0), (0.8, ta * 3.0))  # +X flank
            self.add_quad(mat, a3, b3, b0, a0, (0.0, ta * 3.0), (0.0, tb * 3.0), (0.8, tb * 3.0), (0.8, ta * 3.0))  # -X flank

        # Cap both feet cleanly
        f0 = ring_frames[0]
        f1 = ring_frames[-1]
        self.add_quad(mat, f0[0], f0[3], f0[2], f0[1])
        self.add_quad(mat, f1[0], f1[1], f1[2], f1[3])

    def add_subdivided_plane(self, mat: str, center, width: float, depth: float, nx: int, nz: int, wave_fn=None):
        cx, cy, cz = center
        bv, bn, buv, bi, bc = self.buckets[mat]
        base = len(bv)
        grid = []
        for iz in range(nz + 1):
            v = iz / float(nz)
            row = []
            for ix in range(nx + 1):
                u = ix / float(nx)
                x = cx + (u - 0.5) * width
                z = cz + (v - 0.5) * depth
                y = cy + (wave_fn(u, v) if wave_fn else 0.0)
                row.append((x, y, z, u, v))
            grid.append(row)

        for iz in range(nz + 1):
            for ix in range(nx + 1):
                x, y, z, u, v = grid[iz][ix]
                xm = grid[iz][max(0, ix - 1)]
                xp = grid[iz][min(nx, ix + 1)]
                zm = grid[max(0, iz - 1)][ix]
                zp = grid[min(nz, iz + 1)][ix]
                dx = _v_sub(xp[:3], xm[:3])
                dz = _v_sub(zp[:3], zm[:3])
                n = _v_norm(_v_cross(dz, dx), (0.0, 1.0, 0.0))
                bv.append((x, y, z))
                bn.append(n)
                buv.append((u, v))
                bc.append((1.0, 1.0, 1.0))

        stride = nx + 1
        for iz in range(nz):
            for ix in range(nx):
                a = base + iz * stride + ix
                b = a + 1
                c = base + (iz + 1) * stride + ix + 1
                d = base + (iz + 1) * stride + ix
                bi.extend([a, d, c, a, c, b])


# ---------------------------------------------------------------------------
# 14 Rhine Lab Lonetrail Architectural Assets
# ---------------------------------------------------------------------------

def build_deck_cantilever_edge():
    """Ring 1: Aerodynamic chamfered porcelain cantilevered deck lip + plunging titanium diagonal struts + conduit bundle + white LED nav groove.
    Height = 2.20m (top surface flush at Y=2.20 -> place at Y=-2.20 so top aligns flush with board Y=0.0!).
    """
    mats = [
        _m_porcelain("deck_porcelain", (0.86, 0.80, 0.69), roughness=0.42, seed=101),
        _m_titanium("deck_titanium", (0.48, 0.50, 0.55), metallic=0.89, roughness=0.22, seed=102),
        _m_carbon("deck_carbon", (0.20, 0.21, 0.24), metallic=0.26, roughness=0.48, seed=103),
        _m_light("deck_nav_light", (1.00, 0.80, 0.44), strength=2.0, seed=104),
    ]
    mb = MeshBuilder(mats)

    # Streamlined chamfered wing-section top deck slab (X in [-2.0, +2.0], top at Y=2.20, outer nose at Z=+0.82)
    wing_profile = [
        (2.20, -0.78),
        (2.20,  0.66),
        (2.10,  0.84),
        (1.86,  0.76),
        (1.62,  0.14),
        (1.56, -0.78),
    ]
    mb.add_extruded_profile_along_x("deck_porcelain", wing_profile, -2.0, 2.0, uv_scale=0.5)

    # Carbon-fiber mechanical spine beam underneath the deck lip
    mb.add_box("deck_carbon", (0.0, 1.48, -0.34), (3.92, 0.24, 0.72), uv_scale=0.6)
    mb.add_box("deck_carbon", (0.0, 0.14, -0.66), (3.60, 0.28, 0.34), uv_scale=0.6)

    # Recessed precision titanium edge molding & expansion joint ribs
    mb.add_box("deck_titanium", (0.0, 2.15, 0.76), (3.98, 0.06, 0.12), uv_scale=0.8)
    for sx in (-1.50, -0.50, 0.50, 1.50):
        mb.add_box("deck_titanium", (sx, 2.16, 0.0), (0.08, 0.10, 1.46), uv_scale=1.0)
        # Plunging diagonal titanium hydraulic cantilever struts
        mb.add_strut("deck_titanium", (sx, 0.14, -0.62), (sx, 1.78, 0.56), radius=0.065, segs=8)
        mb.add_strut("deck_carbon", (sx, 0.14, -0.62), (sx, 1.44, -0.42), radius=0.055, segs=8)
        # Hydraulic collar sleeve mid-strut
        mb.add_strut("deck_porcelain", (sx, 0.78, -0.15), (sx, 1.24, 0.18), radius=0.095, segs=8)

    # Horizontal titanium cross-brace & twin cryogenic/power conduit pipes running beneath
    mb.add_strut("deck_titanium", (-1.88, 0.92, -0.04), (1.88, 0.92, -0.04), radius=0.048, segs=8)
    mb.add_strut("deck_titanium", (-1.94, 1.36, 0.12), (1.94, 1.36, 0.12), radius=0.036, segs=8)
    mb.add_strut("deck_carbon", (-1.94, 1.36, -0.04), (1.94, 1.36, -0.04), radius=0.042, segs=8)

    # Razor-thin cold-white navigation light slot nestled under the nose bevel
    mb.add_box("deck_nav_light", (0.0, 1.98, 0.80), (3.60, 0.045, 0.05), uv_scale=0.7)
    return mats, mb


def build_glass_safety_balustrade():
    """Ring 1: Minimalist aerodynamic titanium stanchions, chamfered porcelain curb, chrome top rail & safety index tabs."""
    mats = [
        _m_porcelain("bal_porcelain", (0.87, 0.81, 0.70), roughness=0.40, seed=111),
        _m_titanium("bal_titanium", (0.52, 0.54, 0.59), metallic=0.90, roughness=0.20, seed=112),
        _m_carbon("bal_carbon", (0.20, 0.21, 0.25), metallic=0.28, roughness=0.46, seed=113),
        _m_orange("bal_orange", emissive_strength=0.0, seed=114),
    ]
    mb = MeshBuilder(mats)

    # Low sculpted chamfered porcelain deck curb
    curb = [
        (0.0, -0.14),
        (0.0,  0.14),
        (0.11, 0.11),
        (0.16, 0.06),
        (0.16, -0.06),
        (0.11, -0.11),
    ]
    mb.add_extruded_profile_along_x("bal_porcelain", curb, -1.60, 1.60, uv_scale=0.7)

    # Tapered aerodynamic titanium stanchions with carbon base sockets
    for px in (-1.45, -0.48, 0.48, 1.45):
        mb.add_box("bal_carbon", (px, 0.19, 0.0), (0.14, 0.10, 0.16), uv_scale=1.2)
        mb.add_box("bal_titanium", (px, 0.62, 0.0), (0.065, 0.80, 0.11), taper_top=(0.75, 0.60), uv_scale=1.2)
        # Sleek glass clamp brackets on each stanchion
        mb.add_box("bal_carbon", (px, 0.42, 0.0), (0.11, 0.055, 0.13), uv_scale=1.2)
        mb.add_box("bal_carbon", (px, 0.82, 0.0), (0.11, 0.055, 0.13), uv_scale=1.2)

    # Continuous brushed chrome-titanium aerodynamic top handrail + twin tensioned steel mid-wires
    mb.add_strut("bal_titanium", (-1.58, 1.03, 0.0), (1.58, 1.03, 0.0), radius=0.032, segs=10)
    mb.add_strut("bal_titanium", (-1.52, 0.42, 0.0), (1.52, 0.42, 0.0), radius=0.011, segs=6)
    mb.add_strut("bal_titanium", (-1.52, 0.62, 0.0), (1.52, 0.62, 0.0), radius=0.011, segs=6)
    mb.add_strut("bal_titanium", (-1.52, 0.82, 0.0), (1.52, 0.82, 0.0), radius=0.011, segs=6)

    # Subtle Lonetrail orange safety index clips at end posts
    mb.add_box("bal_orange", (-1.45, 0.94, 0.0), (0.08, 0.06, 0.095), uv_scale=1.4)
    mb.add_box("bal_orange", (1.45, 0.94, 0.0), (0.08, 0.06, 0.095), uv_scale=1.4)
    return mats, mb


def build_rhine_data_pylon():
    """Ring 1: Slender Swiss industrial-design Rhine Lab telemetry & atmospheric sensor pylon (~3.45m tall)."""
    mats = [
        _m_porcelain("pylon_porcelain", (0.88, 0.82, 0.71), roughness=0.39, seed=121),
        _m_titanium("pylon_titanium", (0.50, 0.52, 0.57), metallic=0.90, roughness=0.21, seed=122),
        _m_carbon("pylon_carbon", (0.19, 0.20, 0.24), metallic=0.24, roughness=0.48, seed=123),
        _m_orange("pylon_orange", emissive_strength=1.5, seed=124),
        _m_light("pylon_cyan", (0.28, 0.74, 1.00), strength=2.2, seed=125),
    ]
    mb = MeshBuilder(mats)

    # Chamfered octagonal mounting plinth
    mb.add_cylinder("pylon_carbon", (0.0, 0.0, 0.0), 0.38, 0.34, 0.16, segs=8)
    mb.add_cylinder("pylon_titanium", (0.0, 0.16, 0.0), 0.32, 0.26, 0.14, segs=8)

    # Sculpted twin-shell porcelain vertical column with central carbon sensor channel
    mb.add_box("pylon_carbon", (0.0, 1.48, 0.0), (0.20, 2.38, 0.22), taper_top=(0.82, 0.82), uv_scale=0.8)
    mb.add_box("pylon_porcelain", (-0.11, 1.46, 0.0), (0.11, 2.36, 0.34), taper_top=(0.76, 0.72), uv_scale=0.7)
    mb.add_box("pylon_porcelain", (0.11, 1.46, 0.0), (0.11, 2.36, 0.34), taper_top=(0.76, 0.72), uv_scale=0.7)

    # Precision titanium clamping collars & vertical data beacon strips
    for y_ring in (0.72, 1.48, 2.24):
        mb.add_box("pylon_titanium", (0.0, y_ring, 0.0), (0.36, 0.06, 0.32), uv_scale=1.0)
    mb.add_box("pylon_cyan", (0.0, 1.76, 0.13), (0.042, 0.82, 0.03), uv_scale=1.0)
    mb.add_box("pylon_cyan", (0.0, 1.76, -0.13), (0.042, 0.82, 0.03), uv_scale=1.0)
    mb.add_box("pylon_orange", (0.0, 2.48, 0.0), (0.28, 0.08, 0.28), uv_scale=1.2)

    # Upper atmospheric telemetry head: titanium mast, twin sensor fins, mini dish & strobe cap
    mb.add_cylinder("pylon_titanium", (0.0, 2.64, 0.0), 0.048, 0.026, 0.78, segs=10)
    mb.add_torus_ring("pylon_titanium", (0.0, 3.04, 0.0), 0.22, 0.018, major_segs=20, minor_segs=6,
                      rot=(math.radians(24.0), 0.0, math.radians(12.0)))
    mb.add_strut("pylon_titanium", (0.0, 3.04, 0.0), (0.20, 3.12, 0.0), radius=0.014, segs=6)
    mb.add_strut("pylon_titanium", (0.0, 3.04, 0.0), (-0.20, 2.96, 0.0), radius=0.014, segs=6)
    mb.add_cylinder("pylon_orange", (0.0, 3.38, 0.0), 0.036, 0.022, 0.08, segs=8)
    return mats, mb


def build_parametric_rib_arch():
    """Ring 2 (Hero Signature): 21 progressively twisting pure-white porcelain parametric rib fins casting razor piano-key shadows under 58° sun!"""
    mats = [
        _m_porcelain("rib_porcelain", (0.88, 0.82, 0.71), roughness=0.40, seed=131),
        _m_titanium("rib_titanium", (0.50, 0.52, 0.58), metallic=0.90, roughness=0.21, seed=132),
        _m_carbon("rib_carbon", (0.19, 0.20, 0.24), metallic=0.25, roughness=0.47, seed=133),
        _m_orange("rib_orange", emissive_strength=0.0, seed=134),
        _m_light("rib_uplight", (1.00, 0.82, 0.48), strength=2.0, seed=135),
    ]
    mb = MeshBuilder(mats)

    # Twin sleek carbon-fiber + titanium architectural footing rails along X (length 9.4m)
    mb.add_box("rib_carbon", (0.0, 0.12, -2.18), (9.40, 0.24, 0.42), uv_scale=0.5)
    mb.add_box("rib_carbon", (0.0, 0.12,  2.18), (9.40, 0.24, 0.42), uv_scale=0.5)
    mb.add_box("rib_titanium", (0.0, 0.25, -2.18), (9.44, 0.05, 0.46), uv_scale=0.6)
    mb.add_box("rib_titanium", (0.0, 0.25,  2.18), (9.44, 0.05, 0.46), uv_scale=0.6)

    # Recessed architectural pure-white uplight grooves along inner face of both plinths
    mb.add_box("rib_uplight", (0.0, 0.16, -1.96), (8.90, 0.04, 0.03), uv_scale=0.6)
    mb.add_box("rib_uplight", (0.0, 0.16,  1.96), (8.90, 0.04, 0.03), uv_scale=0.6)

    # 21 progressively flowing & twisting composite-porcelain parametric airfoil rib arches!
    num_ribs = 21
    span_x = 8.80
    spine_pts_top = []
    spine_pts_l = []
    spine_pts_r = []
    for i in range(num_ribs):
        u = i / float(num_ribs - 1)  # 0..1
        x = (u - 0.5) * span_x
        wave = math.sin(u * math.pi)
        # Graceful soaring wave profile along the arch gallery
        h = 3.85 + 1.55 * (wave ** 1.15)
        span_z = 4.32 + 0.12 * math.cos(u * math.pi * 2.0)
        lean_z = 0.58 * math.sin((u - 0.5) * math.pi)
        twist = math.radians(10.5 * math.cos(u * math.pi))
        mb.add_arch_rib_blade(
            "rib_porcelain",
            x_pos=x, z_center=0.0, span_z=span_z, height=h,
            thickness=0.11, depth_chord=0.46, twist_rad=twist, lean_z=lean_z, segs=14
        )
        # Track longitudinal titanium spine anchors
        spine_pts_top.append((x, h - 0.12, lean_z))
        spine_pts_l.append((x, h * 0.70, -span_z * 0.35 + lean_z * 0.65))
        spine_pts_r.append((x, h * 0.70,  span_z * 0.35 + lean_z * 0.65))

        # Titanium pin-joint foot shoes & occasional Lonetrail orange tension clamps
        mb.add_box("rib_titanium", (x, 0.32, -2.18), (0.18, 0.14, 0.34), uv_scale=1.2)
        mb.add_box("rib_titanium", (x, 0.32,  2.18), (0.18, 0.14, 0.34), uv_scale=1.2)
        if i in (0, 10, 20):
            mb.add_box("rib_orange", (x, h - 0.04, lean_z), (0.16, 0.12, 0.52), uv_scale=1.2)

    # 3 sweeping longitudinal brushed-titanium structural spine tubes locking all 21 ribs together
    for i in range(num_ribs - 1):
        mb.add_strut("rib_titanium", spine_pts_top[i], spine_pts_top[i + 1], radius=0.055, segs=8, cap=False)
        mb.add_strut("rib_titanium", spine_pts_l[i], spine_pts_l[i + 1], radius=0.040, segs=8, cap=False)
        mb.add_strut("rib_titanium", spine_pts_r[i], spine_pts_r[i + 1], radius=0.040, segs=8, cap=False)

    return mats, mb


# Shared curved corridor arc geometry constants so frame & WBOIT glass pane align identically at Y=0.0!
CORRIDOR_ARC_R = 12.5
CORRIDOR_ARC_HALF_RAD = math.radians(22.0)
CORRIDOR_TUBE_W = 1.62  # half-width of elliptical tube
CORRIDOR_TUBE_H = 3.10  # arch crown height above floor deck
CORRIDOR_FLOOR_Y = 0.36


def _corridor_frame_pt(arc_ang: float, local_r: float, local_y: float):
    """Map corridor local cross-section (radial offset, y) along circular arc centered at (0, 0, +CORRIDOR_ARC_R)."""
    r = CORRIDOR_ARC_R + local_r
    x = r * math.sin(arc_ang)
    z = CORRIDOR_ARC_R - r * math.cos(arc_ang)
    return (x, local_y, z)


def build_curved_glass_corridor_frame():
    """Ring 2: Streamlined curved elevated zero-G lab skybridge skeleton (pairs seamlessly with curved_glass_corridor_pane.glb)."""
    mats = [
        _m_porcelain("corr_porcelain", (0.87, 0.81, 0.70), roughness=0.41, seed=141),
        _m_titanium("corr_titanium", (0.50, 0.52, 0.58), metallic=0.90, roughness=0.21, seed=142),
        _m_carbon("corr_carbon", (0.19, 0.20, 0.24), metallic=0.26, roughness=0.47, seed=143),
        _m_orange("corr_orange", emissive_strength=0.0, seed=144),
        _m_light("corr_led", (1.00, 0.82, 0.46), strength=2.1, seed=145),
    ]
    mb = MeshBuilder(mats)

    # 1) Curved aerodynamic floor deck & recessed walkway LED guide rails
    deck_segs = 18
    for i in range(deck_segs):
        a0 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, i / float(deck_segs))
        a1 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, (i + 1) / float(deck_segs))
        u0 = i / float(deck_segs) * 4.0
        u1 = (i + 1) / float(deck_segs) * 4.0

        # Porcelain walkway slab top & chamfered underside
        p_t0 = _corridor_frame_pt(a0, -CORRIDOR_TUBE_W, CORRIDOR_FLOOR_Y)
        p_t1 = _corridor_frame_pt(a1, -CORRIDOR_TUBE_W, CORRIDOR_FLOOR_Y)
        p_t2 = _corridor_frame_pt(a1,  CORRIDOR_TUBE_W, CORRIDOR_FLOOR_Y)
        p_t3 = _corridor_frame_pt(a0,  CORRIDOR_TUBE_W, CORRIDOR_FLOOR_Y)
        mb.add_quad("corr_porcelain", p_t0, p_t1, p_t2, p_t3, (u0, 0.0), (u1, 0.0), (u1, 1.2), (u0, 1.2))

        p_b0 = _corridor_frame_pt(a0, -CORRIDOR_TUBE_W * 0.78, 0.02)
        p_b1 = _corridor_frame_pt(a1, -CORRIDOR_TUBE_W * 0.78, 0.02)
        p_b2 = _corridor_frame_pt(a1,  CORRIDOR_TUBE_W * 0.78, 0.02)
        p_b3 = _corridor_frame_pt(a0,  CORRIDOR_TUBE_W * 0.78, 0.02)
        mb.add_quad("corr_carbon", p_b3, p_b2, p_b1, p_b0, (u0, 0.0), (u1, 0.0), (u1, 1.0), (u0, 1.0))
        mb.add_quad("corr_porcelain", p_b0, p_b1, p_t1, p_t0, (u0, 0.0), (u1, 0.0), (u1, 0.35), (u0, 0.35))
        mb.add_quad("corr_porcelain", p_t3, p_t2, p_b2, p_b3, (u0, 0.0), (u1, 0.0), (u1, 0.35), (u0, 0.35))

        # Twin recessed pure-white LED walkway guide channels + top longitudinal crown rail
        for side in (-1.0, 1.0):
            r_in = side * (CORRIDOR_TUBE_W - 0.24)
            r_out = side * (CORRIDOR_TUBE_W - 0.14)
            l0 = _corridor_frame_pt(a0, r_in, CORRIDOR_FLOOR_Y + 0.02)
            l1 = _corridor_frame_pt(a1, r_in, CORRIDOR_FLOOR_Y + 0.02)
            l2 = _corridor_frame_pt(a1, r_out, CORRIDOR_FLOOR_Y + 0.02)
            l3 = _corridor_frame_pt(a0, r_out, CORRIDOR_FLOOR_Y + 0.02)
            mb.add_quad("corr_led", l0, l1, l2, l3, (u0, 0.0), (u1, 0.0), (u1, 0.2), (u0, 0.2))

        # Longitudinal brushed-titanium crown rail & shoulder purlins
        for theta_deg in (32.0, 90.0, 148.0):
            th = math.radians(theta_deg)
            lr = math.cos(th) * (CORRIDOR_TUBE_W + 0.05)
            ly = CORRIDOR_FLOOR_Y + math.sin(th) * (CORRIDOR_TUBE_H + 0.05)
            mb.add_strut("corr_titanium",
                         _corridor_frame_pt(a0, lr, ly),
                         _corridor_frame_pt(a1, lr, ly),
                         radius=0.058 if theta_deg == 90.0 else 0.042, segs=8, cap=False)

    # 2) 9 elliptical portal rib rings along the curved gallery (outer porcelain + inner titanium ring)
    num_rings = 9
    arch_segs = 14
    for r_idx in range(num_rings):
        ang = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, r_idx / float(num_rings - 1))
        is_bulkhead = (r_idx in (0, num_rings - 1))
        rib_mat = "corr_porcelain" if not is_bulkhead else "corr_porcelain"
        rad_tube = 0.13 if is_bulkhead else 0.085
        for s_i in range(arch_segs):
            th0 = math.pi * s_i / float(arch_segs)
            th1 = math.pi * (s_i + 1) / float(arch_segs)
            p0 = _corridor_frame_pt(ang, math.cos(th0) * (CORRIDOR_TUBE_W + 0.06),
                                    CORRIDOR_FLOOR_Y + math.sin(th0) * (CORRIDOR_TUBE_H + 0.06))
            p1 = _corridor_frame_pt(ang, math.cos(th1) * (CORRIDOR_TUBE_W + 0.06),
                                    CORRIDOR_FLOOR_Y + math.sin(th1) * (CORRIDOR_TUBE_H + 0.06))
            mb.add_strut(rib_mat, p0, p1, radius=rad_tube, segs=8, cap=False)

            # Inner brushed-titanium structural arch hoop
            q0 = _corridor_frame_pt(ang, math.cos(th0) * (CORRIDOR_TUBE_W - 0.08),
                                    CORRIDOR_FLOOR_Y + math.sin(th0) * (CORRIDOR_TUBE_H - 0.08))
            q1 = _corridor_frame_pt(ang, math.cos(th1) * (CORRIDOR_TUBE_W - 0.08),
                                    CORRIDOR_FLOOR_Y + math.sin(th1) * (CORRIDOR_TUBE_H - 0.08))
            mb.add_strut("corr_titanium", q0, q1, radius=0.042, segs=6, cap=False)

        # Lonetrail aerospace orange bulkhead ring accent at both corridor portals
        if is_bulkhead:
            for s_i in range(3, arch_segs - 3):
                th0 = math.pi * s_i / float(arch_segs)
                th1 = math.pi * (s_i + 1) / float(arch_segs)
                o0 = _corridor_frame_pt(ang, math.cos(th0) * (CORRIDOR_TUBE_W + 0.15),
                                        CORRIDOR_FLOOR_Y + math.sin(th0) * (CORRIDOR_TUBE_H + 0.15))
                o1 = _corridor_frame_pt(ang, math.cos(th1) * (CORRIDOR_TUBE_W + 0.15),
                                        CORRIDOR_FLOOR_Y + math.sin(th1) * (CORRIDOR_TUBE_H + 0.15))
                mb.add_strut("corr_orange", o0, o1, radius=0.045, segs=6, cap=False)

    # 3) Grounded sculptural support cradles at Y=0.0
    for r_idx in (1, 4, 7):
        ang = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, r_idx / float(num_rings - 1))
        c_pt = _corridor_frame_pt(ang, 0.0, 0.0)
        mb.add_box("corr_carbon", (c_pt[0], 0.09, c_pt[2]), (0.55, 0.18, 1.95), rot=(0.0, -ang, 0.0), uv_scale=0.8)
    return mats, mb


def build_curved_glass_corridor_pane():
    """Ring 2 (WBOIT Glass Curtain): Curved vacuum optical glass shell matching curved_glass_corridor_frame.glb identically at Y=0.0!"""
    mats = [
        _m_glass("glass_wall_primary", (0.76, 0.90, 0.99), seed=151),
        _m_glass("glass_crown_skylight", (0.84, 0.94, 1.00), seed=152),
        _m_glass("glass_etched_trim", (0.68, 0.88, 0.98), seed=153),
    ]
    mb = MeshBuilder(mats)

    u_segs = 20
    # Lower glass sill skirt anchored cleanly at Y=0.0 so min_y == 0.0 locks 1:1 with corridor frame!
    for side in (-1.0, 1.0):
        for i in range(u_segs):
            a0 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, i / float(u_segs))
            a1 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, (i + 1) / float(u_segs))
            u0 = i / float(u_segs) * 3.0
            u1 = (i + 1) / float(u_segs) * 3.0
            r_g = side * (CORRIDOR_TUBE_W - 0.02)
            p0 = _corridor_frame_pt(a0, r_g, 0.0)
            p1 = _corridor_frame_pt(a1, r_g, 0.0)
            p2 = _corridor_frame_pt(a1, r_g, CORRIDOR_FLOOR_Y)
            p3 = _corridor_frame_pt(a0, r_g, CORRIDOR_FLOOR_Y)
            mb.add_quad("glass_etched_trim", p0, p1, p2, p3, (u0, 0.0), (u1, 0.0), (u1, 0.2), (u0, 0.2))

    # Sweeping curved glass curtain walls & skylight crown nested inside portal rings
    v_segs = 14
    for i in range(u_segs):
        a0 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, i / float(u_segs))
        a1 = _lerp(-CORRIDOR_ARC_HALF_RAD, CORRIDOR_ARC_HALF_RAD, (i + 1) / float(u_segs))
        u0 = i / float(u_segs) * 4.0
        u1 = (i + 1) / float(u_segs) * 4.0
        for j in range(v_segs):
            th0 = math.pi * j / float(v_segs)
            th1 = math.pi * (j + 1) / float(v_segs)
            v0 = j / float(v_segs)
            v1 = (j + 1) / float(v_segs)

            r0 = math.cos(th0) * (CORRIDOR_TUBE_W - 0.01)
            y0 = CORRIDOR_FLOOR_Y + math.sin(th0) * (CORRIDOR_TUBE_H - 0.01)
            r1 = math.cos(th1) * (CORRIDOR_TUBE_W - 0.01)
            y1 = CORRIDOR_FLOOR_Y + math.sin(th1) * (CORRIDOR_TUBE_H - 0.01)

            p00 = _corridor_frame_pt(a0, r0, y0)
            p10 = _corridor_frame_pt(a1, r0, y0)
            p11 = _corridor_frame_pt(a1, r1, y1)
            p01 = _corridor_frame_pt(a0, r1, y1)

            mid_th = 0.5 * (th0 + th1)
            if mid_th < math.radians(16.0) or mid_th > math.radians(164.0):
                mat_name = "glass_etched_trim"
            elif math.radians(52.0) <= mid_th <= math.radians(128.0):
                mat_name = "glass_crown_skylight"
            else:
                mat_name = "glass_wall_primary"
            mb.add_quad(mat_name, p00, p10, p11, p01, (u0, v0), (u1, v0), (u1, v1), (u0, v1))

    return mats, mb


def build_white_dome_lab_pod():
    """Ring 2: Streamlined pure-white high-altitude laboratory dome pod on titanium cradle with circular observation viewport."""
    mats = [
        _m_porcelain("pod_porcelain", (0.90, 0.81, 0.68), roughness=0.40, seed=161),
        _m_titanium("pod_titanium", (0.50, 0.52, 0.57), metallic=0.90, roughness=0.21, seed=162),
        _m_carbon("pod_carbon", (0.18, 0.19, 0.23), metallic=0.26, roughness=0.47, seed=163),
        _m_orange("pod_orange", emissive_strength=0.0, seed=164),
        _m_light("pod_viewport_glow", (0.28, 0.64, 0.98), strength=1.8, seed=165),
    ]
    mb = MeshBuilder(mats)

    # Ring cradle plinth & 6 angled titanium landing/stabilizer legs
    mb.add_cylinder("pod_carbon", (0.0, 0.0, 0.0), 3.05, 2.78, 0.24, segs=24)
    mb.add_torus_ring("pod_titanium", (0.0, 0.68, 0.0), 2.86, 0.11, major_segs=28, minor_segs=8)
    for i in range(6):
        ang = 2.0 * math.pi * i / 6.0 + math.radians(15.0)
        ca, sa = math.cos(ang), math.sin(ang)
        mb.add_strut("pod_titanium", (ca * 3.12, 0.08, sa * 3.12), (ca * 2.55, 1.35, sa * 2.55), radius=0.11, segs=8)
        mb.add_strut("pod_carbon", (ca * 2.82, 0.12, sa * 2.82), (ca * 2.38, 0.92, sa * 2.38), radius=0.075, segs=8)

    # Lower carbon mechanical skirt + Lonetrail aerospace orange equatorial mission stripe
    mb.add_cylinder("pod_carbon", (0.0, 0.24, 0.0), 2.62, 2.94, 0.88, segs=24)
    mb.add_cylinder("pod_orange", (0.0, 1.12, 0.0), 2.96, 3.02, 0.18, segs=24)

    # Main double-curved pure-white nano-porcelain spherical-cap dome shell
    mb.add_dome_cap("pod_porcelain", (0.0, 1.28, 0.0), 3.02, 2.88, 3.02, lat_start_deg=0.0, lat_end_deg=86.0, rings=12, segs=28)

    # 4 external sculpted porcelain/titanium meridional structural ribs
    for i in range(4):
        ang = math.pi * 0.5 * i + math.radians(45.0)
        ca, sa = math.cos(ang), math.sin(ang)
        for s_i in range(8):
            lat0 = math.radians(8.0 + s_i * 9.5)
            lat1 = math.radians(8.0 + (s_i + 1) * 9.5)
            p0 = (3.06 * math.cos(lat0) * ca, 1.28 + 2.92 * math.sin(lat0), 3.06 * math.cos(lat0) * sa)
            p1 = (3.06 * math.cos(lat1) * ca, 1.28 + 2.92 * math.sin(lat1), 3.06 * math.cos(lat1) * sa)
            mb.add_strut("pod_titanium", p0, p1, radius=0.068, segs=6, cap=False)

    # Iconic circular beveled vacuum observation viewport facing +Z (toward board/camera)
    mb.add_torus_ring("pod_titanium", (0.0, 2.28, 2.74), 0.88, 0.12, major_segs=24, minor_segs=8,
                      rot=(math.radians(72.0), 0.0, 0.0))
    mb.add_torus_ring("pod_carbon", (0.0, 2.24, 2.66), 0.78, 0.08, major_segs=24, minor_segs=6,
                      rot=(math.radians(72.0), 0.0, 0.0))
    # Recessed softly illuminated ice-cyan lab interior viewport disc
    mb.add_cylinder("pod_viewport_glow", (0.0, 2.22, 2.56), 0.74, 0.74, 0.08, segs=20)
    mb.add_box("pod_viewport_glow", (0.0, 2.26, 2.68), (1.18, 0.92, 0.08), rot=(math.radians(-18.0), 0.0, 0.0), uv_scale=0.8)

    # Recessed thermal radiator louver bay on -Z/+X flank
    mb.add_box("pod_carbon", (0.0, 2.05, -2.72), (1.50, 0.78, 0.24), rot=(math.radians(18.0), 0.0, 0.0), uv_scale=1.0)

    # Rooftop atmospheric sensor crown & precision titanium antenna array
    mb.add_cylinder("pod_titanium", (0.0, 4.10, 0.0), 0.72, 0.56, 0.22, segs=16)
    mb.add_cylinder("pod_carbon", (0.0, 4.32, 0.0), 0.42, 0.32, 0.16, segs=12)
    mb.add_cylinder("pod_titanium", (0.18, 4.42, -0.10), 0.036, 0.018, 0.78, segs=8)
    mb.add_torus_ring("pod_titanium", (0.0, 4.52, 0.0), 0.46, 0.022, major_segs=20, minor_segs=6)
    return mats, mb


def build_holo_orbital_ring_large():
    """Ring 2/3 (WBOIT Holo Ring): Ultra-slender inclined concentric Lonetrail tri-color orbital hologram rings (amber-gold / ice-blue / crimson-red)."""
    mats = [
        _m_holo_ring("holo_ring_outer_gold", (1.00, 0.76, 0.28), strength=1.8, seed=171),
        _m_holo_ring("holo_ring_mid_azure", (0.24, 0.70, 1.00), strength=1.8, seed=172),
        _m_holo_ring("holo_ring_accent_crimson", (1.00, 0.26, 0.18), strength=2.0, seed=173),
    ]
    mb = MeshBuilder(mats)

    # Center at y=2.60 so tilted rings clear Y=0 cleanly
    cy = 2.60
    # 1) Grand primary outer amber-gold vernier orbital ring (razor-slender 0.28m band + delicate 0.16m vertical collar)
    rot_a = (math.radians(14.0), 0.0, math.radians(-8.0))
    mb.add_ribbon_ring("holo_ring_outer_gold", (0.0, cy, 0.0), 5.26, 5.56, 0.0, segs=72, rot=rot_a, flat_band=True)
    mb.add_ribbon_ring("holo_ring_outer_gold", (0.0, cy, 0.0), 5.40, 5.42, 0.17, segs=72, rot=rot_a, flat_band=False)

    # 2) Counter-tilted mid ice-blue orbital trajectory ring (two delicate 150° segmented star-track arcs)
    rot_b = (math.radians(-16.0), math.radians(24.0), math.radians(11.0))
    mb.add_ribbon_ring("holo_ring_mid_azure", (0.0, cy + 0.18, 0.0), 4.02, 4.26, 0.0, segs=48, rot=rot_b,
                       arc_start=math.radians(10.0), arc_end=math.radians(160.0), flat_band=True)
    mb.add_ribbon_ring("holo_ring_mid_azure", (0.0, cy + 0.18, 0.0), 4.02, 4.26, 0.0, segs=48, rot=rot_b,
                       arc_start=math.radians(190.0), arc_end=math.radians(340.0), flat_band=True)
    mb.add_ribbon_ring("holo_ring_mid_azure", (0.0, cy + 0.18, 0.0), 4.13, 4.15, 0.13, segs=64, rot=rot_b, flat_band=False)

    # 3) Inner razor-fine crimson-red calibration arcs + outer cardinal alignment scales
    rot_c = (math.radians(8.0), math.radians(-15.0), math.radians(-14.0))
    mb.add_ribbon_ring("holo_ring_accent_crimson", (0.0, cy - 0.12, 0.0), 2.94, 3.10, 0.0, segs=40, rot=rot_c,
                       arc_start=math.radians(-45.0), arc_end=math.radians(115.0), flat_band=True)
    mb.add_ribbon_ring("holo_ring_accent_crimson", (0.0, cy - 0.12, 0.0), 2.94, 3.10, 0.0, segs=40, rot=rot_c,
                       arc_start=math.radians(150.0), arc_end=math.radians(265.0), flat_band=True)
    mb.add_ribbon_ring("holo_ring_accent_crimson", (0.0, cy - 0.12, 0.0), 5.74, 5.84, 0.0, segs=24, rot=rot_a,
                       arc_start=math.radians(-22.0), arc_end=math.radians(38.0), flat_band=True)
    mb.add_ribbon_ring("holo_ring_accent_crimson", (0.0, cy - 0.12, 0.0), 5.74, 5.84, 0.0, segs=24, rot=rot_a,
                       arc_start=math.radians(158.0), arc_end=math.radians(218.0), flat_band=True)
    return mats, mb


def build_holo_data_screen():
    """Ring 2 (WBOIT Holo Screen): Slanted floating RHINE LAB transparent telemetry data display + offset reticle + orange bracket rails."""
    mats = [
        _m_holo_screen("screen_main_ui", (0.28, 0.72, 1.00), strength=1.85, seed=181),
        _m_holo_ring("screen_reticle_layer", (1.00, 0.78, 0.32), strength=1.75, seed=182),
        _m_holo_ring("screen_orange_rails", (1.00, 0.28, 0.18), strength=1.95, seed=183),
    ]
    mb = MeshBuilder(mats)

    # Gently curved slanted floating main display panel (~3.6m wide x 2.15m tall, tilted 12° back toward overhead camera)
    tilt = math.radians(-12.0)
    w_segs = 10
    width = 3.60
    height = 2.15
    curve_r = 9.5

    def panel_pt(u: float, v: float, z_off: float = 0.0):
        ang = (u - 0.5) * (width / curve_r)
        lx = curve_r * math.sin(ang)
        lz = (curve_r - curve_r * math.cos(ang)) + z_off
        ly = (v - 0.5) * height
        p = _rot_xyz((lx, ly, lz), tilt, 0.0, 0.0)
        return (p[0], p[1] + 1.25, p[2])

    for i in range(w_segs):
        u0 = i / float(w_segs)
        u1 = (i + 1) / float(w_segs)
        p00 = panel_pt(u0, 0.0)
        p10 = panel_pt(u1, 0.0)
        p11 = panel_pt(u1, 1.0)
        p01 = panel_pt(u0, 1.0)
        mb.add_quad("screen_main_ui", p00, p10, p11, p01, (u0, 0.0), (u1, 0.0), (u1, 1.0), (u0, 1.0))

    # Offset floating secondary sub-panel (depth parallax in WBOIT!)
    for i in range(5):
        u0 = 0.52 + 0.42 * (i / 5.0)
        u1 = 0.52 + 0.42 * ((i + 1) / 5.0)
        mb.add_quad("screen_reticle_layer",
                    panel_pt(u0, 0.16, 0.18), panel_pt(u1, 0.16, 0.18),
                    panel_pt(u1, 0.80, 0.18), panel_pt(u0, 0.80, 0.18),
                    (i / 5.0, 0.0), ((i + 1) / 5.0, 0.0), ((i + 1) / 5.0, 1.0), (i / 5.0, 1.0))

    # Floating circular orbital diagram halo offset slightly forward on left half
    mb.add_ribbon_ring("screen_reticle_layer", panel_pt(0.28, 0.50, 0.22), 0.42, 0.54, 0.0, segs=32,
                       rot=(math.radians(90.0) + tilt, 0.0, 0.0), flat_band=True)

    # Top and bottom luminous Lonetrail orange bracket framing rails
    for v_rail in (-0.06, 1.06):
        for i in range(w_segs):
            u0 = i / float(w_segs)
            u1 = (i + 1) / float(w_segs)
            mb.add_quad("screen_orange_rails",
                        panel_pt(u0, v_rail - 0.025, 0.04), panel_pt(u1, v_rail - 0.025, 0.04),
                        panel_pt(u1, v_rail + 0.025, 0.04), panel_pt(u0, v_rail + 0.025, 0.04),
                        (u0, 0.0), (u1, 0.0), (u1, 1.0), (u0, 1.0))
    return mats, mb


def build_space_elevator_launch_tower():
    """Ring 3 (Hero No.1): Soaring Trimount Stratospheric Space Elevator Main Launch Tower (~14m base, ~46m tall!)."""
    mats = [
        _m_porcelain("elev_porcelain", (0.89, 0.83, 0.73), roughness=0.40, seed=191),
        _m_titanium("elev_titanium", (0.50, 0.52, 0.57), metallic=0.91, roughness=0.20, seed=192),
        _m_carbon("elev_carbon", (0.18, 0.19, 0.23), metallic=0.28, roughness=0.47, seed=193),
        _m_orange("elev_orange", emissive_strength=1.3, seed=194),
        _m_light("elev_guide_beam", (1.00, 0.80, 0.42), strength=2.4, seed=195),
    ]
    mb = MeshBuilder(mats)

    # 1) Multi-tiered aerodynamic terraced orbital launch base plinth (Y=0..6.5)
    mb.add_cylinder("elev_carbon", (0.0, 0.0, 0.0), 7.20, 6.40, 1.40, segs=16)
    mb.add_cylinder("elev_porcelain", (0.0, 1.40, 0.0), 6.20, 4.90, 2.20, segs=16)
    mb.add_cylinder("elev_titanium", (0.0, 3.60, 0.0), 4.85, 4.65, 0.45, segs=16)
    mb.add_cylinder("elev_porcelain", (0.0, 4.05, 0.0), 4.45, 3.55, 2.35, segs=12)

    # 4 massive sweeping external porcelain + titanium stabilizer buttress fins anchoring the launch base
    for i in range(4):
        ang = math.pi * 0.5 * i + math.radians(45.0)
        ca, sa = math.cos(ang), math.sin(ang)
        mb.add_box("elev_porcelain", (ca * 4.55, 3.40, sa * 4.55), (1.15, 6.80, 3.60),
                   rot=(0.0, -ang + math.pi * 0.5, 0.0), taper_top=(0.68, 0.35), uv_scale=0.32)
        # Diagonal titanium hydraulic dampener struts bracing each buttress
        mb.add_strut("elev_titanium", (ca * 6.95, 0.60, sa * 6.95), (ca * 2.55, 11.40, sa * 2.55), radius=0.22, segs=8)
        mb.add_strut("elev_titanium", (ca * 5.80, 3.80, sa * 5.80), (ca * 2.30, 17.50, sa * 2.30), radius=0.14, segs=8)
        # Aviation orange caution collar on each buttress shoulder
        mb.add_box("elev_orange", (ca * 3.85, 6.50, sa * 3.85), (1.05, 0.34, 1.45),
                   rot=(0.0, -ang + math.pi * 0.5, 0.0), uv_scale=0.8)

    # 2) Soaring tri-blade magnetic accelerator guide tower shaft (Y=6.0..45.5!)
    # Central dark carbon/titanium tether tube rising straight into the stratosphere
    mb.add_cylinder("elev_carbon", (0.0, 5.80, 0.0), 1.38, 0.88, 39.20, segs=12, uv_v_scale=0.18)
    mb.add_cylinder("elev_titanium", (0.0, 44.50, 0.0), 0.72, 0.14, 2.00, segs=12)

    # 3 sculpted aerodynamic porcelain outer fairing pylons arranged at 120° around the accelerator shaft
    for i in range(3):
        ang = 2.0 * math.pi * i / 3.0 + math.radians(30.0)
        ca, sa = math.cos(ang), math.sin(ang)
        # Lower robust pylon segment (Y=5.5..24.5)
        mb.add_box("elev_porcelain", (ca * 2.15, 15.0, sa * 2.15), (0.86, 19.0, 1.55),
                   rot=(0.0, -ang + math.pi * 0.5, 0.0), taper_top=(0.82, 0.72), uv_scale=0.22)
        # Upper slender stratospheric guide blade (Y=24.5..43.8)
        mb.add_box("elev_porcelain", (ca * 1.72, 34.15, sa * 1.72), (0.64, 19.3, 1.08),
                   rot=(0.0, -ang + math.pi * 0.5, 0.0), taper_top=(0.62, 0.48), uv_scale=0.22)
        # Continuous pure-white magnetic accelerator guide light channel on each pylon spine!
        mb.add_box("elev_guide_beam", (ca * 2.55, 24.5, sa * 2.55), (0.14, 36.2, 0.16),
                   rot=(0.0, -ang + math.pi * 0.5, 0.0), taper_top=(0.75, 0.75), uv_scale=0.18)
        # Inner chrome-steel electromagnetic rail track
        mb.add_strut("elev_titanium", (ca * 1.35, 6.0, sa * 1.35), (ca * 1.05, 44.2, sa * 1.05), radius=0.12, segs=8)

    # 3) 6 tiered circular titanium stabilization collar rings + X-bracing trusses + Lonetrail aviation orange bands
    ring_levels = [
        (10.5, 3.15, 0.24, False),
        (16.8, 2.95, 0.22, True),
        (23.4, 2.72, 0.20, False),
        (30.2, 2.48, 0.19, True),
        (36.8, 2.24, 0.17, False),
        (42.2, 1.98, 0.16, True),
    ]
    for r_idx, (ry, rr, tube_r, has_orange) in enumerate(ring_levels):
        mb.add_torus_ring("elev_titanium", (0.0, ry, 0.0), rr, tube_r, major_segs=24, minor_segs=8)
        mb.add_torus_ring("elev_carbon", (0.0, ry - 0.36, 0.0), rr * 0.94, tube_r * 0.62, major_segs=24, minor_segs=6)
        if has_orange:
            mb.add_torus_ring("elev_orange", (0.0, ry + 0.34, 0.0), rr * 1.02, tube_r * 0.52, major_segs=24, minor_segs=6)
        # Radial truss spokes connecting collar to central shaft
        for k in range(6):
            ka = 2.0 * math.pi * k / 6.0
            mb.add_strut("elev_titanium", (math.cos(ka) * 1.1, ry, math.sin(ka) * 1.1),
                         (math.cos(ka) * rr, ry, math.sin(ka) * rr), radius=0.075, segs=6)
        # Diagonal titanium X-bracing between consecutive collar levels
        if r_idx + 1 < len(ring_levels):
            ny, nr, _, _ = ring_levels[r_idx + 1]
            for k in range(3):
                a0 = 2.0 * math.pi * k / 3.0 + math.radians(30.0)
                a1 = 2.0 * math.pi * ((k + 1) % 3) / 3.0 + math.radians(30.0)
                mb.add_strut("elev_titanium", (math.cos(a0) * rr * 0.96, ry, math.sin(a0) * rr * 0.96),
                             (math.cos(a1) * nr * 0.96, ny, math.sin(a1) * nr * 0.96), radius=0.068, segs=6)
                mb.add_strut("elev_titanium", (math.cos(a1) * rr * 0.96, ry, math.sin(a1) * rr * 0.96),
                             (math.cos(a0) * nr * 0.96, ny, math.sin(a0) * nr * 0.96), radius=0.068, segs=6)

    # 4) Soaring diagonal titanium guy-cables from outer plinth anchors up to tier 3 collar
    for k in range(6):
        ka = 2.0 * math.pi * k / 6.0
        mb.add_strut("elev_titanium", (math.cos(ka) * 6.50, 1.20, math.sin(ka) * 6.50),
                     (math.cos(ka) * 2.65, 23.4, math.sin(ka) * 2.65), radius=0.048, segs=6)

    # Crown beacon ring at very top
    mb.add_torus_ring("elev_guide_beam", (0.0, 44.2, 0.0), 1.35, 0.09, major_segs=20, minor_segs=6)
    return mats, mb


def build_trimount_main_dome_complex():
    """Ring 3 (Hero No.2): Trimount High-Altitude Research Observatory Megadome (~15.5m wide, ~11.8m tall) balancing the space elevator."""
    mats = [
        _m_porcelain("dome_porcelain", (0.90, 0.81, 0.67), roughness=0.42, seed=201),
        _m_titanium("dome_titanium", (0.48, 0.50, 0.56), metallic=0.90, roughness=0.21, seed=202),
        _m_carbon("dome_carbon", (0.18, 0.19, 0.23), metallic=0.26, roughness=0.48, seed=203),
        _m_orange("dome_orange", emissive_strength=0.0, seed=204),
        _m_light("dome_window_glow", (0.22, 0.58, 0.98), strength=1.7, seed=205),
    ]
    mb = MeshBuilder(mats)

    # 1) Sculpted cantilevered terraced observatory pedestal
    mb.add_cylinder("dome_carbon", (0.0, 0.0, 0.0), 6.40, 5.80, 1.50, segs=24)
    mb.add_cylinder("dome_porcelain", (0.0, 1.50, 0.0), 7.60, 7.20, 1.15, segs=28)
    mb.add_torus_ring("dome_titanium", (0.0, 2.65, 0.0), 7.38, 0.18, major_segs=32, minor_segs=8)

    # 12 radial underside titanium cantilever ribs supporting the overhanging white saucer deck
    for i in range(12):
        ang = 2.0 * math.pi * i / 12.0
        ca, sa = math.cos(ang), math.sin(ang)
        mb.add_strut("dome_titanium", (ca * 5.20, 0.35, sa * 5.20), (ca * 7.25, 1.85, sa * 7.25), radius=0.16, segs=8)

    # 2) Panoramic recessed observatory ribbon window ring (clean illuminated ice-cyan lab band)
    mb.add_cylinder("dome_carbon", (0.0, 2.65, 0.0), 6.50, 6.42, 1.48, segs=28)
    mb.add_cylinder("dome_window_glow", (0.0, 2.86, 0.0), 6.56, 6.50, 0.96, segs=28)
    # 16 vertical brushed-titanium window mullions dividing the panoramic ribbon
    for i in range(16):
        ang = 2.0 * math.pi * i / 16.0
        ca, sa = math.cos(ang), math.sin(ang)
        mb.add_strut("dome_titanium", (ca * 6.62, 2.62, sa * 6.62), (ca * 6.52, 4.18, sa * 6.52), radius=0.095, segs=6)

    # 3) Sweeping double-tiered pure-white porcelain observatory megadome + Lonetrail orange collar
    mb.add_cylinder("dome_orange", (0.0, 4.12, 0.0), 6.82, 6.76, 0.24, segs=28)
    mb.add_dome_cap("dome_porcelain", (0.0, 4.30, 0.0), 6.72, 5.40, 6.72, lat_start_deg=0.0, lat_end_deg=86.0, rings=14, segs=32)

    # Sculptural external sweeping meridian arch fins embracing the dome
    for i in range(8):
        ang = 2.0 * math.pi * i / 8.0
        ca, sa = math.cos(ang), math.sin(ang)
        for s_i in range(9):
            l0 = math.radians(4.0 + s_i * 9.0)
            l1 = math.radians(4.0 + (s_i + 1) * 9.0)
            p0 = (6.88 * math.cos(l0) * ca, 4.30 + 5.56 * math.sin(l0), 6.88 * math.cos(l0) * sa)
            p1 = (6.88 * math.cos(l1) * ca, 4.30 + 5.56 * math.sin(l1), 6.88 * math.cos(l1) * sa)
            mb.add_strut("dome_porcelain", p0, p1, radius=0.22 if i % 2 == 0 else 0.12, segs=6, cap=False)

    # 4) Slanted orbital telescope aperture crest & twin docking bridge stubs
    mb.add_box("dome_carbon", (0.0, 8.95, 1.65), (2.40, 1.35, 3.40), rot=(math.radians(-26.0), 0.0, 0.0), uv_scale=0.5)
    mb.add_torus_ring("dome_titanium", (0.0, 9.65, 2.85), 1.05, 0.14, major_segs=24, minor_segs=8,
                      rot=(math.radians(64.0), 0.0, 0.0))
    mb.add_torus_ring("dome_titanium", (0.0, 9.85, 0.0), 2.30, 0.11, major_segs=24, minor_segs=6)
    mb.add_cylinder("dome_titanium", (0.0, 9.65, -0.60), 0.10, 0.04, 2.35, segs=8)

    # Twin streamlined skybridge docking stubs on ±X flanks
    for sx in (-1.0, 1.0):
        mb.add_box("dome_porcelain", (sx * 7.65, 2.55, 0.0), (2.10, 1.55, 2.40), uv_scale=0.45)
        mb.add_box("dome_orange", (sx * 8.65, 2.55, 0.0), (0.22, 1.65, 2.52), uv_scale=0.8)
    return mats, mb


def build_stratosphere_pylon_spire():
    """Ring 3 (Far MDI): Distant Trimount high-altitude orbital relay sub-tower / skyscraper spire (~6.2m base, ~24.5m tall)."""
    mats = [
        _m_porcelain("spire_porcelain", (0.86, 0.80, 0.69), roughness=0.42, seed=211),
        _m_titanium("spire_titanium", (0.48, 0.50, 0.56), metallic=0.89, roughness=0.22, seed=212),
        _m_carbon("spire_carbon", (0.19, 0.20, 0.24), metallic=0.25, roughness=0.48, seed=213),
        _m_orange("spire_orange", emissive_strength=1.2, seed=214),
        _m_light("spire_beacon", (1.00, 0.80, 0.44), strength=2.2, seed=215),
    ]
    mb = MeshBuilder(mats)

    # Floating high-altitude sub-platform base + tapered carbon core
    mb.add_cylinder("spire_carbon", (0.0, 0.0, 0.0), 3.10, 2.45, 2.20, segs=12)
    mb.add_cylinder("spire_titanium", (0.0, 2.20, 0.0), 2.55, 2.45, 0.35, segs=12)
    mb.add_cylinder("spire_carbon", (0.0, 2.55, 0.0), 1.45, 0.82, 18.80, segs=10, uv_v_scale=0.20)

    # Twin sweeping sculpted porcelain wing-blades sandwiching the titanium mast
    mb.add_box("spire_porcelain", (-1.55, 11.2, 0.0), (0.68, 17.6, 2.35), taper_top=(0.52, 0.38), uv_scale=0.22)
    mb.add_box("spire_porcelain", ( 1.55, 11.2, 0.0), (0.68, 17.6, 2.35), taper_top=(0.52, 0.38), uv_scale=0.22)
    mb.add_box("spire_beacon", (0.0, 12.0, 1.12), (0.20, 16.0, 0.10), uv_scale=0.25)
    mb.add_box("spire_beacon", (0.0, 12.0, -1.12), (0.20, 16.0, 0.10), uv_scale=0.25)

    # Mid & upper circular titanium relay halos + aviation orange collar + upper spire needle
    mb.add_torus_ring("spire_titanium", (0.0, 10.4, 0.0), 2.35, 0.14, major_segs=20, minor_segs=6)
    mb.add_torus_ring("spire_orange", (0.0, 17.8, 0.0), 1.75, 0.13, major_segs=20, minor_segs=6)
    mb.add_torus_ring("spire_titanium", (0.0, 20.6, 0.0), 1.32, 0.10, major_segs=18, minor_segs=6)
    mb.add_cylinder("spire_titanium", (0.0, 21.2, 0.0), 0.28, 0.06, 3.60, segs=8)
    mb.add_cylinder("spire_orange", (0.0, 24.4, 0.0), 0.14, 0.08, 0.25, segs=8)
    return mats, mb


def build_orbital_ring_gantry():
    """Ring 3 (Far MDI): Distant Trimount floating orbital platform & twin parabolic launch gantry (~11.5m wide, ~13.8m tall)."""
    mats = [
        _m_porcelain("gantry_porcelain", (0.86, 0.80, 0.69), roughness=0.42, seed=221),
        _m_titanium("gantry_titanium", (0.48, 0.50, 0.56), metallic=0.89, roughness=0.22, seed=222),
        _m_carbon("gantry_carbon", (0.18, 0.19, 0.23), metallic=0.26, roughness=0.48, seed=223),
        _m_orange("gantry_orange", emissive_strength=0.0, seed=224),
        _m_light("gantry_light", (0.34, 0.72, 1.00), strength=2.1, seed=225),
    ]
    mb = MeshBuilder(mats)

    # Floating cantilevered aerodynamic white platform slab
    mb.add_box("gantry_carbon", (0.0, 0.55, 0.0), (10.2, 1.10, 4.40), taper_top=(1.08, 1.08), uv_scale=0.30)
    mb.add_box("gantry_porcelain", (0.0, 1.65, 0.0), (11.6, 1.12, 5.20), taper_top=(0.96, 0.94), uv_scale=0.28)
    mb.add_box("gantry_light", (0.0, 1.92, 2.58), (9.80, 0.12, 0.08), uv_scale=0.40)

    # Twin soaring inclined porcelain portal gantry legs + overhead titanium truss bridge
    for sx in (-1.0, 1.0):
        mb.add_box("gantry_porcelain", (sx * 4.15, 7.60, 0.0), (1.35, 11.4, 2.25),
                   rot=(0.0, 0.0, sx * math.radians(7.5)), taper_top=(0.62, 0.65), uv_scale=0.25)
        mb.add_strut("gantry_titanium", (sx * 5.20, 2.10, 0.0), (sx * 3.25, 12.60, 0.0), radius=0.18, segs=8)
        mb.add_box("gantry_orange", (sx * 3.55, 11.40, 0.0), (1.10, 0.36, 1.75), uv_scale=0.8)

    # Overhead arched titanium gantry bridge & orbital crane rail
    mb.add_box("gantry_porcelain", (0.0, 12.95, 0.0), (8.40, 0.85, 1.65), uv_scale=0.32)
    mb.add_strut("gantry_titanium", (-3.80, 12.20, 0.65), (3.80, 12.20, 0.65), radius=0.12, segs=8)
    mb.add_strut("gantry_titanium", (-3.80, 12.20, -0.65), (3.80, 12.20, -0.65), radius=0.12, segs=8)
    mb.add_box("gantry_light", (0.0, 12.48, 0.82), (6.40, 0.10, 0.06), uv_scale=0.45)

    # Central low sleek lab dome nestled on the floating platform
    mb.add_dome_cap("gantry_porcelain", (0.0, 2.18, 0.0), 2.55, 1.85, 2.25, lat_start_deg=0.0, lat_end_deg=84.0, rings=8, segs=20)
    return mats, mb


def build_high_altitude_cloud_sea():
    """Ring 3 (Cloud Veil): 3-layer billowing stratospheric cloud sea below the floating Trimount deck (cloudVeilSurface=true, veilStyle=cloud)."""
    mats = [
        _m_cloud("strat_cloud_main", (0.96, 0.98, 1.00), seed=231),
        _m_cloud("strat_cloud_mid", (0.90, 0.94, 0.99), seed=232),
        _m_cloud("strat_cloud_wisp", (0.98, 0.99, 1.00), seed=233),
    ]
    mb = MeshBuilder(mats)

    def _wave(u: float, v: float) -> float:
        edge = math.sin(u * math.pi) * math.sin(v * math.pi)
        return edge * (0.36 + 0.20 * math.sin(u * 4.0 * math.pi + v * 2.0 * math.pi)
                       + 0.14 * math.cos(v * 5.0 * math.pi - u * 3.0 * math.pi))

    mb.add_subdivided_plane("strat_cloud_main", (0.0, 0.0, 0.0), width=46.0, depth=28.0, nx=32, nz=20, wave_fn=_wave)
    mb.add_subdivided_plane("strat_cloud_mid", (0.0, 0.42, 0.0), width=38.0, depth=22.0, nx=22, nz=14, wave_fn=_wave)
    mb.add_subdivided_plane("strat_cloud_wisp", (0.0, 0.82, 0.0), width=30.0, depth=18.0, nx=16, nz=10, wave_fn=_wave)
    return mats, mb


def build_lonetrail_galaxy_expanse():
    """Deep-space abyssal canvas (260x260 gently-dished bowl) partitioned into 3 non-overlapping concentric grid zones
    with continuous planar UVs for the Lonetrail Red/Gold/Blue Spiral Galaxy Nebula shader (stargateStyle='lonetrail_galaxy').
    """
    mats = [
        _m_cosmic_void("galaxy_core_zone", (0.04, 0.04, 0.08), seed=241),
        _m_cosmic_void("galaxy_arm_zone", (0.03, 0.04, 0.08), seed=242),
        _m_cosmic_void("galaxy_outer_void", (0.02, 0.03, 0.06), seed=243),
    ]
    mb = MeshBuilder(mats)

    span = 260.0
    nx = 32
    nz = 32

    def _pt(ix: int, iz: int):
        u = ix / float(nx)
        v = iz / float(nz)
        x = (u - 0.5) * span
        z = (v - 0.5) * span
        r = math.hypot((u - 0.5) * 2.0, (v - 0.5) * 2.0)
        # Gentle shallow cosmic bowl (min_y = 0.0 at center, max_y ~ 0.65 at outer corners)
        y = 0.34 * (r * r)
        return (x, y, z, u, v)

    for iz in range(nz):
        for ix in range(nx):
            p00 = _pt(ix, iz)
            p10 = _pt(ix + 1, iz)
            p11 = _pt(ix + 1, iz + 1)
            p01 = _pt(ix, iz + 1)
            cu = ((ix + 0.5) / float(nx) - 0.5) * 2.0
            cv = ((iz + 0.5) / float(nz) - 0.5) * 2.0
            cr = math.hypot(cu, cv)
            if cr < 0.34:
                mat_name = "galaxy_core_zone"
            elif cr < 0.72:
                mat_name = "galaxy_arm_zone"
            else:
                mat_name = "galaxy_outer_void"
            mb.add_quad(
                mat_name,
                p00[:3], p01[:3], p11[:3], p10[:3],
                (p00[3], p00[4]), (p01[3], p01[4]), (p11[3], p11[4]), (p10[3], p10[4]),
                normal=(0.0, 1.0, 0.0),
            )
    return mats, mb


ASSETS = [
    ("deck_cantilever_edge.glb", build_deck_cantilever_edge),
    ("glass_safety_balustrade.glb", build_glass_safety_balustrade),
    ("rhine_data_pylon.glb", build_rhine_data_pylon),
    ("parametric_rib_arch.glb", build_parametric_rib_arch),
    ("curved_glass_corridor_frame.glb", build_curved_glass_corridor_frame),
    ("curved_glass_corridor_pane.glb", build_curved_glass_corridor_pane),
    ("white_dome_lab_pod.glb", build_white_dome_lab_pod),
    ("holo_orbital_ring_large.glb", build_holo_orbital_ring_large),
    ("holo_data_screen.glb", build_holo_data_screen),
    ("space_elevator_launch_tower.glb", build_space_elevator_launch_tower),
    ("trimount_main_dome_complex.glb", build_trimount_main_dome_complex),
    ("stratosphere_pylon_spire.glb", build_stratosphere_pylon_spire),
    ("orbital_ring_gantry.glb", build_orbital_ring_gantry),
    ("high_altitude_cloud_sea.glb", build_high_altitude_cloud_sea),
    ("lonetrail_galaxy_expanse.glb", build_lonetrail_galaxy_expanse),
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

    def embed_png(png_bytes: bytes, label: str) -> int:
        bv_idx = append_bytes(png_bytes, target=None)
        img_idx = len(images)
        images.append({"bufferView": bv_idx, "mimeType": "image/png", "name": label})
        tex_idx = len(textures)
        textures.append({"sampler": 0, "source": img_idx})
        return tex_idx

    gltf_materials = []
    uses_emissive_strength = False
    for m in active_mats:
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
            "normalTexture": {"index": nm_tex, "scale": m.normal_scale},
        }
        if m.double_sided:
            entry["doubleSided"] = True
        if m.emission_strength > 0.0 and "emissive" in tex_map:
            em_tex = embed_png(tex_map["emissive"], f"{m.name}_emissive")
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_rhine_lonetrail_backdrop_assets.py"},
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
    out_dir = os.path.join("assets", "models", "backdrops", "rhine_lonetrail")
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
    print(f"[Rhine Lab Lonetrail Backdrop Generator] Mode: {mode} -> {out_dir}")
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
        print(f"  {filename:36s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] shift={y_shift:+.4f} ({size_kb:.1f} KiB)")
    print(f"Done: {len(selected)} asset(s), {total_v} verts, {total_t} tris, {total_img} embedded PNGs.")


if __name__ == "__main__":
    main()
