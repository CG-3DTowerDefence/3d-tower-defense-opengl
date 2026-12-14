"""Generate 14 modular Yan Shanshu Cloud Plank-Road x Dahuang Mirror Terraces x Endfield 'Shi' PBR glTF (.glb) backdrop assets.

Visual Palette ("Ink-White + Deep Vermilion + Matte Gilded Bronze"):
  - Concentrated ink-black / charcoal-slate rock, black-lacquer mortise timber, dark roof tiles
  - Xuan-paper cold white / moon-grey carved stone, cloud-sea ribbons, summit mist-frost
  - Deep vermilion / cinnabar lacquer columns, ritual seals, paper lanterns, banners
  - Matte gilded bronze cloud-thunder borders, armillary sundial rings, archaic inscriptions
  - Low-saturation ink-slate pine & bamboo silhouettes (strictly avoiding bright green / muddy yellow)

Conventions (matching tools/blender/make_iberia_backdrop_assets.py):
  - 1 tile = 1.0 world unit
  - Origin at bottom center (min Y == 0.0)
  - +Y up, -Z forward
  - All embedded PBR textures strictly 256x256 PNG (zero external dependencies):
      * baseColorTexture         (sRGB RGBA, alpha strictly 255)
      * normalTexture            (linear tangent-space RGB, alpha 255)
      * metallicRoughnessTexture (linear RGBA, G = Roughness, B = Metallic)
      * emissiveTexture          (sRGB RGBA, when emission_strength > 0)

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_yan_shanshu_backdrop_assets.py -- assets/models/backdrops/yan_shanshu

Standalone fallback (pure Python stdlib, zero third-party deps):
  python tools/blender/make_yan_shanshu_backdrop_assets.py -- assets/models/backdrops/yan_shanshu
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
    roughness: float = 0.72
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "ink_slate_stone"
    normal_scale: float = 1.0
    seed: int = 1


@dataclass
class PartSpec:
    # kind: "box", "bevel_box", "cylinder", "dome", "arch_span", "rock_crag",
    #       "karst_spire", "arc_wall", "flat_arc_water", "pagoda_roof",
    #       "torus_ring", "cloud_bank"
    kind: str
    center: tuple
    size: tuple
    material: str
    rotation: tuple = (0.0, 0.0, 0.0)
    segments: int = 12
    top_scale: float = 1.0
    bevel: float = 0.12
    uv_scale: float = 1.0
    seed: int = 1
    extra: tuple = ()


# ---------------------------------------------------------------------------
# Pure Python stdlib 256x256 PNG encoder & math helpers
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


def _height_to_normal_png(height_map: list, strength: float) -> bytes:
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


# ---------------------------------------------------------------------------
# Procedural 256x256 Yan Shanshu x Endfield "Shi" PBR Texture Generator
# ---------------------------------------------------------------------------

_TEX_CACHE = {}


def _seal_glyph_stroke(su: float, sv: float) -> bool:
    """Stylized archaic geometric seal strokes ('祀' inspired) inside normalized [0,1]^2 stamp interior."""
    # Outer crisp seal border
    if su < 0.08 or su > 0.92 or sv < 0.08 or sv > 0.92:
        return True
    # Inner decorative corner ticks
    if (0.14 <= su <= 0.86) and (0.14 <= sv <= 0.19):
        return False
    # Left radical (礻 / ritual altar): vertical spine + top cross + twin hooks
    if 0.24 <= su <= 0.31 and 0.22 <= sv <= 0.82:
        return True
    if 0.16 <= su <= 0.39 and 0.33 <= sv <= 0.39:
        return True
    if 0.21 <= su <= 0.35 and 0.20 <= sv <= 0.25:
        return True
    if 0.16 <= su <= 0.25 and 0.48 <= sv <= 0.54:
        return True
    if 0.30 <= su <= 0.39 and 0.54 <= sv <= 0.60:
        return True
    # Right radical (巳 / cyclical vessel): archaic closed box + hooked lower bowl
    if 0.50 <= su <= 0.80 and 0.22 <= sv <= 0.28:
        return True
    if 0.74 <= su <= 0.80 and 0.22 <= sv <= 0.50:
        return True
    if 0.50 <= su <= 0.80 and 0.45 <= sv <= 0.51:
        return True
    if 0.50 <= su <= 0.56 and 0.22 <= sv <= 0.80:
        return True
    if 0.50 <= su <= 0.82 and 0.75 <= sv <= 0.81:
        return True
    if 0.76 <= su <= 0.82 and 0.64 <= sv <= 0.81:
        return True
    return False


def _generate_material_textures(mat: MatSpec) -> dict:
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
    normal_strength = 2.8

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
            fbm = 0.45 * n8 + 0.35 * n16 + 0.20 * n32

            r_col = 1.0
            g_col = 1.0
            b_col = 1.0
            rough = base_r
            metal = base_m
            h = 0.5
            em_r = 0.0
            em_g = 0.0
            em_b = 0.0

            if surf == "ink_slate_stone":
                # Dressed Shanshu charcoal-ink bluestone masonry with subtle mineral strata & damp crevice sheen
                rows_b = 6.0
                cols_b = 3.0
                row_idx = int(v * rows_b)
                row_v = (v * rows_b) % 1.0
                col_u = ((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0)) % 1.0
                col_idx = int((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0))
                block_tone = 0.84 + 0.24 * _hash2(col_idx, row_idx, mat.seed * 37 + 5)
                mortar = (row_v < 0.055) or (row_v > 0.945) or (col_u < 0.030) or (col_u > 0.970)
                strata = _sample_tile_noise(g16, 16, u * 0.7, v * 2.4)
                frost_vein = _clamp01((n32 - 0.78) * 3.5) * _clamp01((n4 - 0.46) * 2.6)
                h = 0.58 + 0.14 * (fbm - 0.5) + 0.06 * (strata - 0.5) - (0.34 if mortar else 0.0)
                shade = block_tone * (0.80 + 0.24 * fbm)
                if mortar:
                    shade *= 0.44
                r_col = shade * 0.92 + 0.14 * frost_vein
                g_col = shade * 0.96 + 0.15 * frost_vein
                b_col = shade * 1.03 + 0.16 * frost_vein
                rough = _clamp01(base_r + (0.18 if mortar else 0.0) - 0.10 * strata)
                metal = base_m
                normal_strength = 3.4

            elif surf == "xuan_stone_jade":
                # Xuan-paper cold white / carved pale moon-jade & ceremonial stele stone with subtle ink veins
                vein_w = abs(math.sin((u * 3.0 + v * 1.5 + n8 * 1.2) * math.pi))
                ink_vein = _clamp01((0.14 - vein_w) * 5.2) * (0.35 + 0.65 * n16)
                border_u = min((u * 2.0) % 1.0, 1.0 - ((u * 2.0) % 1.0))
                border_v = min((v * 2.0) % 1.0, 1.0 - ((v * 2.0) % 1.0))
                groove = (min(border_u, border_v) < 0.045)
                h = 0.56 + 0.08 * (fbm - 0.5) - (0.24 if groove else 0.0)
                shade = (0.90 + 0.12 * fbm) * (1.0 - 0.24 * ink_vein)
                if groove:
                    shade *= 0.68
                r_col = shade * 0.98
                g_col = shade * 0.99
                b_col = shade * 1.02
                rough = _clamp01(base_r + 0.10 * ink_vein + (0.14 if groove else 0.0))
                metal = base_m
                normal_strength = 2.6

            elif surf == "black_lacquer_timber":
                # Shanshu black-lacquer mortise-and-tenon architectural beams with fine vertical wood grain
                planks = 5.0
                plank_idx = int(u * planks)
                pu = (u * planks) % 1.0
                seam = (pu < 0.045) or (pu > 0.955)
                grain = _sample_tile_noise(g32, 32, u * 4.5 + plank_idx * 0.17, v * 0.45)
                band = abs(((v * 3.0) % 1.0) - 0.5) > 0.465
                h = 0.55 + 0.12 * (grain - 0.5) - (0.28 if seam else 0.0) + (0.14 if band else 0.0)
                shade = (0.78 + 0.26 * grain) * (0.88 + 0.18 * _hash2(plank_idx, 2, mat.seed * 19 + 3))
                if seam:
                    shade *= 0.42
                r_col = shade * 0.96
                g_col = shade * 0.95
                b_col = shade * 1.00
                rough = _clamp01(base_r - 0.10 * grain + (0.22 if seam else 0.0))
                metal = base_m
                normal_strength = 3.0

            elif surf == "vermilion_lacquer":
                # Authoritative deep cinnabar / vermilion palace lacquer with refined wood grain & bronze seam accent
                grain = _sample_tile_noise(g32, 32, u * 4.0, v * 0.5)
                ring_band = (abs(((v * 4.0) % 1.0) - 0.5) > 0.46)
                wear = _clamp01((n16 * 0.7 + n32 * 0.3 - 0.68) * 3.2)
                h = 0.56 + 0.08 * (grain - 0.5) - (0.20 if ring_band else 0.0)
                shade = (0.86 + 0.18 * grain) * (1.0 - 0.22 * wear)
                if ring_band:
                    shade *= 0.58
                r_col = shade * 1.04
                g_col = shade * 0.92
                b_col = shade * 0.88
                rough = _clamp01(base_r + 0.18 * wear + (0.16 if ring_band else 0.0))
                metal = base_m
                normal_strength = 2.4

            elif surf == "ink_roof_tile":
                # Traditional curved concave-convex Oriental dark ink-slate glazed roof tiles (筒瓦/板瓦)
                cols_t = 10.0
                rows_t = 7.0
                cu = (u * cols_t) % 1.0
                rv = (v * rows_t) % 1.0
                flute = math.cos((cu - 0.5) * 2.0 * math.pi)
                ridge_rib = _smoothstep(0.35, 0.85, flute)
                lap_lip = (rv < 0.11)
                frost = _clamp01((n16 - 0.62) * 2.8) * _smoothstep(0.0, 0.35, rv)
                h = 0.42 + 0.28 * ridge_rib - (0.22 if lap_lip else 0.0) + 0.04 * (fbm - 0.5)
                shade = (0.76 + 0.24 * ridge_rib) * (0.88 + 0.16 * fbm)
                if lap_lip:
                    shade *= 0.52
                r_col = shade * 0.92 + 0.18 * frost
                g_col = shade * 0.96 + 0.19 * frost
                b_col = shade * 1.04 + 0.21 * frost
                rough = _clamp01(base_r - 0.14 * ridge_rib + 0.18 * frost)
                metal = base_m
                normal_strength = 3.8

            elif surf == "matte_gilded_bronze":
                # Matte ceremonial gilded bronze with engraved cloud-thunder meander (云雷纹) fret borders
                gu = (u * 8.0) % 1.0
                gv = (v * 8.0) % 1.0
                meander_a = (abs(gu - 0.5) > 0.36 and abs(gv - 0.5) < 0.40) or (abs(gv - 0.5) > 0.36 and abs(gu - 0.5) < 0.40)
                meander_b = (abs(gu - 0.5) < 0.18 and abs(gv - 0.5) < 0.18)
                engrave = meander_a or meander_b
                brush = _sample_tile_noise(g32, 32, u * 0.6, v * 3.8)
                patina = _clamp01((n8 - 0.64) * 2.8)
                h = 0.58 + 0.06 * (brush - 0.5) - (0.20 if engrave else 0.0)
                shade = (0.88 + 0.18 * brush) * (1.0 - 0.20 * patina)
                if engrave:
                    shade *= 0.68
                r_col = shade * 1.03
                g_col = shade * 0.97
                b_col = shade * 0.84
                rough = _clamp01(base_r + 0.12 * patina + (0.14 if engrave else 0.0))
                metal = _clamp01(base_m - 0.18 * patina)
                normal_strength = 2.8

            elif surf == "vermilion_lantern":
                # Deep cinnabar silk paper lantern with dark lacquered ribs & warm inner candle glow
                rib_u = min((u * 6.0) % 1.0, 1.0 - ((u * 6.0) % 1.0)) < 0.055
                rib_v = (v < 0.10) or (v > 0.90)
                if rib_u or rib_v:
                    h = 0.74
                    r_col, g_col, b_col = 0.14, 0.10, 0.10
                    rough = 0.42
                    metal = 0.35
                    em_r = em_g = em_b = 0.04
                else:
                    dy = abs(v - 0.5) * 2.0
                    core = _clamp01(1.0 - dy * dy * 0.72)
                    silk = 0.90 + 0.10 * n16
                    glow = _clamp01((0.52 + 0.48 * core) * silk)
                    h = 0.48 + 0.06 * n16
                    r_col = 0.96
                    g_col = 0.30 + 0.24 * core
                    b_col = 0.14 + 0.12 * core
                    rough = 0.36
                    metal = 0.02
                    em_r = glow
                    em_g = glow * (0.28 + 0.26 * core)
                    em_b = glow * (0.10 + 0.10 * core)
                normal_strength = 2.4

            elif surf == "gilded_rune_glow":
                # Ceremonial matte gold astrolabe / censer rune core with warm gold-cinnabar radiance
                ring_u = abs(math.sin(u * math.pi * 6.0))
                tick_v = min((v * 4.0) % 1.0, 1.0 - ((v * 4.0) % 1.0)) < 0.08
                glyph = (ring_u < 0.24) or tick_v
                core = _clamp01(0.68 + 0.32 * (1.0 - abs(v - 0.5) * 1.4))
                h = 0.48 + (0.24 if glyph else 0.0) + 0.06 * (fbm - 0.5)
                if glyph:
                    r_col, g_col, b_col = 1.00, 0.84, 0.44
                    rough = 0.22
                    metal = 0.65
                    em_r = core * 1.00
                    em_g = core * 0.76
                    em_b = core * 0.30
                else:
                    r_col, g_col, b_col = 0.42, 0.32, 0.18
                    rough = 0.38
                    metal = 0.78
                    em_r = core * 0.36
                    em_g = core * 0.24
                    em_b = core * 0.08
                normal_strength = 2.6

            elif surf == "pavilion_window":
                # Dark lacquer Chinese lattice mullion screen with warm vermilion-amber interior radiance
                cu = (u * 4.0) % 1.0
                cv = (v * 4.0) % 1.0
                frame = (min(cu, 1.0 - cu) < 0.085) or (min(cv, 1.0 - cv) < 0.085)
                inner_cross = (abs(cu - 0.5) < 0.045 and 0.18 < cv < 0.82) or (abs(cv - 0.5) < 0.045 and 0.18 < cu < 0.82)
                if frame or inner_cross:
                    h = 0.78
                    r_col, g_col, b_col = 0.16, 0.10, 0.09
                    rough = 0.46
                    metal = 0.10
                    em_r = em_g = em_b = 0.02
                else:
                    grad = _clamp01(0.58 + 0.38 * (1.0 - abs(v - 0.55) * 1.3) + 0.08 * (n16 - 0.5))
                    h = 0.44 + 0.04 * n16
                    r_col, g_col, b_col = 0.96, 0.62, 0.34
                    rough = 0.38
                    metal = 0.02
                    em_r = grad * 0.98
                    em_g = grad * 0.44
                    em_b = grad * 0.18
                normal_strength = 2.8

            elif surf == "ink_bamboo_pine":
                # Calligraphic low-saturation ink-slate pine needles & bamboo culms (never bright green)
                needle = _sample_tile_noise(g32, 32, u * 2.8, v * 1.6)
                stroke = math.sin((u * 14.0 + n8 * 2.4) * math.pi) * 0.5 + 0.5
                h = 0.46 + 0.24 * needle + 0.12 * stroke
                shade = 0.66 + 0.34 * (0.6 * needle + 0.4 * stroke)
                r_col = shade * 0.84
                g_col = shade * 1.02
                b_col = shade * 0.96
                rough = _clamp01(base_r + 0.12 * (1.0 - needle))
                metal = 0.02
                normal_strength = 3.2

            elif surf == "ink_cliff_rock":
                # Shanshu vertical striated ink-black karst cliff rock with subtle pale moon-white top frost
                striation = _sample_tile_noise(g32, 32, u * 3.8, v * 0.55)
                ledge = _sample_tile_noise(g16, 16, u * 0.7, v * 3.2)
                fissure = _clamp01((0.26 - striation) * 3.0)
                # Subtle pale Xuan-mist frost along upper ridge (v < 0.24)
                top_frost = _smoothstep(0.32, 0.04, v + (n8 - 0.5) * 0.14) * (0.45 + 0.55 * n16)
                h = 0.54 + 0.20 * (striation - 0.5) + 0.10 * (ledge - 0.5) - 0.18 * fissure
                shade = (0.72 + 0.28 * fbm) * (1.0 - 0.34 * fissure)
                r_col = shade * 0.88 + 0.58 * top_frost
                g_col = shade * 0.92 + 0.61 * top_frost
                b_col = shade * 1.00 + 0.66 * top_frost
                rough = _clamp01(base_r + 0.12 * fissure - 0.06 * top_frost)
                metal = base_m
                normal_strength = 3.2

            elif surf == "cloud_sea_silk":
                # Soft Xuan-paper cold white / moon-grey ink-wash cloud sea billows
                billow = 0.55 * n4 + 0.30 * n8 + 0.15 * n16
                wisp = _smoothstep(0.28, 0.82, billow)
                h = 0.46 + 0.16 * billow
                r_col = 0.76 + 0.20 * wisp
                g_col = 0.80 + 0.18 * wisp
                b_col = 0.85 + 0.14 * wisp
                rough = _clamp01(0.86 - 0.08 * wisp)
                metal = 0.0
                if has_emissive:
                    glow = 0.42 + 0.58 * wisp
                    em_r = glow * 0.84
                    em_g = glow * 0.90
                    em_b = glow * 0.98
                normal_strength = 1.1

            elif surf == "terrace_mirror_water":
                # Dark ink-jade calm paddy water texture (backup for GLB material completeness; GPU shader overrides Part 0)
                w1 = math.sin((u * 2.0 + v * 1.0 + n4 * 0.3) * 2.0 * math.pi)
                h = 0.50 + 0.04 * w1
                r_col = 0.08 + 0.04 * fbm
                g_col = 0.14 + 0.05 * fbm
                b_col = 0.16 + 0.05 * fbm
                rough = 0.06
                metal = 0.02
                normal_strength = 0.45

            elif surf == "ritual_ink_scroll":
                # Hero No.1 bespoke 256x256 artwork:
                # Xuan-paper cold-white negative space + splashed-ink Shanshu peaks with dry-brush flying-white
                # + bold deep-vermilion archaic '祀' ritual seal + matte gilded vertical inscription & celestial arc.
                paper = 0.91 + 0.07 * n16 + 0.03 * n32
                # Fine gilded frame hairline near edges
                in_gold_border = (
                    (0.030 <= u <= 0.970 and 0.025 <= v <= 0.975)
                    and not (0.048 <= u <= 0.952 and 0.042 <= v <= 0.958)
                )
                # Subtle golden celestial arc behind peaks
                dx_arc = (u - 0.46) * 1.0
                dy_arc = (v - 0.34) * 1.35
                rad_arc = math.sqrt(dx_arc * dx_arc + dy_arc * dy_arc)
                gold_arc = (abs(rad_arc - 0.27) < 0.0085) or (abs(rad_arc - 0.31) < 0.0045 and u < 0.68)

                # Three overlapping splashed-ink Shanshu mountain silhouettes (v=0 top, v=1 bottom)
                # Far pale ink wash ridge
                ridge_far = (
                    0.50
                    - 0.16 * math.exp(-((u - 0.32) / 0.15) ** 2)
                    - 0.11 * math.exp(-((u - 0.62) / 0.19) ** 2)
                    + (n8 - 0.5) * 0.06
                )
                # Mid ink peak (steep Shanshu karst silhouette on left-center)
                ridge_mid = (
                    0.66
                    - 0.25 * math.exp(-((u - 0.26) / 0.11) ** 2)
                    - 0.18 * math.exp(-((u - 0.54) / 0.13) ** 2)
                    - 0.14 * math.exp(-((u - 0.80) / 0.12) ** 2)
                    + (n16 - 0.5) * 0.05
                )
                # Near concentrated black-ink foreground crag & mist valley
                ridge_near = (
                    0.82
                    - 0.16 * math.exp(-((u - 0.16) / 0.14) ** 2)
                    - 0.19 * math.exp(-((u - 0.72) / 0.17) ** 2)
                    + (n16 - 0.5) * 0.045
                )

                # Horizontal white cloud-sea bands cutting through mountain waists (飞白留白)
                mist_band1 = math.exp(-((v - 0.58 + (n4 - 0.5) * 0.05) / 0.055) ** 2) * (0.65 + 0.35 * n8)
                mist_band2 = math.exp(-((v - 0.75 + (n8 - 0.5) * 0.04) / 0.042) ** 2) * (0.60 + 0.40 * n16)

                ink_tone = 0.0
                if v > ridge_far:
                    # Pale misty ink wash
                    ink_tone = max(ink_tone, 0.36 * _smoothstep(ridge_far, ridge_far + 0.03, v) * (0.85 + 0.15 * n16))
                if v > ridge_mid:
                    # Rich mid ink with dry-brush flying-white streaks along slopes
                    dry_brush = _smoothstep(0.32, 0.72, n32 * 0.7 + n16 * 0.3)
                    depth_m = _smoothstep(ridge_mid, ridge_mid + 0.025, v)
                    ink_tone = max(ink_tone, depth_m * (0.64 + 0.24 * dry_brush))
                # Mist band carves Xuan-white negative space between mid and near mountains
                ink_tone *= (1.0 - 0.68 * mist_band1)
                if v > ridge_near:
                    depth_n = _smoothstep(ridge_near, ridge_near + 0.02, v)
                    ink_tone = max(ink_tone, depth_n * (0.86 + 0.12 * n32))
                ink_tone *= (1.0 - 0.48 * mist_band2)
                ink_tone = _clamp01(ink_tone)

                # Base Xuan-paper + ink wash color
                r_col = paper * (1.0 - 0.87 * ink_tone) * 0.97
                g_col = paper * (1.0 - 0.86 * ink_tone) * 0.98
                b_col = paper * (1.0 - 0.83 * ink_tone) * 1.01
                rough = _clamp01(0.76 - 0.14 * ink_tone)
                metal = 0.02
                h = 0.50 + 0.04 * (n32 - 0.5) + 0.04 * ink_tone

                # Soft luminous Xuan-paper mist glow (kept subtle below Bloom threshold so ink & seal stay crisp)
                paper_lum = (1.0 - 0.82 * ink_tone) * 0.14
                em_r = paper_lum * 0.88
                em_g = paper_lum * 0.92
                em_b = paper_lum * 0.98

                # Bold square deep-vermilion archaic '祀' seal stamp in upper-right negative space
                seal_u0, seal_u1 = 0.63, 0.86
                seal_v0, seal_v1 = 0.13, 0.33
                in_seal = (seal_u0 <= u <= seal_u1) and (seal_v0 <= v <= seal_v1)
                if in_seal:
                    su = (u - seal_u0) / (seal_u1 - seal_u0)
                    sv = (v - seal_v0) / (seal_v1 - seal_v0)
                    stroke = _seal_glyph_stroke(su, sv)
                    if stroke:
                        # Deep cinnabar seal ink
                        r_col, g_col, b_col = 0.86, 0.10, 0.07
                        rough = 0.42
                        metal = 0.05
                        h = 0.62
                        em_r, em_g, em_b = 0.96, 0.14, 0.08
                    else:
                        # Warm Xuan-paper inside seal
                        r_col, g_col, b_col = 0.94, 0.88, 0.83
                        rough = 0.68
                        em_r, em_g, em_b = 0.16, 0.13, 0.11

                # Matte gilded vertical ritual inscription columns on left margin + celestial arc + border
                in_col1 = (0.10 <= u <= 0.135) and (0.12 <= v <= 0.44)
                in_col2 = (0.16 <= u <= 0.190) and (0.16 <= v <= 0.38)
                glyph_tick = (
                    (in_col1 and (((v * 26.0) % 1.0) > 0.28) and (n32 > 0.28))
                    or (in_col2 and (((v * 26.0) % 1.0) > 0.30) and (n16 > 0.30))
                )
                if in_gold_border or (gold_arc and not in_seal) or glyph_tick:
                    r_col, g_col, b_col = 0.92, 0.74, 0.36
                    rough = 0.30
                    metal = 0.72
                    h = 0.66
                    em_r, em_g, em_b = 0.98, 0.76, 0.32

                normal_strength = 1.8

            h_row[x] = _clamp01(h)
            o = x * 4
            bc_row[o] = _byte_srgb(r_col)
            bc_row[o + 1] = _byte_srgb(g_col)
            bc_row[o + 2] = _byte_srgb(b_col)
            bc_row[o + 3] = 255

            mr_row[o] = 255
            mr_row[o + 1] = _byte_lin(rough)
            mr_row[o + 2] = _byte_lin(metal)
            mr_row[o + 3] = 255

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
        "normal": _height_to_normal_png(height_map, normal_strength),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
    }
    if em_rows is not None:
        out["emissive"] = _encode_png_rgba(n, n, em_rows)
    _TEX_CACHE[key] = out
    return out


# ---------------------------------------------------------------------------
# Procedural geometry primitives & tangent builder
# ---------------------------------------------------------------------------

def _rot_matrix_xyz(rx: float, ry: float, rz: float):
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


def _add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _normalize(v):
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return (v[0] / l, v[1] / l, v[2] / l) if l > 1e-9 else (0.0, 1.0, 0.0)


def _build_box_geometry(part: PartSpec):
    hx, hy, hz = part.size[0] * 0.5, part.size[1] * 0.5, part.size[2] * 0.5
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    faces = [
        ((0.0, 0.0, 1.0), [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
        ((0.0, 0.0, -1.0), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)]),
        ((1.0, 0.0, 0.0), [(hx, -hy, hz), (hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz)]),
        ((-1.0, 0.0, 0.0), [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)]),
        ((0.0, 1.0, 0.0), [(-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (-hx, hy, -hz)]),
        ((0.0, -1.0, 0.0), [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)]),
    ]
    uv_quad = [(0.0, s), (s, s), (s, 0.0), (0.0, 0.0)]
    verts, norms, uvs, indices = [], [], [], []
    for n_loc, corners in faces:
        base = len(verts)
        wn = _normalize(_mul_mat_vec(rm, n_loc))
        for c, uv in zip(corners, uv_quad):
            verts.append(_add(part.center, _mul_mat_vec(rm, c)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return verts, norms, uvs, indices


def _build_bevel_box_geometry(part: PartSpec):
    hx, hy, hz = part.size[0] * 0.5, part.size[1] * 0.5, part.size[2] * 0.5
    b = max(0.005, min(hx, hy, hz) * part.bevel)
    ix, iy, iz = max(1e-4, hx - b), max(1e-4, hy - b), max(1e-4, hz - b)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    def add_quad(p0, p1, p2, p3, uv_s=None):
        e1 = _sub(p1, p0)
        e2 = _sub(p2, p0)
        n = _normalize(_cross(e1, e2))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        qs = s if uv_s is None else uv_s
        for p, uv in zip((p0, p1, p2, p3), ((0.0, qs), (qs, qs), (qs, 0.0), (0.0, 0.0))):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    def add_tri(p0, p1, p2):
        n = _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2), ((0.0, 0.2), (0.2, 0.2), (0.1, 0.0))):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2])

    add_quad((-ix, -iy, hz), (ix, -iy, hz), (ix, iy, hz), (-ix, iy, hz))
    add_quad((ix, -iy, -hz), (-ix, -iy, -hz), (-ix, iy, -hz), (ix, iy, -hz))
    add_quad((hx, -iy, iz), (hx, -iy, -iz), (hx, iy, -iz), (hx, iy, iz))
    add_quad((-hx, -iy, -iz), (-hx, -iy, iz), (-hx, iy, iz), (-hx, iy, -iz))
    add_quad((-ix, hy, iz), (ix, hy, iz), (ix, hy, -iz), (-ix, hy, -iz))
    add_quad((-ix, -hy, -iz), (ix, -hy, -iz), (ix, -hy, iz), (-ix, -hy, iz))

    add_quad((-ix, iy, hz), (ix, iy, hz), (ix, hy, iz), (-ix, hy, iz), 0.25)
    add_quad((ix, iy, -hz), (-ix, iy, -hz), (-ix, hy, -iz), (ix, hy, -iz), 0.25)
    add_quad((hx, iy, iz), (hx, iy, -iz), (ix, hy, -iz), (ix, hy, iz), 0.25)
    add_quad((-hx, iy, -iz), (-hx, iy, iz), (-ix, hy, iz), (-ix, hy, -iz), 0.25)
    add_quad((-ix, -hy, iz), (ix, -hy, iz), (ix, -iy, hz), (-ix, -iy, hz), 0.25)
    add_quad((ix, -hy, -iz), (-ix, -hy, -iz), (-ix, -iy, -hz), (ix, -iy, -hz), 0.25)
    add_quad((ix, -hy, iz), (ix, -hy, -iz), (hx, -iy, -iz), (hx, -iy, iz), 0.25)
    add_quad((-ix, -hy, -iz), (-ix, -hy, iz), (-hx, -iy, iz), (-hx, -iy, -iz), 0.25)
    add_quad((ix, -iy, hz), (hx, -iy, iz), (hx, iy, iz), (ix, iy, hz), 0.25)
    add_quad((hx, -iy, -iz), (ix, -iy, -hz), (ix, iy, -hz), (hx, iy, -iz), 0.25)
    add_quad((-ix, -iy, -hz), (-hx, -iy, -iz), (-hx, iy, -iz), (-ix, iy, -hz), 0.25)
    add_quad((-hx, -iy, iz), (-ix, -iy, hz), (-ix, iy, hz), (-hx, iy, iz), 0.25)

    add_tri((ix, iy, hz), (hx, iy, iz), (ix, hy, iz))
    add_tri((hx, iy, -iz), (ix, iy, -hz), (ix, hy, -iz))
    add_tri((-ix, iy, -hz), (-hx, iy, -iz), (-ix, hy, -iz))
    add_tri((-hx, iy, iz), (-ix, iy, hz), (-ix, hy, iz))
    add_tri((hx, -iy, iz), (ix, -iy, hz), (ix, -hy, iz))
    add_tri((ix, -iy, -hz), (hx, -iy, -iz), (ix, -hy, -iz))
    add_tri((-hx, -iy, -iz), (-ix, -iy, -hz), (-ix, -hy, -iz))
    add_tri((-ix, -iy, hz), (-hx, -iy, iz), (-ix, -hy, iz))

    return verts, norms, uvs, indices


def _build_cylinder_geometry(part: PartSpec):
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    hy = h * 0.5
    segs = max(6, part.segments)
    ts = part.top_scale
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    ring_b = []
    ring_t = []
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        ca, sa = math.cos(a), math.sin(a)
        ring_b.append((rx * ca, -hy, rz * sa))
        ring_t.append((rx * ts * ca, hy, rz * ts * sa))

    for i in range(segs):
        j = (i + 1) % segs
        p0, p1, p2, p3 = ring_b[i], ring_b[j], ring_t[j], ring_t[i]
        u0 = (i / segs) * s
        u1 = ((i + 1) / segs) * s
        a0 = 2.0 * math.pi * i / segs
        a1 = 2.0 * math.pi * j / segs
        n0 = _normalize(_mul_mat_vec(rm, (math.cos(a0), (1.0 - ts) * rx / max(h, 1e-4), math.sin(a0))))
        n1 = _normalize(_mul_mat_vec(rm, (math.cos(a1), (1.0 - ts) * rx / max(h, 1e-4), math.sin(a1))))
        base = len(verts)
        for p, wn, uv in ((p0, n0, (u0, s)), (p1, n1, (u1, s)), (p2, n1, (u1, 0.0)), (p3, n0, (u0, 0.0))):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    top_c = _add(part.center, _mul_mat_vec(rm, (0.0, hy, 0.0)))
    top_n = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))
    base = len(verts)
    verts.append(top_c)
    norms.append(top_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        verts.append(_add(part.center, _mul_mat_vec(rm, ring_t[i])))
        norms.append(top_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + j, base + 1 + i])

    bot_c = _add(part.center, _mul_mat_vec(rm, (0.0, -hy, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_c)
    norms.append(bot_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        verts.append(_add(part.center, _mul_mat_vec(rm, ring_b[i])))
        norms.append(bot_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _build_dome_geometry(part: PartSpec):
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    segs = max(8, part.segments)
    rings = 6
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    ring_pts = []
    for r in range(rings + 1):
        t = r / rings
        phi = t * (math.pi * 0.5)
        rad = math.cos(phi) if r < rings else 0.02
        y_loc = math.sin(phi) * h
        pts = []
        for i in range(segs):
            a = 2.0 * math.pi * i / segs
            pts.append((rx * rad * math.cos(a), y_loc, rz * rad * math.sin(a)))
        ring_pts.append((t, pts))

    for r in range(rings):
        t0, p_low = ring_pts[r]
        t1, p_hi = ring_pts[r + 1]
        for i in range(segs):
            j = (i + 1) % segs
            p0, p1, p2, p3 = p_low[i], p_low[j], p_hi[j], p_hi[i]
            fn = _normalize(_cross(_sub(p1, p0), _sub(p3, p0)))
            wn = _normalize(_mul_mat_vec(rm, fn))
            u0 = (i / segs) * s
            u1 = ((i + 1) / segs) * s
            v0 = (1.0 - t0) * s
            v1 = (1.0 - t1) * s
            base = len(verts)
            for p, uv in ((p0, (u0, v0)), (p1, (u1, v0)), (p2, (u1, v1)), (p3, (u0, v1))):
                verts.append(_add(part.center, _mul_mat_vec(rm, p)))
                norms.append(wn)
                uvs.append(uv)
            indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    bot_c = _add(part.center, _mul_mat_vec(rm, (0.0, 0.0, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_c)
    norms.append(bot_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        verts.append(_add(part.center, _mul_mat_vec(rm, ring_pts[0][1][i])))
        norms.append(bot_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _build_arch_span_geometry(part: PartSpec):
    rx, ry, depth = part.size[0], part.size[1], part.size[2]
    hz = depth * 0.5
    inner_ratio = part.extra[0] if len(part.extra) >= 1 else 0.68
    a_start = math.radians(part.extra[1] if len(part.extra) >= 2 else 0.0)
    a_end = math.radians(part.extra[2] if len(part.extra) >= 3 else 180.0)
    segs = max(4, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    def add_quad(p0, p1, p2, p3, uv_coords):
        n = _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2, p3), uv_coords):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    pts_out = []
    pts_in = []
    for i in range(segs + 1):
        t = i / segs
        a = a_start + (a_end - a_start) * t
        ca, sa = math.cos(a), math.sin(a)
        pts_out.append((rx * ca, ry * sa))
        pts_in.append((rx * inner_ratio * ca, ry * inner_ratio * sa))

    for i in range(segs):
        t0, t1 = (i / segs) * s, ((i + 1) / segs) * s
        o0, o1 = pts_out[i], pts_out[i + 1]
        i0, i1 = pts_in[i], pts_in[i + 1]
        add_quad(
            (i0[0], i0[1], hz), (o0[0], o0[1], hz), (o1[0], o1[1], hz), (i1[0], i1[1], hz),
            ((t0, s), (t0, 0.0), (t1, 0.0), (t1, s)),
        )
        add_quad(
            (o0[0], o0[1], -hz), (i0[0], i0[1], -hz), (i1[0], i1[1], -hz), (o1[0], o1[1], -hz),
            ((t0, 0.0), (t0, s), (t1, s), (t1, 0.0)),
        )
        add_quad(
            (o0[0], o0[1], hz), (o0[0], o0[1], -hz), (o1[0], o1[1], -hz), (o1[0], o1[1], hz),
            ((t0, s), (t0, 0.0), (t1, 0.0), (t1, s)),
        )
        add_quad(
            (i0[0], i0[1], -hz), (i0[0], i0[1], hz), (i1[0], i1[1], hz), (i1[0], i1[1], -hz),
            ((t0, 0.0), (t0, s), (t1, s), (t1, 0.0)),
        )

    add_quad(
        (pts_in[0][0], pts_in[0][1], -hz), (pts_out[0][0], pts_out[0][1], -hz),
        (pts_out[0][0], pts_out[0][1], hz), (pts_in[0][0], pts_in[0][1], hz),
        ((0.0, 0.0), (0.4, 0.0), (0.4, 0.4), (0.0, 0.4)),
    )
    add_quad(
        (pts_out[-1][0], pts_out[-1][1], -hz), (pts_in[-1][0], pts_in[-1][1], -hz),
        (pts_in[-1][0], pts_in[-1][1], hz), (pts_out[-1][0], pts_out[-1][1], hz),
        ((0.0, 0.0), (0.4, 0.0), (0.4, 0.4), (0.0, 0.4)),
    )
    return verts, norms, uvs, indices


def _build_rock_crag_geometry(part: PartSpec):
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    segs = max(7, part.segments)
    rings = 5
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    seed = part.seed
    verts, norms, uvs, indices = [], [], [], []

    ring_profiles = [
        (0.00, 1.00),
        (0.24, 0.94),
        (0.54, 0.78),
        (0.80, 0.50),
        (0.96, 0.22),
    ]
    ring_pts = []
    for r_idx, (yt, base_rad) in enumerate(ring_profiles):
        pts = []
        for i in range(segs):
            a = 2.0 * math.pi * i / segs
            jitter = 0.74 + 0.42 * _hash2(i, r_idx, seed * 31 + 17)
            y_jit = (0.05 * (_hash2(i + 13, r_idx, seed * 19 + 3) - 0.5)) if r_idx > 0 else 0.0
            rad = base_rad * jitter
            pts.append((rx * rad * math.cos(a), (yt + y_jit) * h, rz * rad * math.sin(a)))
        ring_pts.append((yt, pts))

    def add_quad(p0, p1, p2, p3, uv_coords):
        n = _normalize(_cross(_sub(p1, p0), _sub(p3, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2, p3), uv_coords):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    for r in range(rings - 1):
        t0, p_lo = ring_pts[r]
        t1, p_hi = ring_pts[r + 1]
        for i in range(segs):
            j = (i + 1) % segs
            u0, u1 = (i / segs) * s, ((i + 1) / segs) * s
            v0, v1 = (1.0 - t0) * s, (1.0 - t1) * s
            add_quad(p_lo[i], p_lo[j], p_hi[j], p_hi[i], ((u0, v0), (u1, v0), (u1, v1), (u0, v1)))

    apex = (
        rx * 0.08 * (_hash2(1, 9, seed) - 0.5),
        h * 1.03,
        rz * 0.08 * (_hash2(2, 9, seed) - 0.5),
    )
    top_ring = ring_pts[-1][1]
    for i in range(segs):
        j = (i + 1) % segs
        p0, p1, p2 = top_ring[i], top_ring[j], apex
        wn = _normalize(_mul_mat_vec(rm, _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))))
        base = len(verts)
        for p, uv in ((p0, (0.0, 0.25)), (p1, (0.25, 0.25)), (p2, (0.12, 0.0))):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2])

    bot_c = _add(part.center, _mul_mat_vec(rm, (0.0, 0.0, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_c)
    norms.append(bot_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        verts.append(_add(part.center, _mul_mat_vec(rm, ring_pts[0][1][i])))
        norms.append(bot_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _build_karst_spire_geometry(part: PartSpec):
    """Sheer Shanshu / Zhangjiajie columnar karst spire with steep striated facets & flat-ish terraced summit."""
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    segs = max(8, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    seed = part.seed
    verts, norms, uvs, indices = [], [], [], []

    # Sheer columnar profile: broad pedestal -> near-vertical waist -> slightly flared karst head -> terraced crown
    ring_profiles = [
        (0.00, 1.00),
        (0.18, 0.84),
        (0.45, 0.72),
        (0.72, 0.68),
        (0.88, 0.58),
        (0.97, 0.42),
    ]
    # Angular lobe profile shared vertically to produce sheer columnar striations
    ang_base = [0.76 + 0.40 * _hash2(i, 7, seed * 29 + 11) for i in range(segs)]
    ring_pts = []
    for r_idx, (yt, base_rad) in enumerate(ring_profiles):
        pts = []
        for i in range(segs):
            a = 2.0 * math.pi * i / segs
            micro = 0.90 + 0.20 * _hash2(i, r_idx, seed * 41 + 5)
            y_jit = (0.025 * (_hash2(i + 5, r_idx, seed * 17 + 3) - 0.5)) if r_idx > 0 else 0.0
            rad = base_rad * ang_base[i] * micro
            pts.append((rx * rad * math.cos(a), (yt + y_jit) * h, rz * rad * math.sin(a)))
        ring_pts.append((yt, pts))

    def add_quad(p0, p1, p2, p3, uv_coords):
        n = _normalize(_cross(_sub(p1, p0), _sub(p3, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2, p3), uv_coords):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    for r in range(len(ring_pts) - 1):
        t0, p_lo = ring_pts[r]
        t1, p_hi = ring_pts[r + 1]
        for i in range(segs):
            j = (i + 1) % segs
            u0, u1 = (i / segs) * s, ((i + 1) / segs) * s
            # Map v=0 at top, v=1 at bottom so ink_cliff_rock top_frost aligns cleanly with peak crown!
            v0, v1 = 1.0 - t0, 1.0 - t1
            add_quad(p_lo[i], p_lo[j], p_hi[j], p_hi[i], ((u0, v0), (u1, v0), (u1, v1), (u0, v1)))

    # Rugged summit plateau cap
    apex = (
        rx * 0.06 * (_hash2(3, 11, seed) - 0.5),
        h * 1.02,
        rz * 0.06 * (_hash2(4, 11, seed) - 0.5),
    )
    top_ring = ring_pts[-1][1]
    for i in range(segs):
        j = (i + 1) % segs
        p0, p1, p2 = top_ring[i], top_ring[j], apex
        wn = _normalize(_mul_mat_vec(rm, _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))))
        base = len(verts)
        for p, uv in ((p0, (0.0, 0.06)), (p1, (0.2, 0.06)), (p2, (0.1, 0.0))):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2])

    bot_c = _add(part.center, _mul_mat_vec(rm, (0.0, 0.0, 0.0)))
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    base = len(verts)
    verts.append(bot_c)
    norms.append(bot_n)
    uvs.append((0.5 * s, 0.5 * s))
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        verts.append(_add(part.center, _mul_mat_vec(rm, ring_pts[0][1][i])))
        norms.append(bot_n)
        uvs.append(((0.5 + 0.5 * math.cos(a)) * s, (0.5 + 0.5 * math.sin(a)) * s))
    for i in range(segs):
        j = (i + 1) % segs
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _build_arc_wall_geometry(part: PartSpec):
    """Curved solid arc wall / dike in XZ plane spanning Y in [center.y, center.y + height].
    size  = (r_in, height, r_out)
    extra = (half_arc_deg, z_offset) — arc curves symmetrically around +Z: x = r*sin(a), z = r*cos(a) + z_offset.
    """
    r_in, height, r_out = part.size[0], part.size[1], part.size[2]
    half_arc = math.radians(part.extra[0] if len(part.extra) >= 1 else 52.0)
    z_off = part.extra[1] if len(part.extra) >= 2 else 0.0
    segs = max(8, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    def add_quad(p0, p1, p2, p3, uv_coords):
        n = _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2, p3), uv_coords):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    pts_in = []
    pts_out = []
    for i in range(segs + 1):
        t = i / segs
        a = -half_arc + (2.0 * half_arc) * t
        sa, ca = math.sin(a), math.cos(a)
        pts_in.append((r_in * sa, r_in * ca + z_off))
        pts_out.append((r_out * sa, r_out * ca + z_off))

    for i in range(segs):
        u0 = (i / segs) * s
        u1 = ((i + 1) / segs) * s
        in0, in1 = pts_in[i], pts_in[i + 1]
        out0, out1 = pts_out[i], pts_out[i + 1]
        # Outer radial wall (normal pointing outward +R)
        add_quad(
            (out0[0], 0.0, out0[1]), (out1[0], 0.0, out1[1]),
            (out1[0], height, out1[1]), (out0[0], height, out0[1]),
            ((u0, s), (u1, s), (u1, 0.0), (u0, 0.0)),
        )
        # Inner radial wall (normal pointing inward -R)
        add_quad(
            (in1[0], 0.0, in1[1]), (in0[0], 0.0, in0[1]),
            (in0[0], height, in0[1]), (in1[0], height, in1[1]),
            ((u1, s), (u0, s), (u0, 0.0), (u1, 0.0)),
        )
        # Top cap (+Y normal)
        add_quad(
            (out0[0], height, out0[1]), (out1[0], height, out1[1]),
            (in1[0], height, in1[1]), (in0[0], height, in0[1]),
            ((u0, 0.0), (u1, 0.0), (u1, 0.5 * s), (u0, 0.5 * s)),
        )
        # Bottom cap (-Y normal)
        add_quad(
            (in0[0], 0.0, in0[1]), (in1[0], 0.0, in1[1]),
            (out1[0], 0.0, out1[1]), (out0[0], 0.0, out0[1]),
            ((u0, 0.0), (u1, 0.0), (u1, 0.5 * s), (u0, 0.5 * s)),
        )

    # End caps at -half_arc and +half_arc
    add_quad(
        (pts_in[0][0], 0.0, pts_in[0][1]), (pts_out[0][0], 0.0, pts_out[0][1]),
        (pts_out[0][0], height, pts_out[0][1]), (pts_in[0][0], height, pts_in[0][1]),
        ((0.0, s), (0.4, s), (0.4, 0.0), (0.0, 0.0)),
    )
    add_quad(
        (pts_out[-1][0], 0.0, pts_out[-1][1]), (pts_in[-1][0], 0.0, pts_in[-1][1]),
        (pts_in[-1][0], height, pts_in[-1][1]), (pts_out[-1][0], height, pts_out[-1][1]),
        ((0.0, s), (0.4, s), (0.4, 0.0), (0.0, 0.0)),
    )
    return verts, norms, uvs, indices


def _build_flat_arc_water_geometry(part: PartSpec):
    """Uniformly subdivided strictly flat crescent water surface at Y = center.y (CCW from +Y).
    size  = (r_in, 0.0, r_out)
    extra = (half_arc_deg, z_offset, radial_segs)
    """
    r_in, r_out = part.size[0], part.size[2]
    half_arc = math.radians(part.extra[0] if len(part.extra) >= 1 else 51.8)
    z_off = part.extra[1] if len(part.extra) >= 2 else 0.0
    n_rad = int(part.extra[2]) if len(part.extra) >= 3 else 12
    n_ang = max(12, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    wn = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))

    verts, norms, uvs, indices = [], [], [], []
    for ir in range(n_rad + 1):
        fr = ir / n_rad
        r = r_in + (r_out - r_in) * fr
        for ia in range(n_ang + 1):
            fa = ia / n_ang
            a = -half_arc + (2.0 * half_arc) * fa
            x = r * math.sin(a)
            z = r * math.cos(a) + z_off
            verts.append(_add(part.center, _mul_mat_vec(rm, (x, 0.0, z))))
            norms.append(wn)
            uvs.append((fa * s, fr * s))

    stride = n_ang + 1
    for ir in range(n_rad):
        for ia in range(n_ang):
            # As angle increases from -half_arc to +half_arc, x increases; as r increases, z increases.
            # Check cross((p_r1 - p_r0), (p_a1 - p_a0)): (0,0,+dr) x (+r*da,0,0) = (0, +r*da*dr, 0) -> +Y!
            i00 = ir * stride + ia
            i01 = i00 + 1
            i10 = i00 + stride
            i11 = i10 + 1
            indices.extend([i00, i10, i11, i00, i11, i01])

    return verts, norms, uvs, indices


def _build_pagoda_roof_geometry(part: PartSpec):
    """Sweeping upturned Oriental flying-eave roof (飞檐翘角) with concave slope & flared corners.
    size  = (half_width_x, height_y, half_depth_z)
    extra = (top_ratio, eave_lift, thickness) defaulting to (0.18, 0.24, 0.14).
    """
    hx, h, hz = part.size[0], part.size[1], part.size[2]
    top_ratio = part.extra[0] if len(part.extra) >= 1 else 0.18
    eave_lift = part.extra[1] if len(part.extra) >= 2 else 0.24
    thickness = part.extra[2] if len(part.extra) >= 3 else 0.14
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    n_ring = 5
    n_side = 4
    verts, norms, uvs, indices = [], [], [], []

    def add_quad(p0, p1, p2, p3, uv_coords):
        n = _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))
        wn = _normalize(_mul_mat_vec(rm, n))
        base = len(verts)
        for p, uv in zip((p0, p1, p2, p3), uv_coords):
            verts.append(_add(part.center, _mul_mat_vec(rm, p)))
            norms.append(wn)
            uvs.append(uv)
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    def ring_loop(t_height: float, y_shift: float):
        # t_height: 0 at outer eaves, 1 at top ridge
        # Concave Chinese roof profile: steep near top, sweeping out gently at eaves
        scale = top_ratio + (1.0 - top_ratio) * ((1.0 - t_height) ** 0.82)
        base_y = h * (t_height ** 1.38) + y_shift
        flare = ((1.0 - t_height) ** 2.4) * eave_lift
        pts = []
        # 4 sides around perimeter in CCW order viewed from +Y: (+Z->+X->-Z->-X? Wait: check!)
        # Viewed from +Y (looking down -Y): (-x, +z) -> (+x, +z) -> (+x, -z) -> (-x, -z) is CCW!
        corners = [(-1.0, 1.0), (1.0, 1.0), (1.0, -1.0), (-1.0, -1.0)]
        for side in range(4):
            c0 = corners[side]
            c1 = corners[(side + 1) % 4]
            for k in range(n_side):
                f = k / n_side
                px = c0[0] + (c1[0] - c0[0]) * f
                pz = c0[1] + (c1[1] - c0[1]) * f
                # Corner upturned flare peaks where both |px| and |pz| approach 1.0
                corner_w = (abs(px) * abs(pz)) ** 2.6
                # Subtle outer corner radial sweep outward
                sweep = 1.0 + 0.14 * corner_w * ((1.0 - t_height) ** 2.0)
                pts.append((px * hx * scale * sweep, base_y + flare * corner_w, pz * hz * scale * sweep))
        return pts

    top_rings = [ring_loop(r / n_ring, 0.0) for r in range(n_ring + 1)]
    bot_rings = [ring_loop(r / n_ring, -thickness) for r in range(n_ring + 1)]
    total_pts = 4 * n_side

    for r in range(n_ring):
        v0 = (1.0 - r / n_ring) * s
        v1 = (1.0 - (r + 1) / n_ring) * s
        for i in range(total_pts):
            j = (i + 1) % total_pts
            u0 = (i / total_pts) * s * 4.0
            u1 = ((i + 1) / total_pts) * s * 4.0
            # Upper roof surface (outward + upward normal)
            add_quad(
                top_rings[r][i], top_rings[r][j], top_rings[r + 1][j], top_rings[r + 1][i],
                ((u0, v0), (u1, v0), (u1, v1), (u0, v1)),
            )
            # Underside soffit (downward normal)
            add_quad(
                bot_rings[r][j], bot_rings[r][i], bot_rings[r + 1][i], bot_rings[r + 1][j],
                ((u1, v0), (u0, v0), (u0, v1), (u1, v1)),
            )

    # Outer eave fascia rim connecting top_rings[0] to bot_rings[0]
    for i in range(total_pts):
        j = (i + 1) % total_pts
        add_quad(
            bot_rings[0][i], bot_rings[0][j], top_rings[0][j], top_rings[0][i],
            ((0.0, 0.3), (0.5, 0.3), (0.5, 0.0), (0.0, 0.0)),
        )

    # Top ridge cap closing top_rings[-1]
    ridge = top_rings[-1]
    top_c = _add(part.center, _mul_mat_vec(rm, (0.0, h, 0.0)))
    top_n = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))
    base = len(verts)
    verts.append(top_c)
    norms.append(top_n)
    uvs.append((0.5, 0.5))
    for i in range(total_pts):
        verts.append(_add(part.center, _mul_mat_vec(rm, ridge[i])))
        norms.append(top_n)
        uvs.append((0.5 + 0.4 * math.cos(2.0 * math.pi * i / total_pts), 0.5 + 0.4 * math.sin(2.0 * math.pi * i / total_pts)))
    for i in range(total_pts):
        j = (i + 1) % total_pts
        indices.extend([base, base + 1 + i, base + 1 + j])

    return verts, norms, uvs, indices


def _build_torus_ring_geometry(part: PartSpec):
    """Smooth circular torus ring in XY plane (for gilded armillary orbital rings & waterwheel rims).
    size = (major_radius, tube_radius_radial, tube_radius_axial)
    """
    R, tr_r, tr_z = part.size[0], part.size[1], part.size[2]
    n_u = max(16, part.segments)
    n_v = 8
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    grid_p = []
    grid_n = []
    for iu in range(n_u):
        theta = 2.0 * math.pi * iu / n_u
        ct, st = math.cos(theta), math.sin(theta)
        row_p = []
        row_n = []
        for iv in range(n_v):
            phi = 2.0 * math.pi * iv / n_v
            cp, sp = math.cos(phi), math.sin(phi)
            rr = R + tr_r * cp
            px, py, pz = rr * ct, rr * st, tr_z * sp
            nx, ny, nz = cp * ct / max(tr_r, 1e-4), cp * st / max(tr_r, 1e-4), sp / max(tr_z, 1e-4)
            row_p.append((px, py, pz))
            row_n.append(_normalize(_mul_mat_vec(rm, _normalize((nx, ny, nz)))))
        grid_p.append(row_p)
        grid_n.append(row_n)

    for iu in range(n_u):
        iu1 = (iu + 1) % n_u
        u0, u1 = (iu / n_u) * s * 4.0, ((iu + 1) / n_u) * s * 4.0
        for iv in range(n_v):
            iv1 = (iv + 1) % n_v
            v0, v1 = (iv / n_v) * s, ((iv + 1) / n_v) * s
            p00, p10 = grid_p[iu][iv], grid_p[iu1][iv]
            p11, p01 = grid_p[iu1][iv1], grid_p[iu][iv1]
            n00, n10 = grid_n[iu][iv], grid_n[iu1][iv]
            n11, n01 = grid_n[iu1][iv1], grid_n[iu][iv1]
            base = len(verts)
            for p, n, uv in (
                (p00, n00, (u0, v0)),
                (p10, n10, (u1, v0)),
                (p11, n11, (u1, v1)),
                (p01, n01, (u0, v1)),
            ):
                verts.append(_add(part.center, _mul_mat_vec(rm, p)))
                norms.append(n)
                uvs.append(uv)
            indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    return verts, norms, uvs, indices


def _build_cloud_bank_geometry(part: PartSpec):
    """Broad softly undulating sculpted cloud-sea ribbon slab in XZ plane (min Y at center.y)."""
    wx, hy, wz = part.size[0], part.size[1], part.size[2]
    nx = max(10, part.segments)
    nz = max(6, part.segments // 2)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    seed = part.seed

    top_grid = []
    for iz in range(nz + 1):
        fz = iz / nz
        z = (fz - 0.5) * wz
        ez = math.sin(fz * math.pi)
        row = []
        for ix in range(nx + 1):
            fx = ix / nx
            x = (fx - 0.5) * wx
            ex = math.sin(fx * math.pi)
            envelope = (ex * ez) ** 0.72
            billow = (
                0.52
                + 0.24 * math.sin((fx * 2.5 + seed * 0.4) * 2.0 * math.pi) * math.cos((fz * 1.5 - seed * 0.2) * 2.0 * math.pi)
                + 0.16 * math.cos((fx * 4.0 - fz * 2.0 + seed * 0.9) * math.pi)
            )
            y = hy * envelope * _clamp01(billow)
            row.append((x, y, z))
        top_grid.append(row)

    top_norms = []
    for iz in range(nz + 1):
        row_n = []
        for ix in range(nx + 1):
            xm = top_grid[iz][max(0, ix - 1)]
            xp = top_grid[iz][min(nx, ix + 1)]
            zm = top_grid[max(0, iz - 1)][ix]
            zp = top_grid[min(nz, iz + 1)][ix]
            n_loc = _normalize(_cross(_sub(zp, zm), _sub(xp, xm)))
            row_n.append(_normalize(_mul_mat_vec(rm, n_loc)))
        top_norms.append(row_n)

    verts, norms, uvs, indices = [], [], [], []
    # Top billowing sheet
    for iz in range(nz + 1):
        fz = iz / nz
        for ix in range(nx + 1):
            fx = ix / nx
            verts.append(_add(part.center, _mul_mat_vec(rm, top_grid[iz][ix])))
            norms.append(top_norms[iz][ix])
            uvs.append((fx * s, fz * s))

    stride = nx + 1
    for iz in range(nz):
        for ix in range(nx):
            i00 = iz * stride + ix
            i10 = i00 + 1
            i01 = i00 + stride
            i11 = i01 + 1
            indices.extend([i00, i01, i11, i00, i11, i10])

    # Flat bottom cap at Y = 0 so silhouette is watertight from lower camera angles
    bot_offset = len(verts)
    bot_n = _normalize(_mul_mat_vec(rm, (0.0, -1.0, 0.0)))
    for iz in range(nz + 1):
        fz = iz / nz
        z = (fz - 0.5) * wz
        for ix in range(nx + 1):
            fx = ix / nx
            x = (fx - 0.5) * wx
            verts.append(_add(part.center, _mul_mat_vec(rm, (x, 0.0, z))))
            norms.append(bot_n)
            uvs.append((fx * s, fz * s))

    for iz in range(nz):
        for ix in range(nx):
            i00 = bot_offset + iz * stride + ix
            i10 = i00 + 1
            i01 = i00 + stride
            i11 = i01 + 1
            indices.extend([i00, i11, i01, i00, i10, i11])

    return verts, norms, uvs, indices


def _compute_tangents(verts: list, norms: list, uvs: list, indices: list) -> list:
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
    if part.kind == "dome":
        return _build_dome_geometry(part)
    if part.kind == "arch_span":
        return _build_arch_span_geometry(part)
    if part.kind == "rock_crag":
        return _build_rock_crag_geometry(part)
    if part.kind == "karst_spire":
        return _build_karst_spire_geometry(part)
    if part.kind == "arc_wall":
        return _build_arc_wall_geometry(part)
    if part.kind == "flat_arc_water":
        return _build_flat_arc_water_geometry(part)
    if part.kind == "pagoda_roof":
        return _build_pagoda_roof_geometry(part)
    if part.kind == "torus_ring":
        return _build_torus_ring_geometry(part)
    if part.kind == "cloud_bank":
        return _build_cloud_bank_geometry(part)
    return _build_cylinder_geometry(part)


def _collect_and_ground_buckets(materials: list, parts: list):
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
# glTF 2.0 (.glb) Dual Exporters (Standalone pure Python & Blender headless)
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
        "magFilter": 9729,
        "minFilter": 9987,
        "wrapS": 10497,
        "wrapT": 10497,
    }]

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
        bv, bn, buv, bi = buckets[m.name]
        if not bi:
            continue
        bt = _compute_tangents(bv, bn, buv, bi)
        total_verts += len(bv)
        total_tris += len(bi) // 3
        for p in bv:
            all_min_y = min(all_min_y, p[1])
            all_max_y = max(all_max_y, p[1])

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
        idx_acc = len(accessors)
        accessors.append({"bufferView": idx_bv, "componentType": 5125, "count": len(bi), "type": "SCALAR"})

        primitives.append({
            "attributes": {"POSITION": pos_acc, "NORMAL": norm_acc, "TEXCOORD_0": uv_acc, "TANGENT": tan_acc},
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
            "normalTexture": {"index": nm_tex, "scale": m.normal_scale},
        }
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_yan_shanshu_backdrop_assets.py"},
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
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for col in (bpy.data.meshes, bpy.data.materials, bpy.data.images):
        for item in list(col):
            if item.users == 0:
                col.remove(item)

    buckets = _collect_and_ground_buckets(materials, parts)
    tmp_dir = tempfile.mkdtemp(prefix="td_yan_shanshu_")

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
        export_tangents=True,
        export_normals=True,
        export_texcoords=True,
        export_materials="EXPORT",
    )
    return total_verts, total_tris, img_count, all_min_y, all_max_y


def export_glb(path: str, materials: list, parts: list):
    if HAS_BPY:
        return _export_glb_blender(path, materials, parts)
    return _export_glb_standalone(path, materials, parts)


# ---------------------------------------------------------------------------
# Material Factory Helpers (Yan Shanshu Ink-White / Vermilion / Matte Gold)
# ---------------------------------------------------------------------------

def _mat_ink_stone(name="ink_stone", base=(0.18, 0.20, 0.23), seed=1):
    return MatSpec(name, base, metallic=0.04, roughness=0.74, surface="ink_slate_stone", normal_scale=1.12, seed=seed)


def _mat_xuan_jade(name="xuan_stone", base=(0.78, 0.80, 0.82), seed=2):
    return MatSpec(name, base, metallic=0.03, roughness=0.58, surface="xuan_stone_jade", normal_scale=0.92, seed=seed)


def _mat_black_timber(name="black_timber", base=(0.13, 0.12, 0.13), seed=3):
    return MatSpec(name, base, metallic=0.05, roughness=0.54, surface="black_lacquer_timber", normal_scale=1.08, seed=seed)


def _mat_vermilion(name="vermilion_lacquer", base=(0.64, 0.11, 0.08), seed=4):
    return MatSpec(name, base, metallic=0.06, roughness=0.40, surface="vermilion_lacquer", normal_scale=0.95, seed=seed)


def _mat_roof_tile(name="roof_tile", base=(0.14, 0.16, 0.19), seed=5):
    return MatSpec(name, base, metallic=0.08, roughness=0.48, surface="ink_roof_tile", normal_scale=1.20, seed=seed)


def _mat_gilded(name="matte_gilded", base=(0.76, 0.61, 0.30), seed=6):
    return MatSpec(name, base, metallic=0.86, roughness=0.36, surface="matte_gilded_bronze", normal_scale=1.00, seed=seed)


def _mat_dark_bronze(name="dark_bronze", base=(0.20, 0.19, 0.18), seed=7):
    return MatSpec(name, base, metallic=0.82, roughness=0.42, surface="matte_gilded_bronze", normal_scale=1.05, seed=seed)


def _mat_lantern(name="vermilion_lantern", color=(1.00, 0.24, 0.11), strength=4.2, seed=8):
    return MatSpec(name, (0.94, 0.34, 0.22), metallic=0.04, roughness=0.36,
                   emission=color, emission_strength=strength, surface="vermilion_lantern", normal_scale=0.88, seed=seed)


def _mat_gilded_glow(name="gilded_rune_glow", color=(1.00, 0.76, 0.32), strength=3.6, seed=9):
    return MatSpec(name, (0.86, 0.68, 0.34), metallic=0.72, roughness=0.30,
                   emission=color, emission_strength=strength, surface="gilded_rune_glow", normal_scale=0.95, seed=seed)


def _mat_window(name="pavilion_window", color=(1.00, 0.42, 0.18), strength=3.2, seed=10):
    return MatSpec(name, (0.82, 0.56, 0.38), metallic=0.06, roughness=0.40,
                   emission=color, emission_strength=strength, surface="pavilion_window", normal_scale=1.00, seed=seed)


def _mat_ink_foliage(name="ink_foliage", base=(0.09, 0.15, 0.13), seed=11):
    return MatSpec(name, base, metallic=0.02, roughness=0.78, surface="ink_bamboo_pine", normal_scale=1.15, seed=seed)


def _mat_karst_cliff(name="karst_cliff", base=(0.15, 0.17, 0.20), seed=12):
    return MatSpec(name, base, metallic=0.03, roughness=0.80, surface="ink_cliff_rock", normal_scale=1.22, seed=seed)


def _mat_cloud_sea(name="cloud_sea", base=(0.82, 0.85, 0.89), strength=0.32, seed=13):
    return MatSpec(name, base, metallic=0.0, roughness=0.88,
                   emission=(0.76, 0.82, 0.90), emission_strength=strength, surface="cloud_sea_silk", normal_scale=0.55, seed=seed)


def _mat_terrace_water(name="terrace_water", base=(0.020, 0.034, 0.040), seed=14):
    return MatSpec(name, base, metallic=0.02, roughness=0.06, surface="terrace_mirror_water", normal_scale=0.40, seed=seed)


def _mat_ritual_scroll(name="ritual_ink_scroll", color=(1.00, 0.95, 0.88), strength=1.55, seed=15):
    return MatSpec(name, (0.98, 0.98, 0.98), metallic=0.06, roughness=0.52,
                   emission=color, emission_strength=strength, surface="ritual_ink_scroll", normal_scale=0.72, seed=seed)


# ---------------------------------------------------------------------------
# 14 Modular Yan Shanshu x Dahuang x Endfield 'Shi' Backdrop Asset Definitions
# ---------------------------------------------------------------------------

def build_cliff_plank_support():
    """Near ring #1: Shanshu blue-ink stone plank deck + plunging black-lacquer mortise trestle brackets (2.0 wide)."""
    mats = [
        _mat_ink_stone("plank_stone", (0.18, 0.20, 0.23), seed=101),
        _mat_black_timber("plank_timber", (0.12, 0.11, 0.12), seed=102),
        _mat_xuan_jade("plank_coping", (0.76, 0.78, 0.81), seed=103),
        _mat_gilded("plank_gilded", (0.76, 0.61, 0.30), seed=104),
    ]
    parts = [
        # Upper stone masonry retaining apron & Xuan-white carved curb (top at Y = 2.68)
        PartSpec("bevel_box", (0.0, 2.40, 0.0), (2.02, 0.44, 0.62), "plank_stone", bevel=0.10, uv_scale=1.0),
        PartSpec("bevel_box", (0.0, 2.63, 0.02), (2.06, 0.10, 0.68), "plank_coping", bevel=0.18, uv_scale=1.0),
        # Longitudinal black-lacquer tie-beams beneath stone deck
        PartSpec("bevel_box", (0.0, 2.08, 0.18), (2.04, 0.18, 0.20), "plank_timber", bevel=0.12),
        PartSpec("bevel_box", (0.0, 2.08, -0.18), (2.04, 0.18, 0.20), "plank_timber", bevel=0.12),
        # Twin vertical mortise-and-tenon cliff stilts plunging down into cloud abyss (Y = 0..2.18)
        PartSpec("bevel_box", (-0.68, 1.09, 0.18), (0.20, 2.18, 0.20), "plank_timber", bevel=0.12),
        PartSpec("bevel_box", (0.68, 1.09, 0.18), (0.20, 2.18, 0.20), "plank_timber", bevel=0.12),
        # Angled diagonal cliff struts bracing outward (+Z / cliff face) back into lower rock anchor
        PartSpec("bevel_box", (-0.68, 1.18, -0.22), (0.16, 2.08, 0.16), "plank_timber", rotation=(0.42, 0.0, 0.0), bevel=0.12),
        PartSpec("bevel_box", (0.68, 1.18, -0.22), (0.16, 2.08, 0.16), "plank_timber", rotation=(0.42, 0.0, 0.0), bevel=0.12),
        # Cross mortise tie-beams & X-brace between stilts
        PartSpec("bevel_box", (0.0, 1.32, 0.18), (1.68, 0.14, 0.16), "plank_timber", bevel=0.14),
        PartSpec("bevel_box", (0.0, 0.56, 0.18), (1.68, 0.14, 0.16), "plank_timber", bevel=0.14),
        PartSpec("bevel_box", (0.0, 0.94, 0.18), (1.56, 0.10, 0.12), "plank_timber", rotation=(0.0, 0.0, 0.44), bevel=0.12),
        PartSpec("bevel_box", (0.0, 0.94, 0.18), (1.56, 0.10, 0.12), "plank_timber", rotation=(0.0, 0.0, -0.44), bevel=0.12),
        # Matte gilded bronze mortise bracket collars & joint caps
        PartSpec("bevel_box", (-0.68, 2.08, 0.20), (0.25, 0.22, 0.24), "plank_gilded", bevel=0.16),
        PartSpec("bevel_box", (0.68, 2.08, 0.20), (0.25, 0.22, 0.24), "plank_gilded", bevel=0.16),
        PartSpec("bevel_box", (-0.68, 1.32, 0.20), (0.24, 0.18, 0.22), "plank_gilded", bevel=0.16),
        PartSpec("bevel_box", (0.68, 1.32, 0.20), (0.24, 0.18, 0.22), "plank_gilded", bevel=0.16),
    ]
    return mats, parts


def build_vermilion_railing_lantern():
    """Near ring #2: Black-lacquer & vermilion carved wooden railing segment + overhanging cinnabar paper lantern."""
    mats = [
        _mat_black_timber("rail_black", (0.12, 0.11, 0.12), seed=111),
        _mat_vermilion("rail_vermilion", (0.66, 0.11, 0.08), seed=112),
        _mat_xuan_jade("rail_plinth", (0.78, 0.80, 0.82), seed=113),
        _mat_gilded("rail_gilded", (0.76, 0.61, 0.30), seed=114),
        _mat_lantern("rail_lantern", (1.00, 0.22, 0.10), 4.6, seed=115),
    ]
    parts = [
        # Low Xuan-white & ink-stone sill plinth
        PartSpec("bevel_box", (0.0, 0.09, 0.0), (2.02, 0.18, 0.28), "rail_plinth", bevel=0.14),
        # Left carved balustrade post & Right tall overhanging lantern column
        PartSpec("bevel_box", (-0.88, 0.56, 0.0), (0.16, 0.86, 0.16), "rail_black", bevel=0.12),
        PartSpec("bevel_box", (-0.88, 1.02, 0.0), (0.20, 0.10, 0.20), "rail_gilded", bevel=0.18),
        PartSpec("bevel_box", (0.88, 1.24, 0.0), (0.18, 2.22, 0.18), "rail_vermilion", bevel=0.12),
        PartSpec("bevel_box", (0.88, 0.24, 0.0), (0.24, 0.22, 0.24), "rail_plinth", bevel=0.14),
        PartSpec("bevel_box", (0.88, 2.38, 0.0), (0.24, 0.10, 0.24), "rail_gilded", bevel=0.18),
        # Upper & lower carved horizontal rails + vermilion geometric fretwork spindles
        PartSpec("bevel_box", (0.0, 0.86, 0.0), (1.76, 0.09, 0.11), "rail_vermilion", bevel=0.14),
        PartSpec("bevel_box", (0.0, 0.34, 0.0), (1.76, 0.08, 0.10), "rail_black", bevel=0.14),
        PartSpec("bevel_box", (-0.44, 0.60, 0.0), (0.07, 0.48, 0.07), "rail_black", bevel=0.12),
        PartSpec("bevel_box", (0.0, 0.60, 0.0), (0.07, 0.48, 0.07), "rail_black", bevel=0.12),
        PartSpec("bevel_box", (0.44, 0.60, 0.0), (0.07, 0.48, 0.07), "rail_black", bevel=0.12),
        PartSpec("bevel_box", (-0.22, 0.60, 0.0), (0.36, 0.06, 0.06), "rail_vermilion", bevel=0.12),
        PartSpec("bevel_box", (0.22, 0.60, 0.0), (0.36, 0.06, 0.06), "rail_vermilion", bevel=0.12),
        # Cantilevered upturned eave bracket arm projecting toward +Z from right column
        PartSpec("bevel_box", (0.88, 2.24, 0.28), (0.12, 0.11, 0.72), "rail_black", bevel=0.14),
        PartSpec("bevel_box", (0.88, 2.02, 0.18), (0.08, 0.40, 0.08), "rail_black", rotation=(0.68, 0.0, 0.0), bevel=0.12),
        PartSpec("pagoda_roof", (0.88, 2.30, 0.12), (0.34, 0.24, 0.48), "rail_black", extra=(0.24, 0.10, 0.06)),
        # Suspended deep-vermilion ceremonial lantern with gilded caps & tassel
        PartSpec("cylinder", (0.88, 2.12, 0.56), (0.022, 0.18, 0.022), "rail_gilded", segments=6),
        PartSpec("cylinder", (0.88, 1.84, 0.56), (0.16, 0.40, 0.16), "rail_lantern", segments=10),
        PartSpec("cylinder", (0.88, 2.05, 0.56), (0.18, 0.06, 0.18), "rail_gilded", top_scale=0.65, segments=10),
        PartSpec("cylinder", (0.88, 1.62, 0.56), (0.16, 0.06, 0.16), "rail_gilded", top_scale=0.80, segments=10),
        PartSpec("cylinder", (0.88, 1.46, 0.56), (0.032, 0.26, 0.032), "rail_vermilion", top_scale=0.5, segments=6),
    ]
    return mats, parts


def build_ink_bamboo_pine_cluster():
    """Near ring #3: Calligraphic ink-wash bamboo cluster & cliff-clinging welcoming black pine on ink-slate crag."""
    mats = [
        _mat_karst_cliff("pine_rock", (0.16, 0.18, 0.21), seed=121),
        _mat_black_timber("pine_trunk", (0.12, 0.11, 0.11), seed=122),
        _mat_ink_foliage("pine_needles", (0.08, 0.14, 0.12), seed=123),
        _mat_xuan_jade("pine_jade_accent", (0.74, 0.77, 0.80), seed=124),
    ]
    parts = [
        # Rooted ink-slate cliff crags with Xuan-white weathered stone ledge
        PartSpec("rock_crag", (-0.18, 0.0, 0.06), (0.86, 0.88, 0.74), "pine_rock", segments=9, seed=1211),
        PartSpec("rock_crag", (0.56, 0.0, -0.18), (0.58, 0.62, 0.52), "pine_rock", segments=8, seed=1212),
        PartSpec("bevel_box", (-0.08, 0.56, 0.34), (0.52, 0.16, 0.32), "pine_jade_accent", rotation=(0.08, 0.25, -0.10), bevel=0.20),
        # Gnarly cliff-clinging welcoming black pine leaning gracefully outward
        PartSpec("cylinder", (-0.20, 1.10, 0.06), (0.11, 0.92, 0.11), "pine_trunk", rotation=(0.18, 0.0, -0.34), top_scale=0.76, segments=8),
        PartSpec("cylinder", (0.06, 1.82, 0.18), (0.085, 0.98, 0.085), "pine_trunk", rotation=(0.24, 0.0, -0.58), top_scale=0.68, segments=8),
        PartSpec("cylinder", (-0.34, 1.72, -0.02), (0.065, 0.74, 0.065), "pine_trunk", rotation=(-0.12, 0.0, 0.42), top_scale=0.62, segments=8),
        # Flat layered cloud-shaped ink-pine foliage pads (distinct calligraphic tiers)
        PartSpec("dome", (0.54, 2.02, 0.36), (0.74, 0.26, 0.56), "pine_needles", segments=10),
        PartSpec("dome", (0.92, 1.94, 0.46), (0.52, 0.20, 0.42), "pine_needles", segments=10),
        PartSpec("dome", (-0.04, 2.26, 0.16), (0.68, 0.28, 0.54), "pine_needles", segments=10),
        PartSpec("dome", (-0.54, 1.98, -0.08), (0.56, 0.24, 0.46), "pine_needles", segments=10),
        # Slender jointed ink-bamboo culms rising behind the pine
        PartSpec("cylinder", (-0.58, 1.66, -0.30), (0.036, 2.45, 0.036), "pine_needles", rotation=(-0.06, 0.0, 0.08), top_scale=0.65, segments=7),
        PartSpec("cylinder", (-0.42, 1.84, -0.40), (0.038, 2.86, 0.038), "pine_needles", rotation=(-0.08, 0.0, -0.05), top_scale=0.60, segments=7),
        PartSpec("cylinder", (-0.72, 1.48, -0.22), (0.030, 2.05, 0.030), "pine_needles", rotation=(0.05, 0.0, 0.14), top_scale=0.65, segments=7),
        # Bamboo leaf fan sprays (slim tilted blades)
        PartSpec("bevel_box", (-0.64, 2.76, -0.36), (0.64, 0.06, 0.42), "pine_needles", rotation=(0.24, 0.32, -0.18), bevel=0.25),
        PartSpec("bevel_box", (-0.36, 3.12, -0.46), (0.72, 0.06, 0.46), "pine_needles", rotation=(-0.18, -0.28, 0.20), bevel=0.25),
        PartSpec("bevel_box", (-0.82, 2.38, -0.18), (0.56, 0.06, 0.38), "pine_needles", rotation=(0.16, 0.55, 0.22), bevel=0.25),
    ]
    return mats, parts


def build_ritual_bronze_censer():
    """Near ring #4: Ancient ritual dark-bronze tripod incense censer / stone shrine lantern with warm-gold ember core."""
    mats = [
        _mat_xuan_jade("censer_base", (0.76, 0.78, 0.81), seed=131),
        _mat_ink_stone("censer_plinth", (0.18, 0.20, 0.23), seed=132),
        _mat_dark_bronze("censer_bronze", (0.20, 0.19, 0.18), seed=133),
        _mat_gilded("censer_gilded", (0.78, 0.62, 0.30), seed=134),
        _mat_gilded_glow("censer_ember", (1.00, 0.68, 0.24), 4.4, seed=135),
    ]
    parts = [
        # Stepped ink-stone & Xuan-white octagonal ceremonial altar pedestal
        PartSpec("cylinder", (0.0, 0.14, 0.0), (0.74, 0.28, 0.74), "censer_plinth", top_scale=0.92, segments=8),
        PartSpec("cylinder", (0.0, 0.36, 0.0), (0.62, 0.18, 0.62), "censer_base", top_scale=0.94, segments=8),
        PartSpec("cylinder", (0.0, 0.52, 0.0), (0.52, 0.14, 0.52), "censer_plinth", segments=8),
        # Three bronze tripod cauldron legs (鼎足)
        PartSpec("cylinder", (0.0, 0.78, 0.30), (0.075, 0.42, 0.075), "censer_bronze", rotation=(0.14, 0.0, 0.0), top_scale=0.80, segments=8),
        PartSpec("cylinder", (-0.26, 0.78, -0.15), (0.075, 0.42, 0.075), "censer_bronze", rotation=(-0.08, 0.0, -0.12), top_scale=0.80, segments=8),
        PartSpec("cylinder", (0.26, 0.78, -0.15), (0.075, 0.42, 0.075), "censer_bronze", rotation=(-0.08, 0.0, 0.12), top_scale=0.80, segments=8),
        # Main bronze cauldron belly + gilded cloud-thunder collar ring
        PartSpec("cylinder", (0.0, 1.14, 0.0), (0.42, 0.44, 0.42), "censer_bronze", top_scale=0.92, segments=12),
        PartSpec("cylinder", (0.0, 1.16, 0.0), (0.45, 0.12, 0.45), "censer_gilded", segments=12),
        PartSpec("cylinder", (0.0, 1.40, 0.0), (0.46, 0.08, 0.46), "censer_gilded", segments=12),
        # Twin upturned ritual cauldron handles (立耳)
        PartSpec("bevel_box", (-0.46, 1.38, 0.0), (0.09, 0.36, 0.12), "censer_gilded", bevel=0.18),
        PartSpec("bevel_box", (0.46, 1.38, 0.0), (0.09, 0.36, 0.12), "censer_gilded", bevel=0.18),
        # Warm glowing ceremonial incense hearth core + openwork bronze pagoda lid
        PartSpec("cylinder", (0.0, 1.56, 0.0), (0.31, 0.26, 0.31), "censer_ember", segments=10),
        PartSpec("pagoda_roof", (0.0, 1.66, 0.0), (0.50, 0.34, 0.50), "censer_bronze", extra=(0.22, 0.14, 0.06)),
        PartSpec("cylinder", (0.0, 2.08, 0.0), (0.09, 0.22, 0.09), "censer_gilded", top_scale=0.25, segments=8),
    ]
    return mats, parts


def build_dahuang_terrace_base():
    """Mid ring #1: Curved Dahuang ink-stone water terrace basin & carved bund dikes (watertight pocket for mirror sheet)."""
    mats = [
        _mat_ink_stone("terrace_masonry", (0.18, 0.20, 0.23), seed=141),
        _mat_xuan_jade("terrace_coping", (0.74, 0.77, 0.80), seed=142),
        _mat_black_timber("terrace_sluice", (0.14, 0.13, 0.13), seed=143),
        _mat_ink_foliage("terrace_reeds", (0.09, 0.14, 0.12), seed=144),
    ]
    z_off = -3.15
    half_deg = 53.0
    parts = [
        # Outer sloped stone batter skirt + main curved retaining embankment wall (Y = 0..1.16)
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (4.24, 0.72, 4.50), "terrace_masonry", segments=24, uv_scale=3.0, extra=(half_deg + 0.6, z_off)),
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (4.00, 1.16, 4.30), "terrace_masonry", segments=24, uv_scale=3.0, extra=(half_deg, z_off)),
        # Inner curved retaining wall backing the terrace pocket (Y = 0..1.14)
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (1.84, 1.14, 2.16), "terrace_masonry", segments=20, uv_scale=2.0, extra=(half_deg, z_off)),
        # Watertight curved stone basin floor (Y = 0..0.56)
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (2.00, 0.56, 4.14), "terrace_masonry", segments=20, uv_scale=2.5, extra=(half_deg - 0.3, z_off)),
        # Xuan-white carved stone coping ribbon crowning the outer curved dike rim (Y = 1.15..1.22)
        PartSpec("arc_wall", (0.0, 1.15, 0.0), (4.03, 0.07, 4.28), "terrace_coping", segments=24, uv_scale=3.0, extra=(half_deg, z_off)),
        PartSpec("arc_wall", (0.0, 1.13, 0.0), (1.87, 0.06, 2.13), "terrace_coping", segments=20, uv_scale=2.0, extra=(half_deg, z_off)),
    ]
    # Twin radial stone end-dikes sealing the -53 deg and +53 deg flanks
    for sign in (-1.0, 1.0):
        ang = math.radians(sign * half_deg)
        r_mid = 3.07
        cx = r_mid * math.sin(ang)
        cz = r_mid * math.cos(ang) + z_off
        parts.append(PartSpec(
            "bevel_box", (cx, 0.57, cz), (0.34, 1.14, 2.38),
            "terrace_masonry", rotation=(0.0, ang, 0.0), bevel=0.10, uv_scale=1.5,
        ))
        parts.append(PartSpec(
            "bevel_box", (cx, 1.17, cz), (0.28, 0.07, 2.34),
            "terrace_coping", rotation=(0.0, ang, 0.0), bevel=0.14,
        ))
    # Dark-timber irrigation spillway sluice notch at front center of outer dike (+Z)
    parts.extend([
        PartSpec("bevel_box", (-0.28, 1.24, 4.15 + z_off), (0.12, 0.32, 0.36), "terrace_sluice", bevel=0.12),
        PartSpec("bevel_box", (0.28, 1.24, 4.15 + z_off), (0.12, 0.32, 0.36), "terrace_sluice", bevel=0.12),
        PartSpec("bevel_box", (0.0, 1.36, 4.15 + z_off), (0.72, 0.10, 0.24), "terrace_sluice", bevel=0.12),
        # Sparse low-saturation ink-reed tufts nestled at dike corners
        PartSpec("dome", (-2.62, 1.16, -0.58), (0.26, 0.34, 0.22), "terrace_reeds", segments=8),
        PartSpec("dome", (2.56, 1.16, -0.62), (0.24, 0.30, 0.22), "terrace_reeds", segments=8),
    ])
    return mats, parts


def build_dahuang_terrace_water():
    """Mid ring #2: Strictly flat curved crescent mirror paddy water sheet (Part 0 at Y=0.27 for terrace_mirror shader)."""
    mats = [
        _mat_terrace_water("mirror_water_surface", (0.020, 0.034, 0.040), seed=151),
        _mat_ink_stone("terrace_silt_bed", (0.06, 0.08, 0.09), seed=152),
        _mat_black_timber("terrace_bed_rim", (0.05, 0.06, 0.07), seed=153),
    ]
    z_off = -3.15
    parts = [
        # Part 0: Strictly flat curved crescent mirror water plane at Y = 0.27 (32x12 polar quads = 384 quads)
        PartSpec("flat_arc_water", (0.0, 0.27, 0.0), (2.11, 0.0, 4.06), "mirror_water_surface",
                 segments=32, uv_scale=2.0, extra=(52.0, z_off, 12)),
        # Parts 1 & 2: Submerged flat silt strata at Y = 0.00..0.04 (keeps min_y == 0.0, max_y == 0.27 > 0.25, >= 3 PBR parts)
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (2.20, 0.03, 3.96), "terrace_silt_bed",
                 segments=16, uv_scale=2.0, extra=(50.0, z_off)),
        PartSpec("arc_wall", (0.0, 0.0, 0.0), (2.30, 0.04, 3.86), "terrace_bed_rim",
                 segments=16, uv_scale=2.0, extra=(48.0, z_off)),
    ]
    return mats, parts


def build_shanshu_eaves_pavilion():
    """Mid ring #3: Shanshu cliffside double-tiered upturned flying-eave ritual pavilion with vermilion columns & warm windows."""
    mats = [
        _mat_ink_stone("pav_platform", (0.18, 0.20, 0.23), seed=161),
        _mat_xuan_jade("pav_jade_trim", (0.78, 0.80, 0.83), seed=162),
        _mat_vermilion("pav_columns", (0.66, 0.11, 0.08), seed=163),
        _mat_roof_tile("pav_roof", (0.13, 0.15, 0.18), seed=164),
        _mat_gilded("pav_gilded", (0.78, 0.62, 0.30), seed=165),
        _mat_window("pav_window", (1.00, 0.42, 0.18), 3.4, seed=166),
    ]
    parts = [
        # Elevated ink-stone cliff plinth + Xuan-white carved terrace rail platform (Y = 0..1.48)
        PartSpec("bevel_box", (0.0, 0.68, 0.0), (3.85, 1.36, 3.85), "pav_platform", bevel=0.08, uv_scale=1.5),
        PartSpec("bevel_box", (0.0, 1.42, 0.0), (4.06, 0.14, 4.06), "pav_jade_trim", bevel=0.14, uv_scale=1.5),
        # Lower story glowing lattice sanctuary core
        PartSpec("bevel_box", (0.0, 2.52, 0.0), (2.30, 2.08, 2.30), "pav_window", bevel=0.06, uv_scale=1.0),
        # Upper story recessed lantern chamber
        PartSpec("bevel_box", (0.0, 4.78, 0.0), (1.68, 1.38, 1.68), "pav_window", bevel=0.06, uv_scale=1.0),
        # Lower sweeping upturned flying-eave roof (Y = 3.50..4.55)
        PartSpec("pagoda_roof", (0.0, 3.52, 0.0), (2.78, 0.96, 2.78), "pav_roof", extra=(0.48, 0.42, 0.14), uv_scale=2.0),
        # Upper double-tier sweeping flying-eave roof (Y = 5.42..6.62)
        PartSpec("pagoda_roof", (0.0, 5.44, 0.0), (2.18, 1.12, 2.18), "pav_roof", extra=(0.14, 0.46, 0.12), uv_scale=1.8),
        # Matte gilded spire finial (鎏金宝顶)
        PartSpec("cylinder", (0.0, 6.72, 0.0), (0.28, 0.24, 0.28), "pav_gilded", top_scale=0.65, segments=10),
        PartSpec("dome", (0.0, 6.84, 0.0), (0.20, 0.34, 0.20), "pav_gilded", segments=10),
        PartSpec("cylinder", (0.0, 7.36, 0.0), (0.055, 0.72, 0.055), "pav_gilded", top_scale=0.22, segments=8),
        # Carved Xuan-white front ceremonial stair apron
        PartSpec("bevel_box", (0.0, 0.98, 2.16), (1.42, 0.30, 0.52), "pav_jade_trim", bevel=0.14),
        PartSpec("bevel_box", (0.0, 0.56, 2.48), (1.42, 0.30, 0.52), "pav_jade_trim", bevel=0.14),
        PartSpec("bevel_box", (0.0, 0.16, 2.80), (1.42, 0.32, 0.52), "pav_platform", bevel=0.14),
    ]
    # 4 corner vermilion columns (lower + upper) + gilded corner eave bells + Xuan-white balustrade corner posts
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            # Lower story vermilion pillar + Xuan-white column base
            parts.append(PartSpec("cylinder", (sx * 1.44, 2.52, sz * 1.44), (0.14, 2.10, 0.14), "pav_columns", segments=10))
            parts.append(PartSpec("cylinder", (sx * 1.44, 1.56, sz * 1.44), (0.20, 0.16, 0.20), "pav_jade_trim", segments=8))
            # Dougong gilded bracket capital
            parts.append(PartSpec("bevel_box", (sx * 1.44, 3.46, sz * 1.44), (0.34, 0.18, 0.34), "pav_gilded", bevel=0.14))
            # Upper story vermilion pillar
            parts.append(PartSpec("cylinder", (sx * 1.02, 4.78, sz * 1.02), (0.11, 1.44, 0.11), "pav_columns", segments=10))
            # Hanging gilded eave wind-bells under lower & upper upturned corners
            parts.append(PartSpec("cylinder", (sx * 2.86, 3.54, sz * 2.86), (0.065, 0.18, 0.065), "pav_gilded", top_scale=0.55, segments=8))
            parts.append(PartSpec("cylinder", (sx * 2.24, 5.48, sz * 2.24), (0.055, 0.16, 0.055), "pav_gilded", top_scale=0.55, segments=8))
            # Platform corner rail posts
            parts.append(PartSpec("bevel_box", (sx * 1.88, 1.78, sz * 1.88), (0.16, 0.64, 0.16), "pav_jade_trim", bevel=0.14))
    # Horizontal perimeter beams on lower story
    parts.extend([
        PartSpec("bevel_box", (0.0, 3.36, 1.44), (3.12, 0.16, 0.18), "pav_columns", bevel=0.12),
        PartSpec("bevel_box", (0.0, 3.36, -1.44), (3.12, 0.16, 0.18), "pav_columns", bevel=0.12),
        PartSpec("bevel_box", (1.44, 3.36, 0.0), (0.18, 0.16, 3.12), "pav_columns", bevel=0.12),
        PartSpec("bevel_box", (-1.44, 3.36, 0.0), (0.18, 0.16, 3.12), "pav_columns", bevel=0.12),
    ])
    return mats, parts


def build_dahuang_waterwheel():
    """Mid ring #4: Ancient Dahuang timber irrigation bucket waterwheel (古木筒车) with stone piers & flume trough."""
    mats = [
        _mat_ink_stone("wheel_pier", (0.18, 0.20, 0.23), seed=171),
        _mat_black_timber("wheel_timber", (0.15, 0.13, 0.12), seed=172),
        _mat_vermilion("wheel_vermilion", (0.60, 0.11, 0.08), seed=173),
        _mat_gilded("wheel_hub", (0.76, 0.60, 0.30), seed=174),
    ]
    hub_y = 2.05
    wheel_r = 1.78
    parts = [
        # Heavy stone base piers straddling the wheel channel
        PartSpec("bevel_box", (0.0, 0.52, 0.72), (1.36, 1.04, 0.44), "wheel_pier", bevel=0.10),
        PartSpec("bevel_box", (0.0, 0.52, -0.72), (1.36, 1.04, 0.44), "wheel_pier", bevel=0.10),
        # Twin A-frame black-lacquer timber support trestles
        PartSpec("bevel_box", (-0.42, 1.56, 0.72), (0.16, 1.38, 0.18), "wheel_timber", rotation=(0.0, 0.0, -0.30), bevel=0.12),
        PartSpec("bevel_box", (0.42, 1.56, 0.72), (0.16, 1.38, 0.18), "wheel_timber", rotation=(0.0, 0.0, 0.30), bevel=0.12),
        PartSpec("bevel_box", (-0.42, 1.56, -0.72), (0.16, 1.38, 0.18), "wheel_timber", rotation=(0.0, 0.0, -0.30), bevel=0.12),
        PartSpec("bevel_box", (0.42, 1.56, -0.72), (0.16, 1.38, 0.18), "wheel_timber", rotation=(0.0, 0.0, 0.30), bevel=0.12),
        # Horizontal main timber axle + matte gilded bronze bearing hubs
        PartSpec("cylinder", (0.0, hub_y, 0.0), (0.16, 1.92, 0.16), "wheel_timber", rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("cylinder", (0.0, hub_y, 0.72), (0.24, 0.24, 0.24), "wheel_hub", rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("cylinder", (0.0, hub_y, -0.72), (0.24, 0.24, 0.24), "wheel_hub", rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        # Twin concentric wooden wheel rims (front & back rings)
        PartSpec("torus_ring", (0.0, hub_y, 0.28), (wheel_r, 0.085, 0.065), "wheel_timber", segments=24),
        PartSpec("torus_ring", (0.0, hub_y, -0.28), (wheel_r, 0.085, 0.065), "wheel_timber", segments=24),
        PartSpec("torus_ring", (0.0, hub_y, 0.22), (wheel_r * 0.62, 0.055, 0.045), "wheel_vermilion", segments=20),
        PartSpec("torus_ring", (0.0, hub_y, -0.22), (wheel_r * 0.62, 0.055, 0.045), "wheel_vermilion", segments=20),
        # Elevated wooden irrigation aqueduct flume trough receiving water at top of wheel
        PartSpec("bevel_box", (1.65, 3.74, 0.0), (2.40, 0.22, 0.56), "wheel_timber", bevel=0.10),
        PartSpec("bevel_box", (1.65, 3.92, 0.24), (2.40, 0.16, 0.08), "wheel_vermilion", bevel=0.12),
        PartSpec("bevel_box", (1.65, 3.92, -0.24), (2.40, 0.16, 0.08), "wheel_vermilion", bevel=0.12),
        PartSpec("bevel_box", (2.52, 1.86, 0.0), (0.20, 3.72, 0.20), "wheel_timber", bevel=0.12),
        PartSpec("bevel_box", (2.52, 0.34, 0.0), (0.52, 0.68, 0.52), "wheel_pier", bevel=0.10),
    ]
    # 10 radial spokes + 10 angled bamboo/timber water-lifting scoop buckets around perimeter
    for i in range(10):
        a = 2.0 * math.pi * i / 10.0
        ca, sa = math.cos(a), math.sin(a)
        # Radial spoke pair
        parts.append(PartSpec(
            "bevel_box", (ca * wheel_r * 0.5, hub_y + sa * wheel_r * 0.5, 0.24),
            (wheel_r, 0.075, 0.065), "wheel_timber", rotation=(0.0, 0.0, a), bevel=0.12,
        ))
        parts.append(PartSpec(
            "bevel_box", (ca * wheel_r * 0.5, hub_y + sa * wheel_r * 0.5, -0.24),
            (wheel_r, 0.075, 0.065), "wheel_timber", rotation=(0.0, 0.0, a), bevel=0.12,
        ))
        # Perimeter paddle & angled bamboo bucket scoop
        parts.append(PartSpec(
            "bevel_box", (ca * wheel_r, hub_y + sa * wheel_r, 0.0),
            (0.24, 0.06, 0.68), "wheel_timber", rotation=(0.0, 0.0, a), bevel=0.14,
        ))
        parts.append(PartSpec(
            "cylinder", (ca * (wheel_r - 0.10), hub_y + sa * (wheel_r - 0.10), 0.0),
            (0.085, 0.54, 0.085), "wheel_vermilion", rotation=(math.pi * 0.5, 0.25, a), segments=8,
        ))
    return mats, parts


def build_shanshu_arch_bridge():
    """Mid ring #5: Shanshu ink-stone single-arch plank bridge with Xuan-white coping, vermilion rails & bridge lanterns."""
    mats = [
        _mat_ink_stone("bridge_stone", (0.18, 0.20, 0.23), seed=181),
        _mat_xuan_jade("bridge_jade", (0.78, 0.80, 0.82), seed=182),
        _mat_vermilion("bridge_vermilion", (0.64, 0.11, 0.08), seed=183),
        _mat_gilded("bridge_gilded", (0.76, 0.61, 0.30), seed=184),
        _mat_lantern("bridge_lantern", (1.00, 0.24, 0.10), 4.0, seed=185),
    ]
    parts = [
        # Heavy stone abutment piers at -3.2 and +3.2
        PartSpec("bevel_box", (-3.25, 1.05, 0.0), (1.35, 2.10, 1.96), "bridge_stone", bevel=0.08, uv_scale=1.5),
        PartSpec("bevel_box", (3.25, 1.05, 0.0), (1.35, 2.10, 1.96), "bridge_stone", bevel=0.08, uv_scale=1.5),
        # Graceful semicircular Shanshu stone arch ring spanning [-2.6, +2.6]
        PartSpec("arch_span", (0.0, 1.18, 0.0), (2.75, 2.25, 1.82), "bridge_stone", segments=18, extra=(0.74, 0.0, 180.0), uv_scale=2.5),
        PartSpec("arch_span", (0.0, 1.18, 0.0), (2.82, 2.32, 1.90), "bridge_jade", segments=18, extra=(0.94, 0.0, 180.0), uv_scale=2.5),
        # Spandrel masonry & gently cambered deck slabs
        PartSpec("bevel_box", (-2.15, 2.54, 0.0), (1.95, 0.72, 1.80), "bridge_stone", rotation=(0.0, 0.0, 0.30), bevel=0.08),
        PartSpec("bevel_box", (2.15, 2.54, 0.0), (1.95, 0.72, 1.80), "bridge_stone", rotation=(0.0, 0.0, -0.30), bevel=0.08),
        PartSpec("bevel_box", (0.0, 3.44, 0.0), (2.56, 0.34, 1.88), "bridge_jade", bevel=0.10, uv_scale=1.5),
        # Sloped approach Xuan-white deck ramps
        PartSpec("bevel_box", (-2.25, 2.98, 0.0), (2.42, 0.24, 1.88), "bridge_jade", rotation=(0.0, 0.0, 0.34), bevel=0.10),
        PartSpec("bevel_box", (2.25, 2.98, 0.0), (2.42, 0.24, 1.88), "bridge_jade", rotation=(0.0, 0.0, -0.34), bevel=0.10),
    ]
    # Side vermilion railings + Xuan-white newel posts + bridge-head glowing stone lanterns
    for sz in (-0.84, 0.84):
        parts.append(PartSpec("bevel_box", (0.0, 3.96, sz), (2.44, 0.11, 0.12), "bridge_vermilion", bevel=0.14))
        parts.append(PartSpec("bevel_box", (-2.15, 3.52, sz), (2.25, 0.10, 0.11), "bridge_vermilion", rotation=(0.0, 0.0, 0.34), bevel=0.14))
        parts.append(PartSpec("bevel_box", (2.15, 3.52, sz), (2.25, 0.10, 0.11), "bridge_vermilion", rotation=(0.0, 0.0, -0.34), bevel=0.14))
        for px, py in ((-3.15, 2.65), (-1.18, 3.68), (0.0, 3.74), (1.18, 3.68), (3.15, 2.65)):
            parts.append(PartSpec("bevel_box", (px, py + 0.30, sz), (0.16, 0.72, 0.16), "bridge_jade", bevel=0.14))
            parts.append(PartSpec("bevel_box", (px, py + 0.68, sz), (0.19, 0.08, 0.19), "bridge_gilded", bevel=0.16))
        # Bridge-head glowing lanterns on the outer abutment posts
        for px in (-3.15, 3.15):
            parts.append(PartSpec("cylinder", (px, 3.46, sz), (0.12, 0.26, 0.12), "bridge_lantern", segments=8))
            parts.append(PartSpec("pagoda_roof", (px, 3.58, sz), (0.24, 0.18, 0.24), "bridge_stone", extra=(0.24, 0.08, 0.05)))
    return mats, parts


def build_hero_ritual_ink_screen():
    """Mid-Far Hero #1: Endfield 'Shi' Monumental Ink-White & Vermilion Ritual Screen Monolith (巨型水墨丹朱立屏)."""
    mats = [
        _mat_ink_stone("hero_obsidian", (0.13, 0.15, 0.18), seed=191),
        _mat_xuan_jade("hero_jade", (0.80, 0.82, 0.85), seed=192),
        _mat_vermilion("hero_vermilion", (0.68, 0.10, 0.07), seed=193),
        _mat_gilded("hero_gilded", (0.80, 0.64, 0.30), seed=194),
        _mat_gilded_glow("hero_rune", (1.00, 0.76, 0.32), 4.2, seed=195),
        _mat_ritual_scroll("hero_scroll_canvas", (1.00, 0.96, 0.92), 0.95, seed=196),
    ]
    parts = [
        # Monumental stepped ceremonial obsidian altar dais + Xuan-white ritual steps (Y = 0..2.25)
        PartSpec("bevel_box", (0.0, 0.48, 0.0), (10.40, 0.96, 4.40), "hero_obsidian", bevel=0.08, uv_scale=2.5),
        PartSpec("bevel_box", (0.0, 1.24, 0.0), (8.80, 0.64, 3.40), "hero_obsidian", bevel=0.08, uv_scale=2.0),
        PartSpec("bevel_box", (0.0, 1.62, 0.0), (9.00, 0.14, 3.56), "hero_jade", bevel=0.14, uv_scale=2.0),
        PartSpec("bevel_box", (0.0, 1.98, 0.0), (7.40, 0.56, 2.36), "hero_obsidian", bevel=0.08),
        # Front ceremonial white-jade stair flight
        PartSpec("bevel_box", (0.0, 0.38, 2.52), (4.20, 0.76, 0.84), "hero_jade", bevel=0.10),
        PartSpec("bevel_box", (0.0, 0.96, 1.98), (3.80, 0.62, 0.76), "hero_jade", bevel=0.10),
        # Central grand vertical ink-scroll painting slab (front & back faces cleanly mapped UV 0..1!)
        # Width = 5.40, Height = 8.40, center Y = 6.75 -> Y in [2.55, 10.95]
        PartSpec("box", (0.0, 6.75, 0.0), (5.40, 8.40, 0.38), "hero_scroll_canvas", uv_scale=1.0),
        # Matte gilded cloud-thunder inner frame surrounding the painting canvas
        PartSpec("bevel_box", (-2.84, 6.75, 0.0), (0.30, 8.76, 0.56), "hero_gilded", bevel=0.14),
        PartSpec("bevel_box", (2.84, 6.75, 0.0), (0.30, 8.76, 0.56), "hero_gilded", bevel=0.14),
        PartSpec("bevel_box", (0.0, 2.40, 0.0), (6.02, 0.32, 0.62), "hero_gilded", bevel=0.14),
        PartSpec("bevel_box", (0.0, 11.10, 0.0), (6.02, 0.32, 0.62), "hero_gilded", bevel=0.14),
        # Massive Endfield Neo-Chinese obsidian monolith flanking pylons with stepped architectural cutouts
        PartSpec("bevel_box", (-3.65, 6.95, 0.0), (1.32, 9.60, 1.38), "hero_obsidian", bevel=0.08, uv_scale=2.5),
        PartSpec("bevel_box", (3.65, 6.95, 0.0), (1.32, 9.60, 1.38), "hero_obsidian", bevel=0.08, uv_scale=2.5),
        # Outer stepped wing buttresses
        PartSpec("bevel_box", (-4.52, 5.10, 0.0), (0.64, 5.80, 1.02), "hero_obsidian", bevel=0.10),
        PartSpec("bevel_box", (4.52, 5.10, 0.0), (0.64, 5.80, 1.02), "hero_obsidian", bevel=0.10),
        # Deep vermilion vertical lacquer channels embedded into the obsidian pylons
        PartSpec("bevel_box", (-3.65, 6.85, 0.72), (0.36, 8.60, 0.14), "hero_vermilion", bevel=0.16),
        PartSpec("bevel_box", (3.65, 6.85, 0.72), (0.36, 8.60, 0.14), "hero_vermilion", bevel=0.16),
        PartSpec("bevel_box", (-3.65, 6.85, -0.72), (0.36, 8.60, 0.14), "hero_vermilion", bevel=0.16),
        PartSpec("bevel_box", (3.65, 6.85, -0.72), (0.36, 8.60, 0.14), "hero_vermilion", bevel=0.16),
        # Gilded rune strips & Xuan-white jade inlay bands on pylons
        PartSpec("bevel_box", (-4.34, 8.40, 0.42), (0.14, 2.80, 0.24), "hero_rune", bevel=0.14),
        PartSpec("bevel_box", (4.34, 8.40, 0.42), (0.14, 2.80, 0.24), "hero_rune", bevel=0.14),
        PartSpec("bevel_box", (-3.65, 11.88, 0.0), (1.54, 0.26, 1.56), "hero_jade", bevel=0.14),
        PartSpec("bevel_box", (3.65, 11.88, 0.0), (1.54, 0.26, 1.56), "hero_jade", bevel=0.14),
        # Grand cantilevered monumental lintel beam + subtle upturned ceremonial roof cornice (Y = 11.5..13.9)
        PartSpec("bevel_box", (0.0, 12.18, 0.0), (10.20, 0.72, 1.48), "hero_obsidian", bevel=0.10, uv_scale=2.5),
        PartSpec("bevel_box", (0.0, 11.76, 0.0), (9.60, 0.18, 1.24), "hero_gilded", bevel=0.14),
        PartSpec("pagoda_roof", (0.0, 12.52, 0.0), (5.55, 1.15, 1.38), "hero_obsidian", extra=(0.68, 0.42, 0.18), uv_scale=2.5),
        # Floating geometric Endfield ceremonial gilded halo bar & seal crest at summit
        PartSpec("bevel_box", (0.0, 13.78, 0.0), (3.40, 0.26, 0.34), "hero_gilded", bevel=0.14),
        PartSpec("bevel_box", (0.0, 14.12, 0.0), (1.05, 0.56, 0.30), "hero_vermilion", bevel=0.14),
        PartSpec("torus_ring", (0.0, 14.12, 0.0), (1.28, 0.075, 0.065), "hero_rune", segments=24),
        # Twin flanking ritual tripod braziers standing on the dais corners
        PartSpec("cylinder", (-3.85, 2.10, 1.55), (0.36, 0.76, 0.36), "hero_obsidian", top_scale=0.84, segments=8),
        PartSpec("cylinder", (-3.85, 2.58, 1.55), (0.28, 0.26, 0.28), "hero_rune", segments=8),
        PartSpec("cylinder", (3.85, 2.10, 1.55), (0.36, 0.76, 0.36), "hero_obsidian", top_scale=0.84, segments=8),
        PartSpec("cylinder", (3.85, 2.58, 1.55), (0.28, 0.26, 0.28), "hero_rune", segments=8),
    ]
    return mats, parts


def build_hero_ritual_armillary_gate():
    """Mid-Far Hero #2: Ancient Ink-Stone Three-Bay Ritual Archway (玄石牌坊) + Suspended Matte-Gilded Armillary Sundial Rings."""
    mats = [
        _mat_ink_stone("gate_obsidian", (0.15, 0.17, 0.20), seed=201),
        _mat_xuan_jade("gate_jade", (0.80, 0.82, 0.85), seed=202),
        _mat_vermilion("gate_vermilion", (0.66, 0.11, 0.08), seed=203),
        _mat_gilded("gate_gilded", (0.80, 0.64, 0.30), seed=204),
        _mat_gilded_glow("gate_rune", (1.00, 0.78, 0.34), 4.8, seed=205),
        _mat_roof_tile("gate_roof", (0.13, 0.15, 0.18), seed=206),
    ]
    parts = [
        # Four monumental gate pillar pedestals (X = -4.3, -2.0, +2.0, +4.3)
        PartSpec("bevel_box", (-4.30, 0.65, 0.0), (1.10, 1.30, 1.56), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (-2.05, 0.75, 0.0), (1.24, 1.50, 1.72), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (2.05, 0.75, 0.0), (1.24, 1.50, 1.72), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (4.30, 0.65, 0.0), (1.10, 1.30, 1.56), "gate_obsidian", bevel=0.10),
        # Xuan-white carved drum-stone pillar collars (抱鼓石)
        PartSpec("bevel_box", (-2.05, 1.58, 0.0), (1.36, 0.20, 1.84), "gate_jade", bevel=0.14),
        PartSpec("bevel_box", (2.05, 1.58, 0.0), (1.36, 0.20, 1.84), "gate_jade", bevel=0.14),
        PartSpec("bevel_box", (-4.30, 1.38, 0.0), (1.20, 0.18, 1.66), "gate_jade", bevel=0.14),
        PartSpec("bevel_box", (4.30, 1.38, 0.0), (1.20, 0.18, 1.66), "gate_jade", bevel=0.14),
        # Four towering pillars: inner pair tall deep-vermilion + obsidian sheath; outer pair ink-stone
        PartSpec("bevel_box", (-2.05, 4.95, 0.0), (0.64, 6.70, 0.64), "gate_vermilion", bevel=0.10),
        PartSpec("bevel_box", (2.05, 4.95, 0.0), (0.64, 6.70, 0.64), "gate_vermilion", bevel=0.10),
        PartSpec("bevel_box", (-4.30, 4.15, 0.0), (0.56, 5.50, 0.56), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (4.30, 4.15, 0.0), (0.56, 5.50, 0.56), "gate_obsidian", bevel=0.10),
        # Gilded collar bands on inner vermilion columns
        PartSpec("bevel_box", (-2.05, 7.20, 0.0), (0.76, 0.28, 0.76), "gate_gilded", bevel=0.14),
        PartSpec("bevel_box", (2.05, 7.20, 0.0), (0.76, 0.28, 0.76), "gate_gilded", bevel=0.14),
        # Side bay lintels & flanking upturned flying-eave roofs
        PartSpec("bevel_box", (-3.18, 6.45, 0.0), (2.75, 0.44, 0.68), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (3.18, 6.45, 0.0), (2.75, 0.44, 0.68), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (-3.18, 6.12, 0.0), (2.10, 0.16, 0.54), "gate_gilded", bevel=0.14),
        PartSpec("bevel_box", (3.18, 6.12, 0.0), (2.10, 0.16, 0.54), "gate_gilded", bevel=0.14),
        PartSpec("pagoda_roof", (-3.28, 6.72, 0.0), (1.76, 0.76, 1.18), "gate_roof", extra=(0.56, 0.34, 0.12), uv_scale=1.5),
        PartSpec("pagoda_roof", (3.28, 6.72, 0.0), (1.76, 0.76, 1.18), "gate_roof", extra=(0.56, 0.34, 0.12), uv_scale=1.5),
        # Central grand lintel beam & ceremonial plaque box + high crowning flying-eave roof
        PartSpec("bevel_box", (0.0, 8.15, 0.0), (5.30, 0.58, 0.84), "gate_obsidian", bevel=0.10),
        PartSpec("bevel_box", (0.0, 7.72, 0.0), (4.60, 0.22, 0.68), "gate_jade", bevel=0.14),
        PartSpec("bevel_box", (0.0, 8.76, 0.0), (2.10, 0.74, 0.42), "gate_vermilion", bevel=0.12),
        PartSpec("bevel_box", (0.0, 8.76, 0.22), (1.72, 0.48, 0.08), "gate_gilded", bevel=0.14),
        PartSpec("pagoda_roof", (0.0, 9.18, 0.0), (3.30, 1.05, 1.42), "gate_roof", extra=(0.62, 0.44, 0.14), uv_scale=2.0),
        # Suspended Concentric Matte-Gilded Armillary / Sundial Orbital Rings (centered at Y = 5.05 inside main bay!)
        PartSpec("torus_ring", (0.0, 5.05, 0.0), (1.82, 0.09, 0.075), "gate_gilded", rotation=(0.24, 0.32, 0.12), segments=32),
        PartSpec("torus_ring", (0.0, 5.05, 0.0), (1.46, 0.075, 0.065), "gate_rune", rotation=(-0.48, 0.55, 0.28), segments=28),
        PartSpec("torus_ring", (0.0, 5.05, 0.0), (1.06, 0.06, 0.055), "gate_gilded", rotation=(0.72, -0.35, -0.40), segments=24),
        # Equatorial sundial horizon bar & central suspended cinnabar-gold gnomon prism
        PartSpec("bevel_box", (0.0, 5.05, 0.0), (3.85, 0.07, 0.09), "gate_gilded", rotation=(0.0, 0.0, 0.18), bevel=0.18),
        PartSpec("cylinder", (0.0, 5.05, 0.0), (0.14, 1.48, 0.14), "gate_vermilion", rotation=(0.0, 0.0, -0.22), top_scale=0.18, segments=6),
        PartSpec("cylinder", (0.0, 5.05, 0.0), (0.30, 0.46, 0.30), "gate_rune", top_scale=0.65, segments=6),
        # Upper crowning solar halo ring above central roof (Y = 10.95)
        PartSpec("torus_ring", (0.0, 10.92, 0.0), (1.12, 0.07, 0.06), "gate_rune", rotation=(0.12, 0.0, 0.0), segments=24),
    ]
    return mats, parts


def build_ink_karst_peak_spire():
    """Far ring #1: Tall sheer Shanshu / Zhangjiajie solitary ink-wash karst spire peak with subtle summit frost & cliff pines."""
    mats = [
        _mat_karst_cliff("spire_main", (0.14, 0.16, 0.19), seed=211),
        _mat_ink_stone("spire_shoulder", (0.19, 0.22, 0.25), seed=212),
        _mat_xuan_jade("spire_frost_crest", (0.68, 0.72, 0.77), seed=213),
        _mat_ink_foliage("spire_pines", (0.07, 0.11, 0.10), seed=214),
    ]
    parts = [
        # Broad anchored mountain foot
        PartSpec("karst_spire", (0.0, 0.0, 0.0), (5.20, 8.60, 4.60), "spire_shoulder", segments=10, seed=2111, uv_scale=3.0),
        # Towering central sheer vertical karst monolith (Y = 2.0..24.5)
        PartSpec("karst_spire", (-0.45, 2.20, -0.20), (3.60, 22.40, 3.25), "spire_main", segments=10, seed=2112, uv_scale=4.0),
        # Flanking buttress pinnacle needle
        PartSpec("karst_spire", (2.85, 0.60, 0.85), (2.25, 14.20, 2.15), "spire_main", rotation=(0.04, 0.25, -0.07), segments=9, seed=2113, uv_scale=3.0),
        PartSpec("karst_spire", (-3.10, 0.0, 0.65), (2.05, 11.40, 1.95), "spire_shoulder", rotation=(-0.03, -0.30, 0.06), segments=8, seed=2114, uv_scale=2.5),
        # Pale mist-frosted mineral summit cap catching cold sky light
        PartSpec("rock_crag", (-0.50, 22.80, -0.20), (1.75, 2.40, 1.60), "spire_frost_crest", segments=8, seed=2115, uv_scale=1.5),
        # Sparse ink-black cliff pines clinging to upper crag shoulders
        PartSpec("dome", (2.90, 14.70, 0.90), (1.15, 0.48, 0.95), "spire_pines", segments=8),
        PartSpec("dome", (-2.95, 11.30, 0.70), (1.05, 0.44, 0.88), "spire_pines", segments=8),
        PartSpec("dome", (-1.15, 23.60, 0.45), (0.95, 0.42, 0.82), "spire_pines", segments=8),
    ]
    return mats, parts


def build_ink_karst_peak_ridge():
    """Far ring #2: Asymmetric twin-peak Shanshu ink mountain ridge with sheer central gorge & mist-frosted ridges."""
    mats = [
        _mat_karst_cliff("ridge_cliff", (0.13, 0.15, 0.18), seed=221),
        _mat_ink_stone("ridge_strata", (0.18, 0.21, 0.24), seed=222),
        _mat_xuan_jade("ridge_frost", (0.66, 0.70, 0.76), seed=223),
        _mat_ink_foliage("ridge_pines", (0.07, 0.11, 0.10), seed=224),
    ]
    parts = [
        # West primary steep peak
        PartSpec("karst_spire", (-4.20, 0.0, -0.30), (4.40, 19.20, 3.80), "ridge_cliff", segments=10, seed=2211, uv_scale=4.0),
        # East secondary taller offset peak creating dramatic ink-wash mountain rhythm
        PartSpec("karst_spire", (3.85, 0.0, 0.40), (4.10, 15.80, 3.60), "ridge_cliff", segments=10, seed=2212, uv_scale=3.5),
        # Low saddle bridge linking the twin peaks
        PartSpec("karst_spire", (-0.15, 0.0, 0.25), (4.80, 8.40, 3.40), "ridge_strata", segments=9, seed=2213, uv_scale=3.0),
        # Far outer rocky spur
        PartSpec("karst_spire", (7.20, 0.0, -0.50), (2.70, 10.40, 2.50), "ridge_strata", rotation=(0.03, 0.20, -0.06), segments=8, seed=2214, uv_scale=2.5),
        # Subtle pale Xuan-white mist-frost crown accents
        PartSpec("rock_crag", (-4.25, 17.60, -0.30), (1.95, 2.30, 1.75), "ridge_frost", segments=8, seed=2215, uv_scale=1.5),
        PartSpec("rock_crag", (3.80, 14.30, 0.40), (1.75, 2.00, 1.60), "ridge_frost", segments=8, seed=2216, uv_scale=1.5),
        # Ink-black summit pine silhouettes
        PartSpec("dome", (-3.50, 18.80, 0.40), (1.25, 0.48, 1.05), "ridge_pines", segments=8),
        PartSpec("dome", (4.30, 15.60, 0.85), (1.15, 0.46, 0.95), "ridge_pines", segments=8),
    ]
    return mats, parts


def build_cloud_sea_ribbon():
    """Far ring #3: Broad softly undulating Xuan-paper cold-white & moon-grey cloud sea ribbon (低空留白云海飘带)."""
    mats = [
        _mat_cloud_sea("cloud_crest_white", (0.86, 0.89, 0.92), strength=0.38, seed=231),
        _mat_cloud_sea("cloud_mid_mist", (0.72, 0.76, 0.81), strength=0.22, seed=232),
        _mat_cloud_sea("cloud_under_grey", (0.56, 0.61, 0.67), strength=0.12, seed=233),
    ]
    parts = [
        # Broad lower mist-grey cloud sea base stratum (18m x 1.0m x 10m)
        PartSpec("cloud_bank", (0.0, 0.0, 0.0), (18.4, 0.95, 10.6), "cloud_under_grey", segments=16, uv_scale=2.0, seed=231),
        # Overlapping mid moon-grey drifting cloud ribbon lobes
        PartSpec("cloud_bank", (-2.6, 0.34, 0.8), (13.6, 1.15, 7.6), "cloud_mid_mist", rotation=(0.0, 0.10, 0.0), segments=14, uv_scale=2.0, seed=232),
        PartSpec("cloud_bank", (3.4, 0.28, -0.9), (12.8, 1.05, 7.2), "cloud_mid_mist", rotation=(0.0, -0.12, 0.0), segments=14, uv_scale=2.0, seed=233),
        # Upper luminous Xuan-white negative-space cloud pillows
        PartSpec("cloud_bank", (0.4, 0.62, 0.2), (11.2, 1.12, 5.8), "cloud_crest_white", segments=14, uv_scale=1.5, seed=234),
        PartSpec("cloud_bank", (-4.8, 0.56, -0.6), (7.6, 0.90, 4.6), "cloud_crest_white", rotation=(0.0, 0.18, 0.0), segments=12, uv_scale=1.5, seed=235),
    ]
    return mats, parts


ASSETS = [
    ("cliff_plank_support.glb", build_cliff_plank_support),
    ("vermilion_railing_lantern.glb", build_vermilion_railing_lantern),
    ("ink_bamboo_pine_cluster.glb", build_ink_bamboo_pine_cluster),
    ("ritual_bronze_censer.glb", build_ritual_bronze_censer),
    ("dahuang_terrace_base.glb", build_dahuang_terrace_base),
    ("dahuang_terrace_water.glb", build_dahuang_terrace_water),
    ("shanshu_eaves_pavilion.glb", build_shanshu_eaves_pavilion),
    ("dahuang_waterwheel.glb", build_dahuang_waterwheel),
    ("shanshu_arch_bridge.glb", build_shanshu_arch_bridge),
    ("hero_ritual_ink_screen.glb", build_hero_ritual_ink_screen),
    ("hero_ritual_armillary_gate.glb", build_hero_ritual_armillary_gate),
    ("ink_karst_peak_spire.glb", build_ink_karst_peak_spire),
    ("ink_karst_peak_ridge.glb", build_ink_karst_peak_ridge),
    ("cloud_sea_ribbon.glb", build_cloud_sea_ribbon),
]


def parse_args(argv):
    only = None
    out_dir = os.path.join("assets", "models", "backdrops", "yan_shanshu")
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
    print(f"[Yan Shanshu Backdrop Generator] Mode: {mode} -> {out_dir}")
    total_v = 0
    total_t = 0
    total_img = 0
    for filename, builder in selected:
        mats, parts = builder()
        out_path = os.path.join(out_dir, filename)
        v, t, imgs, min_y, max_y = export_glb(out_path, mats, parts)
        total_v += v
        total_t += t
        total_img += imgs
        size_kb = os.path.getsize(out_path) / 1024.0
        print(f"  {filename:34s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] ({size_kb:.1f} KiB)")
    print(f"Done: {len(selected)} asset(s), {total_v} verts, {total_t} tris, {total_img} embedded 256x256 PNGs.")


if __name__ == "__main__":
    main()
