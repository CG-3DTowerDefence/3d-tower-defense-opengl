#include "Game.h"

#include <cstring>
#include <iostream>
#include <limits>

namespace {
int failures = 0;

void Expect(bool ok, const char* message) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool SameBits(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

void TestClock() {
    Game game;
    for (float dt : {0.0F, -1.0F, std::numeric_limits<float>::quiet_NaN(),
                     std::numeric_limits<float>::infinity(), std::numeric_limits<float>::max(), 0.01F}) {
        game.Update(dt);
    }
    Expect(game.LogicTick() == 0 && game.SimTime() == 0.0F, "invalid input and a partial step");
    game.TogglePause();
    game.Update(10.0F);
    Expect(game.LogicTick() == 0 && game.SimTime() == 0.0F, "pause freezes the clock");
    game.TogglePause();
    game.Update(0.01F);
    Expect(game.LogicTick() == 1, "resume preserves the first 10 ms");
    for (int i = 3; i <= 1000; ++i) {
        game.Update(0.01F);
        Expect(game.LogicTick() == static_cast<std::uint64_t>(i * 3 / 5), "10 ms sequence tick count");
    }
    game.Reset();
    game.Update(0.01F);
    game.ToggleSpeed();
    game.Update(0.003F);
    Expect(game.LogicTick() == 0, "double speed leaves the previous remainder alone");
    game.Update(0.001F);
    Expect(game.LogicTick() == 1, "double speed scales new time");
    game.ToggleSpeed();
    game.Update(0.015F);
    Expect(game.LogicTick() == 1, "normal speed preserves the double-speed remainder");
    game.Update(0.001F);
    Expect(game.LogicTick() == 2, "time carries across both speed changes");
    game.Update(0.01F);
    game.Reset();
    game.Update(0.01F);
    Expect(game.LogicTick() == 0 && game.SimTime() == 0.0F, "reset discards the remainder");
    game.Update(1.0F);
    Expect(game.LogicTick() == 60, "one second advances 60 ticks");
    game.SetLevel(LevelId::Classic);
    game.Update(0.01F);
    Expect(game.LogicTick() == 0 && game.SimTime() == 0.0F, "level switch resets both clocks");
    game.Reset();
    game.Update(100.0F);
    Expect(game.LogicTick() == 6000, "headless calls consume large intervals in full");
}

bool SameState(const Game& a, const Game& b) {
    if (a.LevelGeneration() != b.LevelGeneration() || a.Deaths().size() != b.Deaths().size()) return false;
    for (std::size_t i = 0; i < a.Deaths().size(); ++i) {
        const auto& x = a.Deaths()[i];
        const auto& y = b.Deaths()[i];
        if (x.enemyId != y.enemyId || x.generation != y.generation || x.cause != y.cause ||
            x.killerId != y.killerId || x.bountyOwnerId != y.bountyOwnerId) return false;
    }
    if (a.LogicTick() != b.LogicTick() || !SameBits(a.SimTime(), b.SimTime()) ||
        a.GetPhase() != b.GetPhase() || a.WaveNumber() != b.WaveNumber() ||
        a.WaveClock() != b.WaveClock() || a.Remaining() != b.Remaining() ||
        a.BaseHealth() != b.BaseHealth() || a.Cost() != b.Cost() || a.Kills() != b.Kills() ||
        a.GetEnvironment().State() != b.GetEnvironment().State() ||
        a.GetEnvironment().WaterHeight() != b.GetEnvironment().WaterHeight() ||
        a.GoldenTileCount() != b.GoldenTileCount() || a.GetSnowSkillWeight() != b.GetSnowSkillWeight() ||
        a.M1RedeployRemaining(td::TowerClass::Defender) != b.M1RedeployRemaining(td::TowerClass::Defender) ||
        a.RedeployRemaining(TowerPreset::Line) != b.RedeployRemaining(TowerPreset::Line) ||
        a.Enemies().size() != b.Enemies().size() || a.Towers().size() != b.Towers().size() ||
        a.Projectiles().size() != b.Projectiles().size()) return false;

    for (std::size_t i = 0; i < a.Enemies().size(); ++i) {
        const auto& x = a.Enemies()[i];
        const auto& y = b.Enemies()[i];
        if (x.id != y.id || x.lastDamageOwnerId != y.lastDamageOwnerId || x.health != y.health ||
            x.position != y.position || x.blockedBy != y.blockedBy || x.blockedById != y.blockedById ||
            x.bountyOwnerId != y.bountyOwnerId || x.lastStampedeId != y.lastStampedeId ||
            x.stampedeHits != y.stampedeHits || x.killingOwnerId != y.killingOwnerId ||
            x.freezeRemaining != y.freezeRemaining || x.freezeLimiter.windowStart != y.freezeLimiter.windowStart ||
            x.freezeLimiter.frozenAccum != y.freezeLimiter.frozenAccum || x.forced.has_value() != y.forced.has_value() ||
            (x.forced && (x.forced->elapsed != y.forced->elapsed || x.forced->destination != y.forced->destination)) ||
            x.stunnedRemaining != y.stunnedRemaining || x.bountyRemaining != y.bountyRemaining) return false;
    }
    for (std::size_t i = 0; i < a.Towers().size(); ++i) {
        const auto& x = a.Towers()[i];
        const auto& y = b.Towers()[i];
        if (x.combat.id != y.combat.id || x.deployOrder != y.deployOrder || x.health != y.health || x.cooldown != y.cooldown ||
            x.combat.sp != y.combat.sp || x.combat.mode != y.combat.mode || x.combat.state != y.combat.state ||
            x.combat.animTimeSec != y.combat.animTimeSec || x.combat.skillActive != y.combat.skillActive ||
            x.combat.attackCooldown != y.combat.attackCooldown) return false;
    }
    for (std::size_t i = 0; i < a.Projectiles().size(); ++i) {
        const auto& x = a.Projectiles()[i];
        const auto& y = b.Projectiles()[i];
        if (x.targetId != y.targetId || x.position != y.position || x.damage != y.damage ||
            x.targetGeneration != y.targetGeneration || x.damageOwnerId != y.damageOwnerId ||
            x.originPos != y.originPos || x.attackMode != y.attackMode || x.ruleset != y.ruleset ||
            x.lifetimeTicks != y.lifetimeTicks || x.skillShot != y.skillShot ||
            x.armorIgnoreRatio != y.armorIgnoreRatio || x.onHitStunSec != y.onHitStunSec ||
            x.arrowKind != y.arrowKind || x.damageType != y.damageType) return false;
    }
    for (std::size_t i = 0; i < Game::kCombatVisualEventCapacity; ++i) {
        const auto& x = a.GetCombatVisualEvents()[i];
        const auto& y = b.GetCombatVisualEvents()[i];
        if (x.kind != y.kind || x.sourceId != y.sourceId || x.targetId != y.targetId ||
            x.flags != y.flags || x.slotIndex != y.slotIndex || x.startPos != y.startPos ||
            x.endPos != y.endPos || !SameBits(x.spawnSimTime, y.spawnSimTime)) return false;
    }
    return true;
}

void Script(Game& game, bool classes, int checkpoint) {
    constexpr TileCoord ground{1, 4};
    constexpr TileCoord high{2, 4};
    if (checkpoint == 0) {
        if (classes) {
            game.SetTowerRuleset(Game::TowerRuleset::Classes8);
            Expect(game.PlaceTowerM1(ground, td::TowerClass::Defender, Facing::South) == Game::Placement::Allowed,
                   "deploy defender");
            Expect(game.PlaceTowerM1(high, td::TowerClass::Medic, Facing::South) == Game::Placement::Allowed,
                   "deploy medic");
            Expect(game.PlaceTowerM1({0, 6}, td::TowerClass::Sniper, Facing::North) == Game::Placement::Allowed,
                   "deploy sniper");
        } else {
            Expect(game.PlaceTower({ground, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
                   "deploy legacy tower");
        }
        game.StartWave();
    } else if (classes && checkpoint == 6) {
        Expect(game.SetTowerHealth(ground, 3) && game.SetTowerSp(high, 100.0F) &&
               game.TryActivateSkillM1(high), "trigger group heal");
        Expect(game.SwitchTowerModeM1({0, 6}, td::TowerMode::Sniper_Fan), "switch sniper mode");
    } else if (checkpoint == 24) {
        Expect(game.RetreatTower(ground), "retreat at a shared boundary");
    }
}

void Replay(bool classes, int speed, int fps) {
    Game reference(Game::kMaxCost);
    Game candidate(Game::kMaxCost);
    if (speed == 2) candidate.ToggleSpeed();
    // 1/6 second is a common boundary for 30, 60 and 144 Hz. Zero selects uneven frames.
    for (int checkpoint = 0; checkpoint < 60; ++checkpoint) {
        Script(reference, classes, checkpoint);
        Script(candidate, classes, checkpoint);
        for (int i = 0; i < 10 * speed; ++i) reference.Update(1.0F / 60.0F);
        if (fps == 0) {
            for (int i = 0; i < 5; ++i) {
                candidate.Update(1.0F / 120.0F);
                candidate.Update(1.0F / 40.0F);
            }
        } else {
            for (int i = 0; i < fps / 6; ++i) candidate.Update(1.0F / static_cast<float>(fps));
        }
        if (!SameState(reference, candidate)) {
            std::cerr << "classes=" << classes << " fps=" << fps << " speed=" << speed
                      << " expected tick=" << reference.LogicTick() << " actual=" << candidate.LogicTick() << '\n';
            Expect(false, "replay diverged");
            return;
        }
    }
    Expect(candidate.LogicTick() == static_cast<std::uint64_t>(600 * speed), "ten-second replay tick count");
    if (classes) Expect(candidate.GetCombatVisualEvents().front().spawnSimTime > 0.0F, "live event timestamps");
}
} // namespace

int main() {
    TestClock();
    for (bool classes : {false, true}) {
        for (int speed : {1, 2}) {
            for (int fps : {30, 60, 144, 0}) Replay(classes, speed, fps);
        }
    }
    return failures == 0 ? 0 : 1;
}
