#pragma once

#include "TowerPattern.h"

#include <vector>

enum class EnvironmentState { Normal, Tide, Darkness, Freeze, OriginiumStorm };
enum class TideDirection { Rising, Ebbing };
enum class AtmospherePreset { Legacy, ClearDaylight, NeonRainNight, TidalDam, FrozenTundra, DuskRuins };
enum class WeatherKind { None, Snow, Storm, Rain, Embers };

EnvironmentState VisualEnvironment(AtmospherePreset preset, EnvironmentState gameplay);
WeatherKind VisualWeather(AtmospherePreset preset, EnvironmentState gameplay);

// Per-unit timers, in seconds.
struct EnvironmentEffects {
    float frozenRemaining = 0.0F;
    double stormTickProgress = 0.0;
};

class Environment {
public:
    static constexpr float kLowWater = -0.18F;
    static constexpr float kHighWater = 0.60F;
    static constexpr float kMaxWaveHeight = 0.07F;

    Environment(const MapGrid& grid, TileCoord beacon);

    void Force(EnvironmentState state, TideDirection tide = TideDirection::Rising);
    void SetTideLevel(float level);
    void ResumeAutomatic();
    void BeginWave();
    void Update(float deltaSeconds, bool waveRunning);
    void AddTowerLight(const TowerPlacement& tower);
    void ResetLights();
    void Reset();
    void Reconfigure(const MapGrid& grid, TileCoord beacon);

    EnvironmentState State() const { return m_state; }
    TideDirection Tide() const { return m_tide; }
    bool IsAutomatic() const { return m_automatic; }
    float WaterHeight() const { return m_waterHeight; }
    float AnimationTime() const { return m_animationTime; }
    TileCoord Beacon() const { return m_beacon; }
    const std::vector<float>& LightMap() const { return m_light; }
    bool IsDark(TileCoord cell) const;
    static float TowerLight(const TowerPlacement& tower, TileCoord cell);
    glm::vec2 WindAt(glm::vec2 worldXZ) const;

private:
    void ApplySchedule();
    void SetState(EnvironmentState state, TideDirection tide);
    void AddLight(TileCoord source, TileCoord forward);

    int m_cellsX;
    int m_cellsZ;
    TileCoord m_beacon;
    std::vector<float> m_light;
    EnvironmentState m_state = EnvironmentState::Normal;
    TideDirection m_tide = TideDirection::Rising;
    bool m_automatic = true;
    float m_waveTime = 0.0F;
    float m_animationTime = 0.0F;
    float m_waterHeight = kLowWater;
    float m_transitionStart = kLowWater;
    float m_transitionTime = 0.0F;
    float m_tideLevel = kHighWater;
};
