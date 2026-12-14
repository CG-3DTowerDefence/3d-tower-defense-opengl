"""Generate 12 modular Lungmen Rainy Night Neon Rooftop PBR glTF (.glb) backdrop assets.

Conventions (matching tools/blender/make_static_assets.py):
  - 1 tile = 1.0 world unit
  - Origin at bottom center (min Y == 0.0)
  - +Y up, -Z forward
  - All embedded PBR textures strictly 256x256 PNG (zero external dependencies):
      * baseColorTexture         (sRGB RGBA, alpha strictly 255)
      * normalTexture            (linear tangent-space RGB, alpha 255)
      * metallicRoughnessTexture (linear RGBA, G = Roughness, B = Metallic)
      * emissiveTexture          (sRGB RGBA, when emission_strength > 0)

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_lungmen_backdrop_assets.py -- assets/models/backdrops/lungmen

Standalone fallback (pure Python stdlib, zero third-party deps):
  python tools/blender/make_lungmen_backdrop_assets.py -- assets/models/backdrops/lungmen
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
    roughness: float = 0.65
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "wet_concrete"
    normal_scale: float = 1.0
    seed: int = 1


@dataclass
class PartSpec:
    kind: str  # "box", "bevel_box", or "cylinder"
    center: tuple
    size: tuple
    material: str
    rotation: tuple = (0.0, 0.0, 0.0)
    segments: int = 12
    top_scale: float = 1.0
    bevel: float = 0.12
    uv_scale: float = 1.0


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
# Crisp bitmap glyphs for Lungmen neon signs (龍 門 物 流 茶 樓 ▼ →)
# ---------------------------------------------------------------------------

GLYPHS = {
    # 12x12 stylized neon kanji bitmaps for crisp glowing tubes at 256x256
    "LONG": [
        "...##..#....",
        ".#####.#.##.",
        "..#.#..###..",
        ".#####.#....",
        ".......####.",
        ".####..#....",
        ".#..#..####.",
        ".####..#....",
        ".#..#..#..#.",
        ".####..####.",
        ".#..#.......",
        ".#..#.......",
    ],
    "MEN": [
        ".####..####.",
        ".#..#..#..#.",
        ".####..####.",
        ".#..#..#..#.",
        ".####..####.",
        ".#........#.",
        ".#..####..#.",
        ".#..#..#..#.",
        ".#..#..#..#.",
        ".#........#.",
        ".#.......##.",
        ".#........#.",
    ],
    "WU": [
        "..#....#....",
        ".####..####.",
        "..#.#.#..#.#",
        "..#..###.#.#",
        ".####..#.#.#",
        "..#...##.#.#",
        "..#..#.#.#.#",
        "..#....#.#.#",
        ".##...#..#.#",
        "..#..#..#..#",
        "..#......##.",
        "............",
    ],
    "LIU": [
        ".#....#.....",
        "..#..######.",
        ".....#.#....",
        ".#..#...##..",
        "..#.######..",
        "............",
        ".#..#..#..#.",
        "..#.#..#..#.",
        "..#.#..#..#.",
        ".#..#..#..#.",
        ".#.#...#.###",
        "............",
    ],
    "CHA": [
        "...#....#...",
        ".##########.",
        "...#....#...",
        ".....##.....",
        "....#..#....",
        "..##....##..",
        "##..####..##",
        ".....##.....",
        "...#.##.#...",
        "..#..##..#..",
        ".#...##...#.",
        "............",
    ],
    "LOU": [
        "..#..#..#.#.",
        ".####.#####.",
        "..#...#.#.#.",
        ".###..#####.",
        "..#....#.#..",
        "..#..######.",
        "..#....#....",
        ".#.#..#####.",
        ".#.#...#.#..",
        "..#...#...#.",
        "..#..#.....#",
        "............",
    ],
    "ARROW_DOWN": [
        ".....##.....",
        ".....##.....",
        ".....##.....",
        ".....##.....",
        ".#...##...#.",
        "..#..##..#..",
        "...#.###.#..",
        "....####....",
        ".....##.....",
        "............",
        ".##########.",
        "............",
    ],
    "ARROW_RIGHT": [
        "............",
        "......##....",
        ".......##...",
        "........##..",
        ".##########.",
        ".##########.",
        "........##..",
        ".......##...",
        "......##....",
        "............",
        "............",
        "............",
    ],
}


def _paint_glyph(buf: list, glyph_key: str, x0: int, y0: int, w: int, h: int, val: float = 1.0):
    rows = GLYPHS[glyph_key]
    gh = len(rows)
    gw = len(rows[0])
    for py in range(h):
        gy = min(gh - 1, int(py * gh / h))
        row_str = rows[gy]
        iy = y0 + py
        if iy < 0 or iy >= TEX_SIZE:
            continue
        dst = buf[iy]
        for px in range(w):
            gx = min(gw - 1, int(px * gw / w))
            if row_str[gx] == "#":
                ix = x0 + px
                if 0 <= ix < TEX_SIZE:
                    if val > dst[ix]:
                        dst[ix] = val


def _paint_rect_border(buf: list, x0: int, y0: int, x1: int, y1: int, thick: int, val: float):
    for y in range(max(0, y0), min(TEX_SIZE, y1)):
        dst = buf[y]
        for x in range(max(0, x0), min(TEX_SIZE, x1)):
            if x < x0 + thick or x >= x1 - thick or y < y0 + thick or y >= y1 - thick:
                if val > dst[x]:
                    dst[x] = val


def _blur_glow(src: list, radius: int = 3) -> list:
    """Fast separable box blur for soft neon tube halo around crisp kanji strokes."""
    n = TEX_SIZE
    tmp = [[0.0] * n for _ in range(n)]
    out = [[0.0] * n for _ in range(n)]
    inv = 1.0 / (2 * radius + 1)
    for y in range(n):
        row = src[y]
        trow = tmp[y]
        acc = sum(row[max(0, min(n - 1, x))] for x in range(-radius, radius + 1))
        for x in range(n):
            trow[x] = acc * inv
            acc += row[min(n - 1, x + radius + 1)] - row[max(0, x - radius)]
    for x in range(n):
        acc = sum(tmp[max(0, min(n - 1, y))][x] for y in range(-radius, radius + 1))
        for y in range(n):
            out[y][x] = acc * inv
            acc += tmp[min(n - 1, y + radius + 1)][x] - tmp[max(0, y - radius)][x]
    return out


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
    normal_strength = 2.6

    surf = mat.surface
    base_m = mat.metallic
    base_r = mat.roughness

    # Pre-rasterize neon sign emissive masks if needed
    neon_core = None
    neon_halo = None
    if surf in ("neon_sign_lungmen", "neon_sign_logistics", "neon_sign_tea", "neon_helipad"):
        neon_core = [[0.0] * n for _ in range(n)]
        if surf == "neon_sign_lungmen":
            _paint_rect_border(neon_core, 10, 10, 246, 246, 7, 0.95)
            _paint_rect_border(neon_core, 22, 22, 234, 234, 3, 0.65)
            _paint_glyph(neon_core, "LONG", 48, 34, 160, 88, 1.0)
            _paint_glyph(neon_core, "MEN", 48, 134, 160, 88, 1.0)
        elif surf == "neon_sign_logistics":
            _paint_rect_border(neon_core, 12, 12, 244, 244, 6, 0.90)
            _paint_glyph(neon_core, "WU", 48, 28, 160, 68, 1.0)
            _paint_glyph(neon_core, "LIU", 48, 102, 160, 68, 1.0)
            _paint_glyph(neon_core, "ARROW_DOWN", 68, 178, 120, 56, 0.95)
        elif surf == "neon_sign_tea":
            _paint_rect_border(neon_core, 8, 14, 248, 242, 6, 0.95)
            _paint_rect_border(neon_core, 18, 26, 238, 230, 3, 0.55)
            _paint_glyph(neon_core, "LONG", 22, 54, 52, 148, 1.0)
            _paint_glyph(neon_core, "MEN", 78, 54, 52, 148, 1.0)
            _paint_glyph(neon_core, "CHA", 134, 54, 52, 148, 1.0)
            _paint_glyph(neon_core, "ARROW_RIGHT", 190, 68, 48, 120, 0.95)
        elif surf == "neon_helipad":
            # Circular helipad ring + central H
            for y in range(n):
                for x in range(n):
                    dx = (x - 127.5) / 108.0
                    dy = (y - 127.5) / 108.0
                    r = math.sqrt(dx * dx + dy * dy)
                    if 0.84 < r < 0.95:
                        neon_core[y][x] = 0.95
            for y in range(74, 182):
                for x in range(84, 98):
                    neon_core[y][x] = 1.0
                for x in range(158, 172):
                    neon_core[y][x] = 1.0
            for y in range(120, 136):
                for x in range(84, 172):
                    neon_core[y][x] = 1.0
        neon_halo = _blur_glow(neon_core, radius=5)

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

            if surf == "wet_concrete":
                # Poured concrete slabs with formwork tie holes, horizontal joints & vertical rain streaks
                streak = _sample_tile_noise(g32, 32, u * 1.5, v * 0.15)
                wet_patch = _clamp01((n4 * 0.65 + streak * 0.35 - 0.38) * 2.4)
                joint_v = (v * 3.0) % 1.0
                joint_u = (u * 2.0) % 1.0
                seam = min(joint_v, 1.0 - joint_v) < 0.022 or min(joint_u, 1.0 - joint_u) < 0.014
                h = 0.56 + 0.12 * (fbm - 0.5) - 0.04 * streak
                shade = 0.78 + 0.24 * fbm - 0.18 * wet_patch
                rough = _clamp01(base_r * (1.0 - 0.56 * wet_patch) + 0.10 * (0.5 - n32))
                metal = base_m
                if seam:
                    h = 0.20
                    shade *= 0.55
                    rough = min(0.92, rough + 0.20)
                # Formwork tie holes
                hu = ((u * 4.0) % 1.0) - 0.5
                hv = ((v * 3.0) % 1.0) - 0.5
                if hu * hu + hv * hv < 0.0022:
                    h = 0.14
                    shade *= 0.48
                r_col = g_col = b_col = shade
                normal_strength = 3.2

            elif surf == "hazard_concrete":
                # Wet concrete upper + industrial diagonal yellow/black hazard curb stripe on lower 28%
                streak = _sample_tile_noise(g32, 32, u * 1.6, v * 0.18)
                wet_patch = _clamp01((n4 * 0.6 + streak * 0.4 - 0.42) * 2.2)
                h = 0.55 + 0.10 * (fbm - 0.5)
                if v > 0.72:
                    stripe = ((u * 6.0 + v * 6.0) % 1.0) < 0.50
                    if stripe:
                        r_col, g_col, b_col = 0.94, 0.74, 0.14
                    else:
                        r_col, g_col, b_col = 0.12, 0.13, 0.15
                    wear = 0.82 + 0.22 * fbm
                    r_col *= wear
                    g_col *= wear
                    b_col *= wear
                    rough = _clamp01(0.32 + 0.26 * (1.0 - wet_patch))
                    h = 0.60 if stripe else 0.52
                else:
                    shade = 0.80 + 0.20 * fbm - 0.16 * wet_patch
                    r_col = g_col = b_col = shade
                    rough = _clamp01(base_r * (1.0 - 0.52 * wet_patch))
                metal = base_m
                normal_strength = 2.8

            elif surf == "wet_steel":
                # Dark rain-slicked painted steel trusses / girders with bolted flange seams & rust flecks
                brush = 0.6 * _sample_tile_noise(g32, 32, u * 0.3, v * 3.0) + 0.4 * n16
                du = min((u * 2.0) % 1.0, 1.0 - ((u * 2.0) % 1.0))
                dv = min((v * 2.0) % 1.0, 1.0 - ((v * 2.0) % 1.0))
                edge = min(du, dv)
                rust = 1.0 if (fbm > 0.72 and edge < 0.16) else 0.0
                h = 0.58 + 0.06 * (brush - 0.5)
                shade = 0.82 + 0.22 * brush
                rough = _clamp01(base_r + 0.16 * (0.5 - brush) + 0.35 * rust)
                metal = _clamp01(base_m - 0.45 * rust)
                if edge < 0.032:
                    h = 0.24
                    shade *= 0.52
                    rough = min(0.82, rough + 0.22)
                if rust > 0.5:
                    r_col, g_col, b_col = shade * 1.15, shade * 0.68, shade * 0.45
                else:
                    r_col = g_col = b_col = shade
                normal_strength = 2.6

            elif surf == "corrugated_metal":
                # Vertical corrugated iron roofing/shed panels with rain sheen & rusted overlaps
                wave = math.sin(u * 2.0 * math.pi * 16.0)
                h = 0.50 + 0.34 * wave + 0.04 * (fbm - 0.5)
                seam = abs(((v * 2.0) % 1.0) - 0.5) > 0.47
                shade = 0.80 + 0.16 * wave + 0.12 * (fbm - 0.5)
                rough = _clamp01(base_r + 0.16 * (0.5 - fbm) + (0.20 if seam else 0.0))
                metal = _clamp01(base_m - (0.25 if seam else 0.0))
                if seam:
                    h -= 0.18
                    shade *= 0.56
                r_col = g_col = b_col = shade
                normal_strength = 3.8

            elif surf == "ac_grille":
                # Brushed AC housing with horizontal louver slats & circular fan grille
                h = 0.56 + 0.04 * (fbm - 0.5)
                shade = 0.86 + 0.14 * fbm
                rough = _clamp01(base_r + 0.12 * (0.5 - fbm))
                metal = base_m
                dx = u - 0.36
                dy = v - 0.50
                dist = math.sqrt(dx * dx + dy * dy)
                if dist < 0.28:
                    ring = abs(math.sin(dist * 70.0))
                    spoke = abs(math.sin(math.atan2(dy, dx) * 4.0))
                    if ring < 0.24 or spoke < 0.14:
                        h = 0.72
                        shade = 0.52
                        metal = 0.88
                        rough = 0.28
                    else:
                        h = 0.18
                        shade = 0.16
                        rough = 0.65
                elif u > 0.70 and 0.18 < v < 0.82:
                    slat = (v * 20.0) % 1.0
                    h = 0.28 + 0.36 * slat
                    shade = 0.64 + 0.26 * slat
                r_col = g_col = b_col = shade
                normal_strength = 3.2

            elif surf == "tenement_windows":
                # Kowloon/Lungmen walled-city facade: wet tiled wall + anti-theft window cages + mixed lit rooms
                cols = 6
                rows_w = 5
                cu = u * cols
                cv = v * rows_w
                ix = int(cu)
                iy = int(cv)
                lu = cu - ix
                lv = cv - iy
                cell_seed = _hash2(ix, iy, mat.seed * 41 + 9)
                is_win = (0.14 < lu < 0.86) and (0.18 < lv < 0.80)
                if is_win:
                    # Security grill bars over recessed window glass
                    bar_u = abs(((lu - 0.14) / 0.72 * 4.0) % 1.0 - 0.5) < 0.08
                    bar_v = abs(((lv - 0.18) / 0.62 * 3.0) % 1.0 - 0.5) < 0.09
                    if bar_u or bar_v:
                        h = 0.66
                        r_col, g_col, b_col = 0.22, 0.24, 0.27
                        rough = 0.34
                        metal = 0.82
                    else:
                        h = 0.22
                        rough = 0.12
                        metal = 0.14
                        if cell_seed > 0.68:
                            # Warm amber/tungsten lived-in apartment window
                            curtain = 0.72 + 0.28 * math.sin(lu * 18.0 + cell_seed * 6.0)
                            r_col, g_col, b_col = 0.96, 0.74, 0.42
                            em_r = 1.00 * curtain
                            em_g = 0.64 * curtain
                            em_b = 0.24 * curtain
                        elif cell_seed > 0.54:
                            # Cool cyan/fluorescent night room
                            curtain = 0.76 + 0.24 * math.cos(lv * 12.0 + cell_seed * 5.0)
                            r_col, g_col, b_col = 0.52, 0.88, 1.00
                            em_r = 0.28 * curtain
                            em_g = 0.82 * curtain
                            em_b = 1.00 * curtain
                        elif cell_seed > 0.48:
                            # Magenta neon reflection / parlor room
                            r_col, g_col, b_col = 0.92, 0.38, 0.68
                            em_r = 0.95
                            em_g = 0.22
                            em_b = 0.58
                        else:
                            # Dark reflective wet glass
                            r_col, g_col, b_col = 0.14, 0.18, 0.24
                else:
                    # Wet exterior mosaic concrete wall with rain grime streaks
                    streak = _sample_tile_noise(g32, 32, u * 2.0, v * 0.2)
                    wet = _clamp01((n8 * 0.55 + streak * 0.45 - 0.42) * 2.3)
                    tile_seam = ((u * 24.0) % 1.0 < 0.07) or ((v * 20.0) % 1.0 < 0.07)
                    h = 0.54 + 0.06 * (fbm - 0.5) - (0.14 if tile_seam else 0.0)
                    shade = 0.74 + 0.22 * fbm - 0.16 * wet - (0.16 if tile_seam else 0.0)
                    r_col = g_col = b_col = shade
                    rough = _clamp01(base_r * (1.0 - 0.50 * wet))
                    metal = 0.04
                normal_strength = 3.4

            elif surf == "skyscraper_glass":
                # Distant Lungmen skyscraper curtain wall with horizontal office window bands
                cols = 16
                rows_w = 24
                cu = u * cols
                cv = v * rows_w
                ix = int(cu)
                iy = int(cv)
                lu = cu - ix
                lv = cv - iy
                mullion = (lu < 0.12) or (lu > 0.88) or (lv < 0.22) or (lv > 0.86)
                floor_band = (iy % 8 == 0)  # Mechanical dark floor every 8 stories
                if mullion or floor_band:
                    h = 0.62
                    r_col, g_col, b_col = 0.24, 0.28, 0.35
                    rough = 0.34
                    metal = 0.76
                else:
                    h = 0.36
                    rough = 0.10
                    metal = 0.22
                    # Band-coherent lit office clusters
                    band_h = _hash2(ix // 3, iy, mat.seed * 53 + 17)
                    cell_h = _hash2(ix, iy, mat.seed * 71 + 5)
                    lit = (band_h > 0.64 and cell_h > 0.36) or (cell_h > 0.86)
                    if lit:
                        if cell_h > 0.76:
                            # Cool cyan-white corporate office
                            em_r, em_g, em_b = 0.48, 0.88, 1.00
                            r_col, g_col, b_col = 0.62, 0.90, 1.00
                        elif cell_h > 0.52:
                            # Warm golden office strip
                            em_r, em_g, em_b = 1.00, 0.74, 0.34
                            r_col, g_col, b_col = 0.98, 0.80, 0.46
                        else:
                            # Neon magenta accent floor
                            em_r, em_g, em_b = 0.98, 0.26, 0.64
                            r_col, g_col, b_col = 0.95, 0.40, 0.70
                    else:
                        r_col, g_col, b_col = 0.14, 0.19, 0.27
                normal_strength = 2.4

            elif surf in ("neon_sign_lungmen", "neon_sign_logistics", "neon_sign_tea", "neon_helipad"):
                core = neon_core[y][x]
                halo = neon_halo[y][x]
                glow = _clamp01(core * 1.0 + halo * 0.55)
                # Subtle horizontal scanline texture on lightbox acrylic
                scan = 0.92 + 0.08 * math.sin(v * math.pi * 64.0)
                if core > 0.15:
                    h = 0.78
                    r_col = g_col = b_col = 0.96
                    rough = 0.14
                    metal = 0.06
                    em_r = em_g = em_b = glow * scan
                else:
                    h = 0.38 + 0.05 * (fbm - 0.5)
                    r_col, g_col, b_col = 0.12 + 0.18 * halo, 0.14 + 0.18 * halo, 0.18 + 0.20 * halo
                    rough = 0.22
                    metal = 0.15
                    em_r = em_g = em_b = halo * 0.48 * scan
                normal_strength = 2.6

            elif surf == "neon_tube":
                # Smooth cylindrical / strip neon light bar with bright center & glossy tube glass
                profile = 1.0 - abs(v - 0.5) * 1.2
                glow = _clamp01(0.65 + 0.45 * profile)
                h = 0.65 + 0.20 * profile
                r_col = g_col = b_col = 0.95
                rough = 0.12
                metal = 0.05
                em_r = em_g = em_b = glow
                normal_strength = 1.6

            elif surf == "aviation_red":
                # Glowing red aviation obstacle lamp / searchlight lens
                dx = u - 0.5
                dy = v - 0.5
                r2 = dx * dx + dy * dy
                core = _clamp01(1.0 - r2 * 2.4)
                h = 0.55 + 0.30 * core
                r_col = g_col = b_col = 0.92
                rough = 0.10
                metal = 0.08
                em_r = em_g = em_b = 0.55 + 0.45 * core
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
# Procedural hard-surface geometry primitives & tangent builder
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
    # Each face: normal, 4 CCW corners, UVs (0..1 * uv_scale)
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

    # 6 main recessed faces
    add_quad((-ix, -iy, hz), (ix, -iy, hz), (ix, iy, hz), (-ix, iy, hz))
    add_quad((ix, -iy, -hz), (-ix, -iy, -hz), (-ix, iy, -hz), (ix, iy, -hz))
    add_quad((hx, -iy, iz), (hx, -iy, -iz), (hx, iy, -iz), (hx, iy, iz))
    add_quad((-hx, -iy, -iz), (-hx, -iy, iz), (-hx, iy, iz), (-hx, iy, -iz))
    add_quad((-ix, hy, iz), (ix, hy, iz), (ix, hy, -iz), (-ix, hy, -iz))
    add_quad((-ix, -hy, -iz), (ix, -hy, -iz), (ix, -hy, iz), (-ix, -hy, iz))

    # 12 chamfer strips
    # Top 4
    add_quad((-ix, iy, hz), (ix, iy, hz), (ix, hy, iz), (-ix, hy, iz), 0.25)
    add_quad((ix, iy, -hz), (-ix, iy, -hz), (-ix, hy, -iz), (ix, hy, -iz), 0.25)
    add_quad((hx, iy, iz), (hx, iy, -iz), (ix, hy, -iz), (ix, hy, iz), 0.25)
    add_quad((-hx, iy, -iz), (-hx, iy, iz), (-ix, hy, iz), (-ix, hy, -iz), 0.25)
    # Bottom 4
    add_quad((-ix, -hy, iz), (ix, -hy, iz), (ix, -iy, hz), (-ix, -iy, hz), 0.25)
    add_quad((ix, -hy, -iz), (-ix, -hy, -iz), (-ix, -iy, -hz), (ix, -iy, -hz), 0.25)
    add_quad((ix, -hy, iz), (ix, -hy, -iz), (hx, -iy, -iz), (hx, -iy, iz), 0.25)
    add_quad((-ix, -hy, -iz), (-ix, -hy, iz), (-hx, -iy, iz), (-hx, -iy, -iz), 0.25)
    # Vertical 4
    add_quad((ix, -iy, hz), (hx, -iy, iz), (hx, iy, iz), (ix, iy, hz), 0.25)
    add_quad((hx, -iy, -iz), (ix, -iy, -hz), (ix, iy, -hz), (hx, iy, -iz), 0.25)
    add_quad((-ix, -iy, -hz), (-hx, -iy, -iz), (-hx, iy, -iz), (-ix, iy, -hz), 0.25)
    add_quad((-hx, -iy, iz), (-ix, -iy, hz), (-ix, iy, hz), (-hx, iy, iz), 0.25)

    # 8 corner bevel triangles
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

    # Top cap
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

    # Bottom cap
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_lungmen_backdrop_assets.py"},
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
    tmp_dir = tempfile.mkdtemp(prefix="td_lungmen_")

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
# 12 Modular Lungmen Rainy Night Neon Rooftop Asset Definitions
# ---------------------------------------------------------------------------

def _mat_concrete(name="concrete", base=(0.24, 0.26, 0.30), seed=1):
    return MatSpec(name, base, metallic=0.04, roughness=0.68, surface="wet_concrete", normal_scale=1.1, seed=seed)


def _mat_steel(name="steel", base=(0.18, 0.20, 0.24), seed=2):
    return MatSpec(name, base, metallic=0.88, roughness=0.28, surface="wet_steel", normal_scale=1.0, seed=seed)


def _mat_corrugated(name="corrugated", base=(0.26, 0.30, 0.34), seed=3):
    return MatSpec(name, base, metallic=0.82, roughness=0.34, surface="corrugated_metal", normal_scale=1.2, seed=seed)


def _mat_neon(name, color, strength, surface="neon_tube", seed=10):
    return MatSpec(name, (0.92, 0.94, 0.98), metallic=0.08, roughness=0.14,
                   emission=color, emission_strength=strength, surface=surface, normal_scale=0.8, seed=seed)


def build_rooftop_parapet():
    """Near ring #1: Weathered concrete rooftop parapet wall with hazard curb & step marker."""
    mats = [
        MatSpec("curb_hazard", (0.85, 0.85, 0.85), metallic=0.04, roughness=0.62, surface="hazard_concrete", seed=11),
        _mat_concrete("parapet_cap", (0.30, 0.32, 0.36), seed=12),
        _mat_steel("brackets", (0.19, 0.21, 0.25), seed=13),
        _mat_neon("step_led", (1.00, 0.62, 0.16), 3.0, "neon_tube", seed=14),
    ]
    parts = [
        PartSpec("bevel_box", (0.0, 0.24, 0.0), (2.0, 0.48, 0.28), "curb_hazard", bevel=0.10),
        PartSpec("bevel_box", (0.0, 0.51, 0.0), (2.04, 0.09, 0.35), "parapet_cap", bevel=0.18),
        # Buttress piers and steel tie-down plates
        PartSpec("bevel_box", (-0.86, 0.27, 0.0), (0.24, 0.54, 0.38), "parapet_cap", bevel=0.12),
        PartSpec("bevel_box", (0.86, 0.27, 0.0), (0.24, 0.54, 0.38), "parapet_cap", bevel=0.12),
        PartSpec("box", (-0.86, 0.05, 0.18), (0.18, 0.10, 0.06), "brackets"),
        PartSpec("box", (0.86, 0.05, 0.18), (0.18, 0.10, 0.06), "brackets"),
        PartSpec("box", (0.0, 0.32, 0.14), (0.32, 0.10, 0.05), "brackets"),
        # Recessed amber edge marker bar
        PartSpec("box", (0.0, 0.32, 0.165), (0.24, 0.045, 0.025), "step_led"),
    ]
    return mats, parts


def build_safety_railing():
    """Near ring #2: Industrial steel fall-arrest handrail segment with cyan placard."""
    mats = [
        _mat_steel("rail_steel", (0.24, 0.27, 0.32), seed=21),
        _mat_concrete("anchor_base", (0.28, 0.30, 0.34), seed=22),
        _mat_neon("placard_cyan", (0.18, 0.88, 1.00), 2.8, "neon_tube", seed=23),
    ]
    parts = [
        # Kickboard toe plate
        PartSpec("bevel_box", (0.0, 0.08, 0.0), (2.0, 0.14, 0.06), "rail_steel", bevel=0.15),
        # Horizontal rails (top, mid)
        PartSpec("cylinder", (0.0, 0.84, 0.0), (0.028, 2.04, 0.028), "rail_steel", rotation=(0.0, 0.0, math.pi * 0.5), segments=8),
        PartSpec("cylinder", (0.0, 0.48, 0.0), (0.022, 2.00, 0.022), "rail_steel", rotation=(0.0, 0.0, math.pi * 0.5), segments=8),
        # Center warning placard frame + glowing strip
        PartSpec("bevel_box", (0.0, 0.58, 0.03), (0.48, 0.24, 0.03), "rail_steel", bevel=0.12),
        PartSpec("box", (0.0, 0.58, 0.048), (0.40, 0.15, 0.015), "placard_cyan"),
    ]
    for sx in (-0.90, 0.0, 0.90):
        parts.append(PartSpec("bevel_box", (sx, 0.025, 0.0), (0.16, 0.05, 0.16), "anchor_base", bevel=0.15))
        parts.append(PartSpec("cylinder", (sx, 0.44, 0.0), (0.030, 0.86, 0.030), "rail_steel", segments=8))
    return mats, parts


def build_ac_pipes_cluster():
    """Near ring #3: Exterior wall drainage pipes + stacked AC condenser cluster."""
    mats = [
        MatSpec("ac_body", (0.58, 0.62, 0.66), metallic=0.45, roughness=0.42, surface="ac_grille", seed=31),
        _mat_steel("pipe_steel", (0.24, 0.27, 0.31), seed=32),
        MatSpec("copper_pipe", (0.52, 0.34, 0.22), metallic=0.88, roughness=0.26, surface="wet_steel", seed=33),
        _mat_neon("status_led", (0.20, 0.96, 0.56), 3.4, "neon_tube", seed=34),
    ]
    parts = [
        # Steel rack base and side uprights
        PartSpec("bevel_box", (0.0, 0.06, 0.0), (1.36, 0.12, 0.64), "pipe_steel", bevel=0.14),
        PartSpec("box", (-0.62, 0.72, -0.22), (0.08, 1.32, 0.08), "pipe_steel"),
        PartSpec("box", (0.62, 0.72, -0.22), (0.08, 1.32, 0.08), "pipe_steel"),
        # Lower & upper AC condenser boxes
        PartSpec("bevel_box", (-0.12, 0.42, 0.04), (0.96, 0.56, 0.46), "ac_body", bevel=0.08),
        PartSpec("bevel_box", (-0.12, 1.06, 0.04), (0.92, 0.52, 0.44), "ac_body", bevel=0.08),
        # Vertical drainage pipes + elbow collars
        PartSpec("cylinder", (0.50, 0.78, -0.02), (0.075, 1.56, 0.075), "pipe_steel", segments=10),
        PartSpec("cylinder", (0.50, 0.36, -0.02), (0.095, 0.07, 0.095), "pipe_steel", segments=10),
        PartSpec("cylinder", (0.50, 1.12, -0.02), (0.095, 0.07, 0.095), "pipe_steel", segments=10),
        # Refrigerant copper tubes
        PartSpec("cylinder", (0.37, 0.72, 0.14), (0.026, 1.18, 0.026), "copper_pipe", segments=8),
        PartSpec("cylinder", (0.42, 0.72, 0.16), (0.022, 1.18, 0.022), "copper_pipe", segments=8),
        # Power junction box & glowing green status LED
        PartSpec("bevel_box", (-0.64, 0.88, 0.06), (0.16, 0.24, 0.14), "pipe_steel", bevel=0.12),
        PartSpec("box", (-0.64, 0.94, 0.135), (0.07, 0.04, 0.02), "status_led"),
    ]
    return mats, parts


def build_rooftop_shed_tank():
    """Near ring #4: Corrugated tin maintenance shed + elevated galvanized water tank."""
    mats = [
        _mat_corrugated("shed_tin", (0.28, 0.33, 0.38), seed=41),
        _mat_concrete("shed_plinth", (0.25, 0.27, 0.31), seed=42),
        _mat_steel("tank_steel", (0.34, 0.38, 0.44), seed=43),
        _mat_neon("bulkhead_lamp", (1.00, 0.72, 0.30), 3.6, "neon_tube", seed=44),
    ]
    parts = [
        # Concrete foundation plinth
        PartSpec("bevel_box", (0.0, 0.10, 0.0), (2.35, 0.20, 1.75), "shed_plinth", bevel=0.12),
        # Corrugated maintenance shed body
        PartSpec("bevel_box", (-0.42, 0.88, 0.0), (1.36, 1.38, 1.46), "shed_tin", bevel=0.05),
        # Sloped overhanging corrugated roof
        PartSpec("bevel_box", (-0.42, 1.66, 0.02), (1.56, 0.12, 1.68), "shed_tin", rotation=(0.12, 0.0, 0.0), bevel=0.10),
        # Steel service door & frame + doorway bulkhead lamp
        PartSpec("bevel_box", (-0.42, 0.74, 0.74), (0.64, 1.12, 0.06), "tank_steel", bevel=0.08),
        PartSpec("box", (-0.42, 1.40, 0.76), (0.26, 0.10, 0.06), "tank_steel"),
        PartSpec("box", (-0.42, 1.40, 0.795), (0.20, 0.06, 0.02), "bulkhead_lamp"),
        # Elevated cylindrical water tank on 4 steel legs
        PartSpec("cylinder", (0.68, 1.62, -0.05), (0.46, 1.12, 0.46), "tank_steel", segments=14),
        PartSpec("cylinder", (0.68, 2.24, -0.05), (0.48, 0.14, 0.48), "tank_steel", top_scale=0.35, segments=14),
        PartSpec("cylinder", (0.68, 1.04, -0.05), (0.50, 0.07, 0.50), "tank_steel", segments=14),
        # Supply riser pipe
        PartSpec("cylinder", (0.34, 0.90, 0.28), (0.05, 1.45, 0.05), "tank_steel", segments=8),
    ]
    for lx in (0.36, 1.00):
        for lz in (-0.36, 0.26):
            parts.append(PartSpec("cylinder", (lx, 0.60, lz), (0.042, 0.92, 0.042), "tank_steel", segments=8))
    return mats, parts


def build_neon_sign_tower_vertical():
    """Mid ring Hero #1: Iconic Lungmen vertical steel truss + multi-tier kanji neon lightboxes."""
    mats = [
        _mat_steel("truss_steel", (0.16, 0.18, 0.22), seed=51),
        _mat_concrete("tower_base", (0.24, 0.26, 0.30), seed=52),
        # Neutral white emissiveFactor -> cleanly tinted per instance via emissiveOverride!
        _mat_neon("sign_lungmen", (1.00, 1.00, 1.00), 4.2, "neon_sign_lungmen", seed=53),
        _mat_neon("sign_logistics", (0.95, 0.95, 0.95), 3.6, "neon_sign_logistics", seed=54),
        _mat_neon("top_beacon", (1.00, 0.14, 0.10), 4.8, "aviation_red", seed=55),
    ]
    parts = [
        # Heavy concrete mounting plinth
        PartSpec("bevel_box", (0.0, 0.24, 0.0), (1.18, 0.48, 0.96), "tower_base", bevel=0.14),
        # Twin vertical steel truss masts
        PartSpec("box", (-0.34, 2.95, 0.0), (0.11, 5.20, 0.11), "truss_steel"),
        PartSpec("box", (0.34, 2.95, 0.0), (0.11, 5.20, 0.11), "truss_steel"),
        # Primary tall vertical Lungmen ("龍門") lightbox housing + double-sided faces
        PartSpec("bevel_box", (0.0, 3.65, 0.0), (1.28, 2.85, 0.24), "truss_steel", bevel=0.08),
        PartSpec("box", (0.0, 3.65, 0.132), (1.16, 2.68, 0.025), "sign_lungmen"),
        PartSpec("box", (0.0, 3.65, -0.132), (1.16, 2.68, 0.025), "sign_lungmen"),
        # Secondary cantilevered side sign ("物流 ▼")
        PartSpec("box", (0.76, 1.85, 0.0), (0.74, 0.09, 0.09), "truss_steel"),
        PartSpec("box", (0.76, 1.15, 0.0), (0.74, 0.09, 0.09), "truss_steel"),
        PartSpec("bevel_box", (0.98, 1.50, 0.0), (0.76, 1.38, 0.20), "truss_steel", bevel=0.08),
        PartSpec("box", (0.98, 1.50, 0.112), (0.66, 1.24, 0.022), "sign_logistics"),
        PartSpec("box", (0.98, 1.50, -0.112), (0.66, 1.24, 0.022), "sign_logistics"),
        # Top mast antenna + aviation obstacle light
        PartSpec("cylinder", (0.0, 5.42, 0.0), (0.036, 0.65, 0.036), "truss_steel", segments=8),
        PartSpec("cylinder", (0.0, 5.76, 0.0), (0.075, 0.12, 0.075), "top_beacon", segments=10),
    ]
    # Horizontal & diagonal truss cross-braces
    for y in (0.95, 1.65, 2.35, 5.18):
        parts.append(PartSpec("box", (0.0, y, 0.0), (0.76, 0.08, 0.08), "truss_steel"))
    for y in (1.30, 2.00):
        parts.append(PartSpec("box", (0.0, y, 0.0), (0.86, 0.06, 0.06), "truss_steel", rotation=(0.0, 0.0, 0.68)))
        parts.append(PartSpec("box", (0.0, y, 0.0), (0.86, 0.06, 0.06), "truss_steel", rotation=(0.0, 0.0, -0.68)))
    return mats, parts


def build_neon_sign_banner_wide():
    """Mid ring Hero #2: Roof-mounted wide Lungmen horizontal neon billboard ('龍門茶樓 →')."""
    mats = [
        _mat_steel("frame_steel", (0.17, 0.19, 0.23), seed=61),
        _mat_neon("banner_face", (1.00, 1.00, 1.00), 4.0, "neon_sign_tea", seed=62),
        _mat_neon("border_bar", (1.00, 1.00, 1.00), 4.5, "neon_tube", seed=63),
    ]
    parts = [
        # Twin A-frame support legs
        PartSpec("box", (-1.35, 0.62, 0.0), (0.12, 1.24, 0.12), "frame_steel"),
        PartSpec("box", (1.35, 0.62, 0.0), (0.12, 1.24, 0.12), "frame_steel"),
        PartSpec("box", (-1.35, 0.56, -0.34), (0.10, 1.22, 0.10), "frame_steel", rotation=(0.45, 0.0, 0.0)),
        PartSpec("box", (1.35, 0.56, -0.34), (0.10, 1.22, 0.10), "frame_steel", rotation=(0.45, 0.0, 0.0)),
        PartSpec("box", (-1.35, 0.06, -0.22), (0.28, 0.12, 0.84), "frame_steel"),
        PartSpec("box", (1.35, 0.06, -0.22), (0.28, 0.12, 0.84), "frame_steel"),
        # Wide lightbox cabinet + front/back faces
        PartSpec("bevel_box", (0.0, 1.48, 0.0), (3.80, 1.24, 0.28), "frame_steel", bevel=0.07),
        PartSpec("box", (0.0, 1.48, 0.152), (3.62, 1.08, 0.025), "banner_face"),
        PartSpec("box", (0.0, 1.48, -0.152), (3.62, 1.08, 0.025), "banner_face"),
        # Top & bottom neon accent tubes
        PartSpec("box", (0.0, 2.13, 0.14), (3.76, 0.06, 0.06), "border_bar"),
        PartSpec("box", (0.0, 0.83, 0.14), (3.76, 0.06, 0.06), "border_bar"),
    ]
    return mats, parts


def build_cyber_tenement_block():
    """Mid ring Hero #3: Stackable Lungmen cyber walled-city tenement module."""
    mats = [
        MatSpec("facade_windows", (0.86, 0.88, 0.94), metallic=0.14, roughness=0.58,
                emission=(1.0, 1.0, 1.0), emission_strength=2.6, surface="tenement_windows", normal_scale=1.15, seed=71),
        _mat_concrete("structural_concrete", (0.20, 0.22, 0.26), seed=72),
        _mat_corrugated("rain_awning", (0.24, 0.30, 0.36), seed=73),
        _mat_steel("exterior_duct", (0.19, 0.22, 0.26), seed=74),
        _mat_neon("cornice_neon", (0.18, 0.86, 1.00), 3.4, "neon_tube", seed=75),
    ]
    parts = [
        # Main recessed windowed tenement core
        PartSpec("box", (0.0, 2.30, 0.0), (3.92, 4.60, 3.32), "facade_windows", uv_scale=1.0),
        # Corner concrete columns & floor slab bands
        PartSpec("bevel_box", (0.0, 0.16, 0.0), (4.22, 0.32, 3.62), "structural_concrete", bevel=0.10),
        PartSpec("bevel_box", (0.0, 2.30, 0.0), (4.18, 0.22, 3.58), "structural_concrete", bevel=0.10),
        PartSpec("bevel_box", (0.0, 4.46, 0.0), (4.24, 0.28, 3.64), "structural_concrete", bevel=0.10),
        # Exterior corrugated rain awnings (front & side)
        PartSpec("bevel_box", (0.0, 2.52, 1.94), (3.60, 0.10, 0.62), "rain_awning", rotation=(0.24, 0.0, 0.0), bevel=0.12),
        PartSpec("bevel_box", (0.0, 0.68, 1.94), (3.60, 0.10, 0.62), "rain_awning", rotation=(0.24, 0.0, 0.0), bevel=0.12),
        PartSpec("bevel_box", (0.0, 2.52, -1.94), (3.60, 0.10, 0.62), "rain_awning", rotation=(-0.24, 0.0, 0.0), bevel=0.12),
        # Side mechanical exhaust duct + AC cages
        PartSpec("bevel_box", (2.14, 2.30, -0.65), (0.34, 4.30, 0.44), "exterior_duct", bevel=0.12),
        PartSpec("bevel_box", (-2.14, 1.45, 0.55), (0.38, 0.58, 0.84), "exterior_duct", bevel=0.10),
        PartSpec("bevel_box", (-2.14, 3.40, -0.45), (0.38, 0.58, 0.84), "exterior_duct", bevel=0.10),
        # Glowing neon cornice accent strip (front & back)
        PartSpec("box", (0.0, 4.34, 1.84), (3.96, 0.09, 0.06), "cornice_neon"),
        PartSpec("box", (0.0, 4.34, -1.84), (3.96, 0.09, 0.06), "cornice_neon"),
    ]
    for cx in (-1.98, 1.98):
        for cz in (-1.68, 1.68):
            parts.append(PartSpec("bevel_box", (cx, 2.30, cz), (0.34, 4.60, 0.34), "structural_concrete", bevel=0.12))
    return mats, parts


def build_cyber_tenement_rooftop():
    """Mid ring Hero #4: Tenement roof cap with stairwell penthouse, antennas & rooftop marquee."""
    mats = [
        _mat_concrete("roof_slab", (0.22, 0.24, 0.28), seed=81),
        _mat_corrugated("penthouse_wall", (0.26, 0.30, 0.35), seed=82),
        _mat_steel("antenna_steel", (0.20, 0.22, 0.26), seed=83),
        _mat_neon("roof_neon", (1.00, 0.22, 0.58), 3.8, "neon_tube", seed=84),
        _mat_neon("roof_beacon", (1.00, 0.12, 0.08), 5.0, "aviation_red", seed=85),
    ]
    parts = [
        # Parapet rim slab
        PartSpec("bevel_box", (0.0, 0.18, 0.0), (4.24, 0.36, 3.64), "roof_slab", bevel=0.10),
        # Rooftop elevator/stairwell penthouse
        PartSpec("bevel_box", (-0.65, 1.05, -0.35), (1.85, 1.48, 1.65), "penthouse_wall", bevel=0.06),
        PartSpec("bevel_box", (-0.65, 1.84, -0.35), (2.02, 0.14, 1.82), "roof_slab", bevel=0.14),
        # Twin rooftop HVAC chillers
        PartSpec("bevel_box", (1.05, 0.68, -0.55), (1.12, 0.72, 0.92), "antenna_steel", bevel=0.10),
        PartSpec("cylinder", (1.05, 1.08, -0.55), (0.34, 0.12, 0.34), "antenna_steel", segments=10),
        # Rooftop horizontal neon bar along front parapet
        PartSpec("box", (0.0, 0.42, 1.76), (3.85, 0.10, 0.08), "roof_neon"),
        # Antenna mast + crossbar + aviation red beacon
        PartSpec("cylinder", (-1.15, 2.62, -0.82), (0.04, 1.55, 0.04), "antenna_steel", segments=8),
        PartSpec("box", (-1.15, 2.95, -0.82), (0.88, 0.04, 0.04), "antenna_steel"),
        PartSpec("box", (-1.15, 2.65, -0.82), (0.58, 0.04, 0.04), "antenna_steel"),
        PartSpec("cylinder", (-1.15, 3.44, -0.82), (0.08, 0.12, 0.08), "roof_beacon", segments=10),
    ]
    return mats, parts


def build_skybridge_neon_arch():
    """Mid ring Hero #5: Elevated Lungmen pedestrian skybridge + neon gate arch spanning North alley."""
    mats = [
        _mat_concrete("bridge_pier", (0.21, 0.23, 0.28), seed=91),
        _mat_steel("bridge_truss", (0.18, 0.21, 0.25), seed=92),
        _mat_corrugated("bridge_roof", (0.24, 0.29, 0.34), seed=93),
        _mat_neon("corridor_glow", (0.98, 0.76, 0.36), 2.8, "neon_tube", seed=94),
        _mat_neon("arch_sign", (1.00, 1.00, 1.00), 4.0, "neon_sign_tea", seed=95),
    ]
    parts = [
        # Left & right structural piers
        PartSpec("bevel_box", (-3.90, 2.25, 0.0), (0.86, 4.50, 1.18), "bridge_pier", bevel=0.10),
        PartSpec("bevel_box", (3.90, 2.25, 0.0), (0.86, 4.50, 1.18), "bridge_pier", bevel=0.10),
        # Diagonal knee braces
        PartSpec("box", (-3.15, 3.05, 0.0), (1.15, 0.22, 0.54), "bridge_truss", rotation=(0.0, 0.0, 0.65)),
        PartSpec("box", (3.15, 3.05, 0.0), (1.15, 0.22, 0.54), "bridge_truss", rotation=(0.0, 0.0, -0.65)),
        # Elevated walkway deck slab & overhead corrugated roof
        PartSpec("bevel_box", (0.0, 3.55, 0.0), (8.60, 0.34, 1.56), "bridge_truss", bevel=0.12),
        PartSpec("bevel_box", (0.0, 5.10, 0.0), (8.80, 0.24, 1.72), "bridge_roof", bevel=0.14),
        # Illuminated frosted corridor window band (front & back)
        PartSpec("box", (0.0, 4.35, 0.68), (7.00, 0.88, 0.06), "corridor_glow"),
        PartSpec("box", (0.0, 4.35, -0.68), (7.00, 0.88, 0.06), "corridor_glow"),
        # Vertical window mullions along bridge span
        # Hanging central Lungmen neon arch lightbox under/on the bridge front
        PartSpec("bevel_box", (0.0, 2.90, 0.86), (3.40, 0.92, 0.24), "bridge_truss", bevel=0.08),
        PartSpec("box", (0.0, 2.90, 0.992), (3.20, 0.78, 0.025), "arch_sign"),
        PartSpec("box", (0.0, 2.90, 0.728), (3.20, 0.78, 0.025), "arch_sign"),
    ]
    for mx in (-3.0, -2.0, -1.0, 0.0, 1.0, 2.0, 3.0):
        parts.append(PartSpec("box", (mx, 4.35, 0.72), (0.11, 1.28, 0.11), "bridge_truss"))
        parts.append(PartSpec("box", (mx, 4.35, -0.72), (0.11, 1.28, 0.11), "bridge_truss"))
    return mats, parts


def build_utility_pole_searchlight():
    """Mid ring Hero #6: High-voltage utility pole & searchlight lattice steel tower."""
    mats = [
        _mat_concrete("pole_base", (0.24, 0.26, 0.30), seed=101),
        _mat_steel("pole_steel", (0.20, 0.23, 0.27), seed=102),
        _mat_neon("searchlight_lens", (0.84, 0.94, 1.00), 5.5, "neon_tube", seed=103),
        _mat_neon("pole_beacon", (1.00, 0.14, 0.08), 4.6, "aviation_red", seed=104),
    ]
    parts = [
        PartSpec("bevel_box", (0.0, 0.22, 0.0), (0.92, 0.44, 0.92), "pole_base", bevel=0.14),
        # Tapered steel main mast
        PartSpec("cylinder", (0.0, 2.65, 0.0), (0.14, 4.60, 0.14), "pole_steel", top_scale=0.58, segments=10),
        # Transformer drum mounted mid-height
        PartSpec("cylinder", (0.34, 2.55, 0.0), (0.22, 0.62, 0.22), "pole_steel", segments=10),
        PartSpec("box", (0.16, 2.55, 0.0), (0.26, 0.10, 0.12), "pole_steel"),
        # High-voltage crossarms & insulators
        PartSpec("bevel_box", (0.0, 3.95, 0.0), (1.42, 0.09, 0.10), "pole_steel", bevel=0.15),
        PartSpec("bevel_box", (0.0, 4.55, 0.0), (1.06, 0.09, 0.10), "pole_steel", bevel=0.15),
        # Swivel searchlight housing & bright cool-white lens aimed toward +Z/-Y
        PartSpec("bevel_box", (0.0, 4.92, 0.14), (0.46, 0.34, 0.42), "pole_steel", rotation=(0.42, 0.0, 0.0), bevel=0.12),
        PartSpec("box", (0.0, 4.84, 0.34), (0.36, 0.24, 0.04), "searchlight_lens", rotation=(0.42, 0.0, 0.0)),
        # Top red aviation beacon
        PartSpec("cylinder", (0.0, 5.26, 0.0), (0.075, 0.12, 0.075), "pole_beacon", segments=10),
    ]
    for ix in (-0.58, -0.26, 0.26, 0.58):
        parts.append(PartSpec("cylinder", (ix, 4.08, 0.0), (0.042, 0.18, 0.042), "pole_base", segments=8))
    return mats, parts


def build_skyscraper_helipad():
    """Far ring #1: Low-poly Lungmen corporate skyscraper with glowing window bands & helipad."""
    mats = [
        MatSpec("curtain_wall", (0.78, 0.84, 0.94), metallic=0.22, roughness=0.18,
                emission=(1.0, 1.0, 1.0), emission_strength=2.2, surface="skyscraper_glass", normal_scale=0.9, seed=111),
        _mat_concrete("tower_frame", (0.14, 0.16, 0.20), seed=112),
        _mat_neon("helipad_ring", (0.20, 0.92, 1.00), 3.6, "neon_helipad", seed=113),
        _mat_neon("obs_red", (1.00, 0.12, 0.08), 5.2, "aviation_red", seed=114),
    ]
    parts = [
        # Lower wide podium & main tower shaft
        PartSpec("box", (0.0, 4.0, 0.0), (6.4, 8.0, 6.4), "curtain_wall", uv_scale=1.0),
        PartSpec("box", (0.0, 14.5, 0.0), (5.4, 15.0, 5.4), "curtain_wall", uv_scale=1.5),
        # Setback structural cornice bands
        PartSpec("box", (0.0, 8.1, 0.0), (6.6, 0.5, 6.6), "tower_frame"),
        PartSpec("box", (0.0, 22.1, 0.0), (5.7, 0.6, 5.7), "tower_frame"),
        # Elevated helipad deck + glowing cyan H-pad
        PartSpec("box", (0.0, 22.65, 0.0), (4.6, 0.5, 4.6), "tower_frame"),
        PartSpec("box", (0.0, 22.92, 0.0), (4.2, 0.06, 4.2), "helipad_ring"),
        # Corner aviation obstacle red lights
        PartSpec("box", (-2.65, 22.65, 2.65), (0.30, 0.40, 0.30), "obs_red"),
        PartSpec("box", (2.65, 22.65, 2.65), (0.30, 0.40, 0.30), "obs_red"),
        PartSpec("box", (-2.65, 22.65, -2.65), (0.30, 0.40, 0.30), "obs_red"),
        PartSpec("box", (2.65, 22.65, -2.65), (0.30, 0.40, 0.30), "obs_red"),
    ]
    return mats, parts


def build_skyscraper_spire():
    """Far ring #2: Tall Lungmen cyber megatower with vertical neon ribs & radio spire."""
    mats = [
        MatSpec("megatower_glass", (0.74, 0.80, 0.92), metallic=0.24, roughness=0.16,
                emission=(1.0, 1.0, 1.0), emission_strength=2.3, surface="skyscraper_glass", normal_scale=0.9, seed=121),
        _mat_steel("spire_frame", (0.14, 0.16, 0.21), seed=122),
        _mat_neon("crown_neon", (1.00, 1.00, 1.00), 3.8, "neon_tube", seed=123),
        _mat_neon("spire_red", (1.00, 0.12, 0.08), 5.6, "aviation_red", seed=124),
    ]
    parts = [
        # Three-tier stepped silhouette
        PartSpec("box", (0.0, 6.0, 0.0), (5.8, 12.0, 5.8), "megatower_glass", uv_scale=1.2),
        PartSpec("box", (0.0, 16.5, 0.0), (4.7, 11.0, 4.7), "megatower_glass", uv_scale=1.3),
        PartSpec("box", (0.0, 23.8, 0.0), (3.4, 4.2, 3.4), "spire_frame"),
        # Vertical glowing neon corner ribs (tintable via emissiveOverride!)
        PartSpec("box", (-2.42, 16.2, 2.42), (0.18, 12.2, 0.18), "crown_neon"),
        PartSpec("box", (2.42, 16.2, 2.42), (0.18, 12.2, 0.18), "crown_neon"),
        PartSpec("box", (0.0, 25.55, 1.76), (3.20, 0.24, 0.14), "crown_neon"),
        PartSpec("box", (0.0, 25.55, -1.76), (3.20, 0.24, 0.14), "crown_neon"),
        # Tall radio spire antenna + red tip beacon
        PartSpec("cylinder", (0.0, 28.4, 0.0), (0.22, 5.2, 0.22), "spire_frame", top_scale=0.22, segments=8),
        PartSpec("box", (0.0, 31.15, 0.0), (0.34, 0.42, 0.34), "spire_red"),
        PartSpec("box", (0.0, 28.60, 0.0), (0.28, 0.30, 0.28), "spire_red"),
    ]
    return mats, parts


ASSETS = [
    ("rooftop_parapet.glb", build_rooftop_parapet),
    ("safety_railing.glb", build_safety_railing),
    ("ac_pipes_cluster.glb", build_ac_pipes_cluster),
    ("rooftop_shed_tank.glb", build_rooftop_shed_tank),
    ("neon_sign_tower_vertical.glb", build_neon_sign_tower_vertical),
    ("neon_sign_banner_wide.glb", build_neon_sign_banner_wide),
    ("cyber_tenement_block.glb", build_cyber_tenement_block),
    ("cyber_tenement_rooftop.glb", build_cyber_tenement_rooftop),
    ("skybridge_neon_arch.glb", build_skybridge_neon_arch),
    ("utility_pole_searchlight.glb", build_utility_pole_searchlight),
    ("skyscraper_helipad.glb", build_skyscraper_helipad),
    ("skyscraper_spire.glb", build_skyscraper_spire),
]


def parse_output_dir(argv):
    if "--" in argv:
        tail = argv[argv.index("--") + 1:]
        if tail:
            return tail[0]
    if len(argv) >= 2 and not argv[1].startswith("-"):
        return argv[1]
    return os.path.join("assets", "models", "backdrops", "lungmen")


def main():
    out_dir = parse_output_dir(sys.argv)
    os.makedirs(out_dir, exist_ok=True)
    mode = "Blender headless" if HAS_BPY else "Pure Python stdlib"
    print(f"[Lungmen Backdrop Generator] Mode: {mode} -> {out_dir}")
    total_v = 0
    total_t = 0
    total_img = 0
    for filename, builder in ASSETS:
        mats, parts = builder()
        out_path = os.path.join(out_dir, filename)
        v, t, imgs, min_y, max_y = export_glb(out_path, mats, parts)
        total_v += v
        total_t += t
        total_img += imgs
        size_kb = os.path.getsize(out_path) / 1024.0
        print(f"  {filename:32s} verts={v:5d} tris={t:5d} imgs={imgs:2d} y=[{min_y:.3f}, {max_y:.2f}] ({size_kb:.1f} KiB)")
    print(f"Done: {len(ASSETS)} assets, {total_v} verts, {total_t} tris, {total_img} embedded 256x256 PNGs.")


if __name__ == "__main__":
    main()
