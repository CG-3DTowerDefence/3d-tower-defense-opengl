#pragma once

#include "IRenderModule.h"
#include "RingSsbo.h"

#include "Game.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

struct CombatVfxSettings {
    bool enabled = false;
    bool wboit = false;
    bool refraction = false;
    float glow = 1.0F;
    float dispersion = 1.0F;
};

class CombatVfxSystem : public IRenderModule {
public:
    const char* Name() const override { return "CombatVfxSystem"; }
    void OnResetHistory() override;

    explicit CombatVfxSystem(const std::filesystem::path& shaders);
    ~CombatVfxSystem();
    CombatVfxSystem(const CombatVfxSystem&) = delete;
    CombatVfxSystem& operator=(const CombatVfxSystem&) = delete;
    void Reset();
    void Update(const Game& game, bool enabled, GLuint terrain, glm::vec3 gridTransform);
    void BeginOit(glm::ivec2 size, GLuint depth, GLuint reactiveMask);
    void Resolve(GLuint scene);
    void Draw(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye, GLuint depth,
              bool oit, float glow) const;
    void BeginSocketFrame();
    void QueueSocketBeam(glm::vec3 from, glm::vec3 to, glm::vec3 eye, float width,
                         glm::vec4 startTint, glm::vec4 endTint, bool highContrast = false);
    void QueueBladeStrip(glm::vec3 baseA, glm::vec3 tipA, glm::vec3 baseB, glm::vec3 tipB,
                         glm::vec4 tintA, glm::vec4 tintB);
    bool QueueRibbon(std::size_t slot, td::EntityId owner, glm::vec3 top, glm::vec3 bottom, glm::vec3 tint,
                     glm::vec4 collider = glm::vec4{0.0F});
    void DrawSockets(const glm::mat4& viewProjection, glm::vec3 eye, glm::vec3 right, bool oit,
                     float simDt, float simTime, glm::vec2 wind) const;
    bool HasSocketDraws() const { return !m_socketStrips.empty() || !m_ribbonCommands.empty(); }
    std::size_t RibbonCount() const { return m_ribbonCommands.size(); }
    const Shader& Ice(const glm::mat4& viewProj, const glm::vec3& eye, const glm::vec3& sun,
                      GLuint color, GLuint depth, bool oit, const CombatVfxSettings& settings) const;
    int ParticleCount() const { return m_count; }
    int EffectCount() const { return static_cast<int>(m_beams.size()); }

private:
    static constexpr int kCapacity = 8192;
    static constexpr std::size_t kMaxCells = 32 * 24;
    static constexpr std::size_t kMaxSocketStrips = kMaxCells * 18 + Game::kCombatVisualEventCapacity;
    static constexpr std::size_t kMaxRibbons = kMaxCells * 6;
    static constexpr std::size_t kRibbonPoints = 9;
    struct SocketStrip { glm::vec4 a, b, c, d, tintA, tintB; };
    struct RibbonCommand { glm::vec4 top, bottom, tint, collider; glm::uvec4 metadata; };
    struct RibbonSlot { td::EntityId owner = 0; std::uint64_t frame = 0; };
    struct Target {
        explicit Target(glm::ivec2 size);
        ~Target();
        glm::ivec2 size;
        Texture2D accum, reveal;
        GLuint fbo = 0;
        GLuint depth = 0;
    };
    struct Burst { glm::vec4 originKind, velocityLife, colorSeed; };
    struct Beam { glm::vec4 fromKind, toAge, colorWidth; };
    struct TimedBeam { Beam beam; float start; float end; std::optional<std::uint32_t> target; };
    struct TrackedProjectile { Game::Projectile projectile; glm::vec3 trail; };
    void BurstAt(glm::vec3 position, glm::vec3 velocity, glm::vec3 color, int kind, int count, float life);
    void Flash(glm::vec3 from, glm::vec3 to, glm::vec3 color, int kind, float width, float life,
               std::optional<std::uint32_t> target = std::nullopt);
    void Observe(const Game& game, float dt);
    void Snapshot(const Game& game);
    std::unique_ptr<Target> m_target;
    Shader m_compute, m_particles, m_effects, m_ice, m_composite;
    GLuint m_pool = 0, m_vao = 0;
    GLuint m_socketBuffer = 0, m_ribbonPool = 0, m_ribbonInputs = 0;
    std::vector<SocketStrip> m_socketStrips;
    std::vector<RibbonCommand> m_ribbonCommands;
    std::vector<RibbonSlot> m_ribbonSlots;
    std::uint64_t m_ribbonFrame = 0;
    mutable std::uint64_t m_ribbonDrawFrame = 0;
    bool m_hasNewRibbon = false;
    RingSsbo m_spawn;
    RingSsbo m_instances;
    float m_prevTime = -1.0F;
    float m_time = 0.0F;
    float m_lastEventSimTime = -1.0F;
    int m_cursor = 0;
    int m_count = 0;
    std::array<float, kCapacity> m_expires{};
    std::vector<Burst> m_bursts;
    std::vector<Beam> m_beams;
    std::vector<TimedBeam> m_timed;
    std::vector<Game::Tower> m_towers;
    std::vector<Game::Enemy> m_enemies;
    std::vector<Game::Pillar> m_pillars;
    std::vector<TrackedProjectile> m_projectiles;
    std::vector<TrackedProjectile> m_nextProjectiles;
};
