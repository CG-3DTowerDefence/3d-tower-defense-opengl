// 阶段一：渲染层只读快照的采集实现（零 GL 依赖）。
#include "Game.h"
#include "TowerRange.h"

#include <algorithm>

namespace {

std::size_t ClassIndex(td::TowerClass cls) {
    return static_cast<std::size_t>(cls);
}

} // namespace

void Game::PushCombatVisualEvent(td::CombatVisualEvent event, float delay) {
    event.spawnSimTime = SimTime() + delay;
    if (m_combatVisualEvents[m_nextCombatVisualEvent].durationSec > 0.0F) ++m_visualEventOverwrites;
    m_combatVisualEvents[m_nextCombatVisualEvent] = event;
    m_nextCombatVisualEvent = (m_nextCombatVisualEvent + 1) % m_combatVisualEvents.size();
}

void Game::RecordMedicBeam(const Tower& medic, const Tower& patient, std::uint8_t slot, std::uint8_t flags) {
    PushCombatVisualEvent({td::CombatVfxKind::MedicHealBeam, medic.combat.id,
        patient.combat.id, TowerBase(medic.placement.cell) + glm::vec3{0, 0.92F, 0},
        TowerBase(patient.placement.cell) + glm::vec3{0, 0.53F, 0}, {0, 1, 0}, 0.0F, 0.35F, slot, flags});
}

void Game::CollectCasterDroneSnapshots(std::vector<td::CasterDroneSnapshot>& out) const {
    out.clear();
    for (const Tower& tower : m_towers) {
        if (!tower.m1Combat || tower.cls != td::TowerClass::Caster) continue;
        // 母塔指令：Focus = 集火（三猫协同聚焦），Disperse = 分散（三猫分翼扫射）
        const auto effectiveMode = td::EffectiveTowerMode(tower.cls,
            tower.combat.skillActive ? tower.combat.activeSkillMode : tower.combat.mode);
        const bool focus = effectiveMode == td::TowerMode::Caster_Focus;
        const bool attacking = tower.combat.state == td::TowerState::Attacking;
        const bool launched = attacking && tower.combat.eventFired;
        constexpr float kReturnTime = 0.24F;
        constexpr float kLaunchRamp = 0.24F;
        constexpr float kDroneAttackDuration = td::FrameToSec(24); // drone_carlton_pbr.glb Attack 0-24f (0.80s)
        constexpr float kDroneCastStart = td::FrameToSec(9);       // 独立猫 10f (0.333s) 施法光束窗口
        constexpr float kDroneCastDuration = 0.26F;
        const bool returning = tower.combat.state == td::TowerState::Idle && tower.combat.eventFired &&
            tower.combat.animTimeSec < kReturnTime;
        const float eventTime = td::FrameToSec(td::GetAttackTiming(tower.cls, effectiveMode).eventFrame);
        const float sinceEvent = launched ? std::max(0.0F, tower.combat.animTimeSec - eventTime) : 0.0F;

        float flight = 0.0F;
        float flightDeriv = 0.0F; // >0 起飞前冲，<0 返航回收
        if (launched) {
            const float u = std::clamp(sinceEvent / kLaunchRamp, 0.0F, 1.0F);
            flight = u * u * (3.0F - 2.0F * u);
            flightDeriv = 6.0F * u * (1.0F - u);
        } else if (returning) {
            const float u = std::clamp(tower.combat.animTimeSec / kReturnTime, 0.0F, 1.0F);
            flight = 1.0F - u * u * (3.0F - 2.0F * u);
            flightDeriv = -6.0F * u * (1.0F - u);
        } else if (tower.combat.skillActive) {
            // 6.0s 技能期母塔参战期间，三猫保持外展环伺，不瞬间跳回停靠位
            flight = 0.72F;
            flightDeriv = 0.0F;
        }
        const bool deployed = launched || returning || tower.combat.skillActive;

        const TileCoord axis = ForwardStep(tower.placement.facing);
        const glm::vec3 forward{static_cast<float>(axis.x), 0.0F, static_cast<float>(axis.z)};
        const glm::vec3 right{-forward.z, 0.0F, forward.x};
        const glm::vec3 base = TowerBase(tower.placement.cell);

        // 只读收集当前母塔射程内最多 3 个优先目标，供独立猫 10f 施法光束对齐
        std::array<glm::vec3, 3> targets{};
        std::size_t targetCount = 0;
        for (const Projectile& proj : m_projectiles) {
            if (proj.damageOwnerId != tower.combat.id) continue;
            if (const Enemy* e = FindEnemy(proj.targetId)) {
                const glm::vec3 center = EnemyDisplayPosition(*e) + glm::vec3{0.0F, kEnemyCenterHeight, 0.0F};
                bool dup = false;
                for (std::size_t k = 0; k < targetCount; ++k) {
                    if (glm::dot(targets[k] - center, targets[k] - center) < 0.01F) {
                        dup = true;
                        break;
                    }
                }
                if (!dup && targetCount < targets.size()) {
                    targets[targetCount++] = center;
                }
            }
        }
        if (targetCount == 0 && (launched || tower.combat.skillActive)) {
            for (const Enemy& enemy : m_enemies) {
                if (targetCount >= targets.size()) break;
                if (!enemy.CanAcquireEnemy()) continue;
                if (!td::IsTargetInTowerRange(td::TowerClass::Caster, effectiveMode,
                                              tower.placement.cell, tower.placement.facing,
                                              tower.combat.skillActive, m_grid, base,
                                              enemy.position, kEnemyHalfWidth, enemy.isFlying)) {
                    continue;
                }
                targets[targetCount++] = EnemyDisplayPosition(enemy) + glm::vec3{0.0F, kEnemyCenterHeight, 0.0F};
            }
        }

        const float simNow = m_environment.AnimationTime();
        for (int slot = 0; slot < 3; ++slot) {
            const float lane = static_cast<float>(slot - 1);
            const float hoverBob = 0.055F * std::sin(simNow * 3.8F + lane * 1.45F);
            const float lateralSpread = focus ? glm::mix(0.24F, 0.34F, flight)
                                              : glm::mix(0.24F, 0.56F, flight);
            const float forwardReach = (focus ? 0.84F : 0.72F) * flight +
                                       (slot == 1 ? 0.14F * flight : 0.0F);
            const glm::vec3 deployedPos = base + right * (lane * lateralSpread) +
                forward * forwardReach + glm::vec3{0.0F, 0.88F + 0.24F * flight + hoverBob * flight, 0.0F};

            // 目标朝向与速度平滑俯仰/侧倾
            glm::vec3 aimDir = forward;
            glm::vec3 targetPos = base + forward * 2.2F + glm::vec3{0.0F, 0.45F, 0.0F};
            if (targetCount > 0) {
                targetPos = focus ? targets[0] : targets[static_cast<std::size_t>(slot) % targetCount];
                const glm::vec3 toTarget = targetPos - deployedPos;
                const glm::vec2 flat{toTarget.x, toTarget.z};
                if (glm::dot(flat, flat) > 1.0e-4F) {
                    aimDir = glm::normalize(glm::vec3{flat.x, 0.0F, flat.y});
                }
            }
            const glm::vec3 blendedDir = glm::normalize(glm::mix(forward, aimDir, 0.75F * flight));

            td::CasterDroneSnapshot snap;
            snap.ownerId = tower.combat.id;
            snap.slotIndex = static_cast<std::uint8_t>(slot);
            snap.worldPos = deployedPos;
            snap.yawRad = std::atan2(blendedDir.x, blendedDir.z) + td::ClassModelYawOffset(td::TowerClass::Caster);
            snap.pitchRad = std::clamp(flightDeriv * 0.22F, -0.26F, 0.34F);
            snap.bankRad = lane * (0.14F * flightDeriv + 0.07F * std::sin(simNow * 3.1F + lane));
            snap.flightRatio = flight;
            snap.deployed = deployed;
            snap.attacking = launched;
            snap.focusMode = focus;
            snap.skillActive = tower.combat.skillActive;
            // 独立猫 24f Attack (0.80s) 与 45f Idle (1.50s) 独立采样时基
            const float slotStagger = focus ? (static_cast<float>(slot) * 0.035F) : (std::abs(lane) * 0.04F);
            const float droneAttackTime = std::clamp(sinceEvent - slotStagger, 0.0F, kDroneAttackDuration);
            snap.animTimeSec = launched ? droneAttackTime : (simNow + static_cast<float>(slot) * 0.45F);
            snap.rampStacks = static_cast<std::uint8_t>(
                std::clamp(focus ? tower.focusStacks : (tower.combat.skillActive ? 3 : 0), 0, 5));
            const float beamElapsed = droneAttackTime - kDroneCastStart;
            snap.hasBeam = launched && targetCount > 0 &&
                           beamElapsed >= 0.0F && beamElapsed < kDroneCastDuration;
            snap.beamAge = snap.hasBeam ? std::clamp(beamElapsed / kDroneCastDuration, 0.0F, 1.0F) : 0.0F;
            snap.targetPos = targetPos;
            out.push_back(snap);
        }
    }
}

void Game::CollectPhantomSteedSnapshots(std::vector<td::PhantomSteedSnapshot>& out) const {
    out.clear();
    for (const StampedeHorse& horse : m_stampedes) {
        if (!horse.alive || horse.step == 0 || !m_grid.Contains(horse.cell)) continue;
        td::PhantomSteedSnapshot snap;
        snap.ownerId = horse.ownerId;
        const TileCoord previous = horse.pathLen > 0
            ? horse.prevCell
            : TileCoord{horse.cell.x - horse.axis.x, horse.cell.z - horse.axis.z};
        const glm::vec3 current = m_grid.CellCenter(horse.cell);
        const float fraction = 1.0F - std::clamp(horse.delay / StampedeHorse::kCellTravelSeconds, 0.0F, 1.0F);
        snap.worldPos = m_grid.Contains(previous) ? glm::mix(m_grid.CellCenter(previous), current, fraction) : current;
        const glm::vec2 dir{static_cast<float>(horse.axis.x), static_cast<float>(horse.axis.z)};
        snap.yawRad = std::atan2(dir.x, dir.y) + td::ClassModelYawOffset(td::TowerClass::Vanguard);
        snap.isSkillSteed = true;
        const float travelled = (static_cast<float>(horse.step - 1) + fraction) / 8.0F;
        snap.lifeRatio = std::clamp(1.0F - travelled, 0.0F, 1.0F);
        snap.steedKey = (static_cast<std::uint64_t>(horse.sid) << 16U) |
                        (static_cast<std::uint64_t>(horse.horseIndex) << 8U) | 0x01ULL;
        snap.horseIndex = horse.horseIndex;
        snap.animTimeSec = (static_cast<float>(horse.step - 1) + fraction) * StampedeHorse::kCellTravelSeconds +
                           0.14F * static_cast<float>(horse.horseIndex);
        out.push_back(snap);
    }
    for (const Tower& tower : m_towers) {
        if (!tower.m1Combat || tower.cls != td::TowerClass::Vanguard) continue;
        const auto& trace = tower.attackVisual;
        const float elapsed = m_environment.AnimationTime() - trace.startTime;
        if (trace.startTime < 0.0F || elapsed < 0.0F || elapsed >= td::kPhantomSteedTravelSec) continue;
        const float progress = elapsed / td::kPhantomSteedTravelSec;
        const glm::vec3 delta = trace.to - trace.from;
        const TileCoord facing = ForwardStep(tower.placement.facing);
        const float yaw = (delta.x * delta.x + delta.z * delta.z > 1.0e-5F
            ? std::atan2(delta.x, delta.z) : std::atan2(static_cast<float>(facing.x), static_cast<float>(facing.z)))
            + td::ClassModelYawOffset(td::TowerClass::Vanguard);
        const std::uint64_t normalKey = (static_cast<std::uint64_t>(tower.combat.id) << 8U) | 0xFEULL;
        out.push_back({tower.combat.id, glm::mix(trace.from, trace.to, progress), yaw, false,
                       1.0F - progress, normalKey, 0, elapsed});
    }
}

void Game::CollectGoldenTileSnapshots(std::vector<td::GoldenTileSnapshot>& out) const {
    out.clear();
    out.reserve(m_goldenTiles.size());
    for (const GoldenTile& tile : m_goldenTiles) {
        td::GoldenTileSnapshot snap;
        snap.cellX = tile.cell.x;
        snap.cellZ = tile.cell.z;
        snap.tileHeight = m_grid.Contains(tile.cell) ? m_grid.At(tile.cell).height : 0.0F;
        snap.lingering = tile.decaying;
        snap.lingerRatio = tile.decaying ? std::clamp(tile.lingerRemaining / 4.0F, 0.0F, 1.0F) : 1.0F;
        out.push_back(snap);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.cellZ != b.cellZ) return a.cellZ < b.cellZ;
        if (a.cellX != b.cellX) return a.cellX < b.cellX;
        if (a.lingering != b.lingering) return !a.lingering;
        return a.lingerRatio > b.lingerRatio;
    });
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.cellX == b.cellX && a.cellZ == b.cellZ;
    }), out.end());
}

td::ClassRedeploySnapshot Game::GetRedeploySnapshotM1(td::TowerClass cls) const {
    td::ClassRedeploySnapshot snap;
    snap.cls = cls;
    snap.deployCost = td::kTowerSpecs[ClassIndex(cls)].deployCost;
    snap.remainingSec = m_redeployM1[ClassIndex(cls)];
    snap.reducedSec = m_redeployReducedM1[ClassIndex(cls)];
    return snap;
}
