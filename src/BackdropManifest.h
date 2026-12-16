#pragma once

#include "Environment.h"
#include "MapGrid.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

enum class BackdropAnchor : int {
    World = 0,
    BoardCenter = 1,
    BoardNorth = 2,
    BoardSouth = 3,
    BoardWest = 4,
    BoardEast = 5,
    BoardNorthWest = 6,
    BoardNorthEast = 7,
    BoardSouthWest = 8,
    BoardSouthEast = 9,
};

enum class BackdropPulseMode : int {
    None = 0,
    Breathe = 1,
    NeonFlicker = 2,
    BeaconStrobe = 3,
    Marquee = 4,
};

enum class BackdropSpotSweepMode : int {
    Sway = 0,
    Rotate360 = 1,
    Static = 2,
};

enum class BackdropWaterStyle : int {
    Ocean = 0,
    TerraceMirror = 1,
    FrozenIce = 2,
};

enum class BackdropVeilStyle : int {
    Cloud = 0,
    Aurora = 1,
};

enum class BackdropHoloStyle : int {
    HoloRing = 0,
    GlassCurtain = 1,
};

enum class BackdropStargateStyle : int {
    BlackHole = 0,
    LonetrailGalaxy = 1,
};

struct BackdropAssetEntry {
    std::string id;
    std::string path; // Relative to assets/ root (e.g. "models/backdrops/lungmen/parapet.glb")
};

struct BackdropInstanceSpec {
    std::string asset;
    int assetIndex = -1;
    BackdropAnchor anchor = BackdropAnchor::BoardCenter;
    glm::vec3 position{0.0F};
    float yawDegrees = 0.0F;
    glm::vec3 scale{1.0F};
    glm::vec3 colorTint{1.0F};
    bool hasEmissiveOverride = false;
    glm::vec3 emissiveOverride{0.0F};
    BackdropPulseMode pulseMode = BackdropPulseMode::None;
    float pulsePhase = 0.0F;
    bool castShadow = false;
    bool vxgiProxy = false;
    float vxgiEmissive = 0.0F;
    bool waterSurface = false;
    BackdropWaterStyle waterStyle = BackdropWaterStyle::Ocean;
    bool foliageSurface = false;
    bool inkPeakSurface = false;
    bool cloudVeilSurface = false;
    bool stargateSurface = false;
    BackdropStargateStyle stargateStyle = BackdropStargateStyle::BlackHole;
    BackdropVeilStyle veilStyle = BackdropVeilStyle::Cloud;
    bool hologramSurface = false;
    BackdropHoloStyle holoStyle = BackdropHoloStyle::HoloRing;
};

struct BackdropAreaLightSpec {
    std::string id;
    BackdropAnchor anchor = BackdropAnchor::BoardCenter;
    glm::vec3 center{0.0F};
    glm::vec3 halfWidth{1.0F, 0.0F, 0.0F};
    glm::vec3 halfHeight{0.0F, 1.0F, 0.0F};
    glm::vec3 color{1.0F};
    float intensity = 1.0F;
    float range = 12.0F;
    int priority = 0;
    bool twoSided = false;
    BackdropPulseMode pulseMode = BackdropPulseMode::None;
    float pulsePhase = 0.0F;
};

struct BackdropSpotLightSpec {
    std::string id;
    BackdropAnchor anchor = BackdropAnchor::BoardCenter;
    glm::vec3 position{0.0F};
    glm::vec3 direction{0.0F, -1.0F, 0.0F};
    glm::vec3 color{1.0F};
    float intensity = 1.0F;
    float range = 20.0F;
    float innerConeDegrees = 18.0F;
    float outerConeDegrees = 32.0F;
    bool castShadow = false;
    int priority = 0;
    BackdropSpotSweepMode sweepMode = BackdropSpotSweepMode::Sway;
    float sweepSpeed = 1.0F;
    float sweepPhase = 0.0F;
    float emitterOffset = 0.0F;
};

struct BackdropPointLightSpec {
    std::string id;
    BackdropAnchor anchor = BackdropAnchor::BoardCenter;
    glm::vec3 position{0.0F};
    glm::vec3 color{1.0F};
    float intensity = 1.0F;
    float range = 10.0F;
    int priority = 0;
    BackdropPulseMode pulseMode = BackdropPulseMode::None;
    float pulsePhase = 0.0F;
};

struct BackdropManifest {
    int version = 1;
    std::string preset;
    std::vector<BackdropAssetEntry> assets;
    std::vector<BackdropInstanceSpec> instances;
    std::vector<BackdropAreaLightSpec> areaLights;
    std::vector<BackdropSpotLightSpec> spotLights;
    std::vector<BackdropPointLightSpec> pointLights;

    bool Empty() const { return instances.empty(); }
};

std::string_view AtmospherePresetKey(AtmospherePreset preset);
std::filesystem::path BackdropManifestPath(const std::filesystem::path& assetRoot, AtmospherePreset preset);

// Pure headless JSON parser (zero GL/GLFW/ImGui dependencies).
bool ParseBackdropManifestJson(std::string_view text, BackdropManifest& out, std::string* errorOut = nullptr);

// Loads assets/backdrops/<preset>.json. If the file does not exist, succeeds with
// an empty manifest and sets *foundOut = false for graceful fallback on other levels.
bool LoadBackdropManifestFile(const std::filesystem::path& path, BackdropManifest& out,
                              bool* foundOut = nullptr, std::string* errorOut = nullptr);

glm::vec3 ResolveBackdropAnchorOrigin(const MapGrid& grid, BackdropAnchor anchor);
glm::vec3 ResolveBackdropPosition(const MapGrid& grid, BackdropAnchor anchor, const glm::vec3& localPos);
glm::mat4 BuildBackdropModelMatrix(const MapGrid& grid, const BackdropInstanceSpec& spec);

// Deterministic emissive modulation bound strictly to Environment::AnimationTime().
float EvaluateBackdropPulse(BackdropPulseMode mode, float animationTime, float phase);

// Deterministic spotlight sweep/rotation bound strictly to Environment::AnimationTime().
glm::vec3 EvaluateBackdropSpotDirection(const glm::vec3& baseDirection, float animationTime, int lightIndex,
                                        BackdropSpotSweepMode sweepMode = BackdropSpotSweepMode::Sway,
                                        float sweepSpeed = 1.0F, float sweepPhase = 0.0F);
