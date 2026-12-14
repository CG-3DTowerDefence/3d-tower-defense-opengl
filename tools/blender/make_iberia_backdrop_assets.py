"""Generate 12 modular Iberia Coastal Tidal Dam & Golden Age Lighthouse PBR glTF (.glb) backdrop assets.

Conventions (matching tools/blender/make_lungmen_backdrop_assets.py):
  - 1 tile = 1.0 world unit
  - Origin at bottom center (min Y == 0.0)
  - +Y up, -Z forward
  - All embedded PBR textures strictly 256x256 PNG (zero external dependencies):
      * baseColorTexture         (sRGB RGBA, alpha strictly 255)
      * normalTexture            (linear tangent-space RGB, alpha 255)
      * metallicRoughnessTexture (linear RGBA, G = Roughness, B = Metallic)
      * emissiveTexture          (sRGB RGBA, when emission_strength > 0)

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_iberia_backdrop_assets.py -- assets/models/backdrops/iberia

Standalone fallback (pure Python stdlib, zero third-party deps):
  python tools/blender/make_iberia_backdrop_assets.py -- assets/models/backdrops/iberia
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
    metallic: float = 0.06
    roughness: float = 0.72
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "mossy_seawall_stone"
    normal_scale: float = 1.0
    seed: int = 1


@dataclass
class PartSpec:
    # kind: "box", "bevel_box", "cylinder", "dome", "arch_span", "rock_crag", "wave_sheet", "flat_ocean_sheet"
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
# Procedural 256x256 Iberia PBR Material Texture Generator
# ---------------------------------------------------------------------------

_TEX_CACHE = {}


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

            if surf == "mossy_seawall_stone":
                # Wet dressed bluestone seawall ashlar blocks with dark tide-line algae band at bottom (v > 0.60)
                rows_b = 6.0
                cols_b = 3.0
                row_idx = int(v * rows_b)
                row_v = (v * rows_b) % 1.0
                col_u = ((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0)) % 1.0
                col_idx = int((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0))
                block_tone = 0.86 + 0.24 * _hash2(col_idx, row_idx, mat.seed * 37 + 5)
                mortar = (row_v < 0.065) or (row_v > 0.945) or (col_u < 0.035) or (col_u > 0.965)
                tide_line = _clamp01((v - 0.58 + (n8 - 0.5) * 0.14) * 3.8)
                algae = _clamp01((tide_line * 0.75 + n16 * 0.55 - 0.48) * 2.6)
                wet_band = _clamp01((v - 0.48 + (n4 - 0.5) * 0.16) * 2.5)
                h = 0.60 + 0.16 * (fbm - 0.5) - (0.34 if mortar else 0.0)
                shade = block_tone * (0.82 + 0.22 * fbm) * (1.0 - 0.36 * wet_band)
                if mortar:
                    shade *= 0.48
                r_col = shade * (1.0 - 0.34 * algae)
                g_col = shade * (1.0 + 0.14 * algae)
                b_col = shade * (1.0 - 0.22 * algae)
                rough = _clamp01(base_r * (1.0 - 0.56 * wet_band) + (0.18 if mortar else 0.0) + 0.08 * algae)
                metal = base_m
                normal_strength = 3.6

            elif surf == "iberia_limestone":
                # Weathered Iberian golden-age warm cream/ivory carved limestone masonry
                rows_b = 8.0
                cols_b = 4.0
                row_idx = int(v * rows_b)
                row_v = (v * rows_b) % 1.0
                col_u = ((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0)) % 1.0
                col_idx = int((u * cols_b) + (0.5 if (row_idx % 2 == 1) else 0.0))
                block_tone = 0.88 + 0.20 * _hash2(col_idx, row_idx, mat.seed * 43 + 7)
                mortar = (row_v < 0.055) or (row_v > 0.955) or (col_u < 0.032) or (col_u > 0.968)
                salt_pit = 1.0 if (n32 > 0.80 and n16 > 0.56) else 0.0
                rain_streak = _sample_tile_noise(g32, 32, u * 1.4, v * 0.16)
                damp = _clamp01((rain_streak * 0.65 + n4 * 0.35 - 0.48) * 2.4)
                h = 0.62 + 0.12 * (fbm - 0.5) - (0.28 if mortar else 0.0) - 0.16 * salt_pit
                shade = block_tone * (0.86 + 0.18 * fbm) * (1.0 - 0.20 * damp)
                if mortar:
                    shade *= 0.56
                # Subtle warm limestone variation + cool salt-weathering in recesses
                r_col = shade * (1.02 - 0.08 * salt_pit)
                g_col = shade * (0.99 - 0.06 * salt_pit)
                b_col = shade * (0.93 + 0.04 * salt_pit)
                rough = _clamp01(base_r * (1.0 - 0.38 * damp) + 0.14 * salt_pit + (0.14 if mortar else 0.0))
                metal = base_m
                normal_strength = 3.2

            elif surf == "patina_cast_iron":
                # Rusted coastal wrought/cast iron with sea-salt verdigris & orange-brown corrosion
                plate_u = min((u * 2.0) % 1.0, 1.0 - ((u * 2.0) % 1.0))
                plate_v = min((v * 2.0) % 1.0, 1.0 - ((v * 2.0) % 1.0))
                edge = min(plate_u, plate_v)
                rivet_u = ((u * 8.0) % 1.0) - 0.5
                rivet_v = ((v * 8.0) % 1.0) - 0.5
                rivet = (edge < 0.11) and (rivet_u * rivet_u + rivet_v * rivet_v < 0.045)
                rust = _clamp01((fbm * 0.72 + (0.22 if edge < 0.15 else 0.0) - 0.54) * 3.0)
                verdigris = _clamp01((n4 * 0.55 + (1.0 - n16) * 0.45 - 0.62) * 3.2) * (1.0 - rust * 0.5)
                h = 0.54 + 0.10 * (fbm - 0.5) + (0.24 if rivet else 0.0) - (0.26 if edge < 0.028 else 0.0)
                shade = 0.80 + 0.22 * fbm
                if edge < 0.028:
                    shade *= 0.48
                # Blend dark iron -> rusty orange-brown -> sea verdigris teal
                ir_r, ir_g, ir_b = shade, shade * 1.02, shade * 1.06
                ru_r, ru_g, ru_b = shade * 1.48, shade * 0.72, shade * 0.42
                ve_r, ve_g, ve_b = shade * 0.52, shade * 1.18, shade * 1.04
                r_col = ir_r * (1.0 - rust) + ru_r * rust
                g_col = ir_g * (1.0 - rust) + ru_g * rust
                b_col = ir_b * (1.0 - rust) + ru_b * rust
                r_col = r_col * (1.0 - verdigris) + ve_r * verdigris
                g_col = g_col * (1.0 - verdigris) + ve_g * verdigris
                b_col = b_col * (1.0 - verdigris) + ve_b * verdigris
                rough = _clamp01(base_r + 0.42 * rust + 0.34 * verdigris + 0.10 * (0.5 - n32))
                metal = _clamp01(base_m - 0.55 * rust - 0.48 * verdigris)
                normal_strength = 3.2

            elif surf == "waterlogged_timber":
                # Dark brine-soaked antique galleon hull planks with wood grain & iron pegs
                planks = 7.0
                plank_idx = int(v * planks)
                pv = (v * planks) % 1.0
                seam = (pv < 0.055) or (pv > 0.945)
                butt = (((u * 2.0 + 0.37 * plank_idx) % 1.0) < 0.022)
                grain = _sample_tile_noise(g32, 32, u * 0.45, v * 5.0 + plank_idx * 0.13)
                wet = _clamp01((n4 * 0.6 + v * 0.5 - 0.45) * 2.2)
                plank_var = 0.80 + 0.28 * _hash2(plank_idx, 3, mat.seed * 29 + 3)
                h = 0.56 + 0.14 * (grain - 0.5) - (0.30 if (seam or butt) else 0.0)
                shade = plank_var * (0.76 + 0.28 * grain) * (1.0 - 0.28 * wet)
                if seam or butt:
                    shade *= 0.42
                r_col = shade * 1.06
                g_col = shade * 0.94
                b_col = shade * 0.82
                rough = _clamp01(base_r * (1.0 - 0.52 * wet) + (0.20 if seam else 0.0))
                metal = base_m
                normal_strength = 3.5

            elif surf == "gilded_bronze":
                # Iberian Golden Age gilded copper/bronze dome & ornate fittings with turquoise patina seams
                rib = abs(math.sin(u * math.pi * 8.0))
                panel_seam = rib < 0.08 or abs(((v * 3.0) % 1.0) - 0.5) > 0.47
                patina = _clamp01((n8 * 0.65 + (0.45 if panel_seam else 0.0) - 0.52) * 2.8)
                h = 0.58 + 0.12 * rib + 0.05 * (fbm - 0.5) - (0.22 if panel_seam else 0.0)
                gold_s = 0.86 + 0.20 * fbm
                r_col = gold_s * (1.0 - 0.64 * patina)
                g_col = gold_s * (0.96 + 0.08 * patina)
                b_col = gold_s * (0.82 + 0.34 * patina)
                rough = _clamp01(base_r + 0.44 * patina + 0.08 * (0.5 - n32))
                metal = _clamp01(base_m - 0.56 * patina)
                normal_strength = 2.8

            elif surf == "fresnel_gold_glass":
                # Concentric/horizontal stepped Fresnel lighthouse lantern prism rings + bronze mullions
                mullion_u = min((u * 4.0) % 1.0, 1.0 - ((u * 4.0) % 1.0)) < 0.045
                mullion_v = min((v * 2.0) % 1.0, 1.0 - ((v * 2.0) % 1.0)) < 0.045
                if mullion_u or mullion_v:
                    h = 0.78
                    r_col, g_col, b_col = 0.32, 0.26, 0.16
                    rough = 0.32
                    metal = 0.84
                    em_r = em_g = em_b = 0.05
                else:
                    # Bright warm bullseye Fresnel rings centered along vertical midpoint
                    dy = (v - 0.5) * 2.0
                    ring = 0.5 + 0.5 * math.cos(dy * math.pi * 14.0)
                    core = _clamp01(1.0 - abs(dy) * 0.75)
                    glow = _clamp01(0.58 + 0.32 * core + 0.16 * ring)
                    h = 0.42 + 0.28 * ring
                    r_col = 1.00
                    g_col = 0.90 + 0.08 * core
                    b_col = 0.62 + 0.22 * core
                    rough = 0.10
                    metal = 0.08
                    em_r = glow
                    em_g = glow * (0.86 + 0.12 * core)
                    em_b = glow * (0.48 + 0.24 * core)
                normal_strength = 3.0

            elif surf == "amber_lantern_glass":
                # Coastal storm lantern: caged iron lattice over warm flickering amber glass
                bar_u = min((u * 4.0) % 1.0, 1.0 - ((u * 4.0) % 1.0)) < 0.065
                bar_v = (v < 0.10) or (v > 0.90) or (abs(v - 0.5) < 0.035)
                if bar_u or bar_v:
                    h = 0.76
                    r_col, g_col, b_col = 0.18, 0.18, 0.20
                    rough = 0.40
                    metal = 0.82
                    em_r = em_g = em_b = 0.04
                else:
                    dy = abs(v - 0.5) * 2.0
                    glow = _clamp01(0.62 + 0.42 * (1.0 - dy * dy) + 0.08 * (n16 - 0.5))
                    h = 0.45 + 0.08 * n16
                    r_col, g_col, b_col = 1.00, 0.82, 0.46
                    rough = 0.14
                    metal = 0.06
                    em_r = glow
                    em_g = glow * 0.74
                    em_b = glow * 0.30
                normal_strength = 2.6

            elif surf == "seaborn_reef_rock":
                # Weathered dark coastal basalt reef rock with smooth fissures & natural damp sheen
                crag = abs(n8 - 0.5) * 2.0
                fissure = _clamp01((0.24 - n16) * 3.2)
                barnacle = _clamp01((n32 - 0.84) * 5.0) * _clamp01((v - 0.52) * 3.0) * _clamp01((n8 - 0.48) * 3.0)
                wet = _clamp01((v - 0.42 + (n4 - 0.5) * 0.18) * 2.0)
                h = 0.55 + 0.18 * (crag - 0.5) - 0.14 * fissure + 0.08 * barnacle
                shade = (0.74 + 0.24 * fbm) * (1.0 - 0.24 * wet) * (1.0 - 0.28 * fissure)
                r_col = shade * 0.90 + 0.22 * barnacle
                g_col = shade * 0.96 + 0.23 * barnacle
                b_col = shade * 1.04 + 0.21 * barnacle
                rough = _clamp01(base_r * (1.0 - 0.18 * wet) + 0.10 * fissure + 0.14 * barnacle)
                metal = base_m
                normal_strength = 2.1

            elif surf == "seaborn_biolum":
                # Seaborn / Netherbrand bioluminescent coastal coral & mycelium veins (cold cyan/aqua)
                vein_wave = abs(math.sin((u * 5.0 + n8 * 1.8) * math.pi) * math.cos((v * 4.0 + n4 * 1.6) * math.pi))
                vein = _clamp01((0.30 - vein_wave) * 4.2)
                spore = _clamp01((n16 * 0.65 + n32 * 0.35 - 0.62) * 3.8)
                glow = _clamp01(max(vein * 0.92, spore * 1.05))
                h = 0.44 + 0.32 * glow + 0.12 * (fbm - 0.5)
                base_s = 0.24 + 0.20 * fbm
                r_col = base_s * 0.65 + 0.26 * glow
                g_col = base_s * 1.05 + 0.86 * glow
                b_col = base_s * 1.20 + 0.96 * glow
                rough = _clamp01(0.24 + 0.30 * (1.0 - glow))
                metal = 0.04
                em_r = glow * 0.24
                em_g = glow * 0.96
                em_b = glow * 1.00
                normal_strength = 3.4

            elif surf == "tattered_sailcloth":
                # Weathered salt-stained canvas sailcloth with woven thread texture & dark brine hem
                weave = 0.5 + 0.5 * math.sin(u * math.pi * 48.0) * math.sin(v * math.pi * 48.0)
                stain = _clamp01((v - 0.55 + (n8 - 0.5) * 0.25) * 2.2)
                h = 0.50 + 0.10 * (weave - 0.5) + 0.08 * (n8 - 0.5)
                shade = (0.84 + 0.14 * fbm) * (1.0 - 0.36 * stain)
                r_col = shade * 1.02
                g_col = shade * 0.95
                b_col = shade * 0.82
                rough = _clamp01(base_r - 0.15 * stain)
                metal = 0.0
                normal_strength = 2.0

            elif surf == "dark_ocean_swell":
                # Deep Iberian twilight abyssal swell harmonized with SWE coastal tidewater
                w1 = math.sin((u * 2.0 + v * 1.0 + n4 * 0.55) * 2.0 * math.pi)
                w2 = math.sin((u * 4.0 - v * 3.0 + n8 * 0.70) * 2.0 * math.pi)
                swell = 0.62 * w1 + 0.38 * w2
                h = 0.50 + 0.18 * swell + 0.06 * (n16 - 0.5)
                crest = _clamp01((swell - 0.58) * 1.4)
                shade = 0.84 + 0.14 * swell + 0.06 * crest
                r_col = shade * 0.62 + 0.04 * crest
                g_col = shade * 0.92 + 0.06 * crest
                b_col = shade * 1.08 + 0.08 * crest
                rough = _clamp01(base_r + 0.04 * crest + 0.02 * (0.5 - n16))
                metal = base_m
                normal_strength = 1.15

            elif surf == "ocean_foam_crest":
                # Subtle dark coastal swell chop (no bright marble blobs; cohesive with SWE water)
                streak = math.sin((u * 3.0 + v * 1.0 + n8 * 0.9) * 2.0 * math.pi)
                foam = _clamp01((streak * 0.50 + n16 * 0.55 - 0.62) * 2.0)
                h = 0.49 + 0.10 * streak + 0.06 * foam
                r_col = 0.30 + 0.18 * foam
                g_col = 0.46 + 0.20 * foam
                b_col = 0.56 + 0.18 * foam
                rough = _clamp01(0.14 + 0.22 * foam)
                metal = 0.02
                normal_strength = 0.95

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
    """Hemispherical / ogival ribbed dome with base at center.y and apex at center.y + size.y."""
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    segs = max(8, part.segments)
    rings = 6
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    verts, norms, uvs, indices = [], [], [], []

    # Build rings from base (phi=0) to near-apex (phi=pi/2 - eps)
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

    # Bottom cap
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
    """Curved stone arch ring in XY plane with extrusion depth along Z.
    size = (outer_radius_x, arch_height_y, depth_z)
    extra = (inner_ratio, start_deg, end_deg) defaulting to (0.68, 0.0, 180.0).
    """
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
        # Front (+Z) face (CCW when viewed from +Z)
        add_quad(
            (i0[0], i0[1], hz), (o0[0], o0[1], hz), (o1[0], o1[1], hz), (i1[0], i1[1], hz),
            ((t0, s), (t0, 0.0), (t1, 0.0), (t1, s)),
        )
        # Back (-Z) face
        add_quad(
            (o0[0], o0[1], -hz), (i0[0], i0[1], -hz), (i1[0], i1[1], -hz), (o1[0], o1[1], -hz),
            ((t0, 0.0), (t0, s), (t1, s), (t1, 0.0)),
        )
        # Outer extrados rim
        add_quad(
            (o0[0], o0[1], hz), (o0[0], o0[1], -hz), (o1[0], o1[1], -hz), (o1[0], o1[1], hz),
            ((t0, s), (t0, 0.0), (t1, 0.0), (t1, s)),
        )
        # Inner intrados soffit
        add_quad(
            (i0[0], i0[1], -hz), (i0[0], i0[1], hz), (i1[0], i1[1], hz), (i1[0], i1[1], -hz),
            ((t0, 0.0), (t0, s), (t1, s), (t1, 0.0)),
        )

    # End caps at start and end angles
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
    """Organic faceted coastal basalt boulder / sea-stack crag with deterministic displacement."""
    rx, h, rz = part.size[0], part.size[1], part.size[2]
    segs = max(7, part.segments)
    rings = 5
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    seed = part.seed
    verts, norms, uvs, indices = [], [], [], []

    # Tapered organic profile from broad base to craggy peak
    ring_profiles = [
        (0.00, 1.00),
        (0.24, 0.96),
        (0.54, 0.78),
        (0.80, 0.50),
        (0.96, 0.20),
    ]
    ring_pts = []
    for r_idx, (yt, base_rad) in enumerate(ring_profiles):
        pts = []
        for i in range(segs):
            a = 2.0 * math.pi * i / segs
            jitter = 0.74 + 0.44 * _hash2(i, r_idx, seed * 31 + 17)
            y_jit = (0.06 * (_hash2(i + 13, r_idx, seed * 19 + 3) - 0.5)) if r_idx > 0 else 0.0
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

    # Craggy peak cap
    apex = (
        rx * 0.10 * (_hash2(1, 9, seed) - 0.5),
        h * 1.04,
        rz * 0.10 * (_hash2(2, 9, seed) - 0.5),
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

    # Bottom cap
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


def _build_wave_sheet_geometry(part: PartSpec):
    """Low-poly gently undulating dark ocean sheet in XZ plane (min Y at center.y, crests +amp)."""
    wx, amp, wz = part.size[0], part.size[1], part.size[2]
    nx = max(4, part.segments)
    nz = max(4, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    seed = part.seed

    grid = []
    for iz in range(nz + 1):
        fz = iz / nz
        z = (fz - 0.5) * wz
        row = []
        for ix in range(nx + 1):
            fx = ix / nx
            x = (fx - 0.5) * wx
            # Periodic waves so adjacent tiled ocean sheets stitch seamlessly!
            ph = seed * 0.7
            w = (
                0.55 * math.sin((fx * 2.0 + fz * 1.0) * 2.0 * math.pi + ph)
                + 0.30 * math.cos((fx * 3.0 - fz * 2.0) * 2.0 * math.pi + ph * 1.3)
                + 0.15 * math.sin((fx * 4.0 + fz * 3.0) * 2.0 * math.pi)
            )
            y = amp * (0.5 + 0.5 * w)
            row.append((x, y, z))
        grid.append(row)

    # Smooth vertex normals from finite differences
    grid_n = []
    for iz in range(nz + 1):
        row_n = []
        for ix in range(nx + 1):
            xm = grid[iz][max(0, ix - 1)]
            xp = grid[iz][min(nx, ix + 1)]
            zm = grid[max(0, iz - 1)][ix]
            zp = grid[min(nz, iz + 1)][ix]
            dx = _sub(xp, xm)
            dz = _sub(zp, zm)
            # +Z cross +X = +Y upward normal
            n_loc = _normalize(_cross(dz, dx))
            row_n.append(_normalize(_mul_mat_vec(rm, n_loc)))
        grid_n.append(row_n)

    verts, norms, uvs, indices = [], [], [], []
    for iz in range(nz + 1):
        fz = iz / nz
        for ix in range(nx + 1):
            fx = ix / nx
            verts.append(_add(part.center, _mul_mat_vec(rm, grid[iz][ix])))
            norms.append(grid_n[iz][ix])
            uvs.append((fx * s, fz * s))

    stride = nx + 1
    for iz in range(nz):
        for ix in range(nx):
            i00 = iz * stride + ix
            i10 = i00 + 1
            i01 = i00 + stride
            i11 = i01 + 1
            # CCW when viewed from +Y: (i00, i01, i11) and (i00, i11, i10)
            indices.extend([i00, i01, i11, i00, i11, i10])

    return verts, norms, uvs, indices


def _build_flat_ocean_sheet_geometry(part: PartSpec):
    """Uniformly subdivided flat ocean tile in XZ plane at Y = center.y (seamless 32x32 tiling for GPU Gerstner waves)."""
    wx, wz = part.size[0], part.size[2]
    nx = max(4, part.segments)
    nz = max(4, part.segments)
    rm = _rot_matrix_xyz(*part.rotation)
    s = part.uv_scale
    wn = _normalize(_mul_mat_vec(rm, (0.0, 1.0, 0.0)))

    verts, norms, uvs, indices = [], [], [], []
    for iz in range(nz + 1):
        fz = iz / nz
        z = (fz - 0.5) * wz
        for ix in range(nx + 1):
            fx = ix / nx
            x = (fx - 0.5) * wx
            verts.append(_add(part.center, _mul_mat_vec(rm, (x, 0.0, z))))
            norms.append(wn)
            uvs.append((fx * s, fz * s))

    stride = nx + 1
    for iz in range(nz):
        for ix in range(nx):
            i00 = iz * stride + ix
            i10 = i00 + 1
            i01 = i00 + stride
            i11 = i01 + 1
            # CCW when viewed from +Y: (i00, i01, i11) and (i00, i11, i10)
            indices.extend([i00, i01, i11, i00, i11, i10])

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
    if part.kind == "wave_sheet":
        return _build_wave_sheet_geometry(part)
    if part.kind == "flat_ocean_sheet":
        return _build_flat_ocean_sheet_geometry(part)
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_iberia_backdrop_assets.py"},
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
    tmp_dir = tempfile.mkdtemp(prefix="td_iberia_")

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
# Material Factory Helpers (Iberia Coastal Palette)
# ---------------------------------------------------------------------------

def _mat_seawall(name="seawall_stone", base=(0.30, 0.34, 0.36), seed=1):
    return MatSpec(name, base, metallic=0.03, roughness=0.72, surface="mossy_seawall_stone", normal_scale=1.15, seed=seed)


def _mat_limestone(name="limestone", base=(0.50, 0.47, 0.41), seed=2):
    return MatSpec(name, base, metallic=0.02, roughness=0.74, surface="iberia_limestone", normal_scale=1.05, seed=seed)


def _mat_iron(name="cast_iron", base=(0.24, 0.25, 0.26), seed=3):
    return MatSpec(name, base, metallic=0.84, roughness=0.34, surface="patina_cast_iron", normal_scale=1.05, seed=seed)


def _mat_timber(name="ship_timber", base=(0.24, 0.17, 0.12), seed=4):
    return MatSpec(name, base, metallic=0.03, roughness=0.68, surface="waterlogged_timber", normal_scale=1.15, seed=seed)


def _mat_gilded(name="gilded_bronze", base=(0.76, 0.58, 0.28), seed=5):
    return MatSpec(name, base, metallic=0.90, roughness=0.26, surface="gilded_bronze", normal_scale=1.0, seed=seed)


def _mat_reef(name="reef_basalt", base=(0.18, 0.21, 0.24), seed=6):
    return MatSpec(name, base, metallic=0.04, roughness=0.70, surface="seaborn_reef_rock", normal_scale=1.25, seed=seed)


def _mat_fresnel(name="fresnel_core", color=(1.00, 0.80, 0.36), strength=6.5, seed=7):
    return MatSpec(name, (0.98, 0.90, 0.72), metallic=0.08, roughness=0.12,
                   emission=color, emission_strength=strength, surface="fresnel_gold_glass", normal_scale=0.9, seed=seed)


def _mat_amber_lamp(name="amber_lamp", color=(1.00, 0.66, 0.22), strength=4.2, seed=8):
    return MatSpec(name, (0.96, 0.80, 0.54), metallic=0.08, roughness=0.16,
                   emission=color, emission_strength=strength, surface="amber_lantern_glass", normal_scale=0.9, seed=seed)


def _mat_seaborn_glow(name="seaborn_biolum", color=(0.14, 0.92, 0.98), strength=3.8, seed=9):
    return MatSpec(name, (0.28, 0.58, 0.66), metallic=0.04, roughness=0.28,
                   emission=color, emission_strength=strength, surface="seaborn_biolum", normal_scale=1.1, seed=seed)


def _mat_sail(name="sailcloth", base=(0.62, 0.57, 0.48), seed=10):
    return MatSpec(name, base, metallic=0.0, roughness=0.86, surface="tattered_sailcloth", normal_scale=0.85, seed=seed)


def _mat_ocean(name="dark_ocean", base=(0.014, 0.052, 0.080), seed=11):
    return MatSpec(name, base, metallic=0.04, roughness=0.19, surface="dark_ocean_swell", normal_scale=0.78, seed=seed)


def _mat_foam(name="ocean_foam", base=(0.024, 0.068, 0.098), seed=12):
    return MatSpec(name, base, metallic=0.02, roughness=0.24, surface="ocean_foam_crest", normal_scale=0.62, seed=seed)


# ---------------------------------------------------------------------------
# 12 Modular Iberia Coastal Backdrop Asset Definitions
# ---------------------------------------------------------------------------

def build_tidal_seawall_segment():
    """Near ring #1: Stone masonry breakwater wall with algae waterline band, coping & mooring rings."""
    mats = [
        _mat_seawall("wall_masonry", (0.31, 0.35, 0.36), seed=11),
        _mat_limestone("wall_coping", (0.58, 0.54, 0.46), seed=12),
        _mat_iron("wall_iron", (0.24, 0.25, 0.26), seed=13),
    ]
    parts = [
        # Deep submerged footing apron + main retaining wall body (2.0 wide)
        PartSpec("bevel_box", (0.0, 0.20, 0.0), (2.02, 0.40, 0.56), "wall_masonry", bevel=0.10, uv_scale=1.0),
        PartSpec("bevel_box", (0.0, 0.68, 0.0), (2.00, 0.62, 0.42), "wall_masonry", bevel=0.08, uv_scale=1.0),
        # Carved Iberian limestone coping slab
        PartSpec("bevel_box", (0.0, 1.05, 0.0), (2.06, 0.14, 0.50), "wall_coping", bevel=0.16, uv_scale=1.0),
        # Twin angled stone buttress piers at segment joints
        PartSpec("bevel_box", (-0.86, 0.54, 0.04), (0.30, 1.08, 0.54), "wall_masonry", bevel=0.10),
        PartSpec("bevel_box", (0.86, 0.54, 0.04), (0.30, 1.08, 0.54), "wall_masonry", bevel=0.10),
        PartSpec("bevel_box", (-0.86, 1.12, 0.04), (0.34, 0.12, 0.58), "wall_coping", bevel=0.16),
        PartSpec("bevel_box", (0.86, 1.12, 0.04), (0.34, 0.12, 0.58), "wall_coping", bevel=0.16),
        # Cast-iron drainage culvert grate & mooring plates
        PartSpec("bevel_box", (0.0, 0.42, 0.22), (0.42, 0.28, 0.06), "wall_iron", bevel=0.12),
        PartSpec("cylinder", (-0.48, 0.80, 0.23), (0.075, 0.05, 0.075), "wall_iron", rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
        PartSpec("cylinder", (0.48, 0.80, 0.23), (0.075, 0.05, 0.075), "wall_iron", rotation=(math.pi * 0.5, 0.0, 0.0), segments=10),
    ]
    return mats, parts


def build_sluice_gate_winch():
    """Near ring #2: Rusted cast-iron tidal sluice gate & manual handwheel winch gantry (tidal_dam signature)."""
    mats = [
        _mat_seawall("sluice_pier", (0.30, 0.34, 0.35), seed=21),
        _mat_limestone("sluice_trim", (0.58, 0.53, 0.45), seed=22),
        _mat_iron("sluice_iron", (0.24, 0.24, 0.25), seed=23),
        _mat_amber_lamp("sluice_lamp", (1.00, 0.66, 0.20), 4.0, seed=24),
    ]
    parts = [
        # Heavy stone flank piers with beveled cutwater noses
        PartSpec("bevel_box", (-1.02, 0.96, 0.0), (0.52, 1.92, 0.84), "sluice_pier", bevel=0.10),
        PartSpec("bevel_box", (1.02, 0.96, 0.0), (0.52, 1.92, 0.84), "sluice_pier", bevel=0.10),
        PartSpec("bevel_box", (-1.02, 1.98, 0.0), (0.60, 0.14, 0.92), "sluice_trim", bevel=0.14),
        PartSpec("bevel_box", (1.02, 1.98, 0.0), (0.60, 0.14, 0.92), "sluice_trim", bevel=0.14),
        # Submerged stone threshold sill
        PartSpec("bevel_box", (0.0, 0.14, 0.0), (2.48, 0.28, 0.72), "sluice_pier", bevel=0.10),
        # Partially raised ribbed cast-iron sluice gate leaf
        PartSpec("bevel_box", (0.0, 1.18, 0.0), (1.62, 0.96, 0.12), "sluice_iron", bevel=0.08),
        PartSpec("box", (0.0, 0.92, 0.0), (1.66, 0.10, 0.18), "sluice_iron"),
        PartSpec("box", (0.0, 1.22, 0.0), (1.66, 0.10, 0.18), "sluice_iron"),
        PartSpec("box", (0.0, 1.52, 0.0), (1.66, 0.10, 0.18), "sluice_iron"),
        # Vertical guide channels on pier inner faces
        PartSpec("box", (-0.75, 1.12, 0.0), (0.08, 1.85, 0.24), "sluice_iron"),
        PartSpec("box", (0.75, 1.12, 0.0), (0.08, 1.85, 0.24), "sluice_iron"),
        # Overhead cast-iron winch gantry bridge & side uprights
        PartSpec("bevel_box", (0.0, 2.08, 0.0), (2.36, 0.22, 0.42), "sluice_iron", bevel=0.12),
        # Twin threaded lifting screw rods
        PartSpec("cylinder", (-0.48, 1.76, 0.0), (0.042, 1.38, 0.042), "sluice_iron", segments=8),
        PartSpec("cylinder", (0.48, 1.76, 0.0), (0.042, 1.38, 0.042), "sluice_iron", segments=8),
        # Gearbox housings + manual spoked handwheels
        PartSpec("bevel_box", (-0.48, 2.28, 0.0), (0.28, 0.24, 0.30), "sluice_iron", bevel=0.12),
        PartSpec("bevel_box", (0.48, 2.28, 0.0), (0.28, 0.24, 0.30), "sluice_iron", bevel=0.12),
        PartSpec("cylinder", (-0.48, 2.30, 0.24), (0.24, 0.05, 0.24), "sluice_iron", rotation=(math.pi * 0.5, 0.0, 0.0), segments=12),
        PartSpec("cylinder", (0.48, 2.30, 0.24), (0.24, 0.05, 0.24), "sluice_iron", rotation=(math.pi * 0.5, 0.0, 0.0), segments=12),
        # Warm harbor warning lantern bracket on left pier
        PartSpec("box", (-1.02, 1.66, 0.52), (0.08, 0.08, 0.28), "sluice_iron"),
        PartSpec("cylinder", (-1.02, 1.50, 0.62), (0.11, 0.24, 0.11), "sluice_lamp", segments=8),
        PartSpec("cylinder", (-1.02, 1.66, 0.62), (0.15, 0.07, 0.15), "sluice_iron", top_scale=0.35, segments=8),
    ]
    return mats, parts


def build_pier_bollard_steps():
    """Near ring #3: Mooring stone bollards, iron chain railing & wet submerged stone tide steps."""
    mats = [
        _mat_seawall("step_stone", (0.29, 0.34, 0.35), seed=31),
        _mat_limestone("bollard_stone", (0.56, 0.52, 0.45), seed=32),
        _mat_iron("chain_iron", (0.23, 0.24, 0.26), seed=33),
        _mat_amber_lamp("dock_lamp", (1.00, 0.68, 0.24), 3.6, seed=34),
    ]
    parts = [
        # Three descending wet tidal stone steps
        PartSpec("bevel_box", (0.0, 0.12, 0.36), (2.10, 0.24, 0.44), "step_stone", bevel=0.12),
        PartSpec("bevel_box", (0.0, 0.26, 0.02), (2.10, 0.52, 0.48), "step_stone", bevel=0.10),
        PartSpec("bevel_box", (0.0, 0.40, -0.34), (2.10, 0.80, 0.46), "step_stone", bevel=0.10),
        # Twin stout stone mooring bollards with iron capstan heads
        PartSpec("cylinder", (-0.82, 0.94, -0.34), (0.18, 0.36, 0.18), "bollard_stone", top_scale=0.84, segments=10),
        PartSpec("cylinder", (-0.82, 1.14, -0.34), (0.21, 0.10, 0.21), "chain_iron", segments=10),
        PartSpec("cylinder", (0.82, 0.94, -0.34), (0.18, 0.36, 0.18), "bollard_stone", top_scale=0.84, segments=10),
        PartSpec("cylinder", (0.82, 1.14, -0.34), (0.21, 0.10, 0.21), "chain_iron", segments=10),
        # Center iron railing post + sagged chain bar segments
        PartSpec("cylinder", (0.0, 0.98, -0.34), (0.055, 0.44, 0.055), "chain_iron", segments=8),
        PartSpec("cylinder", (-0.41, 1.00, -0.34), (0.028, 0.82, 0.028), "chain_iron", rotation=(0.0, 0.0, math.pi * 0.5 + 0.10), segments=8),
        PartSpec("cylinder", (0.41, 1.00, -0.34), (0.028, 0.82, 0.028), "chain_iron", rotation=(0.0, 0.0, math.pi * 0.5 - 0.10), segments=8),
        # Low pier marker lantern atop central post
        PartSpec("cylinder", (0.0, 1.28, -0.34), (0.085, 0.18, 0.085), "dock_lamp", segments=8),
        PartSpec("cylinder", (0.0, 1.40, -0.34), (0.12, 0.06, 0.12), "chain_iron", top_scale=0.3, segments=8),
    ]
    return mats, parts


def build_reef_seaborn_cluster():
    """Near ring #4: Wet basalt coastal reef boulders encrusted with glowing cyan/teal Seaborn coral pods."""
    mats = [
        _mat_reef("reef_dark", (0.18, 0.21, 0.24), seed=41),
        _mat_seawall("reef_moss", (0.22, 0.28, 0.29), seed=42),
        _mat_seaborn_glow("seaborn_pods", (0.14, 0.92, 0.98), 4.0, seed=43),
    ]
    parts = [
        # Three clustered craggy coastal boulders
        PartSpec("rock_crag", (-0.32, 0.0, 0.10), (0.72, 0.88, 0.64), "reef_dark", segments=9, seed=411),
        PartSpec("rock_crag", (0.42, 0.0, -0.18), (0.64, 0.72, 0.56), "reef_moss", segments=9, seed=412),
        PartSpec("rock_crag", (0.06, 0.0, 0.44), (0.50, 0.52, 0.48), "reef_dark", segments=8, seed=413),
        # Bioluminescent Seaborn coral stalks & bulbous glowing spore domes
        PartSpec("cylinder", (-0.10, 0.62, 0.16), (0.09, 0.48, 0.09), "seaborn_pods", rotation=(0.18, 0.0, -0.14), top_scale=0.65, segments=8),
        PartSpec("dome", (-0.06, 0.84, 0.20), (0.16, 0.18, 0.16), "seaborn_pods", segments=10),
        PartSpec("cylinder", (0.34, 0.54, 0.08), (0.075, 0.36, 0.075), "seaborn_pods", rotation=(-0.14, 0.0, 0.22), top_scale=0.68, segments=8),
        PartSpec("dome", (0.38, 0.70, 0.04), (0.13, 0.14, 0.13), "seaborn_pods", segments=10),
        PartSpec("dome", (-0.42, 0.48, 0.36), (0.18, 0.16, 0.18), "seaborn_pods", segments=10),
        PartSpec("dome", (0.14, 0.34, -0.34), (0.15, 0.15, 0.15), "seaborn_pods", segments=10),
    ]
    return mats, parts


def build_iberia_golden_lighthouse():
    """Mid ring Hero #1: Iconic Iberian Golden Age octagonal stone lighthouse with gilded dome & Fresnel lantern."""
    mats = [
        _mat_seawall("lh_foundation", (0.28, 0.32, 0.34), seed=51),
        _mat_limestone("lh_limestone", (0.52, 0.48, 0.42), seed=52),
        _mat_iron("lh_gallery_iron", (0.22, 0.24, 0.25), seed=53),
        _mat_gilded("lh_gilded_dome", (0.80, 0.62, 0.28), seed=54),
        _mat_fresnel("lh_fresnel_lens", (1.00, 0.82, 0.38), 6.8, seed=55),
    ]
    parts = [
        # Broad rocky/stone octagonal seawall plinth + stepped base collar (Y = 0..2.45)
        PartSpec("cylinder", (0.0, 0.85, 0.0), (2.45, 1.70, 2.45), "lh_foundation", top_scale=0.88, segments=8, uv_scale=2.0),
        PartSpec("cylinder", (0.0, 2.02, 0.0), (2.15, 0.66, 2.15), "lh_limestone", top_scale=0.90, segments=8, uv_scale=1.6),
        PartSpec("cylinder", (0.0, 2.42, 0.0), (2.06, 0.18, 2.06), "lh_limestone", segments=8),
        # Arched Gothic entrance portal projecting toward +Z
        PartSpec("bevel_box", (0.0, 1.75, 1.98), (1.16, 1.55, 0.58), "lh_limestone", bevel=0.10),
        PartSpec("bevel_box", (0.0, 1.62, 2.24), (0.64, 1.12, 0.14), "lh_gallery_iron", bevel=0.08),
        # Lower octagonal shaft (Y = 2.5..6.8) + middle belt cornice
        PartSpec("cylinder", (0.0, 4.65, 0.0), (1.84, 4.30, 1.84), "lh_limestone", top_scale=0.86, segments=8, uv_scale=2.2),
        PartSpec("cylinder", (0.0, 6.86, 0.0), (1.72, 0.24, 1.72), "lh_limestone", segments=8),
        # Upper octagonal shaft (Y = 6.95..10.65)
        PartSpec("cylinder", (0.0, 8.80, 0.0), (1.58, 3.70, 1.58), "lh_limestone", top_scale=0.86, segments=8, uv_scale=2.0),
        # Cantilevered stone corbel crown & gallery deck (Y = 10.65..11.25)
        PartSpec("cylinder", (0.0, 10.82, 0.0), (1.42, 0.42, 1.42), "lh_limestone", top_scale=1.34, segments=8),
        PartSpec("cylinder", (0.0, 11.14, 0.0), (1.96, 0.24, 1.96), "lh_limestone", segments=8),
        # Lantern room base plinth (Y = 11.25..11.80)
        PartSpec("cylinder", (0.0, 11.54, 0.0), (1.34, 0.56, 1.34), "lh_limestone", segments=8),
        # Glowing Golden Fresnel Lantern Room (center Y = 12.65!)
        PartSpec("cylinder", (0.0, 12.65, 0.0), (1.16, 1.68, 1.16), "lh_fresnel_lens", segments=12, uv_scale=2.0),
        # Ornate gilded bronze cornice ring above lantern
        PartSpec("cylinder", (0.0, 13.56, 0.0), (1.42, 0.22, 1.42), "lh_gilded_dome", segments=12),
        # Baroque Iberian ribbed gilded cupola dome (Y = 13.65..14.95)
        PartSpec("dome", (0.0, 13.65, 0.0), (1.32, 1.30, 1.32), "lh_gilded_dome", segments=12, uv_scale=1.5),
        # Finial lantern pinnacle & golden astrolabe/cross crown (Y = 14.95..16.10)
        PartSpec("cylinder", (0.0, 15.32, 0.0), (0.24, 0.72, 0.24), "lh_gilded_dome", top_scale=0.35, segments=8),
        PartSpec("cylinder", (0.0, 15.82, 0.0), (0.055, 0.65, 0.055), "lh_gilded_dome", segments=8),
        PartSpec("bevel_box", (0.0, 15.86, 0.0), (0.58, 0.08, 0.08), "lh_gilded_dome", bevel=0.18),
        PartSpec("bevel_box", (0.0, 15.86, 0.0), (0.08, 0.08, 0.58), "lh_gilded_dome", bevel=0.18),
    ]

    # 8 radial stone buttress ribs on lower base + 8 iron gallery handrail stanchions + 8 lantern mullions
    for i in range(8):
        a = 2.0 * math.pi * i / 8.0 + math.pi / 8.0
        ca, sa = math.cos(a), math.sin(a)
        # Base stone buttress piers
        parts.append(PartSpec(
            "bevel_box", (ca * 2.15, 1.15, sa * 2.15), (0.42, 2.25, 0.58),
            "lh_foundation", rotation=(0.0, -a, 0.0), bevel=0.10,
        ))
        # Recessed Gothic pointed blind arch frames around mid-shaft (alternating 4 cardinal + 4 diagonal)
        parts.append(PartSpec(
            "bevel_box", (ca * 1.54, 8.65, sa * 1.54), (0.48, 1.85, 0.16),
            "lh_gallery_iron", rotation=(0.0, -a + math.pi * 0.5, 0.0), bevel=0.10,
        ))
        parts.append(PartSpec(
            "bevel_box", (ca * 1.72, 4.85, sa * 1.72), (0.44, 1.45, 0.16),
            "lh_gallery_iron", rotation=(0.0, -a + math.pi * 0.5, 0.0), bevel=0.10,
        ))
        # Gallery outer railing posts
        parts.append(PartSpec(
            "cylinder", (ca * 1.84, 11.68, sa * 1.84), (0.048, 0.88, 0.048),
            "lh_gallery_iron", segments=8,
        ))
        # Gallery horizontal railing segments connecting post i to i+1
        a_next = a + math.pi * 0.25
        mx = (ca + math.cos(a_next)) * 0.5 * 1.84
        mz = (sa + math.sin(a_next)) * 0.5 * 1.84
        mid_a = a + math.pi * 0.125
        parts.append(PartSpec(
            "box", (mx, 12.06, mz), (0.06, 0.07, 1.44),
            "lh_gallery_iron", rotation=(0.0, -mid_a, 0.0),
        ))
        parts.append(PartSpec(
            "box", (mx, 11.68, mz), (0.05, 0.05, 1.44),
            "lh_gallery_iron", rotation=(0.0, -mid_a, 0.0),
        ))
        # Lantern room outer bronze mullion ribs
        parts.append(PartSpec(
            "cylinder", (ca * 1.24, 12.65, sa * 1.24), (0.055, 1.74, 0.055),
            "lh_gilded_dome", segments=8,
        ))

    return mats, parts


def build_iberia_arched_viaduct():
    """Mid ring Hero #2: Classical Iberian arched stone seawall & collapsed broken bridge ruins."""
    mats = [
        _mat_seawall("viaduct_base", (0.29, 0.34, 0.35), seed=61),
        _mat_limestone("viaduct_arch", (0.63, 0.58, 0.49), seed=62),
        _mat_iron("viaduct_iron", (0.23, 0.25, 0.26), seed=63),
        _mat_amber_lamp("viaduct_sconce", (1.00, 0.66, 0.22), 4.0, seed=64),
    ]
    parts = [
        # Three heavy stone piers grounded into tidewater (span centers at -1.5, +1.5, +4.1 broken)
        PartSpec("bevel_box", (-3.00, 1.45, 0.0), (1.05, 2.90, 1.72), "viaduct_base", bevel=0.08, uv_scale=1.5),
        PartSpec("bevel_box", (0.00, 1.45, 0.0), (1.05, 2.90, 1.72), "viaduct_base", bevel=0.08, uv_scale=1.5),
        PartSpec("bevel_box", (3.00, 1.38, 0.0), (1.05, 2.76, 1.72), "viaduct_base", bevel=0.08, uv_scale=1.5),
        # Pier plinth moldings & impost capitals
        PartSpec("bevel_box", (-3.00, 2.94, 0.0), (1.22, 0.20, 1.88), "viaduct_arch", bevel=0.14),
        PartSpec("bevel_box", (0.00, 2.94, 0.0), (1.22, 0.20, 1.88), "viaduct_arch", bevel=0.14),
        PartSpec("bevel_box", (3.00, 2.82, 0.0), (1.22, 0.20, 1.88), "viaduct_arch", bevel=0.14),
        # Two full classical semicircular stone arches (between piers -3..0 and 0..+3)
        PartSpec("arch_span", (-1.50, 2.94, 0.0), (1.50, 1.50, 1.56), "viaduct_arch", segments=14, extra=(0.66, 0.0, 180.0)),
        PartSpec("arch_span", (1.50, 2.94, 0.0), (1.50, 1.50, 1.56), "viaduct_arch", segments=14, extra=(0.66, 0.0, 180.0)),
        # Dramatic broken/collapsed third arch stump cantilevering off the east pier (+3.0 -> +4.4)
        PartSpec("arch_span", (4.45, 2.82, 0.0), (1.45, 1.45, 1.52), "viaduct_arch", segments=8, extra=(0.66, 118.0, 180.0)),
        # Spandrel masonry wall blocks above the intact arches & upper walkway parapet
        PartSpec("bevel_box", (-3.00, 3.85, 0.0), (1.02, 1.62, 1.56), "viaduct_arch", bevel=0.06),
        PartSpec("bevel_box", (0.00, 3.85, 0.0), (1.02, 1.62, 1.56), "viaduct_arch", bevel=0.06),
        PartSpec("bevel_box", (3.00, 3.68, 0.0), (1.02, 1.48, 1.56), "viaduct_arch", bevel=0.06),
        PartSpec("bevel_box", (-0.35, 4.62, 0.0), (6.50, 0.36, 1.84), "viaduct_arch", bevel=0.12, uv_scale=2.0),
        # Battlement/parapet coping along intact bridge deck + jagged broken rubble end
        PartSpec("bevel_box", (-1.50, 5.00, 0.78), (4.20, 0.44, 0.24), "viaduct_arch", bevel=0.10),
        PartSpec("bevel_box", (-1.50, 5.00, -0.78), (4.20, 0.44, 0.24), "viaduct_arch", bevel=0.10),
        PartSpec("bevel_box", (2.10, 4.92, 0.78), (1.40, 0.34, 0.24), "viaduct_arch", rotation=(0.0, 0.0, -0.14), bevel=0.10),
        PartSpec("rock_crag", (4.10, 0.0, 0.15), (0.85, 0.78, 0.75), "viaduct_base", segments=8, seed=611),
        PartSpec("rock_crag", (4.85, 0.0, -0.25), (0.62, 0.56, 0.58), "viaduct_arch", segments=7, seed=612),
        # Warm amber iron wall-sconce lanterns mounted on central & west piers
        PartSpec("box", (-3.00, 2.52, 0.98), (0.10, 0.10, 0.32), "viaduct_iron"),
        PartSpec("cylinder", (-3.00, 2.34, 1.10), (0.13, 0.28, 0.13), "viaduct_sconce", segments=8),
        PartSpec("box", (0.00, 2.52, 0.98), (0.10, 0.10, 0.32), "viaduct_iron"),
        PartSpec("cylinder", (0.00, 2.34, 1.10), (0.13, 0.28, 0.13), "viaduct_sconce", segments=8),
        # Iron tie-rods / balustrade remnants on deck
        PartSpec("cylinder", (1.60, 5.02, -0.76), (0.045, 0.52, 0.045), "viaduct_iron", segments=8),
        PartSpec("cylinder", (2.60, 4.98, -0.76), (0.045, 0.48, 0.045), "viaduct_iron", segments=8),
    ]
    return mats, parts


def build_beached_galleon_wreck():
    """Mid ring Hero #3: Stranded antique Iberian galleon shipwreck heeled on dark coastal reefs."""
    mats = [
        _mat_timber("hull_timber", (0.24, 0.17, 0.12), seed=71),
        _mat_reef("wreck_reef", (0.17, 0.20, 0.23), seed=72),
        _mat_iron("wreck_iron", (0.22, 0.24, 0.25), seed=73),
        _mat_sail("tattered_sail", (0.60, 0.55, 0.46), seed=74),
        _mat_amber_lamp("stern_lantern", (1.00, 0.64, 0.22), 3.4, seed=75),
    ]
    roll = 0.26   # Dramatic ~15-deg list to starboard
    pitch = -0.08
    parts = [
        # Coastal reef crags cradling the stranded hull
        PartSpec("rock_crag", (-1.85, 0.0, 0.65), (1.35, 0.92, 1.10), "wreck_reef", segments=9, seed=711),
        PartSpec("rock_crag", (1.60, 0.0, -0.70), (1.45, 1.04, 1.18), "wreck_reef", segments=9, seed=712),
        PartSpec("rock_crag", (0.10, 0.0, 0.95), (0.95, 0.62, 0.82), "wreck_reef", segments=8, seed=713),
        # Lower submerged keel & broad galleon hull belly (heeled at roll angle)
        PartSpec("bevel_box", (0.0, 0.78, 0.0), (5.20, 1.10, 1.86), "hull_timber", rotation=(roll, 0.0, pitch), bevel=0.18, uv_scale=2.0),
        # Tapered prow / bowsprit section (-X)
        PartSpec("bevel_box", (-2.95, 1.12, -0.10), (1.65, 1.02, 1.18), "hull_timber", rotation=(roll, 0.0, pitch - 0.18), bevel=0.22),
        PartSpec("cylinder", (-3.85, 1.88, -0.28), (0.085, 2.35, 0.085), "hull_timber", rotation=(roll, 0.0, 1.08), top_scale=0.52, segments=8),
        # High Iberian aft stern castle (+X) with weathered gilded/iron galleries
        PartSpec("bevel_box", (2.15, 1.66, -0.20), (1.75, 1.65, 1.72), "hull_timber", rotation=(roll, 0.0, pitch + 0.05), bevel=0.12),
        PartSpec("bevel_box", (2.98, 1.92, -0.28), (0.20, 1.12, 1.48), "wreck_iron", rotation=(roll, 0.0, pitch + 0.05), bevel=0.10),
        # Dim stern castle beacon lantern (still glowing faintly in the mist)
        PartSpec("cylinder", (3.22, 2.52, -0.36), (0.16, 0.34, 0.16), "stern_lantern", rotation=(roll, 0.0, pitch), segments=8),
        PartSpec("cylinder", (3.22, 2.74, -0.36), (0.20, 0.10, 0.20), "wreck_iron", top_scale=0.35, rotation=(roll, 0.0, pitch), segments=8),
        # Exposed broken curved hull ribs rising along starboard & port breach
        PartSpec("bevel_box", (-1.10, 1.48, 0.72), (0.20, 1.12, 0.16), "hull_timber", rotation=(roll + 0.22, 0.0, -0.08), bevel=0.15),
        PartSpec("bevel_box", (-0.30, 1.56, 0.74), (0.20, 1.24, 0.16), "hull_timber", rotation=(roll + 0.18, 0.0, 0.04), bevel=0.15),
        PartSpec("bevel_box", (0.50, 1.50, 0.70), (0.20, 1.02, 0.16), "hull_timber", rotation=(roll + 0.25, 0.0, -0.05), bevel=0.15),
        PartSpec("bevel_box", (-0.70, 1.54, -0.84), (0.20, 1.18, 0.16), "hull_timber", rotation=(roll - 0.18, 0.0, 0.06), bevel=0.15),
        PartSpec("bevel_box", (0.15, 1.62, -0.86), (0.20, 1.32, 0.16), "hull_timber", rotation=(roll - 0.15, 0.0, -0.04), bevel=0.15),
        # Snapped mainmast (tall angled trunk) & broken crow's nest
        PartSpec("cylinder", (0.15, 2.92, -0.32), (0.15, 3.85, 0.15), "hull_timber", rotation=(roll + 0.06, 0.0, -0.10), top_scale=0.66, segments=10),
        PartSpec("cylinder", (0.28, 3.68, -0.48), (0.48, 0.26, 0.48), "wreck_iron", rotation=(roll + 0.06, 0.0, -0.10), segments=10),
        # Tilted broken foremast (-X)
        PartSpec("cylinder", (-1.55, 2.28, -0.18), (0.12, 2.55, 0.12), "hull_timber", rotation=(roll - 0.08, 0.0, 0.20), top_scale=0.70, segments=8),
        # Broken crooked yardarm + tattered draped canvas sail remnants
        PartSpec("cylinder", (0.24, 3.35, -0.44), (0.075, 2.85, 0.075), "hull_timber", rotation=(0.35, 0.42, 1.28), segments=8),
        PartSpec("bevel_box", (0.24, 2.86, -0.36), (0.12, 1.15, 1.95), "tattered_sail", rotation=(0.32, 0.42, 0.16), bevel=0.15),
        PartSpec("bevel_box", (-1.52, 2.56, -0.10), (0.10, 0.78, 1.32), "tattered_sail", rotation=(0.24, -0.35, 0.22), bevel=0.15),
    ]
    return mats, parts


def build_tidal_watchtower_lamp():
    """Mid ring Hero #4: Rusted harbor tidal-gauge watch pillar with warm amber coastal storm lantern."""
    mats = [
        _mat_seawall("gauge_stone", (0.30, 0.34, 0.36), seed=81),
        _mat_iron("gauge_iron", (0.22, 0.24, 0.25), seed=82),
        _mat_gilded("gauge_brass", (0.74, 0.56, 0.26), seed=83),
        _mat_amber_lamp("storm_lamp", (1.00, 0.66, 0.20), 4.8, seed=84),
    ]
    parts = [
        # Tapered stone tidal-gauge base pier
        PartSpec("cylinder", (0.0, 0.72, 0.0), (0.68, 1.44, 0.68), "gauge_stone", top_scale=0.78, segments=8),
        PartSpec("cylinder", (0.0, 1.50, 0.0), (0.60, 0.14, 0.60), "gauge_stone", segments=8),
        # Four angled wrought-iron lattice corner legs
        PartSpec("cylinder", (-0.28, 3.05, -0.28), (0.045, 3.10, 0.045), "gauge_iron", rotation=(0.06, 0.0, -0.06), segments=8),
        PartSpec("cylinder", (0.28, 3.05, -0.28), (0.045, 3.10, 0.045), "gauge_iron", rotation=(0.06, 0.0, 0.06), segments=8),
        PartSpec("cylinder", (-0.28, 3.05, 0.28), (0.045, 3.10, 0.045), "gauge_iron", rotation=(-0.06, 0.0, -0.06), segments=8),
        PartSpec("cylinder", (0.28, 3.05, 0.28), (0.045, 3.10, 0.045), "gauge_iron", rotation=(-0.06, 0.0, 0.06), segments=8),
        # Horizontal iron bracing rings
        PartSpec("bevel_box", (0.0, 2.40, 0.0), (0.64, 0.08, 0.64), "gauge_iron", bevel=0.14),
        PartSpec("bevel_box", (0.0, 3.45, 0.0), (0.50, 0.08, 0.50), "gauge_iron", bevel=0.14),
        PartSpec("bevel_box", (0.0, 4.55, 0.0), (0.58, 0.12, 0.58), "gauge_iron", bevel=0.14),
        # Cantilevered harbor lamp arm projecting toward +Z
        PartSpec("bevel_box", (0.0, 4.55, 0.52), (0.10, 0.10, 0.96), "gauge_iron", bevel=0.14),
        PartSpec("box", (0.0, 4.24, 0.38), (0.07, 0.64, 0.07), "gauge_iron", rotation=(0.75, 0.0, 0.0)),
        # Hanging warm-amber Iberian storm lantern + brass cap
        PartSpec("cylinder", (0.0, 4.18, 0.92), (0.22, 0.46, 0.22), "storm_lamp", segments=10),
        PartSpec("dome", (0.0, 4.42, 0.92), (0.28, 0.22, 0.28), "gauge_brass", segments=10),
        PartSpec("cylinder", (0.0, 3.92, 0.92), (0.24, 0.08, 0.24), "gauge_brass", top_scale=0.65, segments=10),
        # Top weathervane spire & crossarm
        PartSpec("cylinder", (0.0, 5.18, 0.0), (0.038, 1.18, 0.038), "gauge_iron", segments=8),
        PartSpec("box", (0.0, 5.42, 0.0), (0.72, 0.05, 0.05), "gauge_brass"),
        PartSpec("box", (0.0, 5.42, 0.0), (0.05, 0.05, 0.72), "gauge_brass"),
    ]
    return mats, parts


def build_dark_sea_expanse():
    """Far ring #1: Uniformly subdivided flat 32x32 seamless ocean surface for real-time GPU Gerstner waves."""
    mats = [
        _mat_ocean("ocean_surface", (0.014, 0.052, 0.080), seed=91),
        _mat_foam("ocean_crests", (0.024, 0.068, 0.098), seed=92),
        _mat_reef("ocean_seabed_skirt", (0.015, 0.030, 0.045), seed=93),
    ]
    parts = [
        # Part 0: Flat 32x32 ocean surface at Y = 0.27 with uniform 48x48 subdivision (exact edge alignment at +/-16.0)
        PartSpec("flat_ocean_sheet", (0.0, 0.27, 0.0), (32.0, 0.0, 32.0), "ocean_surface", segments=48, uv_scale=4.0, seed=91),
        # Submerged deep seabed fallback strata (Y = 0.00..0.04, strictly below dynamic wave troughs)
        PartSpec("box", (0.0, 0.015, 0.0), (31.6, 0.03, 31.6), "ocean_crests", uv_scale=4.0),
        PartSpec("box", (0.0, 0.02, 0.0), (32.0, 0.04, 32.0), "ocean_seabed_skirt", uv_scale=4.0),
    ]
    return mats, parts


def build_sea_arch_monolith():
    """Far ring #2: Dramatic coastal sea-eroded basalt arch monolith with ruined stone crown & Seaborn veins."""
    mats = [
        _mat_reef("arch_basalt", (0.16, 0.20, 0.24), seed=101),
        _mat_limestone("arch_ruin_cap", (0.48, 0.46, 0.42), seed=102),
        _mat_seaborn_glow("arch_biolum", (0.12, 0.88, 0.96), 2.8, seed=103),
    ]
    parts = [
        # Twin massive eroded sea-cliff pillars
        PartSpec("rock_crag", (-4.10, 0.0, 0.0), (3.10, 12.20, 3.20), "arch_basalt", segments=9, seed=1011, uv_scale=3.0),
        PartSpec("rock_crag", (4.10, 0.0, 0.20), (2.85, 11.40, 2.95), "arch_basalt", segments=9, seed=1012, uv_scale=3.0),
        # Natural stone sea-arch bridge spanning between the two crags
        PartSpec("arch_span", (0.0, 6.20, 0.0), (4.60, 4.40, 2.90), "arch_basalt", segments=12, extra=(0.56, 0.0, 180.0), uv_scale=2.5),
        # Craggy limestone ridge & weathered ancient ruin stones atop the arch
        PartSpec("rock_crag", (-1.10, 9.60, 0.0), (3.40, 4.60, 2.40), "arch_basalt", segments=8, seed=1013, uv_scale=2.0),
        PartSpec("bevel_box", (-2.20, 11.60, 0.10), (1.85, 2.10, 1.45), "arch_ruin_cap", rotation=(0.0, 0.22, -0.06), bevel=0.10),
        PartSpec("bevel_box", (2.60, 10.60, -0.15), (1.40, 1.55, 1.25), "arch_ruin_cap", rotation=(0.0, -0.18, 0.08), bevel=0.10),
        # Subtle waterline Seaborn bioluminescent reef encrustation at base
        PartSpec("dome", (-2.60, 0.45, 2.10), (0.85, 0.55, 0.85), "arch_biolum", segments=10),
        PartSpec("dome", (2.80, 0.40, 2.00), (0.75, 0.50, 0.75), "arch_biolum", segments=10),
    ]
    return mats, parts


def build_jagged_sea_stack():
    """Far ring #3: Towering splintered coastal sea stack / cliff monolith silhouette."""
    mats = [
        _mat_reef("stack_basalt", (0.15, 0.19, 0.23), seed=111),
        _mat_seawall("stack_strata", (0.24, 0.28, 0.31), seed=112),
        _mat_limestone("stack_crest", (0.44, 0.43, 0.40), seed=113),
    ]
    parts = [
        # Broad undercut reef pedestal
        PartSpec("rock_crag", (0.0, 0.0, 0.0), (4.60, 5.20, 4.10), "stack_basalt", segments=10, seed=1111, uv_scale=3.0),
        # Towering primary splintered spire
        PartSpec("rock_crag", (-0.65, 3.20, -0.30), (3.10, 14.80, 2.85), "stack_basalt", segments=9, seed=1112, uv_scale=3.5),
        # Secondary side pinnacle leaning seaward
        PartSpec("rock_crag", (2.45, 1.80, 0.90), (2.25, 9.60, 2.15), "stack_strata", rotation=(0.08, 0.3, -0.14), segments=8, seed=1113, uv_scale=2.5),
        # Pale eroded limestone cap strata catching high coastal mist light
        PartSpec("rock_crag", (-0.90, 12.40, -0.45), (1.75, 4.80, 1.65), "stack_crest", segments=8, seed=1114, uv_scale=2.0),
    ]
    return mats, parts


def build_distant_ruined_lighthouse():
    """Far ring #4: Abandoned distant coastal watch-ruin & broken sea-jetty silhouette on a rocky islet."""
    mats = [
        _mat_reef("islet_rock", (0.16, 0.20, 0.24), seed=121),
        _mat_limestone("ruin_tower", (0.50, 0.48, 0.43), seed=122),
        _mat_iron("ruin_iron", (0.20, 0.22, 0.24), seed=123),
        _mat_amber_lamp("ruin_ember", (1.00, 0.62, 0.22), 3.2, seed=124),
    ]
    parts = [
        # Rocky coastal islet base
        PartSpec("rock_crag", (0.0, 0.0, 0.0), (4.40, 4.20, 3.80), "islet_rock", segments=10, seed=1211, uv_scale=3.0),
        PartSpec("rock_crag", (3.80, 0.0, 0.60), (2.60, 2.40, 2.20), "islet_rock", segments=8, seed=1212, uv_scale=2.0),
        # Tall weathered octagonal watch-tower shaft with broken slant top
        PartSpec("cylinder", (-0.40, 10.20, -0.20), (1.72, 13.60, 1.72), "ruin_tower", top_scale=0.72, segments=8, uv_scale=3.0),
        PartSpec("cylinder", (-0.40, 17.10, -0.20), (1.36, 0.36, 1.36), "ruin_tower", segments=8),
        # Fractured lantern skeleton & faint distant ember beacon
        PartSpec("cylinder", (-0.40, 18.05, -0.20), (0.86, 1.55, 0.86), "ruin_ember", segments=8),
        PartSpec("cylinder", (-0.40, 18.85, -0.20), (1.10, 0.65, 1.10), "ruin_iron", top_scale=0.18, rotation=(0.18, 0.0, -0.15), segments=8),
        # Broken low sea-jetty wall extending across the islet
        PartSpec("bevel_box", (2.50, 3.10, 0.30), (4.20, 2.10, 1.15), "ruin_tower", bevel=0.08, uv_scale=2.0),
        PartSpec("arch_span", (3.20, 3.80, 0.30), (1.30, 1.25, 1.05), "ruin_tower", segments=8, extra=(0.62, 70.0, 180.0)),
    ]
    return mats, parts


ASSETS = [
    ("tidal_seawall_segment.glb", build_tidal_seawall_segment),
    ("sluice_gate_winch.glb", build_sluice_gate_winch),
    ("pier_bollard_steps.glb", build_pier_bollard_steps),
    ("reef_seaborn_cluster.glb", build_reef_seaborn_cluster),
    ("iberia_golden_lighthouse.glb", build_iberia_golden_lighthouse),
    ("iberia_arched_viaduct.glb", build_iberia_arched_viaduct),
    ("beached_galleon_wreck.glb", build_beached_galleon_wreck),
    ("tidal_watchtower_lamp.glb", build_tidal_watchtower_lamp),
    ("dark_sea_expanse.glb", build_dark_sea_expanse),
    ("sea_arch_monolith.glb", build_sea_arch_monolith),
    ("jagged_sea_stack.glb", build_jagged_sea_stack),
    ("distant_ruined_lighthouse.glb", build_distant_ruined_lighthouse),
]


def parse_args(argv):
    only = None
    out_dir = os.path.join("assets", "models", "backdrops", "iberia")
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
    print(f"[Iberia Backdrop Generator] Mode: {mode} -> {out_dir}")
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
        print(f"  {filename:32s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] ({size_kb:.1f} KiB)")
    print(f"Done: {len(selected)} asset(s), {total_v} verts, {total_t} tris, {total_img} embedded 256x256 PNGs.")


if __name__ == "__main__":
    main()
