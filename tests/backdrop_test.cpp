#include "BackdropManifest.h"
#include "ImageDecode.h"
#include "MapGrid.h"
#include "StaticModel.h"

#include <glm/glm.hpp>

#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool Near(float a, float b, float eps = 1.0e-4F) {
    return std::abs(a - b) <= eps;
}

bool NearVec3(const glm::vec3& a, const glm::vec3& b, float eps = 1.0e-4F) {
    return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

bool HasValidTangents(const StaticModel& model) {
    for (const auto& v : model.Vertices()) {
        const glm::vec3 t{v.tangent};
        if (!std::isfinite(v.tangent.w) || std::abs(v.tangent.w) != 1.0F ||
            !(std::abs(glm::length(t) - 1.0F) < 1.0e-3F) ||
            !(std::abs(glm::dot(t, v.normal)) < 1.0e-3F)) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    const std::filesystem::path assetDir = std::filesystem::u8path(TD_ASSET_DIR);

    // 1) Preset key & manifest path mapping
    Expect(AtmospherePresetKey(AtmospherePreset::NeonRainNight) == "neon_rain_night",
           "NeonRainNight preset key matches filename");
    Expect(AtmospherePresetKey(AtmospherePreset::TidalDam) == "tidal_dam",
           "TidalDam preset key matches filename");
    Expect(AtmospherePresetKey(AtmospherePreset::DuskRuins) == "dusk_ruins",
           "DuskRuins preset key matches filename");
    Expect(AtmospherePresetKey(AtmospherePreset::FrozenTundra) == "frozen_tundra",
           "FrozenTundra preset key matches filename");
    Expect(AtmospherePresetKey(AtmospherePreset::ClearDaylight) == "clear_daylight",
           "ClearDaylight preset key matches filename");
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::NeonRainNight).filename() == "neon_rain_night.json",
           "BackdropManifestPath builds <preset>.json");
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::DuskRuins).filename() == "dusk_ruins.json",
           "BackdropManifestPath builds dusk_ruins.json");
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::FrozenTundra).filename() == "frozen_tundra.json",
           "BackdropManifestPath builds frozen_tundra.json");
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::ClearDaylight).filename() == "clear_daylight.json",
           "BackdropManifestPath builds clear_daylight.json");

    // 2) Graceful fallback when manifest does not exist
    {
        BackdropManifest missing;
        bool found = true;
        std::string err;
        const bool ok = LoadBackdropManifestFile(
            assetDir / "backdrops" / "nonexistent_theme_preset.json", missing, &found, &err);
        Expect(ok, "missing manifest file succeeds gracefully");
        Expect(!found, "missing manifest reports found=false");
        Expect(missing.Empty(), "missing manifest produces empty result");
    }

    // 3) Malformed JSON & schema boundary rejection
    {
        BackdropManifest bad;
        std::string err;
        Expect(!ParseBackdropManifestJson("{invalid", bad, &err) && !err.empty(),
               "invalid JSON syntax fails cleanly");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"missing"}]})", bad, &err),
            "unknown asset reference rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"../outside.glb"},"instances":[]})", bad, &err),
            "parent path traversal rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","scale":0}]})", bad, &err),
            "zero scale rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","anchor":"mars"}]})", bad, &err),
            "unknown anchor rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","pulseMode":"warp"}]})", bad, &err),
            "unknown pulseMode rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"spotLights":[{"direction":[0,0,0]}]})", bad, &err),
            "zero spotlight direction rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"spotLights":[{"direction":[0,-1,0],"sweepMode":"orbit"}]})", bad, &err),
            "unknown spotlight sweepMode rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"areaLights":[{"halfWidth":[0,0,0],"halfHeight":[0,1,0]}]})", bad, &err),
            "zero areaLight halfWidth rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","waterSurface":"yes"}]})", bad, &err),
            "non-boolean waterSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","waterStyle":"lava"}]})", bad, &err),
            "unknown waterStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","waterStyle":123}]})", bad, &err),
            "non-string waterStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","foliageSurface":"yes"}]})", bad, &err),
            "non-boolean foliageSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","inkPeakSurface":1}]})", bad, &err),
            "non-boolean inkPeakSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","cloudVeilSurface":0}]})", bad, &err),
            "non-boolean cloudVeilSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","stargateSurface":"yes"}]})", bad, &err),
            "non-boolean stargateSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","stargateStyle":"wormhole"}]})", bad, &err),
            "unknown stargateStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","stargateStyle":9}]})", bad, &err),
            "non-string stargateStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","veilStyle":"fog"}]})", bad, &err),
            "unknown veilStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","veilStyle":42}]})", bad, &err),
            "non-string veilStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","hologramSurface":"yes"}]})", bad, &err),
            "non-boolean hologramSurface rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","holoStyle":"plasma"}]})", bad, &err),
            "unknown holoStyle rejected");
        Expect(!ParseBackdropManifestJson(
            R"({"assets":{"a":"models/a.glb"},"instances":[{"asset":"a","holoStyle":7}]})", bad, &err),
            "non-string holoStyle rejected");
    }

    // 4) Full schema parsing, clamping, and coordinate transforms
    {
        const char* sampleJson = R"({
            "version": 1,
            "preset": "test_theme",
            "assets": {
                "sign": "models/backdrops/lungmen/neon_sign_tower_vertical.glb"
            },
            "instances": [
                {
                    "asset": "sign",
                    "anchor": "board_north",
                    "position": [-2.0, -0.25, -3.0],
                    "yawDegrees": 90.0,
                    "scale": [1.0, 2.0, 1.5],
                    "emissiveOverride": [1.0, 0.2, 0.6],
                    "pulseMode": "neon_flicker",
                    "pulsePhase": 0.5,
                    "castShadow": true,
                    "vxgiProxy": true,
                    "vxgiEmissive": 3.5
                }
            ],
            "areaLights": [
                {
                    "id": "al_0",
                    "anchor": "board_east",
                    "center": [2.0, 3.0, 0.0],
                    "halfWidth": [0.0, 0.0, 1.5],
                    "halfHeight": [0.0, 1.0, 0.0],
                    "color": [0.2, 0.9, 1.0],
                    "intensity": 16.0,
                    "range": 14.0,
                    "priority": 7,
                    "twoSided": true,
                    "pulseMode": "breathe"
                }
            ],
            "spotLights": [
                {
                    "id": "sl_0",
                    "anchor": "world",
                    "position": [1.0, 5.0, -2.0],
                    "direction": [0.0, -3.0, 4.0],
                    "color": [1.0, 1.0, 1.0],
                    "intensity": 20.0,
                    "range": 18.0,
                    "innerConeDegrees": 30.0,
                    "outerConeDegrees": 15.0,
                    "castShadow": true,
                    "priority": 9
                }
            ],
            "pointLights": [
                {
                    "id": "pl_0",
                    "anchor": "board_south",
                    "position": [0.0, -2.0, 2.0],
                    "color": [0.2, 0.5, 1.0],
                    "intensity": 8.0,
                    "range": 10.0,
                    "priority": 4
                }
            ]
        })";
        BackdropManifest m;
        std::string err;
        Expect(ParseBackdropManifestJson(sampleJson, m, &err), "valid synthetic manifest parses");
        Expect(m.assets.size() == 1U && m.instances.size() == 1U, "asset and instance parsed");
        Expect(m.instances[0].assetIndex == 0, "instance resolved to asset index 0");
        Expect(m.instances[0].hasEmissiveOverride && NearVec3(m.instances[0].emissiveOverride, {1.0F, 0.2F, 0.6F}),
               "emissiveOverride parsed");
        Expect(m.instances[0].castShadow && m.instances[0].vxgiProxy && Near(m.instances[0].vxgiEmissive, 3.5F),
               "shadow and vxgi flags parsed");
        Expect(!m.instances[0].waterSurface, "waterSurface defaults to false when omitted");
        Expect(m.instances[0].waterStyle == BackdropWaterStyle::Ocean,
               "waterStyle defaults to Ocean when omitted");
        Expect(!m.instances[0].foliageSurface && !m.instances[0].inkPeakSurface &&
               !m.instances[0].cloudVeilSurface && !m.instances[0].stargateSurface &&
               !m.instances[0].hologramSurface,
               "foliageSurface/inkPeakSurface/cloudVeilSurface/stargateSurface/hologramSurface default to false when omitted");
        Expect(m.instances[0].veilStyle == BackdropVeilStyle::Cloud,
               "veilStyle defaults to Cloud when omitted");
        Expect(m.instances[0].holoStyle == BackdropHoloStyle::HoloRing,
               "holoStyle defaults to HoloRing when omitted");
        Expect(m.instances[0].stargateStyle == BackdropStargateStyle::BlackHole,
               "stargateStyle defaults to BlackHole when omitted");

        // Explicit foliageSurface / inkPeakSurface / cloudVeilSurface / stargateSurface / hologramSurface parsing
        {
            const char* channelJson = R"({
                "assets": { "a": "models/a.glb" },
                "instances": [
                    { "asset": "a", "foliageSurface": true, "castShadow": true },
                    { "asset": "a", "inkPeakSurface": true, "castShadow": false },
                    { "asset": "a", "cloudVeilSurface": true, "castShadow": false },
                    { "asset": "a", "cloudVeilSurface": true, "veilStyle": "cloud", "castShadow": false },
                    { "asset": "a", "cloudVeilSurface": true, "veilStyle": "aurora", "castShadow": false },
                    { "asset": "a", "stargateSurface": true, "castShadow": false },
                    { "asset": "a", "stargateSurface": true, "stargateStyle": "lonetrail_galaxy", "castShadow": false },
                    { "asset": "a", "hologramSurface": true, "castShadow": false },
                    { "asset": "a", "hologramSurface": true, "holoStyle": "holo_ring", "castShadow": false },
                    { "asset": "a", "hologramSurface": true, "holoStyle": "glass_curtain", "castShadow": false }
                ]
            })";
            BackdropManifest cm;
            std::string cmErr;
            Expect(ParseBackdropManifestJson(channelJson, cm, &cmErr), "surface channel manifest parses");
            Expect(cm.instances.size() == 10U &&
                   cm.instances[0].foliageSurface && !cm.instances[0].inkPeakSurface &&
                   !cm.instances[0].cloudVeilSurface && !cm.instances[0].stargateSurface &&
                   !cm.instances[0].hologramSurface &&
                   !cm.instances[1].foliageSurface && cm.instances[1].inkPeakSurface &&
                   !cm.instances[1].cloudVeilSurface && !cm.instances[1].stargateSurface &&
                   !cm.instances[2].foliageSurface && !cm.instances[2].inkPeakSurface &&
                   cm.instances[2].cloudVeilSurface && !cm.instances[2].stargateSurface &&
                   cm.instances[2].veilStyle == BackdropVeilStyle::Cloud &&
                   cm.instances[3].cloudVeilSurface && cm.instances[3].veilStyle == BackdropVeilStyle::Cloud &&
                   cm.instances[4].cloudVeilSurface && cm.instances[4].veilStyle == BackdropVeilStyle::Aurora &&
                   cm.instances[5].stargateSurface && cm.instances[5].stargateStyle == BackdropStargateStyle::BlackHole &&
                   !cm.instances[5].waterSurface && !cm.instances[5].foliageSurface &&
                   cm.instances[6].stargateSurface && cm.instances[6].stargateStyle == BackdropStargateStyle::LonetrailGalaxy &&
                   cm.instances[7].hologramSurface && cm.instances[7].holoStyle == BackdropHoloStyle::HoloRing &&
                   cm.instances[8].hologramSurface && cm.instances[8].holoStyle == BackdropHoloStyle::HoloRing &&
                   cm.instances[9].hologramSurface && cm.instances[9].holoStyle == BackdropHoloStyle::GlassCurtain,
                   "foliageSurface / inkPeakSurface / cloudVeilSurface / stargateSurface / stargateStyle / hologramSurface / holoStyle parse cleanly");
        }

        // Explicit waterSurface boolean and waterStyle enum parsing (ocean default, terrace_mirror, frozen_ice)
        {
            const char* waterJson = R"({
                "assets": { "sea": "models/backdrops/iberia/dark_sea_expanse.glb" },
                "instances": [
                    { "asset": "sea", "waterSurface": true, "castShadow": false },
                    { "asset": "sea", "waterSurface": false, "waterStyle": "ocean" },
                    { "asset": "sea", "waterSurface": true, "waterStyle": "terrace_mirror", "castShadow": false },
                    { "asset": "sea", "waterSurface": true, "waterStyle": "frozen_ice", "castShadow": false }
                ]
            })";
            BackdropManifest wm;
            std::string wmErr;
            Expect(ParseBackdropManifestJson(waterJson, wm, &wmErr), "waterSurface/waterStyle manifest parses");
            Expect(wm.instances.size() == 4U && wm.instances[0].waterSurface && !wm.instances[1].waterSurface &&
                   wm.instances[2].waterSurface && wm.instances[3].waterSurface,
                   "waterSurface parses explicit true and false");
            Expect(wm.instances[0].waterStyle == BackdropWaterStyle::Ocean &&
                   wm.instances[1].waterStyle == BackdropWaterStyle::Ocean &&
                   wm.instances[2].waterStyle == BackdropWaterStyle::TerraceMirror &&
                   wm.instances[3].waterStyle == BackdropWaterStyle::FrozenIce,
                   "waterStyle defaults to Ocean and parses explicit ocean / terrace_mirror / frozen_ice");
        }
        Expect(m.areaLights.size() == 1U && m.areaLights[0].twoSided && m.areaLights[0].priority == 7,
               "areaLight parsed");
        Expect(m.spotLights.size() == 1U && Near(glm::length(m.spotLights[0].direction), 1.0F),
               "spotLight direction normalized");
        Expect(m.spotLights[0].outerConeDegrees >= m.spotLights[0].innerConeDegrees,
               "spotLight outer cone clamped >= inner cone");
        Expect(m.spotLights[0].sweepMode == BackdropSpotSweepMode::Sway &&
               Near(m.spotLights[0].sweepSpeed, 1.0F) && Near(m.spotLights[0].sweepPhase, 0.0F),
               "spotLight sweep fields default to sway / 1.0 / 0.0 when omitted");
        Expect(m.pointLights.size() == 1U && m.pointLights[0].anchor == BackdropAnchor::BoardSouth,
               "pointLight parsed");

        // Explicit spotLight sweepMode / sweepSpeed / sweepPhase parsing
        {
            const char* sweepJson = R"({
                "spotLights": [
                    {
                        "id": "lh_rot",
                        "direction": [0.6, -0.35, 0.72],
                        "sweepMode": "rotate360",
                        "sweepSpeed": 1.25,
                        "sweepPhase": 1.570796,
                        "emitterOffset": 1.5
                    },
                    {
                        "id": "lh_static",
                        "direction": [0.0, -1.0, 0.5],
                        "sweepMode": "static",
                        "sweepSpeed": 0.5,
                        "sweepPhase": 0.25
                    }
                ]
            })";
            BackdropManifest sm;
            std::string smErr;
            Expect(ParseBackdropManifestJson(sweepJson, sm, &smErr), "explicit spotLight sweep fields parse");
            Expect(sm.spotLights.size() == 2U, "two sweep-mode spotlights parsed");
            Expect(sm.spotLights[0].sweepMode == BackdropSpotSweepMode::Rotate360 &&
                   Near(sm.spotLights[0].sweepSpeed, 1.25F) && Near(sm.spotLights[0].sweepPhase, 1.570796F) &&
                   Near(sm.spotLights[0].emitterOffset, 1.5F),
                   "rotate360 spotLight sweepSpeed, sweepPhase, and emitterOffset parsed");
            Expect(sm.spotLights[1].sweepMode == BackdropSpotSweepMode::Static &&
                   Near(sm.spotLights[1].sweepSpeed, 0.5F) && Near(sm.spotLights[1].sweepPhase, 0.25F) &&
                   Near(sm.spotLights[1].emitterOffset, 0.0F),
                   "static spotLight sweepMode and default emitterOffset parsed");
        }

        // 10x9 board matching custom_stage_3.json: X in [-5, 5], Z in [-4.5, 4.5]
        MapGrid grid(10, 9, 1.0F);
        Expect(NearVec3(ResolveBackdropAnchorOrigin(grid, BackdropAnchor::BoardCenter), {0.0F, 0.0F, 0.0F}),
               "board_center origin matches 10x9 center");
        Expect(NearVec3(ResolveBackdropAnchorOrigin(grid, BackdropAnchor::BoardNorth), {0.0F, 0.0F, -4.5F}),
               "board_north origin matches 10x9 -Z edge");
        Expect(NearVec3(ResolveBackdropAnchorOrigin(grid, BackdropAnchor::BoardSouth), {0.0F, 0.0F, 4.5F}),
               "board_south origin matches 10x9 +Z edge");
        Expect(NearVec3(ResolveBackdropAnchorOrigin(grid, BackdropAnchor::BoardWest), {-5.0F, 0.0F, 0.0F}),
               "board_west origin matches 10x9 -X edge");
        Expect(NearVec3(ResolveBackdropAnchorOrigin(grid, BackdropAnchor::BoardEast), {5.0F, 0.0F, 0.0F}),
               "board_east origin matches 10x9 +X edge");

        const glm::mat4 model = BuildBackdropModelMatrix(grid, m.instances[0]);
        const glm::vec3 origin = glm::vec3(model * glm::vec4{0.0F, 0.0F, 0.0F, 1.0F});
        const glm::vec3 top = glm::vec3(model * glm::vec4{0.0F, 1.0F, 0.0F, 1.0F});
        Expect(NearVec3(origin, {-2.0F, -0.25F, -7.5F}), "board_north offset resolves accurately");
        Expect(NearVec3(top, {-2.0F, 1.75F, -7.5F}), "non-uniform Y scale applies accurately");

        // Deterministic pulse evaluation (pause invariance)
        for (const auto mode : {BackdropPulseMode::None, BackdropPulseMode::Breathe,
                                BackdropPulseMode::NeonFlicker, BackdropPulseMode::BeaconStrobe,
                                BackdropPulseMode::Marquee}) {
            const float a = EvaluateBackdropPulse(mode, 12.345F, 0.75F);
            const float b = EvaluateBackdropPulse(mode, 12.345F, 0.75F);
            Expect(std::isfinite(a) && a > 0.0F && a == b, "pulse mode is finite, positive, and pause-invariant");
        }

        // Deterministic spotlight sweep evaluation (unit length, pause invariance, and smooth motion)
        const glm::vec3 baseDir = glm::normalize(glm::vec3{0.42F, -0.68F, 0.60F});
        const glm::vec3 sweepA = EvaluateBackdropSpotDirection(baseDir, 4.25F, 0);
        const glm::vec3 sweepB = EvaluateBackdropSpotDirection(baseDir, 4.25F, 0);
        const glm::vec3 sweepLater = EvaluateBackdropSpotDirection(baseDir, 7.50F, 0);
        Expect(Near(glm::length(sweepA), 1.0F, 1e-3F) && sweepA.y < -0.15F,
               "spotlight sweep stays normalized and downward-aimed");
        Expect(sweepA.x == sweepB.x && sweepA.y == sweepB.y && sweepA.z == sweepB.z,
               "spotlight sweep is bit-identical when animationTime is paused");
        Expect(glm::length(sweepLater - sweepA) > 0.05F,
               "spotlight sweep visibly sweeps as animationTime advances");

        // Backward-compatible default Sway matches explicit (Sway, 1.0, 0.0) bit-for-bit
        const glm::vec3 sweepExplicit = EvaluateBackdropSpotDirection(
            baseDir, 4.25F, 0, BackdropSpotSweepMode::Sway, 1.0F, 0.0F);
        Expect(sweepA.x == sweepExplicit.x && sweepA.y == sweepExplicit.y && sweepA.z == sweepExplicit.z,
               "explicit default Sway matches legacy 3-arg EvaluateBackdropSpotDirection bit-for-bit");

        // Static mode keeps base direction unchanged across animationTime
        const glm::vec3 staticA = EvaluateBackdropSpotDirection(
            baseDir, 0.0F, 0, BackdropSpotSweepMode::Static, 2.0F, 1.0F);
        const glm::vec3 staticB = EvaluateBackdropSpotDirection(
            baseDir, 19.5F, 0, BackdropSpotSweepMode::Static, 2.0F, 1.0F);
        Expect(NearVec3(staticA, baseDir) && staticA.x == staticB.x && staticA.y == staticB.y && staticA.z == staticB.z,
               "static spotlight mode remains fixed across animationTime");

        // Rotate360 mode preserves pitch, rotates 360 around Y, obeys phase/speed, and is pause-invariant
        const glm::vec3 lhBase = glm::normalize(glm::vec3{0.58F, -0.34F, 0.74F});
        const glm::vec3 rot0 = EvaluateBackdropSpotDirection(
            lhBase, 0.0F, 0, BackdropSpotSweepMode::Rotate360, 1.0F, 0.0F);
        const glm::vec3 rotPausedA = EvaluateBackdropSpotDirection(
            lhBase, 6.4F, 0, BackdropSpotSweepMode::Rotate360, 0.85F, 0.3F);
        const glm::vec3 rotPausedB = EvaluateBackdropSpotDirection(
            lhBase, 6.4F, 0, BackdropSpotSweepMode::Rotate360, 0.85F, 0.3F);
        const glm::vec3 rotOpposite = EvaluateBackdropSpotDirection(
            lhBase, 0.0F, 0, BackdropSpotSweepMode::Rotate360, 1.0F, 3.14159265F);
        const float fullRevSeconds = (2.0F * 3.14159265F) / 0.38F;
        const glm::vec3 rotFull = EvaluateBackdropSpotDirection(
            lhBase, fullRevSeconds, 0, BackdropSpotSweepMode::Rotate360, 1.0F, 0.0F);
        Expect(NearVec3(rot0, lhBase, 1e-4F), "rotate360 at t=0 phase=0 matches base direction");
        Expect(Near(glm::length(rotPausedA), 1.0F, 1e-4F) && Near(rotPausedA.y, lhBase.y, 1e-4F),
               "rotate360 preserves unit length and original pitch angle");
        Expect(rotPausedA.x == rotPausedB.x && rotPausedA.y == rotPausedB.y && rotPausedA.z == rotPausedB.z,
               "rotate360 is bit-identical when animationTime is paused");
        Expect(NearVec3(rotOpposite, {-lhBase.x, lhBase.y, -lhBase.z}, 1e-3F),
               "rotate360 with pi phase points in exact opposite horizontal direction");
        Expect(NearVec3(rotFull, lhBase, 1e-3F),
               "rotate360 completes full 360-degree revolution around Y");
    }

    // 5) Validate live Lungmen manifest (assets/backdrops/neon_rain_night.json) and all 12 GLB assets
    BackdropManifest lungmen;
    bool found = false;
    std::string loadErr;
    const std::filesystem::path lungmenPath = BackdropManifestPath(assetDir, AtmospherePreset::NeonRainNight);
    if (!LoadBackdropManifestFile(lungmenPath, lungmen, &found, &loadErr)) {
        std::cerr << "FAIL: could not load " << lungmenPath.u8string() << ": " << loadErr << '\n';
        return 1;
    }
    Expect(found, "neon_rain_night.json exists");
    Expect(lungmen.assets.size() >= 10U, "Lungmen manifest defines >= 10 modular assets");
    Expect(lungmen.instances.size() >= 80U, "Lungmen manifest populates near/mid/far rings");
    Expect(lungmen.areaLights.size() >= 8U, "Lungmen manifest pre-reserves >= 8 LTC areaLights");
    Expect(lungmen.spotLights.size() >= 2U, "Lungmen manifest pre-reserves >= 2 spotLights");
    Expect(lungmen.pointLights.size() >= 4U, "Lungmen manifest pre-reserves >= 4 pointLights");

    std::vector<glm::vec3> assetMin(lungmen.assets.size());
    std::vector<glm::vec3> assetMax(lungmen.assets.size());
    std::size_t totalVerts = 0;
    std::size_t totalImages = 0;

    for (std::size_t i = 0; i < lungmen.assets.size(); ++i) {
        const auto& entry = lungmen.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load backdrop asset " << entry.id << " (" << glbPath.u8string()
                      << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        assetMin[i] = model.BoundsMin();
        assetMax[i] = model.BoundsMax();
        totalVerts += model.Vertices().size();
        totalImages += model.Images().size();

        Expect(!model.Vertices().empty() && !model.Indices().empty(), "backdrop GLB has mesh geometry");
        Expect(model.Parts().size() >= 3U, "backdrop GLB has >= 3 PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "backdrop GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "backdrop GLB has positive height");
        Expect(HasValidTangents(model), "backdrop GLB has valid orthogonal tangents");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : model.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "backdrop GLB normals are finite unit vectors");
        Expect(uvsOk, "backdrop GLB UVs are finite");

        bool partsHavePbr = true;
        bool all256 = true;
        bool baseOpaque = true;
        for (const auto& part : model.Parts()) {
            const int bc = part.textures[BaseColor].image;
            const int nm = part.textures[NormalMap].image;
            const int mr = part.textures[MetallicRoughness].image;
            if (bc < 0 || nm < 0 || mr < 0) {
                partsHavePbr = false;
                continue;
            }
            for (const int imgIdx : {bc, nm, mr, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                const auto decoded = DecodeMaterialImage(
                    model.Images()[static_cast<std::size_t>(imgIdx)], glbPath.parent_path());
                if (!decoded || decoded.width != 256 || decoded.height != 256) {
                    all256 = false;
                } else if (imgIdx == bc) {
                    for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                        if (decoded.rgba[px] != 255U) {
                            baseOpaque = false;
                            break;
                        }
                    }
                }
            }
        }
        Expect(partsHavePbr, "every backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(all256, "all backdrop embedded PBR PNGs are strictly 256x256");
        Expect(baseOpaque, "all backdrop BaseColor textures are strictly opaque");
    }

    // 6) Verify Lungmen layout invariants on 10x9 board (South foreground non-occlusion & shadow tiering)
    MapGrid stage3Grid(10, 9, 1.0F);
    int shadowCasters = 0;
    int farSkyscrapers = 0;
    bool farShadowFree = true;
    bool southClear = true;

    for (const auto& inst : lungmen.instances) {
        if (inst.castShadow) {
            ++shadowCasters;
        }
        if (inst.asset == "sky_helipad" || inst.asset == "sky_spire") {
            ++farSkyscrapers;
            if (inst.castShadow) {
                farShadowFree = false;
            }
        }
        if (inst.assetIndex >= 0 && static_cast<std::size_t>(inst.assetIndex) < assetMin.size()) {
            const glm::mat4 m = BuildBackdropModelMatrix(stage3Grid, inst);
            const glm::vec3 bMin = assetMin[static_cast<std::size_t>(inst.assetIndex)];
            const glm::vec3 bMax = assetMax[static_cast<std::size_t>(inst.assetIndex)];
            glm::vec3 wMin{1e9F};
            glm::vec3 wMax{-1e9F};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner{
                    (c & 1) ? bMax.x : bMin.x,
                    (c & 2) ? bMax.y : bMin.y,
                    (c & 4) ? bMax.z : bMin.z,
                };
                const glm::vec3 wp = glm::vec3(m * glm::vec4{corner, 1.0F});
                wMin = glm::min(wMin, wp);
                wMax = glm::max(wMax, wp);
            }
            // Any instance placed on the South foreground (+Z > board edge, overlapping camera sightline)
            // must keep its top strictly at or below board ground height (Y <= 0.0).
            if (inst.anchor == BackdropAnchor::BoardSouth && wMax.y > 0.0F) {
                southClear = false;
            }
        }
    }
    Expect(shadowCasters >= 15 && shadowCasters <= 60, "near/mid shadow caster count is well-tiered");
    Expect(farSkyscrapers >= 40, "far skyline has >= 40 skyscraper instances");
    Expect(farShadowFree, "distant skyscrapers skip shadow casting (castShadow == false)");
    Expect(southClear, "South (+Z) foreground instances never rise above board ground height");

    // Verify every LTC areaLight emits inward toward the 10x9 board center (0, 0, 0).
    bool allAreaLightsFaceBoard = true;
    for (const auto& al : lungmen.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage3Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            allAreaLightsFaceBoard = false;
        }
    }
    Expect(allAreaLightsFaceBoard, "all one-sided Lungmen LTC areaLights face inward toward the board");
    bool lungmenSpotsDefaultSweep = true;
    for (const auto& sl : lungmen.spotLights) {
        if (sl.sweepMode != BackdropSpotSweepMode::Sway ||
            !Near(sl.sweepSpeed, 1.0F) || !Near(sl.sweepPhase, 0.0F) || !Near(sl.emitterOffset, 0.0F)) {
            lungmenSpotsDefaultSweep = false;
        }
    }
    Expect(lungmenSpotsDefaultSweep, "Lungmen spotlights retain default Sway / 1.0 / 0.0 (zero regression)");

    bool lungmenWaterSurfaceNone = true;
    for (const auto& inst : lungmen.instances) {
        if (inst.waterSurface) {
            lungmenWaterSurfaceNone = false;
        }
    }
    Expect(lungmenWaterSurfaceNone, "Lungmen instances default waterSurface == false (backward compatible)");

    // 7) Validate live Iberia manifest (assets/backdrops/tidal_dam.json) and all 12 GLB assets
    BackdropManifest iberia;
    bool iberiaFound = false;
    std::string iberiaErr;
    const std::filesystem::path iberiaPath = BackdropManifestPath(assetDir, AtmospherePreset::TidalDam);
    if (!LoadBackdropManifestFile(iberiaPath, iberia, &iberiaFound, &iberiaErr)) {
        std::cerr << "FAIL: could not load " << iberiaPath.u8string() << ": " << iberiaErr << '\n';
        return 1;
    }
    Expect(iberiaFound, "tidal_dam.json exists");
    Expect(iberia.preset == "tidal_dam", "tidal_dam manifest preset matches key");
    Expect(iberia.assets.size() >= 10U, "Iberia manifest defines >= 10 modular assets");
    Expect(iberia.instances.size() >= 100U, "Iberia manifest populates near/mid/far rings");
    Expect(iberia.areaLights.size() >= 4U, "Iberia manifest defines >= 4 LTC areaLights");
    Expect(iberia.spotLights.size() >= 1U, "Iberia manifest defines >= 1 rotating lighthouse spotLight");
    Expect(iberia.pointLights.size() >= 6U, "Iberia manifest defines >= 6 coastal pointLights");

    std::vector<glm::vec3> iberiaAssetMin(iberia.assets.size());
    std::vector<glm::vec3> iberiaAssetMax(iberia.assets.size());
    std::size_t iberiaTotalVerts = 0;
    std::size_t iberiaTotalImages = 0;

    for (std::size_t i = 0; i < iberia.assets.size(); ++i) {
        const auto& entry = iberia.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load Iberia backdrop asset " << entry.id << " (" << glbPath.u8string()
                      << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        iberiaAssetMin[i] = model.BoundsMin();
        iberiaAssetMax[i] = model.BoundsMax();
        iberiaTotalVerts += model.Vertices().size();
        iberiaTotalImages += model.Images().size();

        Expect(!model.Vertices().empty() && !model.Indices().empty(), "Iberia GLB has mesh geometry");
        Expect(model.Parts().size() >= 3U, "Iberia GLB has >= 3 PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "Iberia GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "Iberia GLB has positive height");
        Expect(HasValidTangents(model), "Iberia GLB has valid orthogonal tangents");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : model.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "Iberia GLB normals are finite unit vectors");
        Expect(uvsOk, "Iberia GLB UVs are finite");

        bool partsHavePbr = true;
        bool all256 = true;
        bool baseOpaque = true;
        for (const auto& part : model.Parts()) {
            const int bc = part.textures[BaseColor].image;
            const int nm = part.textures[NormalMap].image;
            const int mr = part.textures[MetallicRoughness].image;
            if (bc < 0 || nm < 0 || mr < 0) {
                partsHavePbr = false;
                continue;
            }
            for (const int imgIdx : {bc, nm, mr, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                const auto decoded = DecodeMaterialImage(
                    model.Images()[static_cast<std::size_t>(imgIdx)], glbPath.parent_path());
                if (!decoded || decoded.width != 256 || decoded.height != 256) {
                    all256 = false;
                } else if (imgIdx == bc) {
                    for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                        if (decoded.rgba[px] != 255U) {
                            baseOpaque = false;
                            break;
                        }
                    }
                }
            }
        }
        Expect(partsHavePbr, "every Iberia backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(all256, "all Iberia backdrop embedded PBR PNGs are strictly 256x256");
        Expect(baseOpaque, "all Iberia backdrop BaseColor textures are strictly opaque");

        if (entry.id == "dark_sea") {
            const auto& surfacePart = model.Parts()[0];
            float surfMinX = 1e9F, surfMaxX = -1e9F;
            float surfMinY = 1e9F, surfMaxY = -1e9F;
            float surfMinZ = 1e9F, surfMaxZ = -1e9F;
            for (std::size_t idx = surfacePart.firstIndex;
                 idx < surfacePart.firstIndex + surfacePart.indexCount; ++idx) {
                const auto& v = model.Vertices()[model.Indices()[idx]];
                surfMinX = std::min(surfMinX, v.position.x);
                surfMaxX = std::max(surfMaxX, v.position.x);
                surfMinY = std::min(surfMinY, v.position.y);
                surfMaxY = std::max(surfMaxY, v.position.y);
                surfMinZ = std::min(surfMinZ, v.position.z);
                surfMaxZ = std::max(surfMaxZ, v.position.z);
            }
            Expect(Near(surfMinX, -16.0F) && Near(surfMaxX, 16.0F) &&
                   Near(surfMinZ, -16.0F) && Near(surfMaxZ, 16.0F),
                   "dark_sea Part 0 spans exact [-16, +16] 32x32 seamless footprint");
            Expect(std::abs(surfMaxY - surfMinY) < 1.0e-5F,
                   "dark_sea Part 0 is strictly flat (no baked static wave height)");
            Expect(surfacePart.indexCount >= 40U * 40U * 6U,
                   "dark_sea Part 0 is uniformly high-subdivided (>= 40x40 quads)");
        }
    }

    // 8) Verify Iberia layout invariants on 13x8 board (custom_stage_2.json)
    MapGrid stage2Grid(13, 8, 1.0F);
    int iberiaShadowCasters = 0;
    int iberiaFarSilhouettes = 0;
    bool iberiaFarShadowFree = true;
    bool iberiaSouthClear = true;
    bool iberiaSeaBelowSwe = true;
    int iberiaWaterSurfaceCount = 0;
    bool iberiaWaterSurfaceConsistent = true;

    for (const auto& inst : iberia.instances) {
        if (inst.asset == "dark_sea") {
            if (inst.waterSurface && !inst.castShadow && inst.waterStyle == BackdropWaterStyle::Ocean) {
                ++iberiaWaterSurfaceCount;
            } else {
                iberiaWaterSurfaceConsistent = false;
            }
        } else if (inst.waterSurface || inst.waterStyle != BackdropWaterStyle::Ocean) {
            iberiaWaterSurfaceConsistent = false;
        }
        if (inst.castShadow) {
            ++iberiaShadowCasters;
        }
        const bool isFar = (inst.asset == "dark_sea" || inst.asset == "sea_arch" ||
                            inst.asset == "sea_stack" || inst.asset == "ruined_lighthouse");
        if (isFar) {
            if (inst.asset != "dark_sea") {
                ++iberiaFarSilhouettes;
            }
            if (inst.castShadow) {
                iberiaFarShadowFree = false;
            }
        }
        if (inst.assetIndex >= 0 && static_cast<std::size_t>(inst.assetIndex) < iberiaAssetMin.size()) {
            const glm::mat4 m = BuildBackdropModelMatrix(stage2Grid, inst);
            const glm::vec3 bMin = iberiaAssetMin[static_cast<std::size_t>(inst.assetIndex)];
            const glm::vec3 bMax = iberiaAssetMax[static_cast<std::size_t>(inst.assetIndex)];
            glm::vec3 wMin{1e9F};
            glm::vec3 wMax{-1e9F};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner{
                    (c & 1) ? bMax.x : bMin.x,
                    (c & 2) ? bMax.y : bMin.y,
                    (c & 4) ? bMax.z : bMin.z,
                };
                const glm::vec3 wp = glm::vec3(m * glm::vec4{corner, 1.0F});
                wMin = glm::min(wMin, wp);
                wMax = glm::max(wMax, wp);
            }
            if (inst.anchor == BackdropAnchor::BoardSouth && wMax.y > 0.0F) {
                iberiaSouthClear = false;
            }
            // Outer sea expanse must stay strictly below board terrain bottom (-0.39) & SWE tidewater
            if (inst.asset == "dark_sea" && wMax.y > -0.40F) {
                iberiaSeaBelowSwe = false;
            }
        }
    }
    Expect(iberiaShadowCasters >= 15 && iberiaShadowCasters <= 60,
           "Iberia near/mid shadow caster count is well-tiered");
    Expect(iberiaFarSilhouettes >= 30, "Iberia far coastline has >= 30 sea-arch/stack/ruin silhouettes");
    Expect(iberiaFarShadowFree, "Iberia far ocean & coastal silhouettes skip shadow casting");
    Expect(iberiaSouthClear, "Iberia South (+Z) foreground instances never rise above board ground height");
    Expect(iberiaSeaBelowSwe, "Iberia dark_sea expanse stays strictly below board terrain and SWE water");
    Expect(iberiaWaterSurfaceCount == 25 && iberiaWaterSurfaceConsistent,
           "all 25 Iberia dark_sea instances have waterSurface == true and castShadow == false");

    int rotatingLighthouseSpots = 0;
    for (const auto& sl : iberia.spotLights) {
        if (sl.sweepMode == BackdropSpotSweepMode::Rotate360 && sl.castShadow && sl.sweepSpeed > 0.0F) {
            ++rotatingLighthouseSpots;
        }
    }
    Expect(rotatingLighthouseSpots >= 1, "Iberia tidal_dam defines >= 1 shadow-casting rotate360 lighthouse beam");

    bool iberiaAreaLightsFaceBoard = true;
    for (const auto& al : iberia.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage2Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            iberiaAreaLightsFaceBoard = false;
        }
    }
    Expect(iberiaAreaLightsFaceBoard, "all one-sided Iberia LTC areaLights face inward toward the board");

    // 9) Validate live Yan Taoyuan manifest (assets/backdrops/dusk_ruins.json) and all 18 GLB assets
    BackdropManifest yan;
    bool yanFound = false;
    std::string yanErr;
    const std::filesystem::path yanPath = BackdropManifestPath(assetDir, AtmospherePreset::DuskRuins);
    if (!LoadBackdropManifestFile(yanPath, yan, &yanFound, &yanErr)) {
        std::cerr << "FAIL: could not load " << yanPath.u8string() << ": " << yanErr << '\n';
        return 1;
    }
    Expect(yanFound, "dusk_ruins.json exists");
    Expect(yan.preset == "dusk_ruins", "dusk_ruins manifest preset matches key");
    Expect(yan.assets.size() >= 15U, "Yan Taoyuan manifest defines >= 15 modular assets");
    Expect(yan.instances.size() >= 65U, "Yan Taoyuan manifest populates minimalist manor + far ink scroll");
    Expect(yan.areaLights.size() >= 4U && yan.areaLights.size() <= 8U,
           "Yan Taoyuan manifest defines 4..8 restrained warm LTC areaLights");
    Expect(yan.spotLights.size() >= 1U && yan.spotLights.size() <= 2U,
           "Yan Taoyuan manifest defines 1..2 restrained architectural spotLights");
    Expect(yan.pointLights.size() >= 6U, "Yan Taoyuan manifest defines >= 6 warm garden lantern pointLights");

    std::vector<glm::vec3> yanAssetMin(yan.assets.size());
    std::vector<glm::vec3> yanAssetMax(yan.assets.size());
    std::size_t yanTotalVerts = 0;
    std::size_t yanTotalImages = 0;
    int yanFoliage512Assets = 0;

    for (std::size_t i = 0; i < yan.assets.size(); ++i) {
        const auto& entry = yan.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load Yan Taoyuan backdrop asset " << entry.id << " ("
                      << glbPath.u8string() << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        yanAssetMin[i] = model.BoundsMin();
        yanAssetMax[i] = model.BoundsMax();
        yanTotalVerts += model.Vertices().size();
        yanTotalImages += model.Images().size();

        Expect(!model.Vertices().empty() && !model.Indices().empty(), "Yan Taoyuan GLB has mesh geometry");
        Expect(model.Parts().size() >= 3U, "Yan Taoyuan GLB has >= 3 PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "Yan Taoyuan GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "Yan Taoyuan GLB has positive height");
        Expect(HasValidTangents(model), "Yan Taoyuan GLB has valid orthogonal tangents");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : model.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "Yan Taoyuan GLB normals are finite unit vectors");
        Expect(uvsOk, "Yan Taoyuan GLB UVs are finite");

        const bool isMapleAsset = (entry.id.rfind("maple_", 0) == 0 && entry.id != "maple_pond");
        bool partsHavePbr = true;
        bool texSizesOk = true;
        bool baseAlphaOk = true;
        bool found512MaskedCanopy = false;
        for (const auto& part : model.Parts()) {
            const int bc = part.textures[BaseColor].image;
            const int nm = part.textures[NormalMap].image;
            const int mr = part.textures[MetallicRoughness].image;
            if (bc < 0 || nm < 0 || mr < 0) {
                partsHavePbr = false;
                continue;
            }
            const bool isLeafPart = isMapleAsset && (part.factors.alphaCutoff > 0.0F);
            const int expectedDim = isLeafPart ? 512 : 256;
            for (const int imgIdx : {bc, nm, mr, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                const auto decoded = DecodeMaterialImage(
                    model.Images()[static_cast<std::size_t>(imgIdx)], glbPath.parent_path());
                if (!decoded || decoded.width != expectedDim || decoded.height != expectedDim) {
                    texSizesOk = false;
                } else if (imgIdx == bc) {
                    if (isLeafPart) {
                        bool hasTransparent = false;
                        bool hasOpaque = false;
                        for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                            if (decoded.rgba[px] < 20U) hasTransparent = true;
                            if (decoded.rgba[px] > 240U) hasOpaque = true;
                        }
                        if (hasTransparent && hasOpaque) {
                            found512MaskedCanopy = true;
                        } else {
                            baseAlphaOk = false;
                        }
                    } else {
                        for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                            if (decoded.rgba[px] != 255U) {
                                baseAlphaOk = false;
                                break;
                            }
                        }
                    }
                }
            }
        }
        Expect(partsHavePbr, "every Yan Taoyuan backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(texSizesOk, "Yan Taoyuan architectural PNGs are 256x256 and maple leaf canopies are 512x512");
        Expect(baseAlphaOk, "Yan Taoyuan opaque textures are alpha=255 and maple canopies have crisp alpha cutout");
        if (isMapleAsset) {
            Expect(found512MaskedCanopy, "each red maple GLB embeds a 512x512 alpha-masked leaf canopy texture");
            if (found512MaskedCanopy) {
                ++yanFoliage512Assets;
            }
        }

        if (entry.id == "maple_pond") {
            const auto& surfacePart = model.Parts()[0];
            float surfMinY = 1e9F, surfMaxY = -1e9F;
            for (std::size_t idx = surfacePart.firstIndex;
                 idx < surfacePart.firstIndex + surfacePart.indexCount; ++idx) {
                const auto& v = model.Vertices()[model.Indices()[idx]];
                surfMinY = std::min(surfMinY, v.position.y);
                surfMaxY = std::max(surfMaxY, v.position.y);
            }
            Expect(std::abs(surfMaxY - surfMinY) < 1.0e-5F,
                   "maple_pond Part 0 is strictly flat (no baked static wave height)");
            Expect(surfacePart.indexCount >= 24U * 10U * 6U,
                   "maple_pond Part 0 is uniformly subdivided (>= 24x10 quads)");
        }
    }
    Expect(yanFoliage512Assets == 3, "Yan Taoyuan defines 3 distinct 512x512 red maple tree poses");

    // 10) Verify Yan Taoyuan layout invariants on 13x8 board (custom_stage.json)
    MapGrid stage1Grid(13, 8, 1.0F);
    int yanShadowCasters = 0;
    int yanMapleCount = 0;
    int yanFarPeaks = 0;
    int yanCloudVeils = 0;
    int yanTerraceMirrorCount = 0;
    bool yanFarShadowFree = true;
    bool yanSouthClear = true;
    bool yanChannelConsistency = true;
    bool yanPortalsAndSpawnsClear = true;

    // Perimeter portals & spawns of custom_stage.json that must never be blocked above ground:
    const std::vector<TileCoord> protectedEdgeCells = {
        {2, 0}, {3, 0}, {11, 0},
        {2, 7}, {3, 7},
        {0, 1}, {0, 6},
        {12, 1}, {12, 3}, {12, 4}, {12, 6},
    };

    for (const auto& inst : yan.instances) {
        const bool isPond = (inst.asset == "maple_pond");
        const bool isMaple = (inst.asset == "maple_hero" || inst.asset == "maple_leaning" || inst.asset == "maple_weeping");
        const bool isPeak = (inst.asset == "feibai_peak_spire" || inst.asset == "feibai_peak_ridge" ||
                             inst.asset == "feibai_peak_fold");
        const bool isCloud = (inst.asset == "cloud_veil");

        if (isPond) {
            if (inst.waterSurface && !inst.castShadow && inst.waterStyle == BackdropWaterStyle::TerraceMirror) {
                ++yanTerraceMirrorCount;
            } else {
                yanChannelConsistency = false;
            }
        } else if (inst.waterSurface || inst.waterStyle != BackdropWaterStyle::Ocean) {
            yanChannelConsistency = false;
        }

        if (isMaple) {
            if (inst.foliageSurface && !inst.inkPeakSurface && !inst.cloudVeilSurface) {
                ++yanMapleCount;
            } else {
                yanChannelConsistency = false;
            }
        } else if (inst.foliageSurface) {
            yanChannelConsistency = false;
        }

        if (isPeak) {
            if (inst.inkPeakSurface && !inst.foliageSurface && !inst.cloudVeilSurface) {
                ++yanFarPeaks;
            } else {
                yanChannelConsistency = false;
            }
            if (inst.castShadow) {
                yanFarShadowFree = false;
            }
        } else if (inst.inkPeakSurface) {
            yanChannelConsistency = false;
        }

        if (isCloud) {
            if (inst.cloudVeilSurface && inst.veilStyle == BackdropVeilStyle::Cloud &&
                !inst.foliageSurface && !inst.inkPeakSurface) {
                ++yanCloudVeils;
            } else {
                yanChannelConsistency = false;
            }
            if (inst.castShadow) {
                yanFarShadowFree = false;
            }
        } else if (inst.cloudVeilSurface || inst.veilStyle != BackdropVeilStyle::Cloud) {
            yanChannelConsistency = false;
        }

        if (inst.castShadow) {
            ++yanShadowCasters;
        }
        if (inst.assetIndex >= 0 && static_cast<std::size_t>(inst.assetIndex) < yanAssetMin.size()) {
            const glm::mat4 m = BuildBackdropModelMatrix(stage1Grid, inst);
            const glm::vec3 bMin = yanAssetMin[static_cast<std::size_t>(inst.assetIndex)];
            const glm::vec3 bMax = yanAssetMax[static_cast<std::size_t>(inst.assetIndex)];
            glm::vec3 wMin{1e9F};
            glm::vec3 wMax{-1e9F};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner{
                    (c & 1) ? bMax.x : bMin.x,
                    (c & 2) ? bMax.y : bMin.y,
                    (c & 4) ? bMax.z : bMin.z,
                };
                const glm::vec3 wp = glm::vec3(m * glm::vec4{corner, 1.0F});
                wMin = glm::min(wMin, wp);
                wMax = glm::max(wMax, wp);
            }
            if (inst.anchor == BackdropAnchor::BoardSouth && wMax.y > 0.0F) {
                yanSouthClear = false;
            }
            if (wMax.y > 0.05F) {
                for (const TileCoord cell : protectedEdgeCells) {
                    const glm::vec3 cc = stage1Grid.CellCenter(cell);
                    const bool overlapX = (wMin.x < cc.x + 0.45F) && (wMax.x > cc.x - 0.45F);
                    const bool overlapZ = (wMin.z < cc.z + 0.45F) && (wMax.z > cc.z - 0.45F);
                    if (overlapX && overlapZ) {
                        yanPortalsAndSpawnsClear = false;
                    }
                }
            }
        }
    }
    Expect(yanShadowCasters >= 15 && yanShadowCasters <= 45,
           "Yan Taoyuan near/mid shadow caster count is well-tiered and minimalist");
    Expect(yanMapleCount >= 6 && yanMapleCount <= 10,
           "Yan Taoyuan manor frames 6..10 hero red maple trees with foliageSurface=true");
    Expect(yanFarPeaks >= 18 && yanFarPeaks <= 32,
           "Yan Taoyuan distant Feibai scroll has 18..32 inkPeakSurface peaks");
    Expect(yanCloudVeils >= 3,
           "Yan Taoyuan reserves >= 3 layered cloudVeilSurface sheets for translucent cloud sea");
    Expect(yanFarShadowFree, "Yan Taoyuan distant Feibai peaks and cloud veil sheets skip shadow casting");
    Expect(yanSouthClear, "Yan Taoyuan South (+Z) foreground instances never rise above board ground height");
    Expect(yanTerraceMirrorCount >= 2 && yanChannelConsistency,
           "all Yan Taoyuan water/foliage/inkPeak/cloudVeil channel flags are consistent");
    Expect(yanPortalsAndSpawnsClear,
           "Yan Taoyuan above-ground backdrop instances keep all custom_stage portals and spawns clear");

    bool yanAreaLightsFaceBoard = true;
    for (const auto& al : yan.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage1Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            yanAreaLightsFaceBoard = false;
        }
    }
    Expect(yanAreaLightsFaceBoard, "all one-sided Yan Taoyuan LTC areaLights face inward toward the board");

    // 11) Validate live Sentinel / Sami Tundra manifest (assets/backdrops/frozen_tundra.json) and all 17 GLB assets
    BackdropManifest sami;
    bool samiFound = false;
    std::string samiErr;
    const std::filesystem::path samiPath = BackdropManifestPath(assetDir, AtmospherePreset::FrozenTundra);
    if (!LoadBackdropManifestFile(samiPath, sami, &samiFound, &samiErr)) {
        std::cerr << "FAIL: could not load " << samiPath.u8string() << ": " << samiErr << '\n';
        return 1;
    }
    Expect(samiFound, "frozen_tundra.json exists");
    Expect(sami.preset == "frozen_tundra", "frozen_tundra manifest preset matches key");
    Expect(sami.assets.size() >= 15U, "Sentinel Sami Tundra manifest defines >= 15 modular assets");
    Expect(sami.instances.size() >= 100U,
           "Sentinel Sami Tundra manifest populates endless ice + stargate + flower sea + wreckage + horizon");
    Expect(sami.areaLights.size() >= 4U && sami.areaLights.size() <= 6U,
           "Sentinel Sami Tundra manifest defines 4..6 prioritized cold/violet LTC areaLights");
    Expect(sami.spotLights.size() >= 1U && sami.spotLights.size() <= 2U,
           "Sentinel Sami Tundra manifest defines 1..2 restrained polar volumetric spotLights");
    Expect(sami.pointLights.size() >= 6U, "Sentinel Sami Tundra manifest defines >= 6 stargate/flower/wreckage pointLights");

    std::vector<glm::vec3> samiAssetMin(sami.assets.size());
    std::vector<glm::vec3> samiAssetMax(sami.assets.size());
    std::size_t samiTotalVerts = 0;
    std::size_t samiTotalImages = 0;
    int samiFlower512Assets = 0;
    int samiFir512Assets = 0;

    for (std::size_t i = 0; i < sami.assets.size(); ++i) {
        const auto& entry = sami.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load Sami Tundra backdrop asset " << entry.id << " ("
                      << glbPath.u8string() << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        samiAssetMin[i] = model.BoundsMin();
        samiAssetMax[i] = model.BoundsMax();
        samiTotalVerts += model.Vertices().size();
        samiTotalImages += model.Images().size();

        const bool isDiscAsset = (entry.id == "stargate_singularity_disc");
        Expect(!model.Vertices().empty() && !model.Indices().empty(), "Sami Tundra GLB has mesh geometry");
        Expect(model.Parts().size() >= (isDiscAsset ? 1U : 3U),
               "Sami Tundra GLB has required PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "Sami Tundra GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "Sami Tundra GLB has positive height");
        Expect(HasValidTangents(model), "Sami Tundra GLB has valid orthogonal tangents");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : model.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "Sami Tundra GLB normals are finite unit vectors");
        Expect(uvsOk, "Sami Tundra GLB UVs are finite");

        const bool isFlowerAsset = (entry.id.rfind("polar_flower_", 0) == 0);
        const bool isFirAsset = (entry.id.rfind("silver_fir_", 0) == 0);
        const bool isBotanicalAsset = isFlowerAsset || isFirAsset;
        bool partsHavePbr = true;
        bool texSizesOk = true;
        bool baseAlphaOk = true;
        bool found512MaskedCanopy = false;
        for (const auto& part : model.Parts()) {
            const int bc = part.textures[BaseColor].image;
            const int nm = part.textures[NormalMap].image;
            const int mr = part.textures[MetallicRoughness].image;
            if (bc < 0 || nm < 0 || mr < 0) {
                partsHavePbr = false;
                continue;
            }
            const bool isLeafPart = isBotanicalAsset && (part.factors.alphaCutoff > 0.0F);
            const int expectedDim = isLeafPart ? 512 : 256;
            for (const int imgIdx : {bc, nm, mr, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                const auto decoded = DecodeMaterialImage(
                    model.Images()[static_cast<std::size_t>(imgIdx)], glbPath.parent_path());
                if (!decoded || decoded.width != expectedDim || decoded.height != expectedDim) {
                    texSizesOk = false;
                } else if (imgIdx == bc) {
                    if (isLeafPart) {
                        bool hasTransparent = false;
                        bool hasOpaque = false;
                        for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                            if (decoded.rgba[px] < 20U) hasTransparent = true;
                            if (decoded.rgba[px] > 240U) hasOpaque = true;
                        }
                        if (hasTransparent && hasOpaque) {
                            found512MaskedCanopy = true;
                        } else {
                            baseAlphaOk = false;
                        }
                    } else {
                        for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                            if (decoded.rgba[px] != 255U) {
                                baseAlphaOk = false;
                                break;
                            }
                        }
                    }
                }
            }
        }
        Expect(partsHavePbr, "every Sami Tundra backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(texSizesOk, "Sami Tundra ordinary PNGs are 256x256 and polar flower / silver-fir canopies are 512x512");
        Expect(baseAlphaOk, "Sami Tundra opaque textures are alpha=255 and botanical canopies have crisp alpha cutout");
        if (isFlowerAsset) {
            Expect(found512MaskedCanopy, "each polar flower patch GLB embeds 512x512 alpha-masked blossom textures");
            if (found512MaskedCanopy) {
                ++samiFlower512Assets;
            }
        }
        if (isFirAsset) {
            Expect(found512MaskedCanopy, "each silver-fir GLB embeds a 512x512 alpha-masked hoarfrost canopy texture");
            if (found512MaskedCanopy) {
                ++samiFir512Assets;
            }
        }

        if (entry.id == "frozen_ice_expanse") {
            const auto& surfacePart = model.Parts()[0];
            float surfMinX = 1e9F, surfMaxX = -1e9F;
            float surfMinY = 1e9F, surfMaxY = -1e9F;
            float surfMinZ = 1e9F, surfMaxZ = -1e9F;
            for (std::size_t idx = surfacePart.firstIndex;
                 idx < surfacePart.firstIndex + surfacePart.indexCount; ++idx) {
                const auto& v = model.Vertices()[model.Indices()[idx]];
                surfMinX = std::min(surfMinX, v.position.x);
                surfMaxX = std::max(surfMaxX, v.position.x);
                surfMinY = std::min(surfMinY, v.position.y);
                surfMaxY = std::max(surfMaxY, v.position.y);
                surfMinZ = std::min(surfMinZ, v.position.z);
                surfMaxZ = std::max(surfMaxZ, v.position.z);
            }
            Expect(Near(surfMinX, -16.0F) && Near(surfMaxX, 16.0F) &&
                   Near(surfMinZ, -16.0F) && Near(surfMaxZ, 16.0F),
                   "frozen_ice_expanse Part 0 spans exact [-16, +16] 32x32 seamless footprint");
            Expect(std::abs(surfMaxY - surfMinY) < 1.0e-5F,
                   "frozen_ice_expanse Part 0 is strictly flat (zero baked wave displacement)");
            Expect(surfacePart.indexCount >= 32U * 32U * 6U,
                   "frozen_ice_expanse Part 0 is uniformly subdivided (>= 32x32 quads)");
        }
    }
    Expect(samiFlower512Assets == 2, "Sentinel Sami Tundra defines 2 distinct 512x512 polar purple flower patch assets");
    Expect(samiFir512Assets == 2, "Sentinel Sami Tundra retains 2 distinct 512x512 silver-frost fir tree poses");

    // 12) Verify Sentinel / Sami Tundra layout invariants on 12x8 board (custom_stage_4.json)
    MapGrid stage4Grid(12, 8, 1.0F);
    int samiShadowCasters = 0;
    int samiStargateRings = 0;
    int samiStargateDiscs = 0;
    int samiBrokenArcs = 0;
    int samiFlowerPatches = 0;
    int samiFirs = 0;
    int samiSnowSlopes = 0;
    int samiWreckage = 0;
    int samiFrozenIceTiles = 0;
    int samiFarGlaciers = 0;
    int samiBlowingSnowVeils = 0;
    int samiAuroraCurtains = 0;
    bool samiIceBelowBoard = true;
    bool samiFarShadowFree = true;
    bool samiSouthClear = true;
    bool samiChannelConsistency = true;
    bool samiSpawnsAndEdgesClear = true;

    // Perimeter spawns & active edge cells of custom_stage_4.json that must stay clear above ground:
    const std::vector<TileCoord> stage4ProtectedCells = {
        {1, 0}, {5, 0},
        {11, 5},
        {0, 2}, {0, 3}, {0, 4}, {0, 5}, {0, 6},
        {3, 7}, {4, 7}, {5, 7}, {6, 7}, {7, 7}, {8, 7}, {9, 7}, {10, 7},
    };

    for (const auto& inst : sami.instances) {
        const bool isIce = (inst.asset == "frozen_ice_expanse");
        const bool isStargateRing = (inst.asset == "stargate_mega_ring");
        const bool isStargateDisc = (inst.asset == "stargate_singularity_disc");
        const bool isBrokenArc = (inst.asset == "distant_broken_ring_arc");
        const bool isFlower = (inst.asset == "polar_flower_dense" || inst.asset == "polar_flower_scatter");
        const bool isFir = (inst.asset == "silver_fir_tall" || inst.asset == "silver_fir_windswept");
        const bool isSnowSlope = (inst.asset == "snow_drift_ridge" || inst.asset == "snow_cliff_outcrop");
        const bool isWreck = (inst.asset == "ruined_cryo_tanks" || inst.asset == "tilted_outpost_wreck" ||
                              inst.asset == "broken_truss_debris");
        const bool isGlacier = (inst.asset == "glacier_spire" || inst.asset == "glacier_range");
        const bool isSnowVeil = (inst.asset == "blowing_snow");
        const bool isAurora = (inst.asset == "aurora_curtain");

        if (isIce) {
            if (inst.waterSurface && !inst.castShadow && inst.waterStyle == BackdropWaterStyle::FrozenIce) {
                ++samiFrozenIceTiles;
            } else {
                samiChannelConsistency = false;
            }
        } else if (inst.waterSurface || inst.waterStyle != BackdropWaterStyle::Ocean) {
            samiChannelConsistency = false;
        }

        if (isStargateDisc) {
            if (inst.stargateSurface && !inst.castShadow && !inst.waterSurface &&
                !inst.foliageSurface && !inst.cloudVeilSurface) {
                ++samiStargateDiscs;
            } else {
                samiChannelConsistency = false;
            }
        } else if (inst.stargateSurface) {
            samiChannelConsistency = false;
        }

        if (isFlower || isFir) {
            if (inst.foliageSurface && !inst.cloudVeilSurface && !inst.inkPeakSurface && !inst.stargateSurface) {
                if (isFlower) ++samiFlowerPatches;
                if (isFir) ++samiFirs;
            } else {
                samiChannelConsistency = false;
            }
        } else if (inst.foliageSurface) {
            samiChannelConsistency = false;
        }

        if (isSnowVeil) {
            if (inst.cloudVeilSurface && inst.veilStyle == BackdropVeilStyle::Cloud && !inst.castShadow) {
                ++samiBlowingSnowVeils;
            } else {
                samiChannelConsistency = false;
            }
        } else if (isAurora) {
            if (inst.cloudVeilSurface && inst.veilStyle == BackdropVeilStyle::Aurora && !inst.castShadow) {
                ++samiAuroraCurtains;
            } else {
                samiChannelConsistency = false;
            }
        } else if (inst.cloudVeilSurface || inst.veilStyle != BackdropVeilStyle::Cloud) {
            samiChannelConsistency = false;
        }

        if (isStargateRing) ++samiStargateRings;
        if (isSnowSlope) ++samiSnowSlopes;
        if (isWreck) ++samiWreckage;
        if (isBrokenArc) {
            ++samiBrokenArcs;
            if (inst.castShadow) samiFarShadowFree = false;
        }
        if (isGlacier) {
            ++samiFarGlaciers;
            if (inst.castShadow) samiFarShadowFree = false;
        }
        if (inst.castShadow) {
            ++samiShadowCasters;
        }

        if (inst.assetIndex >= 0 && static_cast<std::size_t>(inst.assetIndex) < samiAssetMin.size()) {
            const glm::mat4 m = BuildBackdropModelMatrix(stage4Grid, inst);
            const glm::vec3 bMin = samiAssetMin[static_cast<std::size_t>(inst.assetIndex)];
            const glm::vec3 bMax = samiAssetMax[static_cast<std::size_t>(inst.assetIndex)];
            glm::vec3 wMin{1e9F};
            glm::vec3 wMax{-1e9F};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner{
                    (c & 1) ? bMax.x : bMin.x,
                    (c & 2) ? bMax.y : bMin.y,
                    (c & 4) ? bMax.z : bMin.z,
                };
                const glm::vec3 wp = glm::vec3(m * glm::vec4{corner, 1.0F});
                wMin = glm::min(wMin, wp);
                wMax = glm::max(wMax, wp);
            }
            if (inst.anchor == BackdropAnchor::BoardSouth && wMax.y > 0.0F) {
                samiSouthClear = false;
            }
            if (isIce && wMax.y > -0.40F) {
                samiIceBelowBoard = false;
            }
            if (wMax.y > 0.05F) {
                for (const TileCoord cell : stage4ProtectedCells) {
                    const glm::vec3 cc = stage4Grid.CellCenter(cell);
                    const bool overlapX = (wMin.x < cc.x + 0.45F) && (wMax.x > cc.x - 0.45F);
                    const bool overlapZ = (wMin.z < cc.z + 0.45F) && (wMax.z > cc.z - 0.45F);
                    if (overlapX && overlapZ) {
                        samiSpawnsAndEdgesClear = false;
                    }
                }
            }
        }
    }
    Expect(samiShadowCasters >= 18 && samiShadowCasters <= 55,
           "Sentinel Sami Tundra near/mid shadow caster count is well-tiered");
    Expect(samiStargateRings == 1 && samiStargateDiscs == 1,
           "Sentinel Sami Tundra crowns the north with 1 Stargate mega-ring and 1 stargateSurface singularity disc");
    Expect(samiBrokenArcs >= 2, "Sentinel Sami Tundra places >= 2 distant shattered Precursor mega-ring arcs");
    Expect(samiFlowerPatches >= 20,
           "Sentinel Sami Tundra spreads >= 20 lush polar purple flower sea patches with foliageSurface=true");
    Expect(samiFirs >= 3 && samiFirs <= 8, "Sentinel Sami Tundra places 3..8 restrained distant silver-frost conifers");
    Expect(samiSnowSlopes >= 14, "Sentinel Sami Tundra frames perimeter with >= 14 sculpted snowdrifts & cliff outcrops");
    Expect(samiWreckage >= 10, "Sentinel Sami Tundra embeds >= 10 half-buried cryo-tank/outpost/truss wreckage props");
    Expect(samiFrozenIceTiles == 25 && samiIceBelowBoard,
           "all 25 Sentinel frozen_ice_expanse tiles use frozen_ice style and stay strictly below board terrain");
    Expect(samiFarGlaciers >= 14, "Sentinel Sami Tundra surrounds horizon with >= 14 distant glacier peaks/ranges");
    Expect(samiBlowingSnowVeils >= 4, "Sentinel Sami Tundra places >= 4 flowing polar mist/cloud veils");
    Expect(samiAuroraCurtains >= 2 && samiAuroraCurtains <= 3,
           "Sentinel Sami Tundra suspends 2..3 curved northern aurora sky curtains (veilStyle=aurora)");
    Expect(samiFarShadowFree, "Sentinel Sami Tundra distant glaciers & broken ring arcs skip shadow casting");
    Expect(samiSouthClear, "Sentinel Sami Tundra South (+Z) foreground instances never rise above board ground height");
    Expect(samiChannelConsistency,
           "all Sentinel Sami Tundra water/stargate/foliage/cloudVeil/veilStyle channel flags are consistent");
    Expect(samiSpawnsAndEdgesClear,
           "Sentinel Sami Tundra above-ground instances keep all custom_stage_4 spawns and active edge cells clear");

    bool samiAreaLightsFaceBoard = true;
    for (const auto& al : sami.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage4Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            samiAreaLightsFaceBoard = false;
        }
    }
    Expect(samiAreaLightsFaceBoard, "all one-sided Sentinel Sami Tundra LTC areaLights face inward toward the board");

    // Verify zero hologramSurface regression on stages 1..4
    bool priorStagesHoloFree = true;
    bool priorStagesStargateDefault = true;
    for (const auto* prior : {&lungmen, &iberia, &yan, &sami}) {
        for (const auto& inst : prior->instances) {
            if (inst.hologramSurface || inst.holoStyle != BackdropHoloStyle::HoloRing) {
                priorStagesHoloFree = false;
            }
            if (inst.stargateStyle != BackdropStargateStyle::BlackHole) {
                priorStagesStargateDefault = false;
            }
        }
    }
    Expect(priorStagesHoloFree, "prior 4 stage manifests default hologramSurface==false and holoStyle==HoloRing");
    Expect(priorStagesStargateDefault, "prior 4 stage manifests default stargateStyle==BlackHole (Stage 4 blackhole untouched)");

    // 13) Validate live Rhine Lab Lonetrail Orbital Station manifest (assets/backdrops/clear_daylight.json) and GLB assets
    BackdropManifest rhine;
    bool rhineFound = false;
    std::string rhineErr;
    const std::filesystem::path rhinePath = BackdropManifestPath(assetDir, AtmospherePreset::ClearDaylight);
    if (!LoadBackdropManifestFile(rhinePath, rhine, &rhineFound, &rhineErr)) {
        std::cerr << "FAIL: could not load " << rhinePath.u8string() << ": " << rhineErr << '\n';
        return 1;
    }
    Expect(rhineFound, "clear_daylight.json exists");
    Expect(rhine.preset == "clear_daylight", "clear_daylight manifest preset matches key");
    Expect(rhine.assets.size() >= 10U, "Rhine Lab Lonetrail orbital manifest defines >= 10 modular aerospace assets");
    Expect(rhine.instances.size() >= 20U && rhine.instances.size() <= 40U,
           "Rhine Lab Lonetrail orbital manifest maintains minimalist high-negative-space instance count");
    Expect(rhine.areaLights.size() >= 5U && rhine.areaLights.size() <= 8U,
           "Rhine Lab Lonetrail manifest defines 5..8 gameplay-budget-safe LTC areaLights");
    Expect(rhine.spotLights.size() >= 1U && rhine.spotLights.size() <= 2U,
           "Rhine Lab Lonetrail manifest defines 1..2 restrained orbital scanner spotLights");
    Expect(rhine.pointLights.size() >= 5U, "Rhine Lab Lonetrail manifest defines >= 5 orbital beacon pointLights");

    std::vector<glm::vec3> rhineAssetMin(rhine.assets.size());
    std::vector<glm::vec3> rhineAssetMax(rhine.assets.size());
    std::size_t rhineTotalVerts = 0;
    std::size_t rhineTotalImages = 0;

    for (std::size_t i = 0; i < rhine.assets.size(); ++i) {
        const auto& entry = rhine.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load Rhine Lab backdrop asset " << entry.id << " ("
                      << glbPath.u8string() << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        rhineAssetMin[i] = model.BoundsMin();
        rhineAssetMax[i] = model.BoundsMax();
        rhineTotalVerts += model.Vertices().size();
        rhineTotalImages += model.Images().size();

        Expect(!model.Vertices().empty() && !model.Indices().empty(), "Rhine Lab GLB has mesh geometry");
        Expect(model.Parts().size() >= 3U, "Rhine Lab GLB has >= 3 PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "Rhine Lab GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "Rhine Lab GLB has positive height");
        Expect(HasValidTangents(model), "Rhine Lab GLB has valid orthogonal tangents");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : model.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "Rhine Lab GLB normals are finite unit vectors");
        Expect(uvsOk, "Rhine Lab GLB UVs are finite");

        bool partsHavePbr = true;
        bool all256 = true;
        bool baseOpaque = true;
        for (const auto& part : model.Parts()) {
            const int bc = part.textures[BaseColor].image;
            const int nm = part.textures[NormalMap].image;
            const int mr = part.textures[MetallicRoughness].image;
            if (bc < 0 || nm < 0 || mr < 0) {
                partsHavePbr = false;
                continue;
            }
            for (const int imgIdx : {bc, nm, mr, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                const auto decoded = DecodeMaterialImage(
                    model.Images()[static_cast<std::size_t>(imgIdx)], glbPath.parent_path());
                if (!decoded || decoded.width != 256 || decoded.height != 256) {
                    all256 = false;
                } else if (imgIdx == bc) {
                    for (std::size_t px = 3U; px < decoded.rgba.size(); px += 4U) {
                        if (decoded.rgba[px] != 255U) {
                            baseOpaque = false;
                            break;
                        }
                    }
                }
            }
        }
        Expect(partsHavePbr, "every Rhine Lab backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(all256, "all Rhine Lab backdrop embedded PBR PNGs are strictly 256x256");
        Expect(baseOpaque, "all Rhine Lab backdrop BaseColor textures are strictly opaque");
    }

    // 14) Verify Rhine Lab Lonetrail orbital station layout invariants on 13x9 board (custom_stage_5.json / JT8-3)
    MapGrid stage5Grid(13, 9, 1.0F);
    int rhineShadowCasters = 0;
    int rhineHoloRings = 0;
    int rhineHoloScreens = 0;
    int rhineGlassCurtains = 0;
    int rhineRibArches = 0;
    int rhineElevators = 0;
    int rhineMainDomes = 0;
    int rhineLabPods = 0;
    int rhineGalaxyPlanes = 0;
    int rhineCloudSea = 0;
    bool rhineSouthClear = true;
    bool rhineGalaxyBelowDeck = true;
    bool rhineChannelConsistency = true;
    bool rhinePortalsAndSpawnsClear = true;

    // Perimeter portals, spawns, goals, and south edge cells of custom_stage_5.json (JT8-3):
    const std::vector<TileCoord> stage5ProtectedCells = {
        {2, 0}, {8, 0}, {10, 0},
        {0, 1}, {0, 3}, {0, 4},
        {12, 1}, {12, 3}, {12, 5},
        {3, 7}, {6, 7}, {11, 7},
        {3, 8}, {11, 8},
    };

    for (const auto& inst : rhine.instances) {
        const bool isHoloRing = (inst.asset == "holo_orbital_ring_large");
        const bool isHoloScreen = (inst.asset == "holo_data_screen");
        const bool isGlassPane = (inst.asset == "curved_glass_corridor_pane");
        const bool isGalaxy = (inst.asset == "lonetrail_galaxy_expanse");
        const bool isCloud = (inst.asset == "high_altitude_cloud_sea");

        if (isHoloRing || isHoloScreen) {
            if (inst.hologramSurface && inst.holoStyle == BackdropHoloStyle::HoloRing && !inst.castShadow &&
                !inst.waterSurface && !inst.foliageSurface && !inst.cloudVeilSurface && !inst.stargateSurface) {
                if (isHoloRing) ++rhineHoloRings;
                if (isHoloScreen) ++rhineHoloScreens;
            } else {
                rhineChannelConsistency = false;
            }
        } else if (isGlassPane) {
            if (inst.hologramSurface && inst.holoStyle == BackdropHoloStyle::GlassCurtain && !inst.castShadow &&
                !inst.waterSurface && !inst.foliageSurface && !inst.cloudVeilSurface && !inst.stargateSurface) {
                ++rhineGlassCurtains;
            } else {
                rhineChannelConsistency = false;
            }
        } else if (inst.hologramSurface || inst.holoStyle != BackdropHoloStyle::HoloRing) {
            rhineChannelConsistency = false;
        }

        if (isGalaxy) {
            if (inst.stargateSurface && inst.stargateStyle == BackdropStargateStyle::LonetrailGalaxy && !inst.castShadow &&
                !inst.waterSurface && !inst.foliageSurface && !inst.cloudVeilSurface && !inst.hologramSurface) {
                ++rhineGalaxyPlanes;
            } else {
                rhineChannelConsistency = false;
            }
        } else if (inst.stargateSurface || inst.stargateStyle != BackdropStargateStyle::BlackHole) {
            rhineChannelConsistency = false;
        }

        if (isCloud || inst.cloudVeilSurface) {
            ++rhineCloudSea;
        }

        if (inst.asset == "parametric_rib_arch") ++rhineRibArches;
        if (inst.asset == "space_elevator_launch_tower") ++rhineElevators;
        if (inst.asset == "trimount_main_dome_complex") ++rhineMainDomes;
        if (inst.asset == "white_dome_lab_pod") ++rhineLabPods;
        if (inst.castShadow) {
            ++rhineShadowCasters;
        }

        if (inst.assetIndex >= 0 && static_cast<std::size_t>(inst.assetIndex) < rhineAssetMin.size()) {
            const glm::mat4 m = BuildBackdropModelMatrix(stage5Grid, inst);
            const glm::vec3 bMin = rhineAssetMin[static_cast<std::size_t>(inst.assetIndex)];
            const glm::vec3 bMax = rhineAssetMax[static_cast<std::size_t>(inst.assetIndex)];
            glm::vec3 wMin{1e9F};
            glm::vec3 wMax{-1e9F};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner{
                    (c & 1) ? bMax.x : bMin.x,
                    (c & 2) ? bMax.y : bMin.y,
                    (c & 4) ? bMax.z : bMin.z,
                };
                const glm::vec3 wp = glm::vec3(m * glm::vec4{corner, 1.0F});
                wMin = glm::min(wMin, wp);
                wMax = glm::max(wMax, wp);
            }
            if (inst.anchor == BackdropAnchor::BoardSouth && wMax.y > 0.0F) {
                rhineSouthClear = false;
            }
            if (isGalaxy && wMax.y > -12.0F) {
                rhineGalaxyBelowDeck = false;
            }
            if (wMax.y > 0.05F) {
                for (const TileCoord cell : stage5ProtectedCells) {
                    const glm::vec3 cc = stage5Grid.CellCenter(cell);
                    const bool overlapX = (wMin.x < cc.x + 0.45F) && (wMax.x > cc.x - 0.45F);
                    const bool overlapZ = (wMin.z < cc.z + 0.45F) && (wMax.z > cc.z - 0.45F);
                    if (overlapX && overlapZ) {
                        rhinePortalsAndSpawnsClear = false;
                    }
                }
            }
        }
    }
    Expect(rhineShadowCasters >= 8 && rhineShadowCasters <= 20,
           "Rhine Lab minimalist orbital shadow caster count is well-tiered");
    Expect(rhineElevators == 1 && rhineMainDomes == 1 && rhineLabPods >= 1,
           "Rhine Lab frames outer space with 1 Space Elevator tower, 1 main observatory dome, and >= 1 research dome pod");
    Expect(rhineRibArches == 0, "Rhine Lab removes all dense board-side parametric_rib_arch canopies for open cosmic view");
    Expect(rhineCloudSea == 0, "Rhine Lab removes all white cloudVeilSurface layers for pure deep-space vacuum");
    Expect(rhineGalaxyPlanes >= 1 && rhineGalaxyBelowDeck,
           "Rhine Lab deploys >= 1 lonetrail_galaxy deep-space nebula expanse far below deck (y <= -12)");
    Expect(rhineGlassCurtains >= 1 && rhineGlassCurtains <= 2,
           "Rhine Lab places 1..2 slender WBOIT glass_curtain vacuum corridors");
    Expect(rhineHoloRings >= 2 && rhineHoloScreens == 2,
           "Rhine Lab suspends >= 2 slender tri-color orbital holo rings and 2 floating RHINE LAB data screens");
    Expect(rhineSouthClear, "Rhine Lab South (+Z) foreground instances never rise above board ground height");
    Expect(rhineChannelConsistency,
           "all Rhine Lab hologramSurface/holoStyle/stargateSurface/stargateStyle channel flags are consistent");
    Expect(rhinePortalsAndSpawnsClear,
           "Rhine Lab above-ground backdrop instances keep all JT8-3 portals, spawns, and goals clear");

    bool rhineAreaLightsFaceBoard = true;
    for (const auto& al : rhine.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage5Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            rhineAreaLightsFaceBoard = false;
        }
    }
    Expect(rhineAreaLightsFaceBoard, "all one-sided Rhine Lab LTC areaLights face inward toward the 13x9 board");

    if (g_failures == 0) {
        std::cout << "backdrop_test: OK (Lungmen=" << lungmen.assets.size() << " assets/"
                  << lungmen.instances.size() << " insts/" << totalVerts << " verts/" << totalImages << " PNGs; "
                  << "Iberia=" << iberia.assets.size() << " assets/" << iberia.instances.size()
                  << " insts [shadow=" << iberiaShadowCasters << ", far=" << iberiaFarSilhouettes
                  << "]/" << iberiaTotalVerts << " verts/" << iberiaTotalImages << " PNGs, "
                  << iberia.areaLights.size() << " areaLights, "
                  << iberia.spotLights.size() << " spotLights, "
                  << iberia.pointLights.size() << " pointLights; "
                  << "YanTaoyuan=" << yan.assets.size() << " assets/" << yan.instances.size()
                  << " insts [shadow=" << yanShadowCasters << ", maples=" << yanMapleCount
                  << ", pond=" << yanTerraceMirrorCount << ", peaks=" << yanFarPeaks
                  << ", cloudVeils=" << yanCloudVeils
                  << "]/" << yanTotalVerts << " verts/" << yanTotalImages << " PNGs, "
                  << yan.areaLights.size() << " areaLights, "
                  << yan.spotLights.size() << " spotLights, "
                  << yan.pointLights.size() << " pointLights; "
                  << "SentinelTundra=" << sami.assets.size() << " assets/" << sami.instances.size()
                  << " insts [shadow=" << samiShadowCasters << ", stargate=" << samiStargateRings
                  << "+" << samiStargateDiscs << ", brokenArcs=" << samiBrokenArcs
                  << ", flowers=" << samiFlowerPatches << ", firs=" << samiFirs
                  << ", slopes=" << samiSnowSlopes << ", wrecks=" << samiWreckage
                  << ", frozenIce=" << samiFrozenIceTiles << ", glaciers=" << samiFarGlaciers
                  << ", veils=" << samiBlowingSnowVeils << ", auroras=" << samiAuroraCurtains
                  << "]/" << samiTotalVerts << " verts/" << samiTotalImages << " PNGs, "
                  << sami.areaLights.size() << " areaLights, "
                  << sami.spotLights.size() << " spotLights, "
                  << sami.pointLights.size() << " pointLights; "
                  << "RhineLonetrail=" << rhine.assets.size() << " assets/" << rhine.instances.size()
                  << " insts [shadow=" << rhineShadowCasters << ", elevator=" << rhineElevators
                  << ", mainDome=" << rhineMainDomes << ", pods=" << rhineLabPods
                  << ", galaxy=" << rhineGalaxyPlanes << ", glass=" << rhineGlassCurtains
                  << ", holoRings=" << rhineHoloRings << ", holoScreens=" << rhineHoloScreens
                  << "]/" << rhineTotalVerts << " verts/" << rhineTotalImages << " PNGs, "
                  << rhine.areaLights.size() << " areaLights, "
                  << rhine.spotLights.size() << " spotLights, "
                  << rhine.pointLights.size() << " pointLights)\n";
        return 0;
    }
    std::cerr << "backdrop_test: " << g_failures << " failure(s)\n";
    return 1;
}
