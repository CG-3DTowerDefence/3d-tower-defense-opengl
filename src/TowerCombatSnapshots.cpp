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
        // 母塔指令：Focus = 集火（三猫轮转出击），Disperse = 分散（三猫各自锁敌）
        const bool disperse = tower.combat.mode == td::TowerMode::Caster_Disperse;
        const bool attacking = tower.combat.state == td::TowerState::Attacking;
        const bool launched = attacking && tower.combat.eventFired;
        constexpr float returnTime = 0.22F;
        const bool returning = tower.combat.state == td::TowerState::Idle && tower.combat.eventFired &&
            tower.combat.animTimeSec < returnTime;
        const float eventTime = td::FrameToSec(td::GetAttackTiming(tower.cls, tower.combat.mode).eventFrame);
        const float flight = launched ? glm::smoothstep(0.0F, 0.27F, tower.combat.animTimeSec - eventTime)
                                      : (returning ? 1.0F - glm::smoothstep(0.0F, returnTime, tower.combat.animTimeSec)
                                                   : 0.0F);
        const TileCoord axis = ForwardStep(tower.placement.facing);
        const glm::vec3 forward{static_cast<float>(axis.x), 0.0F, static_cast<float>(axis.z)};
        const glm::vec3 right{-forward.z, 0.0F, forward.x};
        const glm::vec3 base = TowerBase(tower.placement.cell);
        for (int slot = 0; slot < 3; ++slot) {
            td::CasterDroneSnapshot snap;
            snap.ownerId = tower.combat.id;
            snap.slotIndex = static_cast<std::uint8_t>(slot);
            snap.worldPos = base + right * (static_cast<float>(slot - 1) * glm::mix(0.22F, 0.37F, flight)) +
                            forward * (0.73F * flight) + glm::vec3{0.0F, 0.86F + 0.22F * flight, 0.0F};
            snap.yawRad = std::atan2(forward.x, forward.z) + td::ClassModelYawOffset(td::TowerClass::Caster);
            snap.deployed = launched || returning;
            snap.attacking = attacking;
            snap.animTimeSec = tower.combat.animTimeSec;
            snap.rampStacks = static_cast<std::uint8_t>(
                std::clamp(disperse ? 0 : tower.focusStacks, 0, 5));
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
        out.push_back({tower.combat.id, glm::mix(trace.from, trace.to, progress), yaw, false, 1.0F - progress});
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
