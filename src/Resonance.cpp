#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>

const ResonanceTile& Game::ResonanceAt(TileCoord cell) const {
    return m_resonance.At(m_grid, cell);
}

bool Game::HasResonance(TileCoord cell) const {
    return m_resonance.Has(m_grid, cell);
}

bool Game::IsResonanceSuppressed(TileCoord cell) const {
    return HasResonance(cell) && (FindTower(cell) || HasBox(cell) || HasRock(cell));
}

float Game::ResonanceSpreadProgress(TileCoord cell) const {
    return HasResonance(cell) && !IsResonanceSuppressed(cell) ? m_resonance.Progress(m_grid, cell) : 0.0F;
}

void Game::ResetResonance() {
    m_resonance.Reset(m_grid, m_levelConfig.resonanceSeeds.data(), m_levelConfig.resonanceSeeds.size());
}

void Game::UpdateResonance(float deltaSeconds) {
    const auto rules = [this](TileCoord cell) {
        const bool occupied = HasBox(cell) || HasRock(cell);
        return ResonanceField::CellRules{IsFlooded(cell), occupied, occupied || FindTower(cell)};
    };
    const double previousTime = m_resonance.Time();
    const bool advanceResonance = IsPlaying() && m_phase != Phase::Build;
    m_resonance.Update(m_grid, deltaSeconds, advanceResonance, std::cref(rules));
    for (auto& tower : m_towers) {
        const auto& tile = ResonanceAt(tower.placement.cell);
        if (!tile.nextSpread || tower.onPad) {
            tower.resonanceCycle = 0.0;
        } else if (advanceResonance) {
            const double elapsed = m_resonance.Time() - std::max(previousTime, tile.activatedAt);
            const double cycle = tower.resonanceCycle + elapsed;
            if (!tower.IsStunned() && cycle >= kResonanceFillSeconds) {
                ReleaseBlocks(tower.placement.cell);
            }
            tower.resonanceCycle = std::fmod(cycle, kResonanceFillSeconds + kResonanceRecoverySeconds);
        }
    }
}
