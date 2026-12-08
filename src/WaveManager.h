#pragma once

#include <array>
#include <cstddef>

enum class EnemyArchetype { Regular, Swift, Armored, Lamb };

struct EnemyStats {
    const char* name;
    int health;
    float speed;
    int armor;
};

constexpr EnemyStats EnemyStatsOf(EnemyArchetype type) {
    switch (type) {
        case EnemyArchetype::Swift: return {"Swift enemy", 15, 2.65F, 0};
        case EnemyArchetype::Armored: return {"Pink sheep", 26, 1.55F, 1};
        case EnemyArchetype::Lamb: return {"Lamb", 8, 2.35F, 0};
        default: return {"Regular enemy", 20, 2.0F, 0};
    }
}

struct EnemySpawn {
    EnemyArchetype archetype;
    int weight;
    bool pitImmune = false;
};

struct WaveDefinition {
    const EnemySpawn* spawns;
    std::size_t count;
    float interval;
};

inline constexpr auto kRegular = EnemyArchetype::Regular;
inline constexpr auto kSwift = EnemyArchetype::Swift;
inline constexpr auto kArmored = EnemyArchetype::Armored;
inline constexpr std::array<EnemySpawn, 12> kFirstWave{{
    {kRegular, 1}, {kRegular, 2}, {kRegular, 3}, {kRegular, 1, true},
    {kRegular, 2}, {kRegular, 3}, {kRegular, 1}, {kRegular, 2},
    {kRegular, 3}, {kRegular, 1}, {kRegular, 2}, {kRegular, 3},
}};
inline constexpr std::array<EnemySpawn, 18> kSecondWave{{
    {kSwift, 1}, {kRegular, 2}, {kArmored, 3}, {kSwift, 1}, {kSwift, 1}, {kArmored, 3},
    {kRegular, 2}, {kSwift, 1}, {kArmored, 3, true}, {kRegular, 2}, {kSwift, 1}, {kArmored, 3},
    {kSwift, 1}, {kRegular, 2}, {kArmored, 3}, {kSwift, 1}, {kRegular, 2}, {kArmored, 3},
}};
inline constexpr std::array<WaveDefinition, 2> kWavePlan{{
    {kFirstWave.data(), kFirstWave.size(), 1.35F},
    {kSecondWave.data(), kSecondWave.size(), 1.45F},
}};

class WaveManager {
public:
    static constexpr int TotalWaves() { return static_cast<int>(kWavePlan.size()); }
    int Number() const { return static_cast<int>(m_index) + 1; }
    double BuildSeconds() const { return m_buildSeconds; }
    int Pending() const { return static_cast<int>(Current().count - m_spawned); }
    int UnspawnedTotal() const {
        int total = Pending();
        for (std::size_t wave = m_index + 1; wave < kWavePlan.size(); ++wave) {
            total += static_cast<int>(kWavePlan[wave].count);
        }
        return total;
    }
    void Begin() { m_spawnTimer = m_buildSeconds = 0.0; }
    void TickSpawns(float seconds) { m_spawnTimer -= seconds; }
    const EnemySpawn* TakeSpawn() {
        if (Pending() == 0 || m_spawnTimer > 0.0) {
            return nullptr;
        }
        m_spawnTimer += Current().interval;
        return &Current().spawns[m_spawned++];
    }
    bool PrepareNext() {
        if (m_index + 1 >= kWavePlan.size()) {
            return false;
        }
        ++m_index;
        m_spawned = 0;
        m_buildSeconds = 8.0;
        return true;
    }
    bool TickBuild(float seconds) {
        m_buildSeconds -= seconds;
        return m_buildSeconds <= 0.0;
    }

private:
    const WaveDefinition& Current() const { return kWavePlan[m_index]; }
    std::size_t m_index = 0;
    std::size_t m_spawned = 0;
    double m_spawnTimer = 0;
    double m_buildSeconds = 0;
};
