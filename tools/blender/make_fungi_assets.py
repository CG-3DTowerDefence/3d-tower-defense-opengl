"""Generate 3 distinct procedural mushroom glTF (.glb) assets (Fungi Old Dam: Thick Jelly Umbrella + Psychedelic Glowing Small Mushrooms).

Assets generated (all 1 tile = 1.0 world unit, +Y up, strictly grounded |minY| < 1e-3,
orthogonal unit tangents w = +/-1, embedded 256x256 RGBA PNG PBR textures):
  1. mushroom_jelly.glb   - Plump psychedelic bioluminescent jelly mushroom (Part 0: Stem, Part 1: JellyCap, Part 2: SporeCore)
  2. mushroom_glass.glb   - Thick non-emissive solid jelly umbrella giant mushroom (Part 0: GiantStem, Part 1: GiantJellyCap, Part 2: GiantGills)
  3. mushroom_cluster.glb - 7-cap plump psychedelic glowing jelly cluster for GPU-Driven MDI (Part 0: Stems, Part 1: Caps, Part 2: EmissiveGills)

Usage with Blender 4.5 LTS (headless):
  blender --background --python tools/blender/make_fungi_assets.py -- assets/models

Standalone fallback (pure Python stdlib, zero third-party deps):
  python tools/blender/make_fungi_assets.py -- assets/models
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
class FungiMat:
    name: str
    base_color: tuple
    metallic: float = 0.05
    roughness: float = 0.45
    emission: tuple = (0.0, 0.0, 0.0)
    emission_strength: float = 0.0
    surface: str = "jelly_skin"
    normal_scale: float = 1.0
    seed: int = 1


# ---------------------------------------------------------------------------
# Pure Python stdlib PNG encoder & procedural noise helpers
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
    s = 12.92 * v if v <= 0.0031308 else (1.055 * (v ** (1.0 / 2.4)) - 0.055)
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
    tx = tx * tx * (3.0 - 2.0 * tx)
    ty = ty * ty * (3.0 - 2.0 * ty)
    a = grid[y0][x0] * (1.0 - tx) + grid[y0][x1] * tx
    b = grid[y1][x0] * (1.0 - tx) + grid[y1][x1] * tx
    return a * (1.0 - ty) + b * ty


def _height_to_normal_png(height_map: list, strength: float) -> bytes:
    n = TEX_SIZE
    rows = []
    for y in range(n):
        ym = (y - 1) % n
        yp = (y + 1) % n
        row = bytearray(n * 4)
        for x in range(n):
            xm = (x - 1) % n
            xp = (x + 1) % n
            dx = (height_map[y][xp] - height_map[y][xm]) * strength
            dy = (height_map[yp][x] - height_map[ym][x]) * strength
            nx, ny, nz = -dx, -dy, 1.0
            inv_l = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            nx *= inv_l
            ny *= inv_l
            nz *= inv_l
            idx = x * 4
            row[idx + 0] = _byte_lin(nx * 0.5 + 0.5)
            row[idx + 1] = _byte_lin(ny * 0.5 + 0.5)
            row[idx + 2] = _byte_lin(nz * 0.5 + 0.5)
            row[idx + 3] = 255
        rows.append(row)
    return _encode_png_rgba(n, n, rows)


def _generate_textures(mat: FungiMat) -> dict:
    n = TEX_SIZE
    g8 = _tile_noise_grid(8, mat.seed * 17 + 3)
    g24 = _tile_noise_grid(24, mat.seed * 31 + 11)
    g48 = _tile_noise_grid(48, mat.seed * 53 + 29)

    bc_rows = [bytearray(n * 4) for _ in range(n)]
    mr_rows = [bytearray(n * 4) for _ in range(n)]
    em_rows = [bytearray(n * 4) for _ in range(n)] if mat.emission_strength > 0.0 else None
    hmap = [[0.5] * n for _ in range(n)]

    surf = mat.surface
    for y in range(n):
        v = (y + 0.5) / n
        bc_r = bc_rows[y]
        mr_r = mr_rows[y]
        em_r = em_rows[y] if em_rows is not None else None
        h_r = hmap[y]
        for x in range(n):
            u = (x + 0.5) / n
            n_lo = _sample_tile_noise(g8, 8, u, v)
            n_md = _sample_tile_noise(g24, 24, u, v)
            n_hi = _sample_tile_noise(g48, 48, u, v)
            fbm = 0.55 * n_lo + 0.30 * n_md + 0.15 * n_hi

            r, g, b = 1.0, 1.0, 1.0
            rough = mat.roughness
            metal = mat.metallic
            em = (0.0, 0.0, 0.0)
            h = 0.5

            if surf == "jelly_skin":
                # Smooth plump pudding/jelly dome with soft psychedelic glowing spots & concentric bands
                ring = 0.5 + 0.5 * math.sin(v * math.tau * 3.0 + n_lo * 1.4)
                speck = max(0.0, (n_md - 0.56) * 2.6)
                rim = max(0.0, 1.0 - abs(v - 0.16) * 4.2)
                tone = 0.88 + 0.10 * fbm + 0.12 * speck
                r, g, b = tone, tone, tone
                rough = _clamp01(mat.roughness + 0.05 * (1.0 - fbm) - 0.03 * speck)
                h = 0.5 + 0.08 * ring + 0.10 * n_md
                glow = _clamp01(0.42 + 0.42 * rim + 0.58 * speck)
                em = (glow, glow, glow)

            elif surf == "jelly_stem":
                fib = 0.5 + 0.5 * math.sin(u * math.tau * 16.0 + n_lo * 2.0)
                base_ring = max(0.0, 1.0 - v * 3.0)
                tone = 0.86 + 0.12 * fib + 0.06 * base_ring
                r, g, b = tone, tone, tone
                rough = _clamp01(mat.roughness + 0.07 * (1.0 - fib))
                h = 0.5 + 0.12 * fib + 0.05 * n_hi
                glow = _clamp01(0.30 + 0.50 * base_ring + 0.22 * fib)
                em = (glow, glow, glow)

            elif surf == "jelly_core":
                cell = 0.5 + 0.5 * math.sin(u * math.tau * 8.0) * math.cos(v * math.tau * 6.0)
                pulse = _clamp01(0.68 + 0.32 * fbm + 0.22 * cell)
                r, g, b = pulse, pulse, pulse
                rough = 0.18
                h = 0.5 + 0.10 * cell
                em = (pulse, pulse, pulse)

            elif surf == "giant_jelly_cap":
                # Classic warm mushroom orange / chanterelle tangerine canopy (LINEAR PBR, STRICTLY ZERO EMISSIVE!):
                # Crown: rich warm chanterelle orange (lin 0.74, 0.20, 0.025 -> sRGB #DE7B2A)
                # Rim:   soft warm apricot-peach (lin 0.86, 0.38, 0.10 -> sRGB #EEAA58)
                # Spots: soft creamy-white (lin 0.84, 0.74, 0.58 -> sRGB #ECE0CA)
                ripple = 0.5 + 0.5 * math.sin(v * math.tau * 3.0 + n_lo * 2.0)
                spot_mask = _clamp01((v - 0.18) * 2.2)
                spot_a = _clamp01((n_lo - 0.57) * 3.8)
                spot_b = _clamp01((n_md - 0.64) * 3.6)
                spot = _clamp01((0.76 * spot_a + 0.36 * spot_b) * spot_mask)

                t_crown = _clamp01((v - 0.06) / 0.86)
                base_r = 0.86 - 0.12 * t_crown + 0.05 * ripple
                base_g = 0.38 - 0.18 * t_crown + 0.03 * ripple
                base_b = 0.10 - 0.075 * t_crown + 0.01 * ripple

                # Blend soft creamy-white spots cleanly over the rich chanterelle orange dome
                r = _clamp01(base_r * (1.0 - spot * 0.76) + 0.84 * (spot * 0.76))
                g = _clamp01(base_g * (1.0 - spot * 0.76) + 0.74 * (spot * 0.76))
                b = _clamp01(base_b * (1.0 - spot * 0.76) + 0.58 * (spot * 0.76))
                metal = 0.0
                # Plump glossy non-emissive mushroom skin roughness strictly in [0.22, 0.30] (no Bloom halo!)
                rough = _clamp01(0.22 + 0.08 * (1.0 - fbm) - 0.02 * spot)
                h = 0.50 + 0.11 * ripple + 0.13 * spot + 0.04 * n_md
                em = (0.0, 0.0, 0.0)

            elif surf == "giant_stem":
                # Thick fleshy warm creamy-beige mushroom stalk (LINEAR PBR, never blows out to white, zero emission)
                fib = 0.5 + 0.5 * math.sin(u * math.tau * 18.0 + n_lo * 2.2)
                ring_band = 0.5 + 0.5 * math.sin(v * math.tau * 2.5 + n_lo)
                tone = 0.56 + 0.14 * fib + 0.06 * ring_band
                r = _clamp01(tone * 1.00)
                g = _clamp01(tone * 0.88)
                b = _clamp01(tone * 0.72)
                metal = 0.0
                rough = _clamp01(0.42 + 0.14 * (1.0 - fib))
                h = 0.50 + 0.14 * fib + 0.05 * n_hi
                em = (0.0, 0.0, 0.0)

            elif surf == "giant_gills":
                # Soft fleshy warm cream-apricot underside radial gills (LINEAR PBR, strictly non-emissive)
                gill = 0.5 + 0.5 * math.sin(u * math.tau * 44.0)
                blade = gill * gill
                tone = 0.52 + 0.22 * blade
                r = _clamp01(tone * 0.98)
                g = _clamp01(tone * 0.74)
                b = _clamp01(tone * 0.52)
                metal = 0.0
                rough = _clamp01(0.42 + 0.16 * (1.0 - blade))
                h = 0.30 + 0.48 * blade
                em = (0.0, 0.0, 0.0)

            elif surf == "cluster_cap":
                # Moody saturated psychedelic jelly cap: rich dark-tinted body with delicate glowing spots & rim
                spot = max(0.0, (n_md - 0.60) * 2.8)
                rim = max(0.0, 1.0 - v * 3.2)
                tone = 0.52 + 0.20 * fbm + 0.18 * spot
                r, g, b = _clamp01(tone), _clamp01(tone), _clamp01(tone)
                metal = 0.0
                rough = _clamp01(mat.roughness + 0.10 * (1.0 - fbm) - 0.06 * spot)
                h = 0.48 + 0.16 * fbm + 0.14 * spot
                glow = _clamp01(0.12 + 0.22 * rim + 0.58 * spot)
                em = (glow, glow, glow)

            elif surf == "cluster_gills":
                # Soft jewel-like radial bioluminescent gills (vivid color without white-out Bloom!)
                gill = 0.5 + 0.5 * math.sin(u * math.tau * 32.0)
                blade = gill * gill
                inner = _clamp01(1.05 - v * 0.80)
                tone = 0.62 + 0.24 * blade
                r, g, b = tone, tone, tone
                metal = 0.0
                rough = _clamp01(0.28 + 0.18 * (1.0 - blade))
                h = 0.26 + 0.48 * blade
                glow = _clamp01((0.28 + 0.48 * blade) * inner)
                em = (glow, glow, glow)

            else:  # cluster_stem
                fib = 0.5 + 0.5 * math.sin(u * math.tau * 18.0 + n_lo * 1.8)
                tone = 0.56 + 0.14 * fib
                r, g, b = _clamp01(tone), _clamp01(tone * 0.97), _clamp01(tone * 0.94)
                metal = 0.0
                rough = _clamp01(mat.roughness + 0.10 * (1.0 - fib))
                h = 0.46 + 0.16 * fib + 0.08 * n_hi

            idx = x * 4
            bc_r[idx + 0] = _byte_srgb(r)
            bc_r[idx + 1] = _byte_srgb(g)
            bc_r[idx + 2] = _byte_srgb(b)
            bc_r[idx + 3] = 255

            mr_r[idx + 0] = 255
            mr_r[idx + 1] = _byte_lin(rough)
            mr_r[idx + 2] = _byte_lin(metal)
            mr_r[idx + 3] = 255

            if em_r is not None:
                em_r[idx + 0] = _byte_srgb(em[0])
                em_r[idx + 1] = _byte_srgb(em[1])
                em_r[idx + 2] = _byte_srgb(em[2])
                em_r[idx + 3] = 255
            h_r[x] = h

    out = {
        "baseColor": _encode_png_rgba(n, n, bc_rows),
        "metallicRoughness": _encode_png_rgba(n, n, mr_rows),
        "normal": _height_to_normal_png(hmap, 2.2),
    }
    if em_rows is not None:
        out["emissive"] = _encode_png_rgba(n, n, em_rows)
    return out


# ---------------------------------------------------------------------------
# Organic Lathe & Gothic Faceted Geometry Builders
# ---------------------------------------------------------------------------

def _v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _v_cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _v_dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _v_norm(a):
    l = math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-8 else (0.0, 1.0, 0.0)


def _rot_euler(v, rot):
    x, y, z = v
    rx, ry, rz = rot
    if abs(rx) > 1e-8:
        c, s = math.cos(rx), math.sin(rx)
        y, z = y * c - z * s, y * s + z * c
    if abs(ry) > 1e-8:
        c, s = math.cos(ry), math.sin(ry)
        x, z = x * c + z * s, -x * s + z * c
    if abs(rz) > 1e-8:
        c, s = math.cos(rz), math.sin(rz)
        x, y = x * c - y * s, x * s + y * c
    return (x, y, z)


def _append_lathe(bucket, profile, segments=24, offset=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0),
                  scale=1.0, bend=(0.0, 0.0), flute_amp=0.0, flute_freq=0, flat=False,
                  uv_v_scale=1.0, flip_winding=False):
    """Build a closed or open surface of revolution from profile=[(r, y), ...] bottom->top."""
    verts, norms, uvs, inds = bucket
    rings = len(profile)
    max_y = max(p[1] for p in profile)
    min_y = min(p[1] for p in profile)
    span_y = max(max_y - min_y, 1e-5)

    # Precompute ring positions (rings x (segments+1))
    grid_pos = []
    for ri, (rad, py) in enumerate(profile):
        t_y = (py - min_y) / span_y
        bx = bend[0] * (t_y * t_y)
        bz = bend[1] * (t_y * t_y)
        ring = []
        for si in range(segments + 1):
            ang = (si / segments) * math.tau
            flute = 1.0 + flute_amp * math.sin(ang * flute_freq) * math.sin(t_y * math.pi)
            r = rad * flute
            p = (r * math.cos(ang) + bx, py, r * math.sin(ang) + bz)
            p = _rot_euler((p[0] * scale, p[1] * scale, p[2] * scale), rot)
            p = (p[0] + offset[0], p[1] + offset[1], p[2] + offset[2])
            ring.append(p)
        grid_pos.append(ring)

    if flat:
        # Flat-faceted triangles (crisp stained-glass crystal panels!)
        for ri in range(rings - 1):
            v0 = (ri / (rings - 1)) * uv_v_scale
            v1 = ((ri + 1) / (rings - 1)) * uv_v_scale
            for si in range(segments):
                u0 = si / segments
                u1 = (si + 1) / segments
                p00 = grid_pos[ri][si]
                p10 = grid_pos[ri][si + 1]
                p11 = grid_pos[ri + 1][si + 1]
                p01 = grid_pos[ri + 1][si]
                tris = (
                    [(p00, (u0, v0), p10, (u1, v0), p11, (u1, v1)),
                     (p00, (u0, v0), p11, (u1, v1), p01, (u0, v1))]
                    if not flip_winding else
                    [(p00, (u0, v0), p11, (u1, v1), p10, (u1, v0)),
                     (p00, (u0, v0), p01, (u0, v1), p11, (u1, v1))]
                )
                for a, uva, b, uvb, c, uvc in tris:
                    fn = _v_cross(_v_sub(b, a), _v_sub(c, a))
                    if _v_dot(fn, fn) < 1e-12:
                        continue
                    nrm = _v_norm(fn)
                    base = len(verts)
                    verts.extend([a, b, c])
                    norms.extend([nrm, nrm, nrm])
                    uvs.extend([uva, uvb, uvc])
                    inds.extend([base, base + 1, base + 2])
    else:
        base = len(verts)
        # Smooth analytic/finite-difference normals
        for ri in range(rings):
            tv = (ri / max(1, rings - 1)) * uv_v_scale
            r_prev = max(0, ri - 1)
            r_next = min(rings - 1, ri + 1)
            for si in range(segments + 1):
                tu = si / segments
                p = grid_pos[ri][si]
                s_prev = (si - 1) % segments
                s_next = (si + 1) % segments
                dp_u = _v_sub(grid_pos[ri][s_next], grid_pos[ri][s_prev])
                dp_v = _v_sub(grid_pos[r_next][si], grid_pos[r_prev][si])
                nrm = _v_cross(dp_u, dp_v)
                if flip_winding:
                    nrm = (-nrm[0], -nrm[1], -nrm[2])
                if _v_dot(nrm, nrm) < 1e-12:
                    # Pole normal
                    nrm = (0.0, 1.0 if ri > rings // 2 else -1.0, 0.0)
                    nrm = _rot_euler(nrm, rot)
                nrm = _v_norm(nrm)
                verts.append(p)
                norms.append(nrm)
                uvs.append((tu, tv))

        stride = segments + 1
        for ri in range(rings - 1):
            for si in range(segments):
                i00 = base + ri * stride + si
                i10 = i00 + 1
                i01 = i00 + stride
                i11 = i01 + 1
                # Skip degenerate pole triangles
                p00, p10, p01, p11 = verts[i00], verts[i10], verts[i01], verts[i11]
                if not flip_winding:
                    if _v_dot(_v_cross(_v_sub(p10, p00), _v_sub(p11, p00)),
                              _v_cross(_v_sub(p10, p00), _v_sub(p11, p00))) > 1e-12:
                        inds.extend([i00, i10, i11])
                    if _v_dot(_v_cross(_v_sub(p11, p00), _v_sub(p01, p00)),
                              _v_cross(_v_sub(p11, p00), _v_sub(p01, p00))) > 1e-12:
                        inds.extend([i00, i11, i01])
                else:
                    if _v_dot(_v_cross(_v_sub(p11, p00), _v_sub(p10, p00)),
                              _v_cross(_v_sub(p11, p00), _v_sub(p10, p00))) > 1e-12:
                        inds.extend([i00, i11, i10])
                    if _v_dot(_v_cross(_v_sub(p01, p00), _v_sub(p11, p00)),
                              _v_cross(_v_sub(p01, p00), _v_sub(p11, p00))) > 1e-12:
                        inds.extend([i00, i01, i11])


def _append_rib_strut(bucket, p0, p1, radius, segments=6):
    """Build a sleek tapered gothic metallic rib strut between p0 and p1."""
    verts, norms, uvs, inds = bucket
    axis = _v_sub(p1, p0)
    length = math.sqrt(_v_dot(axis, axis))
    if length < 1e-5:
        return
    d = (axis[0] / length, axis[1] / length, axis[2] / length)
    ref = (0.0, 1.0, 0.0) if abs(d[1]) < 0.92 else (1.0, 0.0, 0.0)
    t = _v_norm(_v_cross(ref, d))
    b = _v_norm(_v_cross(d, t))

    base = len(verts)
    for ri, (pt, rv) in enumerate([(p0, radius), (p1, radius * 0.78)]):
        for si in range(segments + 1):
            ang = (si / segments) * math.tau
            ca, sa = math.cos(ang), math.sin(ang)
            nrm = (t[0] * ca + b[0] * sa, t[1] * ca + b[1] * sa, t[2] * ca + b[2] * sa)
            pos = (pt[0] + nrm[0] * rv, pt[1] + nrm[1] * rv, pt[2] + nrm[2] * rv)
            verts.append(pos)
            norms.append(_v_norm(nrm))
            uvs.append((si / segments, float(ri)))
    stride = segments + 1
    for si in range(segments):
        i00 = base + si
        i10 = i00 + 1
        i01 = i00 + stride
        i11 = i01 + 1
        inds.extend([i00, i10, i11, i00, i11, i01])


def _compute_tangents(verts, norms, uvs, inds):
    n = len(verts)
    tan1 = [[0.0, 0.0, 0.0] for _ in range(n)]
    tan2 = [[0.0, 0.0, 0.0] for _ in range(n)]
    for i in range(0, len(inds), 3):
        i0, i1, i2 = inds[i], inds[i + 1], inds[i + 2]
        v0, v1, v2 = verts[i0], verts[i1], verts[i2]
        w0, w1, w2 = uvs[i0], uvs[i1], uvs[i2]
        x1, y1, z1 = v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]
        x2, y2, z2 = v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]
        s1, t1 = w1[0] - w0[0], w1[1] - w0[1]
        s2, t2 = w2[0] - w0[0], w2[1] - w0[1]
        denom = s1 * t2 - s2 * t1
        if abs(denom) < 1e-8:
            continue
        r = 1.0 / denom
        sx, sy, sz = (t2 * x1 - t1 * x2) * r, (t2 * y1 - t1 * y2) * r, (t2 * z1 - t1 * z2) * r
        tx, ty, tz = (s1 * x2 - s2 * x1) * r, (s1 * y2 - s2 * y1) * r, (s1 * z2 - s2 * z1) * r
        for idx in (i0, i1, i2):
            tan1[idx][0] += sx
            tan1[idx][1] += sy
            tan1[idx][2] += sz
            tan2[idx][0] += tx
            tan2[idx][1] += ty
            tan2[idx][2] += tz

    tangents = []
    for i in range(n):
        nx, ny, nz = norms[i]
        tx, ty, tz = tan1[i]
        dot_nt = nx * tx + ny * ty + nz * tz
        ox, oy, oz = tx - nx * dot_nt, ty - ny * dot_nt, tz - nz * dot_nt
        ol = math.sqrt(ox * ox + oy * oy + oz * oz)
        if ol < 1e-6:
            ref = (1.0, 0.0, 0.0) if abs(nx) < 0.9 else (0.0, 1.0, 0.0)
            c = _v_cross((nx, ny, nz), ref)
            ox, oy, oz = _v_norm(c)
            w = 1.0
        else:
            ox, oy, oz = ox / ol, oy / ol, oz / ol
            cx = ny * oz - nz * oy
            cy = nz * ox - nx * oz
            cz = nx * oy - ny * ox
            w = -1.0 if (cx * tan2[i][0] + cy * tan2[i][1] + cz * tan2[i][2]) < 0.0 else 1.0
        tangents.append((ox, oy, oz, w))
    return tangents


def _ground_buckets(buckets: dict):
    min_y = 1e9
    for v, _, _, _ in buckets.values():
        for p in v:
            if p[1] < min_y:
                min_y = p[1]
    if min_y < 1e8 and abs(min_y) > 1e-6:
        for v, _, _, _ in buckets.values():
            for i in range(len(v)):
                p = v[i]
                v[i] = (p[0], p[1] - min_y, p[2])


# ---------------------------------------------------------------------------
# 3 Distinct Mushroom Builders
# ---------------------------------------------------------------------------

def build_mushroom_jelly():
    """Asset 1: Plump soft psychedelic glowing jelly mushroom.
    Part 0 = JellyStem (soft glowing stem), Part 1 = JellyCap (plump WBOIT SSS dome), Part 2 = JellyCore (vivid HDR nucleus).
    """
    mats = [
        FungiMat("JellyStem", (0.72, 0.76, 0.80), metallic=0.0, roughness=0.34,
                 emission=(0.85, 0.90, 0.96), emission_strength=0.22,
                 surface="jelly_stem", normal_scale=0.75, seed=101),
        FungiMat("JellyCap", (0.82, 0.85, 0.90), metallic=0.0, roughness=0.22,
                 emission=(0.95, 0.98, 1.00), emission_strength=0.42,
                 surface="jelly_skin", normal_scale=0.80, seed=102),
        FungiMat("JellyCore", (0.90, 0.92, 0.95), metallic=0.0, roughness=0.24,
                 emission=(1.00, 1.00, 1.00), emission_strength=0.88,
                 surface="jelly_core", normal_scale=0.55, seed=103),
    ]
    buckets = {m.name: ([], [], [], []) for m in mats}

    # Part 0: Plump curved organic stem with bulbous mycelial base (Y = 0.0 .. 0.64)
    stem_profile = [
        (0.01, 0.00),
        (0.22, 0.00),
        (0.24, 0.07),
        (0.19, 0.17),
        (0.14, 0.30),
        (0.12, 0.44),
        (0.14, 0.55),
        (0.19, 0.62),
        (0.02, 0.65),
    ]
    _append_lathe(buckets["JellyStem"], stem_profile, segments=22, bend=(0.04, -0.025),
                  flute_amp=0.04, flute_freq=7, flat=False, flip_winding=True)

    # Part 1: Rounder, juicier plump jelly dome with soft wavy cushion rim (Y = 0.46 .. 1.06)
    cap_profile = [
        (0.16, 0.54),
        (0.33, 0.49),
        (0.47, 0.48),
        (0.53, 0.55),
        (0.54, 0.66),
        (0.49, 0.80),
        (0.39, 0.93),
        (0.25, 1.02),
        (0.11, 1.06),
        (0.008, 1.075),
    ]
    _append_lathe(buckets["JellyCap"], cap_profile, segments=28, offset=(0.04, 0.0, -0.025),
                  flute_amp=0.055, flute_freq=9, flat=False, flip_winding=True)

    # Part 2: Vivid bioluminescent inner spore heart floating inside upper jelly dome (Y = 0.56 .. 0.92)
    core_profile = [
        (0.008, 0.57),
        (0.16, 0.62),
        (0.27, 0.71),
        (0.26, 0.81),
        (0.17, 0.89),
        (0.008, 0.93),
    ]
    _append_lathe(buckets["JellyCore"], core_profile, segments=20, offset=(0.04, 0.0, -0.025),
                  flute_amp=0.035, flute_freq=6, flat=False, flip_winding=True)

    _ground_buckets(buckets)
    return mats, buckets


def build_mushroom_glass():
    """Asset 2: Wide-canopy, thick, plump, NON-EMISSIVE warm-orange jelly giant umbrella mushroom.
    Sweeping umbrella canopy (radius ~0.86-0.91 world units) casts broad crisp shadows over glowing small mushrooms!
    Part 0 = GiantStem (thick creamy-beige stalk centered strictly on tile),
    Part 1 = GiantJellyCap (wide sweeping warm-orange-to-apricot wavy canopy w/ cream spots, roughness 0.16-0.26, emissive=0),
    Part 2 = GiantGills (wide fleshy cream-apricot non-emissive underside pleats).
    """
    mats = [
        FungiMat("GiantStem", (0.94, 0.90, 0.84), metallic=0.0, roughness=0.46,
                 emission=(0.0, 0.0, 0.0), emission_strength=0.0,
                 surface="giant_stem", normal_scale=0.85, seed=201),
        FungiMat("GiantJellyCap", (1.00, 1.00, 1.00), metallic=0.0, roughness=0.20,
                 emission=(0.0, 0.0, 0.0), emission_strength=0.0,
                 surface="giant_jelly_cap", normal_scale=0.72, seed=202),
        FungiMat("GiantGills", (0.94, 0.88, 0.80), metallic=0.0, roughness=0.46,
                 emission=(0.0, 0.0, 0.0), emission_strength=0.0,
                 surface="giant_gills", normal_scale=0.95, seed=203),
    ]
    buckets = {m.name: ([], [], [], []) for m in mats}

    # Part 0: Thick sturdy creamy-beige stalk centered tightly inside tile footprint (Y = 0.0 .. 1.06)
    stem_profile = [
        (0.01, 0.00),
        (0.25, 0.00),
        (0.27, 0.08),
        (0.21, 0.22),
        (0.17, 0.44),
        (0.155, 0.66),
        (0.17, 0.84),
        (0.23, 0.96),
        (0.27, 1.02),
        (0.02, 1.06),
    ]
    _append_lathe(buckets["GiantStem"], stem_profile, segments=24, bend=(0.038, -0.022),
                  flute_amp=0.035, flute_freq=7, flat=False, flip_winding=True)

    # Part 1: Monumental wide-canopy thick jelly umbrella (radius 0.86, wavy margin ~0.91, Y = 0.91 .. 1.50)
    cap_profile = [
        (0.22, 0.98),
        (0.48, 0.93),
        (0.72, 0.91),
        (0.845, 0.935),
        (0.865, 1.005),
        (0.810, 1.125),
        (0.680, 1.260),
        (0.495, 1.380),
        (0.295, 1.460),
        (0.120, 1.492),
        (0.010, 1.502),
    ]
    _append_lathe(buckets["GiantJellyCap"], cap_profile, segments=36, offset=(0.038, 0.0, -0.022),
                  flute_amp=0.052, flute_freq=10, flat=False, flip_winding=True)

    # Part 2: Wide fleshy cream-apricot underside gills tucked neatly beneath the wide umbrella canopy
    gill_profile = [
        (0.21, 0.975),
        (0.48, 0.925),
        (0.78, 0.915),
    ]
    _append_lathe(buckets["GiantGills"], gill_profile, segments=32, offset=(0.038, 0.0, -0.022),
                  flute_amp=0.045, flute_freq=10, flat=False, flip_winding=False)

    _ground_buckets(buckets)
    return mats, buckets


def build_mushroom_cluster():
    """Asset 3: 7-cap plump psychedelic glowing jelly mushroom cluster for GPU-Driven MDI Mega-Buffer.
    Neutral-white caps & gills multiply cleanly with per-instance MDI colorTint for 7 vivid psychedelic hues!
    Part 0 = ClusterStems, Part 1 = ClusterCaps, Part 2 = ClusterGills (vivid emissiveTexture).
    """
    mats = [
        FungiMat("ClusterStems", (0.58, 0.56, 0.54), metallic=0.0, roughness=0.64,
                 surface="cluster_stem", normal_scale=0.85, seed=301),
        FungiMat("ClusterCaps", (0.68, 0.68, 0.70), metallic=0.0, roughness=0.26,
                 emission=(1.00, 1.00, 1.00), emission_strength=0.34,
                 surface="cluster_cap", normal_scale=0.85, seed=302),
        FungiMat("ClusterGills", (0.74, 0.74, 0.76), metallic=0.0, roughness=0.32,
                 emission=(1.00, 1.00, 1.00), emission_strength=0.65,
                 surface="cluster_gills", normal_scale=0.95, seed=303),
    ]
    buckets = {m.name: ([], [], [], []) for m in mats}

    # 7 plump rounded jelly mushrooms tightly clustered inside ~0.84 diameter footprint, grounded at Y=0
    specs = [
        # (ox, oz, scale, lean_x, lean_z, yaw)
        (0.00, 0.00, 0.60, 0.03, -0.02, 0.2),
        (0.21, 0.11, 0.46, 0.08, 0.05, 1.3),
        (-0.21, 0.09, 0.50, -0.08, 0.04, 2.4),
        (0.11, -0.21, 0.42, 0.05, -0.08, 3.6),
        (-0.16, -0.18, 0.37, -0.06, -0.07, 4.7),
        (0.02, 0.24, 0.33, 0.01, 0.07, 5.5),
        (-0.07, -0.03, 0.28, -0.04, 0.02, 0.9),
    ]
    stem_p = [(0.008, 0.00), (0.16, 0.00), (0.14, 0.22), (0.105, 0.52), (0.12, 0.74), (0.01, 0.78)]
    # Plumper, rounder bouncy jelly dome caps
    cap_p = [(0.34, 0.68), (0.44, 0.76), (0.45, 0.87), (0.37, 0.99), (0.23, 1.08), (0.09, 1.12), (0.008, 1.13)]
    gill_p = [(0.10, 0.68), (0.24, 0.68), (0.36, 0.69)]

    for ox, oz, sc, bx, bz, yaw in specs:
        rot = (0.0, yaw, 0.0)
        _append_lathe(buckets["ClusterStems"], stem_p, segments=12, offset=(ox, 0.0, oz),
                      rot=rot, scale=sc, bend=(bx / sc, bz / sc), flat=False, flip_winding=True)
        tip_local = _rot_euler((bx, 0.0, bz), rot)
        cap_off = (ox + tip_local[0], 0.0, oz + tip_local[2])
        _append_lathe(buckets["ClusterCaps"], cap_p, segments=14, offset=cap_off,
                      rot=rot, scale=sc, flute_amp=0.045, flute_freq=6, flat=False, flip_winding=True)
        _append_lathe(buckets["ClusterGills"], gill_p, segments=14, offset=cap_off,
                      rot=rot, scale=sc, flat=False, flip_winding=False)

    _ground_buckets(buckets)
    return mats, buckets


# ---------------------------------------------------------------------------
# GLB Exporters (Standalone Pure-Python & Blender 4.5 Headless)
# ---------------------------------------------------------------------------

def _export_glb_standalone(path: str, materials: list, buckets: dict):
    mat_index = {m.name: idx for idx, m in enumerate(materials)}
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
        accessors.append({"bufferView": pos_bv, "componentType": 5126, "count": len(bv),
                          "type": "VEC3", "min": min_p, "max": max_p})
        norm_acc = len(accessors)
        accessors.append({"bufferView": norm_bv, "componentType": 5126, "count": len(bn), "type": "VEC3"})
        uv_acc = len(accessors)
        accessors.append({"bufferView": uv_bv, "componentType": 5126, "count": len(buv), "type": "VEC2"})
        tan_acc = len(accessors)
        accessors.append({"bufferView": tan_bv, "componentType": 5126, "count": len(bt), "type": "VEC4"})
        idx_acc = len(accessors)
        accessors.append({"bufferView": idx_bv, "componentType": 5125, "count": len(bi), "type": "SCALAR"})

        primitives.append({
            "attributes": {
                "POSITION": pos_acc, "NORMAL": norm_acc,
                "TEXCOORD_0": uv_acc, "TANGENT": tan_acc,
            },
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
        tex_map = _generate_textures(m)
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
        "asset": {"version": "2.0", "generator": "tools/blender/make_fungi_assets.py (Step 18)"},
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


def _export_glb_blender(path: str, materials: list, buckets: dict):
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    tmp_dir = tempfile.mkdtemp(prefix="td_fungi_")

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
        tex_map = _generate_textures(m)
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


ASSETS = {
    "mushroom_jelly.glb": build_mushroom_jelly,
    "mushroom_glass.glb": build_mushroom_glass,
    "mushroom_cluster.glb": build_mushroom_cluster,
}


def main():
    argv = sys.argv
    if "--" in argv:
        args = argv[argv.index("--") + 1:]
    else:
        args = argv[1:]
    out_dir = args[0] if args else "assets/models"
    selected = args[1:] if len(args) > 1 else list(ASSETS.keys())
    exporter = _export_glb_blender if HAS_BPY else _export_glb_standalone
    mode = "Blender 4.5" if HAS_BPY else "Pure Python stdlib"
    print(f"[make_fungi_assets] mode={mode}, out_dir={out_dir}")
    for name in selected:
        if name not in ASSETS:
            raise SystemExit(f"Unknown fungi asset: {name}")
        mats, buckets = ASSETS[name]()
        out_path = os.path.join(out_dir, name)
        v_cnt, t_cnt, img_cnt, min_y, max_y = exporter(out_path, mats, buckets)
        size_kb = os.path.getsize(out_path) / 1024.0
        print(f"  -> {name}: verts={v_cnt}, tris={t_cnt}, pngs={img_cnt}, "
              f"Y=[{min_y:.4f}, {max_y:.4f}], size={size_kb:.1f} KiB")


if __name__ == "__main__":
    main()
