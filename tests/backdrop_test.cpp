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
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::NeonRainNight).filename() == "neon_rain_night.json",
           "BackdropManifestPath builds <preset>.json");
    Expect(BackdropManifestPath(assetDir, AtmospherePreset::DuskRuins).filename() == "dusk_ruins.json",
           "BackdropManifestPath builds dusk_ruins.json");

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

        // Explicit waterSurface boolean and waterStyle enum parsing (ocean default & terrace_mirror)
        {
            const char* waterJson = R"({
                "assets": { "sea": "models/backdrops/iberia/dark_sea_expanse.glb" },
                "instances": [
                    { "asset": "sea", "waterSurface": true, "castShadow": false },
                    { "asset": "sea", "waterSurface": false, "waterStyle": "ocean" },
                    { "asset": "sea", "waterSurface": true, "waterStyle": "terrace_mirror", "castShadow": false }
                ]
            })";
            BackdropManifest wm;
            std::string wmErr;
            Expect(ParseBackdropManifestJson(waterJson, wm, &wmErr), "waterSurface/waterStyle manifest parses");
            Expect(wm.instances.size() == 3U && wm.instances[0].waterSurface && !wm.instances[1].waterSurface &&
                   wm.instances[2].waterSurface,
                   "waterSurface parses explicit true and false");
            Expect(wm.instances[0].waterStyle == BackdropWaterStyle::Ocean &&
                   wm.instances[1].waterStyle == BackdropWaterStyle::Ocean &&
                   wm.instances[2].waterStyle == BackdropWaterStyle::TerraceMirror,
                   "waterStyle defaults to Ocean and parses explicit ocean / terrace_mirror");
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

    // 9) Validate live Yan Shanshu manifest (assets/backdrops/dusk_ruins.json) and all 14 GLB assets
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
    Expect(yan.assets.size() >= 11U, "Yan Shanshu manifest defines >= 11 modular assets");
    Expect(yan.instances.size() >= 90U, "Yan Shanshu manifest populates near/mid/far rings");
    Expect(yan.areaLights.size() >= 5U && yan.areaLights.size() <= 8U,
           "Yan Shanshu manifest defines 5..8 LTC areaLights");
    Expect(yan.spotLights.size() >= 1U && yan.spotLights.size() <= 2U,
           "Yan Shanshu manifest defines 1..2 restrained ritual spotLights");
    Expect(yan.pointLights.size() >= 6U, "Yan Shanshu manifest defines >= 6 perimeter/terrace pointLights");

    std::vector<glm::vec3> yanAssetMin(yan.assets.size());
    std::vector<glm::vec3> yanAssetMax(yan.assets.size());
    std::size_t yanTotalVerts = 0;
    std::size_t yanTotalImages = 0;

    for (std::size_t i = 0; i < yan.assets.size(); ++i) {
        const auto& entry = yan.assets[i];
        const std::filesystem::path glbPath = assetDir / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string modelErr;
        if (!model.Load(glbPath, modelErr)) {
            std::cerr << "FAIL: failed to load Yan Shanshu backdrop asset " << entry.id << " ("
                      << glbPath.u8string() << "): " << modelErr << '\n';
            ++g_failures;
            continue;
        }
        yanAssetMin[i] = model.BoundsMin();
        yanAssetMax[i] = model.BoundsMax();
        yanTotalVerts += model.Vertices().size();
        yanTotalImages += model.Images().size();

        Expect(!model.Vertices().empty() && !model.Indices().empty(), "Yan Shanshu GLB has mesh geometry");
        Expect(model.Parts().size() >= 3U, "Yan Shanshu GLB has >= 3 PBR material parts");
        Expect(std::abs(model.BoundsMin().y) < 1.0e-3F, "Yan Shanshu GLB grounded at Y = 0");
        Expect(model.BoundsMax().y > 0.25F, "Yan Shanshu GLB has positive height");
        Expect(HasValidTangents(model), "Yan Shanshu GLB has valid orthogonal tangents");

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
        Expect(normalsOk, "Yan Shanshu GLB normals are finite unit vectors");
        Expect(uvsOk, "Yan Shanshu GLB UVs are finite");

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
        Expect(partsHavePbr, "every Yan Shanshu backdrop part binds BaseColor, Normal, and MetallicRoughness");
        Expect(all256, "all Yan Shanshu backdrop embedded PBR PNGs are strictly 256x256");
        Expect(baseOpaque, "all Yan Shanshu backdrop BaseColor textures are strictly opaque");

        if (entry.id == "terrace_water") {
            const auto& surfacePart = model.Parts()[0];
            float surfMinY = 1e9F, surfMaxY = -1e9F;
            for (std::size_t idx = surfacePart.firstIndex;
                 idx < surfacePart.firstIndex + surfacePart.indexCount; ++idx) {
                const auto& v = model.Vertices()[model.Indices()[idx]];
                surfMinY = std::min(surfMinY, v.position.y);
                surfMaxY = std::max(surfMaxY, v.position.y);
            }
            Expect(std::abs(surfMaxY - surfMinY) < 1.0e-5F,
                   "terrace_water Part 0 is strictly flat (no baked static wave height)");
            Expect(surfacePart.indexCount >= 24U * 10U * 6U,
                   "terrace_water Part 0 is uniformly subdivided (>= 24x10 quads)");
        }
    }

    // 10) Verify Yan Shanshu layout invariants on 13x8 board (custom_stage.json)
    MapGrid stage1Grid(13, 8, 1.0F);
    int yanShadowCasters = 0;
    int yanFarPeaks = 0;
    int yanCloudRibbons = 0;
    int yanTerraceMirrorCount = 0;
    bool yanFarShadowFree = true;
    bool yanSouthClear = true;
    bool yanTerraceWaterConsistent = true;
    bool yanPortalsAndSpawnsClear = true;

    // Perimeter portals & spawns of custom_stage.json that must never be blocked above ground:
    const std::vector<TileCoord> protectedEdgeCells = {
        {2, 0}, {3, 0}, {11, 0},
        {2, 7}, {3, 7},
        {0, 1}, {0, 6},
        {12, 1}, {12, 3}, {12, 4}, {12, 6},
    };

    for (const auto& inst : yan.instances) {
        if (inst.asset == "terrace_water") {
            if (inst.waterSurface && !inst.castShadow && inst.waterStyle == BackdropWaterStyle::TerraceMirror) {
                ++yanTerraceMirrorCount;
            } else {
                yanTerraceWaterConsistent = false;
            }
        } else if (inst.waterSurface || inst.waterStyle != BackdropWaterStyle::Ocean) {
            yanTerraceWaterConsistent = false;
        }
        if (inst.castShadow) {
            ++yanShadowCasters;
        }
        const bool isPeak = (inst.asset == "ink_peak_spire" || inst.asset == "ink_peak_ridge");
        const bool isCloud = (inst.asset == "cloud_sea_ribbon");
        if (isPeak) {
            ++yanFarPeaks;
            if (inst.castShadow) {
                yanFarShadowFree = false;
            }
        }
        if (isCloud) {
            ++yanCloudRibbons;
            if (inst.castShadow) {
                yanFarShadowFree = false;
            }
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
    Expect(yanShadowCasters >= 15 && yanShadowCasters <= 60,
           "Yan Shanshu near/mid shadow caster count is well-tiered");
    Expect(yanFarPeaks >= 30, "Yan Shanshu far ink mountain scroll has >= 30 karst peaks");
    Expect(yanCloudRibbons >= 12, "Yan Shanshu layout has >= 12 low-altitude cloud sea ribbons");
    Expect(yanFarShadowFree, "Yan Shanshu karst peaks and cloud sea ribbons skip shadow casting");
    Expect(yanSouthClear, "Yan Shanshu South (+Z) foreground instances never rise above board ground height");
    Expect(yanTerraceMirrorCount >= 6 && yanTerraceWaterConsistent,
           "all Yan Shanshu terrace_water instances use waterSurface=true, waterStyle=terrace_mirror, castShadow=false");
    Expect(yanPortalsAndSpawnsClear,
           "Yan Shanshu above-ground backdrop instances keep all custom_stage portals and spawns clear");

    bool yanAreaLightsFaceBoard = true;
    for (const auto& al : yan.areaLights) {
        const glm::vec3 center = ResolveBackdropPosition(stage1Grid, al.anchor, al.center);
        const glm::vec3 normal = glm::cross(al.halfWidth, al.halfHeight);
        const glm::vec3 toBoard = glm::vec3{0.0F, 0.0F, 0.0F} - center;
        if (!al.twoSided && glm::dot(normal, toBoard) <= 0.0F) {
            yanAreaLightsFaceBoard = false;
        }
    }
    Expect(yanAreaLightsFaceBoard, "all one-sided Yan Shanshu LTC areaLights face inward toward the board");

    if (g_failures == 0) {
        std::cout << "backdrop_test: OK (Lungmen=" << lungmen.assets.size() << " assets/"
                  << lungmen.instances.size() << " insts/" << totalVerts << " verts/" << totalImages << " PNGs; "
                  << "Iberia=" << iberia.assets.size() << " assets/" << iberia.instances.size()
                  << " insts [shadow=" << iberiaShadowCasters << ", far=" << iberiaFarSilhouettes
                  << "]/" << iberiaTotalVerts << " verts/" << iberiaTotalImages << " PNGs, "
                  << iberia.areaLights.size() << " areaLights, "
                  << iberia.spotLights.size() << " spotLights, "
                  << iberia.pointLights.size() << " pointLights; "
                  << "YanShanshu=" << yan.assets.size() << " assets/" << yan.instances.size()
                  << " insts [shadow=" << yanShadowCasters << ", mirror=" << yanTerraceMirrorCount
                  << ", peaks=" << yanFarPeaks << ", clouds=" << yanCloudRibbons
                  << "]/" << yanTotalVerts << " verts/" << yanTotalImages << " PNGs, "
                  << yan.areaLights.size() << " areaLights, "
                  << yan.spotLights.size() << " spotLights, "
                  << yan.pointLights.size() << " pointLights)\n";
        return 0;
    }
    std::cerr << "backdrop_test: " << g_failures << " failure(s)\n";
    return 1;
}
