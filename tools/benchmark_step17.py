"""Run the Step 17 OpenGL replay and aggregate its ASCII per-frame CSV data."""

import argparse
import csv
import math
import os
import subprocess
from pathlib import Path

SCENES = ("frost_combat", "darkness_spotlights", "tide_low_glide")
PRESETS = ("legacy", "high_fixed", "ultra_fixed", "high_auto")
ABLATIONS = ("A0", "A1", "A2", "A3", "B1", "B2", "B3", "B4", "B3_low", "B4_low")
HISTOGRAM_FOR = {
    "A0": "A0", "A1": "A2", "A2": "A2", "A3": "A2",
    "B1": "B2", "B2": "B2", "B3": "B4", "B4": "B4",
    "B3_low": "B4_low", "B4_low": "B4_low",
}
METRICS = (
    "FPS", "CPU", "CPUUpdate", "CPUSubmit", "Frame", "QueueWait", "Swap", "TotalGPU",
    "Shadow", "SpotShadow", "Geometry", "HiZBuild", "GpuCull", "Decal", "SSAO", "TileCull",
    "DeferredLight", "VxgiInject", "VxgiTrace", "SSR", "FluidSim", "Water", "VfxCompute",
    "Wboit", "Volumetric", "Cloud", "DoF", "TAA", "MotionBlur", "AutoExposure", "Bloom",
    "Present", "Atmosphere", "Skybox", "ParticlesCompute", "ParticlesDraw", "Transparent", "Overlay",
)
NATIVE = (2560, 1494)
AUTO = (1309, 764)
SAMPLES = 180
WARMUP = 60


def read_csv(path):
    with path.open(encoding="ascii", newline="") as handle:
        return list(csv.DictReader(handle))


def run(executable, raw, scene, variant, histogram=False):
    stem = f"{scene}-{variant}" + ("-tiles" if histogram else "")
    path = raw / f"{stem}.csv"
    env = dict(os.environ, TD_STEP17_SCENE=scene, TD_STEP17_VARIANT=variant, TD_STEP17_OUTPUT=str(path))
    env.pop("TD_STEP17_HISTOGRAM", None)
    if histogram:
        env["TD_STEP17_HISTOGRAM"] = "1"
    log = raw / f"{stem}.log"
    with log.open("w", encoding="utf-8") as handle:
        result = subprocess.run([executable], stdout=handle, stderr=subprocess.STDOUT, env=env, timeout=120)
    contents = log.read_text(encoding="utf-8", errors="replace")
    if result.returncode or "OpenGL debug:" in contents:
        raise RuntimeError(f"{stem} failed. See {log}\n{contents}")
    return read_csv(path)


def percentile(values, quantile):
    ordered = sorted(values)
    offset = (len(ordered) - 1) * quantile
    index = math.floor(offset)
    return ordered[index] + (ordered[min(index + 1, len(ordered) - 1)] - ordered[index]) * (offset - index)


def summarize(scene, variant, rows):
    size = AUTO if variant == "high_auto" else NATIVE
    expected_frames = list(range(WARMUP + 1, WARMUP + SAMPLES + 1))
    if [int(row["frame"]) for row in rows] != expected_frames:
        raise ValueError(f"{scene}/{variant}: missing or out-of-order GPU samples")
    stats = {
        "Scene": scene, "Variant": variant, "Window": "2560x1494",
        "RenderSize": f"{size[0]}x{size[1]}", "WarmupFrames": WARMUP, "SampleFrames": SAMPLES,
    }
    for row in rows:
        if (int(row["windowW"]), int(row["windowH"])) != NATIVE or (
            int(row["renderW"]), int(row["renderH"])
        ) != size:
            raise ValueError(f"{scene}/{variant}: frame dimensions do not match")
    for field in ("towers", "frozen", "enemies", "projectiles", "resonance", "lights",
                  "ltcLights", "spotSlots", "vfxParticles", "vfxEffects"):
        values = [int(row[field]) for row in rows]
        stats[field + "_min"] = min(values)
        stats[field + "_max"] = max(values)
        stats[field + "_activeFrames"] = sum(value > 0 for value in values)
    water = [float(row["waterHeight"]) for row in rows]
    stats["waterHeight_min"], stats["waterHeight_max"] = min(water), max(water)
    if stats["towers_min"] != 10 or stats["towers_max"] != 10 or stats["enemies_activeFrames"] == 0:
        raise ValueError(f"{scene}/{variant}: incomplete battle fixture")
    if scene == "frost_combat" and (stats["frozen_min"] != 5 or stats["frozen_max"] != 5):
        raise ValueError(f"{scene}/{variant}: the five ice shells did not persist")
    if scene == "darkness_spotlights" and (
            not stats["projectiles_activeFrames"] or not stats["resonance_activeFrames"]):
        raise ValueError(f"{scene}/{variant}: in-flight projectiles and active resonance are required")
    if scene == "tide_low_glide" and (max(water) <= 0 or max(water) - min(water) < .18):
        raise ValueError(f"{scene}/{variant}: tide replay did not cover high and ebbing water")
    for metric in METRICS:
        values = [float(row[metric]) for row in rows]
        if not all(math.isfinite(value) and value >= 0 for value in values):
            raise ValueError(f"{scene}/{variant}: invalid {metric} measurements")
        for label, quantile in (("P50", .50), ("P95", .95), ("P99", .99)):
            stats[f"{metric}_{label}"] = round(percentile(values, quantile), 6)
    lighting = [float(row["TileCull"]) + float(row["DeferredLight"]) for row in rows]
    for label, quantile in (("P50", .50), ("P95", .95), ("P99", .99)):
        stats[f"TileCullPlusDeferred_{label}"] = round(percentile(lighting, quantile), 6)
    stats["FPS_at_Frame_P99"] = round(1000 / stats["Frame_P99"], 6)
    return stats


def replay_hash(state):
    value = 14695981039346656037
    for word in state:
        value = ((value ^ int(word)) * 1099511628211) & ((1 << 64) - 1)
    return value


def hist_summary(rows, state):
    if int(rows[0]["replayHash"]) != replay_hash(state):
        raise ValueError("Tile diagnostics did not use the timed replay's game state")
    foreground = [int(row["foregroundTiles"]) for row in rows]
    all_tiles = [int(row["allTiles"]) for row in rows]
    expected = ((NATIVE[0] + 15) // 16) * ((NATIVE[1] + 15) // 16) * SAMPLES
    if [int(row["count"]) for row in rows] != list(range(512)) or sum(all_tiles) != expected:
        raise ValueError("Incomplete tile histogram")
    if all_tiles[-1]:
        raise ValueError("Tile counts reached the diagnostic histogram clamp")
    deep = sum(int(row["deepTiles"]) for row in rows)
    deep_crowded = sum(int(row["deepAndCrowdedTiles"]) for row in rows)

    def describe(bins, prefix=""):
        count = sum(bins)
        target = math.ceil(count * .95)
        running = 0
        p95 = 0
        for lights, tiles in enumerate(bins):
            running += tiles
            if running >= target:
                p95 = lights
                break
        return {
            prefix + "avgLightsPerTile": round(sum(i * n for i, n in enumerate(bins)) / count, 6),
            prefix + "p95LightsPerTile": p95,
            prefix + "maxLightsPerTile": max(i for i, n in enumerate(bins) if n),
            prefix + "tilesOver32Pct": round(100 * sum(bins[33:]) / count, 6),
            prefix + "tilesOver128Pct": round(100 * sum(bins[129:]) / count, 6),
        }

    return {
        **describe(all_tiles), **describe(foreground, "fg_"),
        "tileFrames": sum(all_tiles), "foregroundTileFrames": sum(foreground),
        "foregroundDeepPct": round(100 * deep / sum(foreground), 6),
        "deepTilesOver32Pct": round(100 * deep_crowded / deep, 6) if deep else 0,
    }


def write_csv(path, rows):
    with path.open("w", encoding="ascii", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    if len(read_csv(path)) != len(rows):
        raise ValueError(f"Could not verify {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--smoke", action="store_true", help="Run one timed and one diagnostic darkness replay.")
    args = parser.parse_args()
    exe = args.exe.resolve(strict=True)
    out = args.out.resolve()
    raw = out / "raw"
    raw.mkdir(parents=True, exist_ok=True)
    if args.smoke:
        timed = run(exe, raw, "darkness_spotlights", "A2")
        summary = summarize("darkness_spotlights", "A2", timed)
        tiles = hist_summary(run(exe, raw, "darkness_spotlights", "A2", histogram=True),
                             [r["stateHash"] for r in timed])
        print({key: summary[key] for key in ("TotalGPU_P50", "projectiles_max", "resonance_max", "spotSlots_max")})
        print(tiles)
        return

    checkpoints = {}
    camera_paths = {}

    def verified(scene, variant):
        rows = run(exe, raw, scene, variant)
        state = tuple(row["stateHash"] for row in rows)
        if checkpoints.setdefault(scene, state) != state:
            raise ValueError(f"{scene}/{variant}: game replay diverged")
        camera = tuple(tuple(row[f"eye{axis}"] for axis in "XYZ") for row in rows)
        camera_group = (scene, variant.endswith("_low"))
        if camera_paths.setdefault(camera_group, camera) != camera:
            raise ValueError(f"{scene}/{variant}: camera replay diverged")
        result = summarize(scene, variant, rows)
        print(f"{scene}/{variant}: {result['Frame_P50']:.3f} ms frame, "
              f"{result['TotalGPU_P50']:.3f} ms GPU", flush=True)
        return result

    scene_rows = [verified(scene, variant) for scene in SCENES for variant in PRESETS]
    write_csv(out / "profile-step17-scenes.csv", scene_rows)
    ablation_rows = [verified(SCENES[1], variant) for variant in ABLATIONS]
    diagnostics = {variant: hist_summary(run(exe, raw, SCENES[1], variant, histogram=True), checkpoints[SCENES[1]])
                   for variant in dict.fromkeys(HISTOGRAM_FOR.values())}
    for row in ablation_rows:
        variant = row["Variant"]
        row["HistogramReplay"] = HISTOGRAM_FOR[variant]
        row.update(diagnostics[row["HistogramReplay"]])
        row["TileAndDeferredPctTotalGPU_P50"] = round(100 * row["TileCullPlusDeferred_P50"] / row["TotalGPU_P50"], 6)
        row["DeferredPctTotalGPU_P50"] = round(100 * row["DeferredLight_P50"] / row["TotalGPU_P50"], 6)
    write_csv(out / "profile-step17-ablation.csv", ablation_rows)


if __name__ == "__main__":
    main()
