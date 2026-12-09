#include "Environment.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kTransitionSeconds = 2.5F;
constexpr float kRiseAt = 5.0F;
constexpr float kEbbAt = 11.0F;
constexpr float kDarkAt = 16.0F;
constexpr int kBeaconRadius = 2;
constexpr int kTowerRadius = 1;
constexpr int kBeamReach = 5;

float LightAt(TileCoord source, TileCoord forward, TileCoord target) {
    const int radius = forward == TileCoord{} ? kBeaconRadius : kTowerRadius;
    const int dx = target.x - source.x;
    const int dz = target.z - source.z;
    const int distanceSquared = dx * dx + dz * dz;
    const int ahead = dx * forward.x + dz * forward.z;
    const int across = dx * forward.z - dz * forward.x;
    float light = distanceSquared <= radius * radius
        ? 1.0F - 0.12F * static_cast<float>(distanceSquared) : 0.0F;
    if (ahead > 0 && ahead <= kBeamReach && std::abs(across) * 2 <= ahead) {
        light = std::max(light, 1.0F - 0.075F * static_cast<float>(ahead + std::abs(across)));
    }
    return light;
}

} // namespace

EnvironmentState VisualEnvironment(AtmospherePreset preset, EnvironmentState gameplay) {
    switch (preset) {
        case AtmospherePreset::NeonRainNight: return EnvironmentState::Darkness;
        case AtmospherePreset::TidalDam: return EnvironmentState::Tide;
        case AtmospherePreset::FrozenTundra: return EnvironmentState::Freeze;
        case AtmospherePreset::Legacy: return gameplay;
        default: return EnvironmentState::Normal;
    }
}

WeatherKind VisualWeather(AtmospherePreset preset, EnvironmentState gameplay) {
    if (preset == AtmospherePreset::NeonRainNight) return WeatherKind::Rain;
    if (preset == AtmospherePreset::DuskRuins) return WeatherKind::Embers;
    const auto visual = VisualEnvironment(preset, gameplay);
    if (visual == EnvironmentState::Freeze) return WeatherKind::Snow;
    if (visual == EnvironmentState::OriginiumStorm) return WeatherKind::Storm;
    return WeatherKind::None;
}

Environment::Environment(const MapGrid& grid, TileCoord beacon)
    : m_cellsX(grid.CellsX()), m_cellsZ(grid.CellsZ()), m_beacon(beacon),
      m_light(static_cast<std::size_t>(m_cellsX) * m_cellsZ, 0.0F) {
    Reset();
}

void Environment::Reconfigure(const MapGrid& grid, TileCoord beacon) {
    m_cellsX = grid.CellsX();
    m_cellsZ = grid.CellsZ();
    m_beacon = beacon;
    m_light.assign(static_cast<std::size_t>(m_cellsX) * m_cellsZ, 0.0F);
    Reset();
}

void Environment::Force(EnvironmentState state, TideDirection tide) {
    m_automatic = false;
    SetState(state, tide);
}

void Environment::SetTideLevel(float level) {
    m_tideLevel = level;
    m_waterHeight = m_transitionStart = level;
}

void Environment::ResumeAutomatic() {
    m_automatic = true;
    ApplySchedule();
}

void Environment::BeginWave() {
    m_waveTime = 0.0F;
    if (m_automatic) {
        ApplySchedule();
    }
}

void Environment::ApplySchedule() {
    if (m_waveTime >= kDarkAt) {
        SetState(EnvironmentState::Darkness, TideDirection::Rising);
    } else if (m_waveTime >= kRiseAt) {
        SetState(EnvironmentState::Tide, m_waveTime >= kEbbAt ? TideDirection::Ebbing
                                                             : TideDirection::Rising);
    } else {
        SetState(EnvironmentState::Normal, TideDirection::Rising);
    }
}

void Environment::SetState(EnvironmentState state, TideDirection tide) {
    if (m_state == state && m_tide == tide) {
        return;
    }
    m_state = state;
    m_tide = tide;
    if (state != EnvironmentState::Tide) {
        m_waterHeight = kLowWater;
    }
    m_transitionStart = m_waterHeight;
    m_transitionTime = 0.0F;
}

void Environment::Update(float deltaSeconds, bool waveRunning) {
    m_animationTime += deltaSeconds;
    if (waveRunning) {
        m_waveTime += deltaSeconds;
        if (m_automatic) {
            ApplySchedule();
        }
    }
    if (m_state == EnvironmentState::Tide) {
        m_transitionTime = std::min(kTransitionSeconds, m_transitionTime + deltaSeconds);
        const float t = m_transitionTime / kTransitionSeconds;
        const float smooth = t * t * (3.0F - 2.0F * t);
        const float target = m_tide == TideDirection::Rising ? m_tideLevel : kLowWater;
        m_waterHeight = glm::mix(m_transitionStart, target, smooth);
    }
}

void Environment::AddTowerLight(const TowerPlacement& tower) {
    AddLight(tower.cell, ForwardStep(tower.facing));
}

float Environment::TowerLight(const TowerPlacement& tower, TileCoord cell) {
    return LightAt(tower.cell, ForwardStep(tower.facing), cell);
}

void Environment::ResetLights() {
    std::fill(m_light.begin(), m_light.end(), 0.0F);
    if (m_beacon.x >= 0 && m_beacon.x < m_cellsX && m_beacon.z >= 0 && m_beacon.z < m_cellsZ) {
        AddLight(m_beacon, {});
    }
}

void Environment::AddLight(TileCoord source, TileCoord forward) {
    for (int z = 0; z < m_cellsZ; ++z) {
        for (int x = 0; x < m_cellsX; ++x) {
            auto& cell = m_light[static_cast<std::size_t>(z) * m_cellsX + x];
            cell = std::max(cell, LightAt(source, forward, {x, z}));
        }
    }
}

bool Environment::IsDark(TileCoord cell) const {
    return m_state == EnvironmentState::Darkness && cell.x >= 0 && cell.x < m_cellsX &&
           cell.z >= 0 && cell.z < m_cellsZ &&
           m_light[static_cast<std::size_t>(cell.z) * m_cellsX + cell.x] == 0.0F;
}

glm::vec2 Environment::WindAt(glm::vec2 worldXZ) const {
    // Velocity on the map plane, in world units per second.
    const float gust = std::sin(0.40F * worldXZ.y - 1.7F * m_animationTime);
    const float bend = std::sin(0.32F * worldXZ.x + 0.55F * m_animationTime);
    return {8.0F + 2.3F * gust, 2.8F + 2.3F * bend};
}

void Environment::Reset() {
    m_tideLevel = kHighWater;
    m_automatic = true;
    m_waveTime = m_animationTime = 0.0F;
    m_state = EnvironmentState::Normal;
    m_tide = TideDirection::Rising;
    m_waterHeight = m_transitionStart = kLowWater;
    m_transitionTime = 0.0F;
    ResetLights();
}
