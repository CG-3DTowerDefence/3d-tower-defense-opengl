#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr std::array<TileCoord, 4> kNeighbors{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

TileCoord Neighbor(TileCoord cell, TileCoord offset) {
    return {cell.x + offset.x, cell.z + offset.z};
}

} // namespace

std::size_t Game::ResonanceIndex(TileCoord cell) const {
    return static_cast<std::size_t>(cell.z) * m_grid.CellsX() + cell.x;
}

const Game::ResonanceTile& Game::ResonanceAt(TileCoord cell) const {
    return m_resonance[ResonanceIndex(cell)];
}

bool Game::HasResonance(TileCoord cell) const {
    return m_grid.Contains(cell) && ResonanceAt(cell).nextSpread.has_value();
}

bool Game::IsResonanceSuppressed(TileCoord cell) const {
    return HasResonance(cell) && (FindTower(cell) || HasBox(cell) || HasRock(cell));
}

float Game::ResonanceSpreadProgress(TileCoord cell) const {
    if (!HasResonance(cell) || IsResonanceSuppressed(cell)) {
        return 0.0F;
    }
    const double remaining = *ResonanceAt(cell).nextSpread - m_resonanceTime;
    return static_cast<float>(std::clamp(1.0 - remaining / kResonanceSpreadSeconds, 0.0, 1.0));
}

bool Game::CanSpreadResonanceTo(TileCoord cell) const {
    if (!m_grid.Contains(cell) || HasResonance(cell) || HasBox(cell) || HasRock(cell) || IsFlooded(cell)) {
        return false;
    }
    const auto& tile = m_grid.At(cell);
    return tile.height == 0.0F &&
           (tile.kind == TileKind::Ground || tile.kind == TileKind::Build || tile.kind == TileKind::Path);
}

void Game::ResetResonance() {
    m_resonance.assign(static_cast<std::size_t>(m_grid.CellsX()) * m_grid.CellsZ(), {});
    m_resonanceCount = 0;
    m_resonanceTime = 0.0;
    for (const auto cell : kResonanceSeeds) {
        if (m_resonanceCount < kResonanceMaxCells && CanSpreadResonanceTo(cell)) {
            m_resonance[ResonanceIndex(cell)].nextSpread = kResonanceSpreadSeconds;
            ++m_resonanceCount;
        }
    }
}

void Game::RestartResonance(TileCoord cell) {
    if (HasResonance(cell)) {
        m_resonance[ResonanceIndex(cell)].nextSpread = m_resonanceTime + kResonanceSpreadSeconds;
    }
}

void Game::SpreadResonance(double until) {
    const int width = m_grid.CellsX();
    const auto cellOf = [width](std::size_t index) {
        return TileCoord{static_cast<int>(index % width), static_cast<int>(index / width)};
    };

    // Process the oldest source first. A newborn cell gets a full interval before it can spread.
    while (m_resonanceCount < kResonanceMaxCells) {
        auto source = m_resonance.size();
        double firstDue = until;
        for (std::size_t index = 0; index < m_resonance.size(); ++index) {
            const auto due = m_resonance[index].nextSpread;
            if (!due || *due > firstDue) {
                continue;
            }
            const auto cell = cellOf(index);
            if (!IsResonanceSuppressed(cell) &&
                std::any_of(kNeighbors.begin(), kNeighbors.end(), [&](TileCoord offset) {
                    return CanSpreadResonanceTo(Neighbor(cell, offset));
                })) {
                source = index;
                firstDue = *due;
            }
        }
        if (source == m_resonance.size()) {
            break;
        }
        const double next = firstDue + kResonanceSpreadSeconds;
        m_resonance[source].nextSpread = next;
        for (const auto offset : kNeighbors) {
            const auto cell = Neighbor(cellOf(source), offset);
            if (m_resonanceCount < kResonanceMaxCells && CanSpreadResonanceTo(cell)) {
                m_resonance[ResonanceIndex(cell)] = {next, firstDue, 0.0F};
                ++m_resonanceCount;
            }
        }
    }
    // Sources with no eligible neighbor still keep their normal cadence.
    for (std::size_t index = 0; index < m_resonance.size(); ++index) {
        auto& due = m_resonance[index].nextSpread;
        if (!due) {
            continue;
        }
        if (IsResonanceSuppressed(cellOf(index))) {
            due = until + kResonanceSpreadSeconds;
        } else if (*due <= until) {
            const double elapsed = std::fmod(until - *due, kResonanceSpreadSeconds);
            due = until + (kResonanceSpreadSeconds - elapsed);
        }
    }
}

void Game::UpdateResonance(float deltaSeconds) {
    for (int z = 0; z < m_grid.CellsZ(); ++z) {
        for (int x = 0; x < m_grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            auto& tile = m_resonance[ResonanceIndex(cell)];
            tile.washRemaining = std::max(0.0F, tile.washRemaining - deltaSeconds);
            if (tile.nextSpread && IsFlooded(cell)) {
                tile = {std::nullopt, 0.0, kResonanceWashSeconds};
                --m_resonanceCount;
            }
        }
    }
    const bool playing = m_phase == Phase::Build || m_phase == Phase::Wave;
    const double until = playing ? m_resonanceTime + deltaSeconds : m_resonanceTime;
    if (playing && m_resonanceCount > 0) {
        SpreadResonance(until);
    }
    for (auto& tower : m_towers) {
        const auto& tile = ResonanceAt(tower.placement.cell);
        if (!tile.nextSpread || tower.onPad) {
            tower.resonanceCycle = 0.0;
        } else if (playing) {
            const double elapsed = until - std::max(m_resonanceTime, tile.activatedAt);
            const double cycle = tower.resonanceCycle + elapsed;
            if (!tower.IsStunned() && cycle >= kResonanceFillSeconds) {
                ReleaseBlocks(tower.placement.cell);
            }
            tower.resonanceCycle = std::fmod(cycle, kResonanceFillSeconds + kResonanceRecoverySeconds);
        }
    }
    m_resonanceTime = until;
}
