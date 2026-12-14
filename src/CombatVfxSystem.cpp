#include "CombatVfxSystem.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
constexpr GLuint kParticles = 9, kSpawns = 10, kBeams = 11;
constexpr GLuint kSocketStrips = 12, kRibbonParticles = 13, kRibbonCommands = 14;
constexpr int kMaxBeams = 256;

glm::vec3 Color(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Line: return {0.08F, 0.52F, 1.0F};
        case TowerPreset::Fan:  return {1.0F, 0.34F, 0.045F};
        case TowerPreset::Push: return {0.40F, 0.94F, 1.0F};
        case TowerPreset::Pull: return {0.49F, 0.20F, 1.0F};
        case TowerPreset::Slow: return {0.43F, 0.84F, 1.0F};
    }
    return {1, 1, 1};
}

glm::vec3 Unit(glm::vec3 v, glm::vec3 fallback) {
    return glm::dot(v, v) > 1e-8F ? glm::normalize(v) : fallback;
}
}

CombatVfxSystem::Target::Target(glm::ivec2 extent)
    : size(extent), accum(size.x, size.y, GL_RGBA16F, GL_NEAREST), reveal(size.x, size.y, GL_R16F, GL_NEAREST) {
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, accum.Id(), 0);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT1, reveal.Id(), 0);
    constexpr GLenum outputs[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glNamedFramebufferDrawBuffers(fbo, 2, outputs);
}

CombatVfxSystem::Target::~Target() { glDeleteFramebuffers(1, &fbo); }

CombatVfxSystem::CombatVfxSystem(const std::filesystem::path& shaders)
    : m_compute(shaders / "vfx_particles.comp"),
      m_particles(shaders / "vfx_particles.vert", shaders / "vfx_effects.frag"),
      m_effects(shaders / "vfx_effects.vert", shaders / "vfx_effects.frag"),
      m_ice(shaders / "ice_shell.vert", shaders / "ice_shell.frag"),
      m_composite(shaders / "fullscreen.vert", shaders / "wboit_composite.frag") {
    glCreateBuffers(1, &m_pool);
    glNamedBufferStorage(m_pool, sizeof(glm::vec4) * 3 * kCapacity, nullptr, 0);
    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_socketBuffer);
    glCreateBuffers(1, &m_ribbonPool);
    glCreateBuffers(1, &m_ribbonInputs);
    glNamedBufferStorage(m_socketBuffer, sizeof(SocketStrip) * kMaxSocketStrips, nullptr, GL_DYNAMIC_STORAGE_BIT);
    glNamedBufferStorage(m_ribbonPool, 2 * sizeof(glm::vec4) * kRibbonPoints * kMaxRibbons, nullptr, 0);
    glNamedBufferStorage(m_ribbonInputs, sizeof(RibbonCommand) * kMaxRibbons, nullptr, GL_DYNAMIC_STORAGE_BIT);
    m_socketStrips.reserve(kMaxSocketStrips);
    m_ribbonCommands.reserve(kMaxRibbons);
    m_ribbonSlots.resize(kMaxRibbons);
    Reset();
}

CombatVfxSystem::~CombatVfxSystem() {
    glDeleteVertexArrays(1, &m_vao);
    glDeleteBuffers(1, &m_pool);
    glDeleteBuffers(1, &m_socketBuffer);
    glDeleteBuffers(1, &m_ribbonPool);
    glDeleteBuffers(1, &m_ribbonInputs);
}

void CombatVfxSystem::OnResetHistory() {
    Reset();
    m_socketStrips.clear();
    m_ribbonCommands.clear();
    std::fill(m_ribbonSlots.begin(), m_ribbonSlots.end(), RibbonSlot{});
    m_ribbonFrame = 0;
    m_ribbonDrawFrame = 0;
}

void CombatVfxSystem::BeginSocketFrame() {
    m_socketStrips.clear();
    m_ribbonCommands.clear();
    ++m_ribbonFrame;
    m_hasNewRibbon = false;
}

void CombatVfxSystem::QueueSocketBeam(glm::vec3 from, glm::vec3 to, glm::vec3 eye, float width,
                                      glm::vec4 startTint, glm::vec4 endTint, bool highContrast) {
    const auto delta = to - from;
    if (glm::dot(delta, delta) <= 1.0e-7F || m_socketStrips.size() == kMaxSocketStrips) return;
    const auto side = width * Unit(glm::cross(delta, eye - (from + to) * 0.5F),
                                  Unit(glm::cross(delta, glm::vec3{1, 0, 0}), {0, 1, 0}));
    const float style = highContrast ? 2.0F : 0.0F;
    m_socketStrips.push_back({{from - side, style}, {from + side, 0}, {to - side, 0}, {to + side, 0},
                              startTint, endTint});
}

void CombatVfxSystem::QueueBladeStrip(glm::vec3 baseA, glm::vec3 tipA, glm::vec3 baseB, glm::vec3 tipB,
                                      glm::vec4 tintA, glm::vec4 tintB) {
    if (m_socketStrips.size() == kMaxSocketStrips) return;
    m_socketStrips.push_back({{baseA, 1}, {tipA, 0}, {baseB, 0}, {tipB, 0}, tintA, tintB});
}

bool CombatVfxSystem::QueueRibbon(std::size_t slot, td::EntityId owner, glm::vec3 top, glm::vec3 bottom,
                                   glm::vec3 tint, glm::vec4 collider) {
    if (slot >= m_ribbonSlots.size() || m_ribbonCommands.size() >= kMaxRibbons) return false;
    if (glm::distance(top, bottom) < 0.025F) return false;
    auto& previous = m_ribbonSlots[slot];
    const bool reset = previous.owner != owner || previous.frame + 1 != m_ribbonFrame ||
                       previous.frame != m_ribbonDrawFrame;
    previous = {owner, m_ribbonFrame};
    m_hasNewRibbon |= reset;
    m_ribbonCommands.push_back({{top, 0}, {bottom, 0}, {tint, 1}, collider,
                                {static_cast<glm::uint>(slot), reset ? 1U : 0U, 0U, 0U}});
    return true;
}

void CombatVfxSystem::Reset() {
    m_prevTime = -1.0F;
    m_time = 0.0F;
    m_lastEventSimTime = -1.0F;
    m_cursor = m_count = 0;
    m_expires.fill(0);
    m_bursts.clear();
    m_beams.clear();
    m_timed.clear();
    m_towers.clear();
    m_enemies.clear();
    m_pillars.clear();
    m_projectiles.clear();
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glClearNamedBufferData(m_pool, GL_RGBA32F, GL_RGBA, GL_FLOAT, nullptr);
}

void CombatVfxSystem::BurstAt(glm::vec3 p, glm::vec3 velocity, glm::vec3 color, int kind, int count, float life) {
    for (int i = 0; i < count && m_bursts.size() < kCapacity; ++i) {
        const float duration = life * (0.56F + 0.44F * static_cast<float>((i * 13) % 23) / 22.0F);
        const auto seed = static_cast<float>((m_cursor + static_cast<int>(m_bursts.size())) % kCapacity);
        m_bursts.push_back({{p, static_cast<float>(kind)}, {velocity, duration}, {color, seed}});
    }
}

void CombatVfxSystem::Flash(glm::vec3 from, glm::vec3 to, glm::vec3 color, int kind, float width, float life,
                           std::optional<std::uint32_t> target) {
    if (m_timed.size() < kMaxBeams) {
        m_timed.push_back({{{from, static_cast<float>(kind)}, {to, 0}, {color, width}}, m_time, m_time + life, target});
    }
}

void CombatVfxSystem::Snapshot(const Game& game) {
    m_towers.assign(game.Towers().begin(), game.Towers().end());
    m_enemies.assign(game.Enemies().begin(), game.Enemies().end());
    m_pillars.assign(game.Pillars().begin(), game.Pillars().end());
}

void CombatVfxSystem::Observe(const Game& game, float dt) {
    std::vector<bool> matched(m_projectiles.size(), false);
    m_nextProjectiles.clear();
    for (const auto& p : game.Projectiles()) {
        std::size_t best = m_projectiles.size();
        float closest = 2.25F;
        for (std::size_t i = 0; i < m_projectiles.size(); ++i) {
            const auto& old = m_projectiles[i].projectile;
            if (matched[i] || p.arrowVisualId != old.arrowVisualId) continue;
            if (p.arrowVisualId != 0) {
                best = i;
                break;
            }
            if (p.damageOwnerId != old.damageOwnerId || p.targetGeneration != old.targetGeneration ||
                p.targetId != old.targetId || p.pillar != old.pillar) continue;
            const float d = glm::dot(p.position - old.position, p.position - old.position);
            if (d < closest) { closest = d; best = i; }
        }
        const auto forward = ForwardStep(p.source.facing);
        const glm::vec3 facing{forward.x, 0, forward.z};
        const float maxTrail = p.arrowVisualId != 0 ? (p.arrowKind == td::SniperArrowKind::Charged ? 1.15F : 0.92F) : 0.78F;
        glm::vec3 tail = p.position - facing * (p.arrowVisualId != 0 ? 0.36F : 0.24F);
        if (best < m_projectiles.size()) {
            matched[best] = true;
            const auto& old = m_projectiles[best];
            const glm::vec3 delta = p.position - old.projectile.position;
            tail = glm::mix(old.trail, p.position, p.arrowVisualId != 0 ? 0.30F : 0.20F);
            if (glm::length(p.position - tail) > maxTrail) tail = p.position - Unit(delta, facing) * maxTrail;
        }
        m_nextProjectiles.push_back({p, tail});
    }
    for (std::size_t i = 0; i < m_projectiles.size(); ++i) {
        if (matched[i]) continue;
        const auto& p = m_projectiles[i].projectile;
        const auto enemy = std::find_if(game.Enemies().begin(), game.Enemies().end(),
            [&](const auto& e) { return e.id == p.targetId; });
        const glm::vec3 point = enemy != game.Enemies().end() ? game.EnemyDisplayPosition(*enemy) + glm::vec3{0,0.42F,0} : p.position;
        if (glm::distance(point, p.position) < 0.95F) {
            if (p.arrowVisualId != 0) {
                const glm::vec3 arrowColor = p.arrowKind == td::SniperArrowKind::Triple
                    ? glm::vec3{0.66F, 0.44F, 1.0F}
                    : (p.skillShot ? glm::vec3{0.62F, 0.95F, 1.0F} : glm::vec3{0.28F, 0.86F, 1.0F});
                BurstAt(point, {0, 0.72F, 0}, arrowColor, 0, p.skillShot ? 20 : 12, 0.42F);
            } else {
                const bool frost = p.source.preset == TowerPreset::Slow;
                BurstAt(point, {0,0.68F,0}, Color(p.source.preset), frost ? 1 : 0, frost ? 28 : 19, 0.55F);
            }
        }
    }
    m_projectiles.swap(m_nextProjectiles);

    for (const auto& tower : game.Towers()) {
        const auto old = std::find_if(m_towers.begin(), m_towers.end(), [&](const auto& t) { return t.placement.cell == tower.placement.cell; });
        const auto step = ForwardStep(tower.placement.facing);
        const glm::vec3 facing{step.x, 0, step.z};
        const glm::vec3 start = game.TowerBase(tower.placement.cell) + facing * 0.34F + glm::vec3{0,0.63F,0};
        const auto preset = tower.placement.preset;
        const auto color = Color(preset);
        if ((old == m_towers.end() || !old->IsFrozen()) && tower.IsFrozen()) {
            BurstAt(start, {0,0.55F,0}, Color(TowerPreset::Slow), 1, 25, 0.72F);
        }
        if (old == m_towers.end()) continue;
        const bool shot = tower.cooldown > old->cooldown + 1e-4F;
        const bool skill = tower.skillCooldown > old->skillCooldown + 1e-4F;
        if (shot && preset == TowerPreset::Fan) Flash(start, start + facing, color, 1, 1.1F, 0.48F);
        if (skill && preset == TowerPreset::Push) {
            Flash(start, start + facing, color, 2, 0.57F, 0.46F);
            BurstAt(start, facing * 3.0F, color, 4, 28, 0.39F);
        }
        if (skill && preset == TowerPreset::Pull) {
            const Game::Enemy* target = nullptr;
            float nearest = 25.0F;
            for (const auto& e : game.Enemies()) {
                if (!e.forced || !CoversCell(tower.placement, e.forced->source)) continue;
                const float d = glm::distance(start, e.forced->start);
                if (d < nearest) { nearest = d; target = &e; }
            }
            const glm::vec3 end = target ? game.EnemyDisplayPosition(*target) + glm::vec3{0,0.48F,0} : start + facing * 1.8F;
            Flash(start, end, color, 3, 0.12F, 0.50F, target ? std::optional{target->id} : std::nullopt);
        }
    }

    for (const auto& e : game.Enemies()) {
        const auto old = std::find_if(m_enemies.begin(), m_enemies.end(), [&](const auto& a) { return a.id == e.id; });
        if (old == m_enemies.end()) continue;
        const auto p = game.EnemyDisplayPosition(e) + glm::vec3{0,0.46F,0};
        if (e.teleportGeneration > old->teleportGeneration) {
            glm::vec3 warpColor{0.25F, 0.92F, 1.0F};
            for (const auto& portal : game.Portals()) {
                if (game.Grid().WorldToCell(e.position) == portal.exitCell) {
                    warpColor = portal.color;
                    break;
                }
            }
            const glm::vec3 srcPos = old->position + glm::vec3{0.0F, 0.55F, 0.0F};
            const glm::vec3 dstPos = e.position + glm::vec3{0.0F, 0.55F, 0.0F};
            Flash(srcPos, srcPos + glm::vec3{0.0F, 0.65F, 0.0F}, warpColor * 1.4F, 1, 0.68F, 0.48F);
            Flash(dstPos, dstPos + glm::vec3{0.0F, 0.65F, 0.0F}, warpColor * 1.6F, 1, 0.78F, 0.55F);
            BurstAt(srcPos, {0.0F, 0.75F, 0.0F}, warpColor * 1.3F, 3, 24, 0.65F);
            BurstAt(dstPos, {0.0F, 0.95F, 0.0F}, warpColor * 1.5F, 3, 30, 0.78F);
        }
        if (old->airdropRemaining > 0.0F && e.airdropRemaining <= 0.0F) {
            const glm::vec3 impact = e.position + glm::vec3{0.0F, 0.14F, 0.0F};
            // Landing shockwave ring + warm dust cloud & kinetic spark burst!
            Flash(impact, impact + glm::vec3{0.0F, 0.28F, 0.0F}, {1.00F, 0.56F, 0.20F}, 1, 1.38F, 0.52F);
            Flash(impact, impact + glm::vec3{0.0F, 0.48F, 0.0F}, {1.00F, 0.84F, 0.52F}, 2, 0.96F, 0.44F);
            BurstAt(impact, {0.0F, 1.35F, 0.0F}, {0.66F, 0.54F, 0.40F}, 2, 42, 1.35F);
            BurstAt(impact, {0.0F, 1.95F, 0.0F}, {1.00F, 0.62F, 0.24F}, 0, 24, 0.65F);
        }
        if (e.hitFlashRemaining > old->hitFlashRemaining + 1e-4F || e.health < old->health) {
            BurstAt(p, {0,0.5F,0}, e.slowedRemaining > old->slowedRemaining ? Color(TowerPreset::Slow) : glm::vec3{0.20F,0.70F,1.0F},
                    e.slowedRemaining > old->slowedRemaining ? 1 : 0, 12, 0.44F);
        }
        if (e.forced && (!old->forced || e.forced->elapsed < old->forced->elapsed) && e.forced->elapsed < 0.12F) {
            const auto velocity = Unit(e.forced->end - e.forced->start, {0,0,1});
            const float speed = glm::distance(e.position, old->position) / std::max(dt, 0.005F);
            BurstAt(p, velocity * std::clamp(speed, 1.8F, 5.2F), {0.43F,0.85F,1.0F}, 4, 22, 0.42F);
        }
    }
    const auto goals = game.Goals();
    for (const auto& e : m_enemies) {
        const bool nearAnyGoal = std::any_of(goals.begin(), goals.end(), [&](TileCoord g) {
            return glm::distance(e.position, game.Grid().CellCenter(g)) <= 0.62F;
        });
        if (std::none_of(game.Enemies().begin(), game.Enemies().end(), [&](const auto& a) { return a.id == e.id; }) &&
            !nearAnyGoal) {
            BurstAt(e.position + glm::vec3{0,0.50F,0}, {0,0.95F,0}, {0.89F,0.39F,1.0F}, 3, 34, 0.83F);
        }
    }
    for (const auto& pillar : game.Pillars()) {
        const auto old = std::find_if(m_pillars.begin(), m_pillars.end(), [&](const auto& a) { return a.cell == pillar.cell; });
        if (old == m_pillars.end() || old->collapsed || !pillar.collapsed) continue;
        const auto falling = pillar.fallStep ? pillar.fallStep : old->fallStep;
        const glm::vec3 direction = falling ? glm::vec3{falling->x, 0, falling->z} : glm::vec3{0,0,1};
        const auto center = game.Grid().CellCenter(pillar.cell) + glm::vec3{0,0.13F,0};
        for (float d : {0.18F,0.68F,1.18F,1.68F}) {
            BurstAt(center + direction * d, direction * 0.38F, {0.54F,0.43F,0.32F}, 2, 31, 1.85F);
            BurstAt(center + direction * d, direction * 1.8F, {1.0F,0.56F,0.27F}, 0, 14, 0.69F);
        }
    }
    // Phase 2D-1a: Observe newly published M1 tower visual events for GPU spark bursts (read-only).
    const float simNow = game.SimTime();
    if (m_lastEventSimTime < 0.0F) {
        m_lastEventSimTime = simNow;
    } else if (dt > 0.0F) {
        for (const auto& ev : game.GetCombatVisualEvents()) {
            if (ev.durationSec <= 0.0F) continue;
            if (ev.spawnSimTime <= m_lastEventSimTime || ev.spawnSimTime > simNow) continue;
            const bool skill = (ev.flags & td::CombatVisualEvent::kSkill) != 0;
            switch (ev.kind) {
                case td::CombatVfxKind::SniperPierceHit:
                    BurstAt(ev.startPos, ev.normal * 2.2F + glm::vec3{0, 0.55F, 0},
                            skill ? glm::vec3{0.72F, 0.94F, 1.0F} : glm::vec3{0.34F, 0.88F, 1.0F},
                            0, skill ? 22 : 14, 0.42F);
                    break;
                case td::CombatVfxKind::GuardSkillBurst: {
                    const bool fullCharge = (ev.flags & td::CombatVisualEvent::kCritical) != 0;
                    const glm::vec3 dir = Unit({ev.normal.x, 0.0F, ev.normal.z}, {0, 0, 1});
                    BurstAt(ev.startPos, dir * 2.4F + glm::vec3{0, 1.35F, 0},
                            fullCharge ? glm::vec3{1.0F, 0.62F, 0.14F} : glm::vec3{1.0F, 0.42F, 0.08F},
                            0, fullCharge ? 36 : 24, 0.58F);
                    break;
                }
                case td::CombatVfxKind::GuardSwordWave:
                    BurstAt(ev.startPos, ev.normal * 3.1F + glm::vec3{0, 0.45F, 0},
                            {1.0F, 0.52F, 0.12F}, 0, 14, 0.36F);
                    break;
                case td::CombatVfxKind::DefenderSkillWave:
                    BurstAt(ev.startPos + glm::vec3{0, 0.25F, 0}, {0, 1.05F, 0},
                            {0.42F, 0.96F, 0.62F}, 3, 28, 0.72F);
                    break;
                case td::CombatVfxKind::DefenderRecall:
                    BurstAt(ev.startPos + glm::vec3{0, 0.45F, 0}, {0, 1.0F, 0},
                            {0.32F, 0.96F, 0.88F}, 3, 18, 0.52F);
                    BurstAt(ev.endPos + glm::vec3{0, 0.45F, 0}, {0, 1.15F, 0},
                            {0.84F, 0.99F, 1.0F}, 3, 22, 0.56F);
                    break;
                case td::CombatVfxKind::VanguardSlamWave:
                    BurstAt(ev.startPos + glm::vec3{0, 0.14F, 0}, ev.normal * 1.9F + glm::vec3{0, 0.95F, 0},
                            {0.34F, 0.84F, 1.0F}, 0, 18, 0.44F);
                    break;
                case td::CombatVfxKind::VanguardSkillCall:
                    BurstAt(ev.startPos + glm::vec3{0, 0.25F, 0}, {0, 1.45F, 0},
                            {1.00F, 0.78F, 0.24F}, 3, 28, 0.68F);
                    BurstAt(ev.endPos, {0, 1.85F, 0}, {1.00F, 0.92F, 0.46F}, 0, 18, 0.54F);
                    break;
                case td::CombatVfxKind::MedicSkillBurst:
                    BurstAt(ev.startPos + glm::vec3{0, 0.35F, 0}, {0, 1.15F, 0},
                            {0.16F, 1.00F, 0.66F}, 3, 30, 0.68F);
                    break;
                case td::CombatVfxKind::MedicCleanse:
                    BurstAt(ev.endPos + glm::vec3{0, 0.42F, 0}, {0, 1.35F, 0},
                            {0.78F, 1.00F, 0.92F}, 3, 20, 0.52F);
                    break;
                case td::CombatVfxKind::SupporterSkillWave: {
                    const bool weightless = (ev.flags & td::CombatVisualEvent::kVariant) != 0;
                    const glm::vec3 col = weightless ? glm::vec3{0.98F, 0.82F, 0.34F}
                                                     : glm::vec3{0.64F, 0.52F, 1.00F};
                    BurstAt(ev.startPos + glm::vec3{0, 0.62F, 0}, {0, 1.10F, 0},
                            col, 3, ev.slotIndex == 1 ? 26 : 18, 0.62F);
                    break;
                }
                case td::CombatVfxKind::SpecialistWindWave: {
                    const bool pull = (ev.flags & td::CombatVisualEvent::kVariant) != 0;
                    const glm::vec3 dir = Unit(ev.normal, {0, 0, 1});
                    const glm::vec3 col = pull ? glm::vec3{0.66F, 0.48F, 1.00F}
                                               : glm::vec3{0.28F, 0.92F, 1.00F};
                    BurstAt(pull ? ev.endPos + glm::vec3{0, 0.35F, 0} : ev.startPos + glm::vec3{0, 0.42F, 0},
                            dir * (pull ? -2.2F : 3.2F) + glm::vec3{0, 0.48F, 0},
                            col, 4, skill ? 28 : 16, skill ? 0.48F : 0.38F);
                    break;
                }
                case td::CombatVfxKind::SpecialistWallSlam:
                    BurstAt(ev.startPos, ev.normal * 2.4F + glm::vec3{0, 1.25F, 0},
                            {1.00F, 0.48F, 0.16F}, 0, 26, 0.48F);
                    BurstAt(ev.startPos, ev.normal * 1.4F + glm::vec3{0, 0.70F, 0},
                            {0.24F, 0.84F, 1.00F}, 0, 12, 0.36F);
                    break;
                case td::CombatVfxKind::SpecialistPitVortex:
                    BurstAt(ev.endPos + glm::vec3{0, 0.15F, 0}, {0, 1.25F, 0},
                            {0.44F, 0.86F, 1.00F}, 3, 22, 0.56F);
                    break;
                default:
                    break;
            }
        }
        // Guard 10s liberation ambient ember sparks (deterministic AnimationTime ticks, zero drift on pause).
        const int prevEmberTick = static_cast<int>(std::floor((simNow - dt) * 10.0F));
        const int currEmberTick = static_cast<int>(std::floor(simNow * 10.0F));
        if (currEmberTick > prevEmberTick) {
            for (const auto& tower : game.Towers()) {
                if (!tower.m1Combat || tower.cls != td::TowerClass::Guard || !tower.combat.skillActive) continue;
                const glm::vec3 base = game.TowerBase(tower.placement.cell) + glm::vec3{0.0F, 0.58F, 0.0F};
                BurstAt(base, {0.0F, 0.95F, 0.0F}, {1.0F, 0.46F, 0.10F}, 3, 2, 0.62F);
            }
        }
        m_lastEventSimTime = simNow;
    }

    if (!game.Level().fungiProps.empty() && dt > 0.0F) {
        const auto& props = game.Level().fungiProps;
        const int prevTick = static_cast<int>(std::floor((m_time - dt) * 14.0F));
        const int currTick = static_cast<int>(std::floor(m_time * 14.0F));
        for (int tick = prevTick + 1; tick <= currTick && !props.empty(); ++tick) {
            const auto& prop = props[static_cast<std::size_t>((tick * 17) % static_cast<int>(props.size()))];
            if (prop.kind == FungiKind::Cluster && (tick % 3 != 0)) continue;
            const glm::vec3 base = game.Grid().CellCenter(prop.cell) + glm::vec3{prop.offsetXZ.x, 0.0F, prop.offsetXZ.y};
            const float h = (prop.kind == FungiKind::StainedGlass ? 1.15F : (prop.kind == FungiKind::Jelly ? 0.80F : 0.35F)) * prop.scale;
            const float ang = static_cast<float>((tick * 73) % 360) * 0.01745329F;
            const float rad = 0.16F + 0.34F * static_cast<float>((tick * 29) % 11) / 10.0F;
            const glm::vec3 spawn = base + glm::vec3{std::cos(ang) * rad, h, std::sin(ang) * rad};
            BurstAt(spawn, {0.0F, 0.34F, 0.0F}, prop.color * 1.15F, 3, 1, 2.35F);
        }
    }
    Snapshot(game);
}

void CombatVfxSystem::Update(const Game& game, bool enabled, GLuint terrain, glm::vec3 gridTransform) {
    const float now = game.GetEnvironment().AnimationTime();
    if (now < m_prevTime || (!enabled && m_prevTime >= 0.0F)) Reset();
    if (!enabled) return;
    const float dt = m_prevTime < 0.0F || game.IsPaused() ? 0.0F : now - m_prevTime;
    if (m_prevTime < 0.0F) {
        Observe(game, 0.0F);
    } else if (dt <= 0.0F) {
        if (!m_beams.empty()) m_instances.Upload(m_beams.data(), m_beams.size() * sizeof(Beam));
        return;
    }
    m_prevTime = now;
    m_time += dt;
    if (dt > 0.0F) Observe(game, dt);
    m_timed.erase(std::remove_if(m_timed.begin(), m_timed.end(), [&](const auto& b) { return b.end <= m_time; }), m_timed.end());
    m_beams.clear();
    for (const auto& shot : m_projectiles) {
        if (m_beams.size() == kMaxBeams) break;
        if (shot.projectile.arrowVisualId != 0) {
            const auto kind = shot.projectile.arrowKind;
            const glm::vec3 tint = kind == td::SniperArrowKind::Triple
                ? glm::vec3{0.66F, 0.44F, 1.0F}
                : (kind == td::SniperArrowKind::Charged
                    ? glm::vec3{0.76F, 0.96F, 1.0F}
                    : (shot.projectile.skillShot ? glm::vec3{0.58F, 0.95F, 1.0F}
                                                 : glm::vec3{0.28F, 0.86F, 1.0F}));
            const float width = kind == td::SniperArrowKind::Charged ? 0.095F
                : (shot.projectile.skillShot ? 0.072F : 0.056F);
            m_beams.push_back({{shot.trail, 0}, {shot.projectile.position, 0}, {tint, width}});
            continue;
        }
        const auto type = shot.projectile.source.preset;
        m_beams.push_back({{shot.trail, 0}, {shot.projectile.position, 0},
                           {Color(type), type == TowerPreset::Slow ? 0.105F : 0.084F}});
    }
    for (const auto& b : m_timed) {
        if (m_beams.size() == kMaxBeams) break;
        auto beam = b.beam;
        beam.toAge.w = (m_time - b.start) / (b.end - b.start);
        if (b.target) {
            const auto enemy = std::find_if(game.Enemies().begin(), game.Enemies().end(),
                                            [&](const auto& e) { return e.id == *b.target; });
            if (enemy != game.Enemies().end()) {
                beam.toAge = {game.EnemyDisplayPosition(*enemy) + glm::vec3{0,0.48F,0}, beam.toAge.w};
            }
        }
        m_beams.push_back(beam);
    }
    if (!m_beams.empty()) m_instances.Upload(m_beams.data(), m_beams.size() * sizeof(Beam));

    if (m_bursts.empty() && (dt <= 0.0F || m_count == 0)) return;
    const int spawned = static_cast<int>(m_bursts.size());
    if (spawned > 0) {
        m_spawn.Upload(m_bursts.data(), m_bursts.size() * sizeof(Burst));
        m_spawn.Bind(kSpawns);
    } else {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSpawns, 0);
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kParticles, m_pool);
    m_compute.Use();
    m_compute.SetInt("uStart", m_cursor);
    m_compute.SetInt("uCount", spawned);
    m_compute.SetFloat("uDt", dt);
    m_compute.SetFloat("uSeedTime", m_time);
    m_compute.SetVec3("uGrid", gridTransform);
    const auto wind = game.GetEnvironment().WindAt({0,0});
    m_compute.SetVec3("uWind", {wind.x, 0, wind.y});
    glBindTextureUnit(3, terrain);
    glDispatchCompute(kCapacity / 128, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    glBindTextureUnit(3, 0);
    for (int i = 0; i < spawned; ++i) {
        m_expires[(m_cursor + i) % kCapacity] = m_time + m_bursts[i].velocityLife.w;
    }
    m_cursor = (m_cursor + spawned) % kCapacity;
    m_count = static_cast<int>(std::count_if(m_expires.begin(), m_expires.end(), [&](float end) { return end > m_time; }));
    m_bursts.clear();
}

void CombatVfxSystem::BeginOit(glm::ivec2 size, GLuint depth, GLuint reactiveMask) {
    if (!m_target || m_target->size != size) m_target = std::make_unique<Target>(size);
    auto& t = *m_target;
    if (t.depth != depth) {
        t.depth = depth;
        glNamedFramebufferTexture(t.fbo, GL_DEPTH_ATTACHMENT, depth, 0);
        if (glCheckNamedFramebufferStatus(t.fbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            throw std::runtime_error("Incomplete WBOIT framebuffer");
        }
    }
    constexpr GLenum outputs[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
    glNamedFramebufferTexture(t.fbo, GL_COLOR_ATTACHMENT2, reactiveMask, 0);
    glNamedFramebufferDrawBuffers(t.fbo, reactiveMask ? 3 : 2, outputs);
    constexpr float zero[4]{}, one[4]{1,1,1,1};
    glClearNamedFramebufferfv(t.fbo, GL_COLOR, 0, zero);
    glClearNamedFramebufferfv(t.fbo, GL_COLOR, 1, one);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunci(0, GL_ONE, GL_ONE);
    glBlendFunci(1, GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
    if (reactiveMask) glBlendEquationi(2, GL_MAX);
}

void CombatVfxSystem::Resolve(GLuint scene) {
    glNamedFramebufferDrawBuffers(m_target->fbo, 2,
                                  std::array<GLenum, 2>{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}.data());
    glNamedFramebufferTexture(m_target->fbo, GL_COLOR_ATTACHMENT2, 0, 0);
    glBlendEquationi(2, GL_FUNC_ADD);
    glBindFramebuffer(GL_FRAMEBUFFER, scene);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    m_composite.Use();
    glBindTextureUnit(0, m_target->accum.Id());
    glBindTextureUnit(1, m_target->reveal.Id());
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTextures(0, 2, nullptr);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

void CombatVfxSystem::Draw(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye,
                           GLuint depth, bool oit, float glow) const {
    const auto prepare = [&](const Shader& shader) {
        shader.Use();
        shader.SetMat4("uViewProj", projection * view);
        shader.SetVec3("uEye", eye);
        shader.SetVec3("uRight", {view[0][0], view[1][0], view[2][0]});
        shader.SetVec3("uUp", {view[0][1], view[1][1], view[2][1]});
        shader.SetVec3("uProjZ", {projection[2][2], projection[3][2], 0});
        shader.SetFloat("uGlow", glow);
        shader.SetInt("uOit", oit);
    };
    glBindTextureUnit(5, depth);
    glBindVertexArray(m_vao);
    if (m_count > 0) {
        prepare(m_particles);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kParticles, m_pool);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, kCapacity);
    }
    if (!m_beams.empty()) {
        prepare(m_effects);
        m_effects.SetInt("uSocketDrawMode", 0);
        m_instances.Bind(kBeams);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 72, EffectCount());
    }
    glBindVertexArray(0);
    glBindTextureUnit(5, 0);
}

void CombatVfxSystem::DrawSockets(const glm::mat4& viewProjection, glm::vec3 eye, glm::vec3 right,
                                 bool oit, float simDt, float simTime, glm::vec2 wind) const {
    if (!HasSocketDraws()) return;
    GLint program = 0, vao = 0, buffers[3]{};
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, kSocketStrips, &buffers[0]);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, kRibbonParticles, &buffers[1]);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, kRibbonCommands, &buffers[2]);
    const bool cull = glIsEnabled(GL_CULL_FACE) != GL_FALSE;
    glDisable(GL_CULL_FACE);
    if (!m_ribbonCommands.empty()) {
        m_ribbonDrawFrame = m_ribbonFrame;
        glNamedBufferSubData(m_ribbonInputs, 0, m_ribbonCommands.size() * sizeof(RibbonCommand),
                             m_ribbonCommands.data());
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kRibbonCommands, m_ribbonInputs);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kRibbonParticles, m_ribbonPool);
        if (simDt > 0.0F || m_hasNewRibbon) {
            const auto count = static_cast<int>(m_ribbonCommands.size());
            m_compute.Use();
            m_compute.SetInt("uRibbonSolve", count);
            m_compute.SetFloat("uDt", std::clamp(simDt, 0.0F, 0.05F));
            m_compute.SetFloat("uSeedTime", simTime);
            m_compute.SetVec3("uWind", {wind.x, 0.0F, wind.y});
            glDispatchCompute(static_cast<GLuint>((count + 127) / 128), 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
            m_compute.SetInt("uRibbonSolve", 0);
        }
    }
    glBindVertexArray(m_vao);
    m_effects.Use();
    m_effects.SetMat4("uViewProj", viewProjection);
    m_effects.SetVec3("uEye", eye);
    m_effects.SetVec3("uRight", right);
    m_effects.SetInt("uOit", oit);
    if (!m_socketStrips.empty()) {
        glNamedBufferSubData(m_socketBuffer, 0, m_socketStrips.size() * sizeof(SocketStrip), m_socketStrips.data());
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSocketStrips, m_socketBuffer);
        m_effects.SetInt("uSocketDrawMode", 1);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(m_socketStrips.size()));
    }
    if (!m_ribbonCommands.empty()) {
        m_effects.SetInt("uSocketDrawMode", 2);
        glDrawArraysInstanced(GL_TRIANGLES, 0, static_cast<GLsizei>(kRibbonPoints * 6),
                              static_cast<GLsizei>(m_ribbonCommands.size()));
    }
    m_effects.SetInt("uSocketDrawMode", 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSocketStrips, static_cast<GLuint>(buffers[0]));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kRibbonParticles, static_cast<GLuint>(buffers[1]));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kRibbonCommands, static_cast<GLuint>(buffers[2]));
    glBindVertexArray(static_cast<GLuint>(vao));
    glUseProgram(static_cast<GLuint>(program));
    if (cull) glEnable(GL_CULL_FACE);
}

const Shader& CombatVfxSystem::Ice(const glm::mat4& viewProj, const glm::vec3& eye, const glm::vec3& sun,
                                   GLuint color, GLuint depth, bool oit, const CombatVfxSettings& settings) const {
    m_ice.Use();
    m_ice.SetMat4("uViewProj", viewProj);
    m_ice.SetVec3("uEye", eye);
    m_ice.SetVec3("uSun", sun);
    m_ice.SetInt("uOit", oit);
    const bool refract = settings.refraction && color != 0 && depth != 0;
    m_ice.SetInt("uRefract", refract);
    m_ice.SetFloat("uDispersion", settings.dispersion);
    if (refract) {
        glBindTextureUnit(4, color);
        glBindTextureUnit(5, depth);
    }
    return m_ice;
}
