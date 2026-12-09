#include "LevelEditor.h"

#include "UiTheme.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {

constexpr TileCoord kNoCell{-1, -1};
constexpr float kAutosaveIntervalSeconds = 30.0F;
constexpr TileKind kTerrainKinds[]{
    TileKind::Path, TileKind::NoDeployGround, TileKind::Build, TileKind::NoDeployHighGround,
    TileKind::Fence, TileKind::Pit, TileKind::Void};
constexpr const char* kTerrainLabels[]{
    "可部署地面", "不可部署地面", "可部署高台", "不可部署高台", "围栏 (敌不可达)", "深坑", "虚空"};

float TerrainBrushHeight(TileKind kind, float height) {
    if (kind == TileKind::Build || kind == TileKind::NoDeployHighGround) {
        return height > 0.0F ? height : kDefaultHighGroundHeight;
    }
    if (kind == TileKind::Pit) return height < 0.0F ? height : MapGrid::kPitDepth;
    return std::max(0.0F, height);
}

bool HasMarker(const std::vector<TileCoord>& markers, TileCoord cell) {
    return std::find(markers.begin(), markers.end(), cell) != markers.end();
}

void RemoveMarker(std::vector<TileCoord>& markers, TileCoord cell) {
    markers.erase(std::remove(markers.begin(), markers.end(), cell), markers.end());
}
constexpr glm::vec3 kFungiColors[]{
    {0.24F, 0.92F, 1.0F}, {1.0F, 0.22F, 0.72F}, {0.64F, 0.36F, 1.0F},
    {1.0F, 0.78F, 0.22F}, {0.24F, 1.0F, 0.56F}, {1.0F, 0.42F, 0.36F},
    {0.29F, 0.66F, 1.0F}};
constexpr const char* kFungiColorLabels[]{"青蓝", "品红", "紫罗兰", "琥珀", "薄荷绿", "珊瑚橙", "冰海蓝"};
constexpr const char* kFacingAxisLabels[]{"-Z (北)", "+X (东)", "+Z (南)", "-X (西)"};

template <std::size_t N>
void SetText(std::array<char, N>& target, std::string_view value) {
    const auto length = std::min(N - 1, value.size());
    std::copy_n(value.begin(), length, target.begin());
    target[length] = '\0';
}

Facing RotateFacingCw(Facing f) {
    return static_cast<Facing>((static_cast<int>(f) + 1) % 4);
}

glm::vec3 PortalColorForPair(int pairId) {
    return DefaultPortalColor(pairId);
}

std::string MakeUniqueCustomKey(std::string_view base, const std::vector<LevelFile>& levels) {
    std::string stem;
    for (char ch : base) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            stem.push_back(ch);
        }
    }
    if (stem.empty() || stem == "classic" || stem == "fungi_dam") {
        stem = "custom_level";
    }
    if (stem.size() > 36) stem.resize(36);
    auto exists = [&](std::string_view candidate) {
        return std::any_of(levels.begin(), levels.end(),
            [&](const LevelFile& f) { return f.key == candidate; });
    };
    if (!exists(stem)) return stem;
    for (int i = 2; i < 999; ++i) {
        const std::string candidate = stem + "_" + std::to_string(i);
        if (!exists(candidate)) return candidate;
    }
    return stem + "_copy";
}

} // namespace

void LevelEditor::Open(const Game& game, std::string_view key, bool readOnly) {
    Load({game.Level(), game.Grid()}, key, readOnly, false);
}

void LevelEditor::Close() {
    m_draft.reset();
    m_strokeBefore.reset();
    m_uiBefore.reset();
    m_undo.clear();
    m_redo.clear();
    m_anchor.reset();
    m_pointerDown = false;
    m_strokeAllowed = false;
    m_dirty = false;
    m_autosaveAccum = 0.0F;
    m_autosavePending = false;
    m_quickSaveRequested = false;
    m_toolMode = ToolMode::Select;
    m_pickingWaypoints = false;
    m_pickingAirdrop = false;
    m_selection.clear();
    m_marqueeAnchor.reset();
    m_marqueeBase.clear();
    m_marqueeDragged = false;
    m_showPastePreview = false;
    m_templateNameIndex = -1;
    m_lastCell.reset();
    m_disconnectedSpawns.clear();
    m_view = {};
    m_refresh = Refresh::None;
    m_leftDrawerWidth = 0.0F;
}

void LevelEditor::Load(LevelData level, std::string_view key, bool readOnly, bool keepDirty) {
    m_isReadOnly = readOnly;
    if (level.config.displayName.empty()) {
        level.config.displayName = level.config.name;
    }
    if (!readOnly) {
        level.config.id = LevelId::Custom;
        if (!key.empty() && key != "classic" && key != "fungi_dam") {
            level.config.customId = std::string(key);
        } else if (level.config.customId.empty()) {
            level.config.customId = "custom_level";
        }
    }
    level.config.SyncPillarYaws();
    m_draft = std::move(level);
    m_editCols = m_draft->grid.CellsX();
    m_editRows = m_draft->grid.CellsZ();
    SyncSpawnAndGoalLists();
    m_selectedKey = std::string(key);
    SetFilename(readOnly ? std::string_view{key} : std::string_view{m_draft->config.customId});
    SetText(m_name, m_draft->config.EffectiveDisplayName());
    m_undo.clear();
    m_redo.clear();
    m_strokeBefore.reset();
    m_uiBefore.reset();
    m_uiBeforeOwner = 0;
    m_lastCell.reset();
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    m_view.hover.reset();
    m_view.painting = false;
    m_toolMode = ToolMode::Select;
    m_pickingWaypoints = false;
    m_pickingAirdrop = false;
    m_selection.clear();
    m_marqueeAnchor.reset();
    m_marqueeBase.clear();
    m_marqueeDragged = false;
    m_showPastePreview = false;
    m_dirty = keepDirty;
    m_autosaveAccum = 0.0F;
    m_autosavePending = false;
    m_quickSaveRequested = false;
    m_pendingKind = PendingKind::None;
    m_saveAsThenExecutePending = false;
    SyncSelectionView();
    m_selectedTemplate = 0;
    m_selectedEvent = 0;
    m_templateNameIndex = -1;
    m_pointerDown = false;
    m_strokeAllowed = false;
    m_message.clear();
    Mark(Refresh::Full);
    RefreshPreview();
    Mark(Refresh::Full);
}

void LevelEditor::NewBlank(int cols, int rows, std::string_view displayName, std::string_view key, bool markDirty) {
    cols = std::clamp(cols, 6, 32);
    rows = std::clamp(rows, 6, 24);
    LevelData flat{LevelConfig{}, MapGrid{cols, rows, 1.0F}};
    flat.config.id = LevelId::Custom;
    flat.config.customId = std::string(key);
    flat.config.name = displayName.empty() ? std::string(key) : std::string(displayName);
    flat.config.displayName = flat.config.name;
    flat.config.initialCost = 10;
    flat.config.initialBaseHp = 30;
    for (int z = 0; z < rows; ++z) {
        for (int x = 0; x < cols; ++x) {
            flat.grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    const int midZ = rows / 2;
    for (int x = 0; x < cols; ++x) {
        flat.grid.SetTile({x, midZ}, {TileKind::Path, 0.0F});
    }
    flat.config.entryCell = {0, midZ};
    flat.config.goalCell = {cols - 1, midZ};
    flat.grid.SetTile(flat.config.entryCell, {TileKind::Start, 0.0F});
    flat.grid.SetTile(flat.config.goalCell, {TileKind::Goal, 0.0F});
    flat.config.groundSpawns = {flat.config.entryCell};
    flat.config.goals = {flat.config.goalCell};
    Load(std::move(flat), key, false, markDirty);
}

void LevelEditor::ResizeMap(int newCols, int newRows, bool blank) {
    FinishStroke();
    newCols = std::clamp(newCols, 6, 32);
    newRows = std::clamp(newRows, 6, 24);
    if (!blank && m_draft && m_draft->grid.CellsX() == newCols && m_draft->grid.CellsZ() == newRows) {
        return;
    }
    auto previous = *m_draft;
    if (blank) {
        LevelData flat{LevelConfig{}, MapGrid{newCols, newRows, 1.0F}};
        flat.config.id = m_draft->config.id;
        flat.config.customId = m_draft->config.customId;
        flat.config.name = m_draft->config.name;
        flat.config.displayName = m_draft->config.EffectiveDisplayName();
        flat.config.initialCost = m_draft->config.initialCost;
        flat.config.initialBaseHp = m_draft->config.initialBaseHp;
        for (int z = 0; z < newRows; ++z) {
            for (int x = 0; x < newCols; ++x) {
                flat.grid.SetTile({x, z}, {TileKind::Build, 0.0F});
            }
        }
        const int midZ = newRows / 2;
        for (int x = 0; x < newCols; ++x) {
            flat.grid.SetTile({x, midZ}, {TileKind::Path, 0.0F});
        }
        flat.config.entryCell = {0, midZ};
        flat.config.goalCell = {newCols - 1, midZ};
        flat.grid.SetTile(flat.config.entryCell, {TileKind::Start, 0.0F});
        flat.grid.SetTile(flat.config.goalCell, {TileKind::Goal, 0.0F});
        flat.config.groundSpawns = {flat.config.entryCell};
        flat.config.goals = {flat.config.goalCell};
        m_draft = std::move(flat);
        ShowToast("已重建 " + std::to_string(newCols) + "×" + std::to_string(newRows) + " 空白平地");
    } else {
        auto next = *m_draft;
        MapGrid nextGrid{newCols, newRows, m_draft->grid.TileSize()};
        for (int z = 0; z < newRows; ++z) {
            for (int x = 0; x < newCols; ++x) {
                nextGrid.SetTile({x, z}, {TileKind::Build, 0.0F});
            }
        }
        const int copyW = std::min(m_draft->grid.CellsX(), newCols);
        const int copyH = std::min(m_draft->grid.CellsZ(), newRows);
        for (int z = 0; z < copyH; ++z) {
            for (int x = 0; x < copyW; ++x) {
                nextGrid.SetTile({x, z}, m_draft->grid.At({x, z}));
            }
        }
        auto& cfg = next.config;
        auto pruneCells = [&](std::vector<TileCoord>& list) {
            list.erase(std::remove_if(list.begin(), list.end(), [&](TileCoord c) {
                return !nextGrid.Contains(c);
            }), list.end());
        };
        pruneCells(cfg.groundSpawns);
        pruneCells(cfg.airSpawns);
        pruneCells(cfg.goals);
        cfg.SyncPillarYaws();
        for (std::size_t i = cfg.pillarCells.size(); i-- > 0;) {
            if (!nextGrid.Contains(cfg.pillarCells[i])) {
                cfg.pillarCells.erase(cfg.pillarCells.begin() + static_cast<std::ptrdiff_t>(i));
                cfg.pillarYawDegrees.erase(cfg.pillarYawDegrees.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        pruneCells(cfg.resonanceSeeds);
        for (auto& s : cfg.springCells) {
            if (!nextGrid.Contains(s)) s = kNoCell;
        }
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(), [&](const PortalPair& p) {
            return !nextGrid.Contains(p.entryCell) || !nextGrid.Contains(p.exitCell);
        }), cfg.portals.end());
        cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(), [&](const FungiPropSpec& f) {
            return !nextGrid.Contains(f.cell);
        }), cfg.fungiProps.end());

        for (auto& ev : cfg.spawnEvents) {
            ev.waypoints.erase(std::remove_if(ev.waypoints.begin(), ev.waypoints.end(), [&](const PathWaypoint& wp) {
                return !nextGrid.Contains(wp.cell);
            }), ev.waypoints.end());
            if (!nextGrid.Contains(ev.dropCell)) {
                ev.dropCell = {0, std::clamp(cfg.entryCell.z >= 0 ? cfg.entryCell.z : newRows / 2, 0, newRows - 1)};
            }
        }
        next.grid = std::move(nextGrid);
        m_draft = std::move(next);
        ShowToast("已无损调整尺寸为 " + std::to_string(newCols) + "×" + std::to_string(newRows));
    }
    m_editCols = newCols;
    m_editRows = newRows;
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    m_toolMode = ToolMode::Select;
    m_pickingWaypoints = false;
    m_pickingAirdrop = false;
    m_selection.clear();
    SyncSpawnAndGoalLists();
    SyncSelectionView();
    m_templateNameIndex = -1;
    Record(std::move(previous));
    Mark(Refresh::Full);
}

void LevelEditor::SetFilename(std::string_view name) {
    SetText(m_filename, name);
}

void LevelEditor::SetMessage(std::string message, bool error) {
    m_message = message;
    m_messageError = error;
    ShowToast(std::move(message), error, error ? 3.5F : 2.6F);
}

void LevelEditor::ShowToast(std::string text, bool error, float duration) {
    m_toastText = std::move(text);
    m_toastError = error;
    m_toastTime = duration;
}

void LevelEditor::Tick(float deltaSeconds) {
    if (m_toastTime > 0.0F) {
        m_toastTime = std::max(0.0F, m_toastTime - deltaSeconds);
    }
    if (m_draft && m_dirty) {
        m_autosaveAccum += deltaSeconds;
        if (m_autosaveAccum >= kAutosaveIntervalSeconds) {
            m_autosaveAccum = 0.0F;
            m_autosavePending = true;
        }
    } else {
        m_autosaveAccum = 0.0F;
    }
}

bool LevelEditor::ShouldAutosave() {
    if (m_autosavePending && m_draft && m_dirty) {
        m_autosavePending = false;
        return true;
    }
    return false;
}

void LevelEditor::ResetAutosaveTimer() {
    m_autosaveAccum = 0.0F;
    m_autosavePending = false;
}

void LevelEditor::MarkSaved(std::string_view key, std::string_view displayName) {
    m_dirty = false;
    m_isReadOnly = false;
    m_selectedKey = std::string(key);
    SetFilename(key);
    if (m_draft) {
        m_draft->config.id = LevelId::Custom;
        m_draft->config.customId = std::string(key);
        if (!displayName.empty()) {
            m_draft->config.displayName = std::string(displayName);
            m_draft->config.name = std::string(displayName);
            SetText(m_name, displayName);
        }
    }
    ResetAutosaveTimer();
    const std::string label = !displayName.empty() ? std::string(displayName)
                            : (m_draft ? m_draft->config.EffectiveDisplayName() : std::string(key));
    m_message = "已保存：" + label;
    m_messageError = false;
    ShowToast("已保存：" + label, false, 3.0F);
}

bool LevelEditor::StashForPlaytest() {
    if (!m_draft) return false;
    FinishStroke();
    RefreshPreview();
    if (!Connected()) {
        if (m_routeStatus == RouteStatus::MissingBoth ||
            m_routeStatus == RouteStatus::MissingSpawn ||
            m_routeStatus == RouteStatus::MissingGoal) {
            SetMessage("请至少放置 1 个起点和 1 个基地后再试玩", true);
        } else {
            SetMessage("请先连通全部地面起点与基地后再试玩", true);
        }
        return false;
    }
    WorkspaceSnapshot snap{
        *m_draft,
        m_undo,
        m_redo,
        m_selectedKey,
        std::string(m_filename.data()),
        std::string(m_name.data()),
        m_dirty,
        m_isReadOnly,
        m_editCols,
        m_editRows};
    m_playtestStash = std::move(snap);
    Close();
    return true;
}

bool LevelEditor::RestoreFromPlaytest() {
    if (!m_playtestStash) return false;
    auto snap = std::move(*m_playtestStash);
    m_playtestStash.reset();
    Load(std::move(snap.draft), snap.selectedKey, snap.readOnly, snap.dirty);
    m_undo = std::move(snap.undo);
    m_redo = std::move(snap.redo);
    SetFilename(snap.filename);
    SetText(m_name, snap.displayName);
    m_editCols = snap.editCols;
    m_editRows = snap.editRows;
    ShowToast("已返回编辑，未保存改动完整保留", false, 2.4F);
    return true;
}

void LevelEditor::RequestSwitchLevel(std::size_t index) {
    FinishStroke();
    if (m_dirty) {
        m_pendingKind = PendingKind::LoadIndex;
        m_pendingLoadIndex = index;
        m_openUnsavedModal = true;
    } else {
        m_pendingKind = PendingKind::LoadIndex;
        m_pendingLoadIndex = index;
    }
}

void LevelEditor::RequestExit() {
    FinishStroke();
    if (m_dirty) {
        m_pendingKind = PendingKind::ExitEditor;
        m_openUnsavedModal = true;
    } else {
        m_pendingKind = PendingKind::ExitEditor;
    }
}

void LevelEditor::RequestQuickSave() {
    if (!m_draft) return;
    FinishStroke();
    RefreshPreview();
    if (m_isReadOnly || m_selectedKey.empty() || m_selectedKey == "classic" || m_selectedKey == "fungi_dam") {
        m_saveAsThenExecutePending = false;
        SetText(m_modalTitle, m_draft->config.EffectiveDisplayName() + "（自制）");
        SetText(m_modalKey, "my_level");
        m_modalError.clear();
        m_openSaveAsModal = true;
    } else {
        m_quickSaveRequested = true;
    }
}

void LevelEditor::RequestNewLevelModal(bool copyCurrent) {
    FinishStroke();
    if (m_dirty) {
        m_pendingKind = PendingKind::NewModal;
        m_pendingNewCopyCurrent = copyCurrent;
        m_openUnsavedModal = true;
    } else {
        m_modalSourceMode = copyCurrent ? 1 : 0;
        m_modalCols = m_draft ? m_draft->grid.CellsX() : 16;
        m_modalRows = m_draft ? m_draft->grid.CellsZ() : 8;
        SetText(m_modalTitle, copyCurrent && m_draft ? (m_draft->config.EffectiveDisplayName() + " 副本") : "新自制关卡");
        SetText(m_modalKey, "");
        m_modalError.clear();
        m_openNewModal = true;
    }
}

void LevelEditor::MarkDirty() {
    m_dirty = true;
}

void LevelEditor::AddSnapshot(std::deque<LevelData>& history, LevelData level) {
    constexpr std::size_t kMaxSteps = 25;
    if (history.size() == kMaxSteps) history.pop_front();
    history.push_back(std::move(level));
}

void LevelEditor::Record(LevelData level) {
    AddSnapshot(m_undo, std::move(level));
    m_redo.clear();
    MarkDirty();
}

void LevelEditor::Undo() {
    if (!Active()) return;
    FinishStroke();
    if (m_anchor) {
        m_anchor.reset();
        m_view.portalAnchor.reset();
        m_view.portalAnchorFacing.reset();
        return;
    }
    if (m_undo.empty()) return;
    AddSnapshot(m_redo, std::move(*m_draft));
    *m_draft = std::move(m_undo.back());
    m_undo.pop_back();
    m_editCols = m_draft->grid.CellsX();
    m_editRows = m_draft->grid.CellsZ();
    m_selection.clear();
    SyncSelectionView();
    SetText(m_name, m_draft->config.EffectiveDisplayName());
    MarkDirty();
    Mark(Refresh::Full);
}

void LevelEditor::Redo() {
    if (!Active()) return;
    FinishStroke();
    if (m_redo.empty()) return;
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    AddSnapshot(m_undo, std::move(*m_draft));
    *m_draft = std::move(m_redo.back());
    m_redo.pop_back();
    m_editCols = m_draft->grid.CellsX();
    m_editRows = m_draft->grid.CellsZ();
    m_selection.clear();
    SyncSelectionView();
    SetText(m_name, m_draft->config.EffectiveDisplayName());
    MarkDirty();
    Mark(Refresh::Full);
}

void LevelEditor::Mark(Refresh refresh) {
    m_refresh = std::max(m_refresh, refresh);
}

void LevelEditor::SyncSpawnAndGoalLists() {
    if (!m_draft) return;
    SyncLevelSpawnsAndGoals(*m_draft);
    const auto& grid = m_draft->grid;
    for (auto& event : m_draft->config.spawnEvents) {
        auto& points = event.waypoints;
        points.erase(std::remove_if(points.begin(), points.end(), [&](const PathWaypoint& point) {
            return grid.Contains(point.cell) && grid.At(point.cell).kind == TileKind::NoDeployHighGround;
        }), points.end());
    }
}

void LevelEditor::UpdateRoute() {
    m_routeSteps.reset();
    m_disconnectedSpawns.clear();
    m_routeStatus = RouteStatus::MissingBoth;
    if (!m_draft) return;
    const auto& cfg = m_draft->config;
    const bool hasSpawn = cfg.HasPlayableSpawn();
    const bool hasGoal = !cfg.goals.empty();
    if (!hasSpawn && !hasGoal) {
        m_routeStatus = RouteStatus::MissingBoth;
        return;
    }
    if (!hasSpawn) {
        m_routeStatus = RouteStatus::MissingSpawn;
        return;
    }
    if (!hasGoal) {
        m_routeStatus = RouteStatus::MissingGoal;
        return;
    }
    const auto& route = m_preview.Routes();
    if (cfg.groundSpawns.empty()) {
        m_routeSteps = 0;
        m_routeStatus = RouteStatus::Ready;
        return;
    }
    int bestSteps = 999999;
    for (const auto spawn : cfg.groundSpawns) {
        const int dist = route.DistanceToGoal(spawn);
        if (dist < 0) {
            m_disconnectedSpawns.push_back(spawn);
        } else {
            bestSteps = std::min(bestSteps, dist);
        }
    }
    if (m_disconnectedSpawns.empty()) {
        m_routeSteps = bestSteps;
        m_routeStatus = RouteStatus::Ready;
    } else {
        m_routeStatus = RouteStatus::Disconnected;
    }
}

void LevelEditor::SyncSelectionView() {
    m_view.selectedCells = m_selection;
    m_view.selectMode = (m_toolMode == ToolMode::Select) && !m_pickingWaypoints && !m_pickingAirdrop;
    m_view.portalBrushActive = (m_toolMode == ToolMode::Paint && m_brush == Brush::Portal &&
                                !m_pickingWaypoints && !m_pickingAirdrop);
    m_view.portalPreviewFacing = static_cast<Facing>(std::clamp(m_facing, 0, 3));
    m_view.portalPreviewColor = DefaultPortalColor(m_pair);
    if (m_draft) {
        for (const auto& p : m_draft->config.portals) {
            if (p.id == m_pair) {
                m_view.portalPreviewColor = p.color;
                break;
            }
        }
    }
    if (m_anchor) {
        m_view.portalAnchor = m_anchor->cell;
        m_view.portalAnchorFacing = m_anchor->facing;
    } else {
        m_view.portalAnchor.reset();
        m_view.portalAnchorFacing.reset();
    }
    UpdatePastePreview();
}

void LevelEditor::UpdatePastePreview() {
    m_view.pastePreviewCells.clear();
    if (!m_draft || !m_showPastePreview || m_clipboard.Empty() || !m_view.hover ||
        m_toolMode != ToolMode::Select) {
        return;
    }
    const int rot = m_clipboard.rotationSteps & 3;
    const int w = m_clipboard.width;
    const int h = m_clipboard.height;
    const TileCoord anchor = *m_view.hover;
    for (int dz = 0; dz < h; ++dz) {
        for (int dx = 0; dx < w; ++dx) {
            const auto& cellData = m_clipboard.cells[static_cast<std::size_t>(dz * w + dx)];
            if (!cellData.occupied) continue;
            int rx = dx;
            int rz = dz;
            if (rot == 1) { rx = (h - 1) - dz; rz = dx; }
            else if (rot == 2) { rx = (w - 1) - dx; rz = (h - 1) - dz; }
            else if (rot == 3) { rx = dz; rz = (w - 1) - dx; }
            const TileCoord dst{anchor.x + rx, anchor.z + rz};
            if (m_draft->grid.Contains(dst)) {
                m_view.pastePreviewCells.push_back(dst);
            }
        }
    }
}

bool LevelEditor::HandleRightClick() {
    FinishStroke();
    if (m_showPastePreview) {
        m_showPastePreview = false;
        SyncSelectionView();
        return true;
    }
    if (m_pickingWaypoints || m_pickingAirdrop || m_anchor || m_toolMode != ToolMode::Select) {
        m_pickingWaypoints = false;
        m_pickingAirdrop = false;
        m_anchor.reset();
        m_view.portalAnchor.reset();
        m_view.portalAnchorFacing.reset();
        m_toolMode = ToolMode::Select;
        SyncSelectionView();
        UpdatePathPreview();
        return true;
    }
    if (!m_selection.empty()) {
        m_selection.clear();
        SyncSelectionView();
        return true;
    }
    return false;
}

bool LevelEditor::HandleEscape() {
    if (HandleRightClick()) {
        return true;
    }
    RequestExit();
    return true;
}

bool LevelEditor::HandleRotateKey() {
    if (!m_draft) return false;
    FinishStroke();

    // 1) Portal brush active -> rotate portal preview 90° CW immediately.
    if (m_toolMode == ToolMode::Paint && m_brush == Brush::Portal) {
        m_facing = (m_facing + 1) % 4;
        SyncSelectionView();
        ShowToast(std::string("传送门朝向：") + kFacingAxisLabels[m_facing], false, 1.8F);
        return true;
    }

    // 2) Prop brush active -> rotate default placement angle (pillar 90°, mushrooms 45°).
    if (m_toolMode == ToolMode::Paint && m_brush == Brush::Prop) {
        if (m_prop == 0) {
            m_propPillarYaw = std::fmod(m_propPillarYaw + 90.0F, 360.0F);
            ShowToast("石柱放置角度：" + std::to_string(static_cast<int>(std::round(m_propPillarYaw))) + "°", false, 1.8F);
            return true;
        }
        if (m_prop == 2 || m_prop == 3 || m_prop == 4) {
            m_propFungiYaw = std::fmod(m_propFungiYaw + 45.0F, 360.0F);
            ShowToast("蘑菇放置角度：" + std::to_string(static_cast<int>(std::round(m_propFungiYaw))) + "°", false, 1.8F);
            return true;
        }
    }

    // 3) Paste preview active -> rotate clipboard 90° CW.
    if (m_showPastePreview && !m_clipboard.Empty()) {
        m_clipboard.rotationSteps = (m_clipboard.rotationSteps + 1) % 4;
        UpdatePastePreview();
        ShowToast("粘贴选区已旋转至 " + std::to_string(m_clipboard.rotationSteps * 90) + "°", false, 1.8F);
        return true;
    }

    // 4) Rotate existing rotatable objects (portal 90°, pillar 90°, mushroom 45°) on selected or hovered cells.
    auto tryRotateCells = [&](const std::vector<TileCoord>& targets) -> bool {
        if (targets.empty()) return false;
        auto before = *m_draft;
        auto& cfg = m_draft->config;
        bool rotatedPortal = false;
        bool rotatedPillar = false;
        bool rotatedFungi = false;
        Facing lastPortalFacing = Facing::North;
        float lastYaw = 0.0F;

        for (const auto cell : targets) {
            for (auto& p : cfg.portals) {
                if (p.entryCell == cell) {
                    p.entryFacing = RotateFacingCw(p.entryFacing);
                    lastPortalFacing = p.entryFacing;
                    rotatedPortal = true;
                }
                if (p.exitCell == cell) {
                    p.exitFacing = RotateFacingCw(p.exitFacing);
                    lastPortalFacing = p.exitFacing;
                    rotatedPortal = true;
                }
            }
            if (cfg.RotatePillar(cell, 90.0F)) {
                rotatedPillar = true;
                lastYaw = cfg.PillarYawFor(cell);
            }
            for (auto& f : cfg.fungiProps) {
                if (f.cell == cell) {
                    f.SetYawDegrees(f.YawDegrees() + 45.0F);
                    rotatedFungi = true;
                    lastYaw = f.YawDegrees();
                }
            }
        }
        if (rotatedPortal || rotatedPillar || rotatedFungi) {
            Record(std::move(before));
            Mark(Refresh::Full);
            if (rotatedPortal && !rotatedPillar && !rotatedFungi) {
                ShowToast(std::string("传送门已旋转至 ") + kFacingAxisLabels[static_cast<int>(lastPortalFacing)], false, 1.8F);
            } else if (rotatedPillar && !rotatedFungi && !rotatedPortal) {
                ShowToast("石柱已旋转至 " + std::to_string(static_cast<int>(std::round(lastYaw))) + "°", false, 1.8F);
            } else if (rotatedFungi && !rotatedPillar && !rotatedPortal) {
                ShowToast("蘑菇已旋转至 " + std::to_string(static_cast<int>(std::round(lastYaw))) + "°", false, 1.8F);
            } else {
                ShowToast("已旋转选中物件", false, 1.8F);
            }
            return true;
        }
        return false;
    };

    if (tryRotateCells(m_selection)) {
        return true;
    }
    if (m_view.hover) {
        if (tryRotateCells({*m_view.hover})) {
            return true;
        }
    }

    // 5) Fallback: if clipboard has copied cells, rotate clipboard 90° CW!
    if (!m_clipboard.Empty()) {
        m_clipboard.rotationSteps = (m_clipboard.rotationSteps + 1) % 4;
        m_showPastePreview = true;
        UpdatePastePreview();
        ShowToast("剪贴板选区已旋转至 " + std::to_string(m_clipboard.rotationSteps * 90) + "°（Ctrl+V 粘贴）", false, 2.0F);
        return true;
    }

    return false;
}

bool LevelEditor::CopySelection() {
    if (!m_draft || m_selection.empty()) {
        ShowToast("请先框选或单选格子后再按 Ctrl+C 复制", true, 2.0F);
        return false;
    }
    const auto& grid = m_draft->grid;
    const auto& cfg = m_draft->config;
    int minX = grid.CellsX();
    int minZ = grid.CellsZ();
    int maxX = -1;
    int maxZ = -1;
    for (const auto c : m_selection) {
        if (!grid.Contains(c)) continue;
        minX = std::min(minX, c.x);
        minZ = std::min(minZ, c.z);
        maxX = std::max(maxX, c.x);
        maxZ = std::max(maxZ, c.z);
    }
    if (maxX < minX || maxZ < minZ) return false;

    ClipboardRegion clip;
    clip.width = maxX - minX + 1;
    clip.height = maxZ - minZ + 1;
    clip.rotationSteps = 0;
    clip.cells.resize(static_cast<std::size_t>(clip.width * clip.height));

    for (const auto c : m_selection) {
        if (!grid.Contains(c)) continue;
        auto& dst = clip.cells[static_cast<std::size_t>((c.z - minZ) * clip.width + (c.x - minX))];
        dst.occupied = true;
        dst.tile = grid.At(c);
        for (std::size_t i = 0; i < cfg.pillarCells.size(); ++i) {
            if (cfg.pillarCells[i] == c) {
                dst.hasPillar = true;
                dst.pillarYaw = cfg.PillarYawAt(i);
                break;
            }
        }
        dst.hasResonance = std::find(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), c) != cfg.resonanceSeeds.end();
        dst.hasAirSpawn = std::find(cfg.airSpawns.begin(), cfg.airSpawns.end(), c) != cfg.airSpawns.end();
        dst.hasGroundSpawn = HasMarker(cfg.groundSpawns, c);
        dst.hasGoal = HasMarker(cfg.goals, c);
        for (const auto& f : cfg.fungiProps) {
            if (f.cell == c) dst.fungi.push_back(f);
        }
    }
    m_clipboard = std::move(clip);
    m_showPastePreview = true;
    UpdatePastePreview();
    ShowToast("已复制 " + std::to_string(m_clipboard.width) + "×" + std::to_string(m_clipboard.height) +
              " 选区（移到目标格按 Ctrl+V 粘贴，按 R 旋转 90°）", false, 2.8F);
    return true;
}

bool LevelEditor::PasteClipboard() {
    if (!m_draft || m_clipboard.Empty()) {
        ShowToast("剪贴板为空，请先框选并按 Ctrl+C 复制", true, 2.0F);
        return false;
    }
    TileCoord anchor{};
    if (m_view.hover && m_draft->grid.Contains(*m_view.hover)) {
        anchor = *m_view.hover;
    } else if (!m_selection.empty()) {
        anchor = m_selection.front();
    } else {
        ShowToast("请将鼠标移到地图目标格再按 Ctrl+V 粘贴", true, 2.0F);
        return false;
    }

    FinishStroke();
    auto before = *m_draft;
    auto& grid = m_draft->grid;
    auto& cfg = m_draft->config;
    const int w = m_clipboard.width;
    const int h = m_clipboard.height;
    const int rot = m_clipboard.rotationSteps & 3;
    const float extraYaw = static_cast<float>(rot * 90);

    bool changed = false;
    std::vector<TileCoord> pastedCells;
    for (int dz = 0; dz < h; ++dz) {
        for (int dx = 0; dx < w; ++dx) {
            const auto& src = m_clipboard.cells[static_cast<std::size_t>(dz * w + dx)];
            if (!src.occupied) continue;
            int rx = dx;
            int rz = dz;
            if (rot == 1) { rx = (h - 1) - dz; rz = dx; }
            else if (rot == 2) { rx = (w - 1) - dx; rz = (h - 1) - dz; }
            else if (rot == 3) { rx = dz; rz = (w - 1) - dx; }
            const TileCoord dst{anchor.x + rx, anchor.z + rz};
            if (!grid.Contains(dst)) continue;

            // Clear existing objects on target cell before applying pasted cell.
            cfg.RemovePillar(dst);
            cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(),
                [&](const FungiPropSpec& f) { return f.cell == dst; }), cfg.fungiProps.end());
            cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), dst),
                                     cfg.resonanceSeeds.end());
            cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), dst),
                                cfg.airSpawns.end());
            RemoveMarker(cfg.groundSpawns, dst);
            RemoveMarker(cfg.goals, dst);
            if (!IsGroundWalkable(src.tile.kind)) {
                cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
                    [&](const PortalPair& p) { return p.entryCell == dst || p.exitCell == dst; }),
                    cfg.portals.end());
            }

            grid.SetTile(dst, src.tile);
            if (src.hasGroundSpawn) cfg.groundSpawns.push_back(dst);
            if (src.hasGoal) cfg.goals.push_back(dst);
            if (src.hasPillar && !IsGroundWalkable(src.tile.kind) && src.tile.kind != TileKind::Pit) {
                cfg.AddPillar(dst, src.pillarYaw + extraYaw);
            }
            if (src.hasResonance) {
                cfg.resonanceSeeds.push_back(dst);
            }
            if (src.hasAirSpawn && src.tile.kind != TileKind::Goal) {
                cfg.airSpawns.push_back(dst);
            }
            for (auto f : src.fungi) {
                f.cell = dst;
                const glm::vec2 o = f.offsetXZ;
                if (rot == 1) f.offsetXZ = {-o.y, o.x};
                else if (rot == 2) f.offsetXZ = {-o.x, -o.y};
                else if (rot == 3) f.offsetXZ = {o.y, -o.x};
                f.SetYawDegrees(f.YawDegrees() + extraYaw);
                cfg.fungiProps.push_back(f);
            }
            pastedCells.push_back(dst);
            changed = true;
        }
    }

    if (changed) {
        m_selection = std::move(pastedCells);
        SyncSpawnAndGoalLists();
        SyncSelectionView();
        Record(std::move(before));
        Mark(Refresh::Full);
        ShowToast("已粘贴选区（可 Ctrl+Z 撤销）", false, 2.2F);
    }
    return changed;
}

bool LevelEditor::MirrorSelection(bool horizontal) {
    if (!m_draft || m_selection.size() < 2U) {
        ShowToast("请先框选至少 2 个格子再执行镜像", true, 2.0F);
        return false;
    }
    FinishStroke();
    const auto& grid = m_draft->grid;
    int minX = grid.CellsX();
    int minZ = grid.CellsZ();
    int maxX = -1;
    int maxZ = -1;
    for (const auto c : m_selection) {
        if (!grid.Contains(c)) continue;
        minX = std::min(minX, c.x);
        minZ = std::min(minZ, c.z);
        maxX = std::max(maxX, c.x);
        maxZ = std::max(maxZ, c.z);
    }
    if (maxX < minX || maxZ < minZ) return false;

    auto before = *m_draft;
    auto& editGrid = m_draft->grid;
    auto& cfg = m_draft->config;

    struct SavedCell {
        TileCoord dst;
        Tile tile;
        bool hasPillar = false;
        float pillarYaw = 0.0F;
        bool hasResonance = false;
        bool hasAirSpawn = false;
        bool hasGroundSpawn = false;
        bool hasGoal = false;
        std::vector<FungiPropSpec> fungi;
    };
    std::vector<SavedCell> mirrored;
    mirrored.reserve(m_selection.size());

    for (const auto c : m_selection) {
        if (!editGrid.Contains(c)) continue;
        const TileCoord dst = horizontal
            ? TileCoord{minX + maxX - c.x, c.z}
            : TileCoord{c.x, minZ + maxZ - c.z};
        if (!editGrid.Contains(dst)) continue;
        SavedCell s;
        s.dst = dst;
        s.tile = editGrid.At(c);
        for (std::size_t i = 0; i < cfg.pillarCells.size(); ++i) {
            if (cfg.pillarCells[i] == c) {
                s.hasPillar = true;
                s.pillarYaw = horizontal ? (360.0F - cfg.PillarYawAt(i)) : (180.0F - cfg.PillarYawAt(i));
                break;
            }
        }
        s.hasResonance = std::find(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), c) != cfg.resonanceSeeds.end();
        s.hasAirSpawn = std::find(cfg.airSpawns.begin(), cfg.airSpawns.end(), c) != cfg.airSpawns.end();
        s.hasGroundSpawn = HasMarker(cfg.groundSpawns, c);
        s.hasGoal = HasMarker(cfg.goals, c);
        for (auto f : cfg.fungiProps) {
            if (f.cell == c) {
                f.cell = dst;
                if (horizontal) {
                    f.offsetXZ.x = -f.offsetXZ.x;
                    f.SetYawDegrees(360.0F - f.YawDegrees());
                } else {
                    f.offsetXZ.y = -f.offsetXZ.y;
                    f.SetYawDegrees(180.0F - f.YawDegrees());
                }
                s.fungi.push_back(f);
            }
        }
        mirrored.push_back(std::move(s));
    }

    for (const auto& m : mirrored) {
        cfg.RemovePillar(m.dst);
        cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(),
            [&](const FungiPropSpec& f) { return f.cell == m.dst; }), cfg.fungiProps.end());
        cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), m.dst),
                                 cfg.resonanceSeeds.end());
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), m.dst),
                            cfg.airSpawns.end());
        RemoveMarker(cfg.groundSpawns, m.dst);
        RemoveMarker(cfg.goals, m.dst);
        if (!IsGroundWalkable(m.tile.kind)) {
            cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
                [&](const PortalPair& p) { return p.entryCell == m.dst || p.exitCell == m.dst; }),
                cfg.portals.end());
        }
    }
    for (const auto& m : mirrored) {
        editGrid.SetTile(m.dst, m.tile);
        if (m.hasGroundSpawn) cfg.groundSpawns.push_back(m.dst);
        if (m.hasGoal) cfg.goals.push_back(m.dst);
        if (m.hasPillar && !IsGroundWalkable(m.tile.kind) && m.tile.kind != TileKind::Pit) {
            cfg.AddPillar(m.dst, m.pillarYaw);
        }
        if (m.hasResonance) cfg.resonanceSeeds.push_back(m.dst);
        if (m.hasAirSpawn && m.tile.kind != TileKind::Goal) cfg.airSpawns.push_back(m.dst);
        for (const auto& f : m.fungi) cfg.fungiProps.push_back(f);
    }

    SyncSpawnAndGoalLists();
    SyncSelectionView();
    Record(std::move(before));
    Mark(Refresh::Full);
    ShowToast(horizontal ? "已对选区执行左右镜像（可 Ctrl+Z 撤销）" : "已对选区执行上下镜像（可 Ctrl+Z 撤销）", false, 2.2F);
    return true;
}

bool LevelEditor::DeleteSelectedObjects() {
    if (!m_draft || m_selection.empty()) {
        return false;
    }
    FinishStroke();
    auto before = *m_draft;
    const SmartDeleteResult res = SmartDeleteCells(*m_draft, m_selection);
    if (res.clearedObjects) {
        Record(std::move(before));
        Mark(Refresh::Full);
        ShowToast("已清空选区物件与标记（再按 X 删除地形格，Ctrl+Z 撤销）", false, 2.4F);
        return true;
    }
    if (res.deletedTerrain) {
        Record(std::move(before));
        Mark(Refresh::Full);
        ShowToast("已删除选区地形格为虚空（Ctrl+Z 撤销，悬停空位可刷回）", false, 2.4F);
        return true;
    }
    return false;
}

bool LevelEditor::DeleteSelectedTerrainToVoid() {
    if (!m_draft || m_selection.empty()) {
        return false;
    }
    FinishStroke();
    auto before = *m_draft;
    auto& cfg = m_draft->config;
    auto& grid = m_draft->grid;
    bool changed = false;
    for (const auto cell : m_selection) {
        if (!grid.Contains(cell)) continue;
        changed |= cfg.RemovePillar(cell);
        const auto fBefore = cfg.fungiProps.size();
        cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(),
            [&](const FungiPropSpec& p) { return p.cell == cell; }), cfg.fungiProps.end());
        changed |= (cfg.fungiProps.size() != fBefore);
        for (auto& spring : cfg.springCells) {
            if (spring == cell) { spring = kNoCell; changed = true; }
        }
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        const auto portalBefore = cfg.portals.size();
        cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
            [&](const PortalPair& p) { return p.entryCell == cell || p.exitCell == cell; }), cfg.portals.end());
        changed |= (cfg.portals.size() != portalBefore);
        const auto airBefore = cfg.airSpawns.size();
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
        changed |= (cfg.airSpawns.size() != airBefore);
        const auto seedBefore = cfg.resonanceSeeds.size();
        cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), cell),
                                 cfg.resonanceSeeds.end());
        changed |= (cfg.resonanceSeeds.size() != seedBefore);
        if (grid.At(cell).kind != TileKind::Void) {
            grid.SetTile(cell, {TileKind::Void, 0.0F, false, TileEffect::None});
            changed = true;
        }
    }
    if (changed) {
        SyncSpawnAndGoalLists();
        Record(std::move(before));
        Mark(Refresh::Full);
        ShowToast("已将选区设为虚空空位（可 Ctrl+Z 撤销）", false, 2.2F);
    }
    return changed;
}

void LevelEditor::UpdatePathPreview() {
    m_view.selectMode = (m_toolMode == ToolMode::Select) && !m_pickingWaypoints && !m_pickingAirdrop;
    m_view.pickingWaypoints = m_pickingWaypoints;
    m_view.pickingAirdrop = m_pickingAirdrop;
    m_view.previewOrigin.reset();
    m_view.previewAirdropCell.reset();
    m_view.previewGoal.reset();
    m_view.previewWaypoints.clear();
    m_view.previewFlying = false;
    if (!m_draft || m_draft->config.spawnEvents.empty()) {
        return;
    }
    const auto& cfg = m_draft->config;
    m_selectedEvent = std::clamp(m_selectedEvent, 0, static_cast<int>(cfg.spawnEvents.size()) - 1);
    const auto& ev = cfg.spawnEvents[static_cast<std::size_t>(m_selectedEvent)];

    bool flying = (ev.spawnType == SpawnSourceType::Air);
    if (!cfg.enemyTemplates.empty()) {
        const std::size_t ti = static_cast<std::size_t>(
            std::clamp(ev.templateIndex, 0, static_cast<int>(cfg.enemyTemplates.size()) - 1));
        flying = flying || cfg.enemyTemplates[ti].isFlying;
    }
    m_view.previewFlying = flying;

    if (ev.spawnType == SpawnSourceType::Airdrop) {
        if (m_draft->grid.Contains(ev.dropCell)) {
            m_view.previewAirdropCell = ev.dropCell;
            m_view.previewOrigin = ev.dropCell;
        }
    } else if (ev.spawnType == SpawnSourceType::Air && !cfg.airSpawns.empty()) {
        const std::size_t si = static_cast<std::size_t>(
            std::clamp(ev.spawnIndex, 0, static_cast<int>(cfg.airSpawns.size()) - 1));
        m_view.previewOrigin = cfg.airSpawns[si];
    } else if (!cfg.groundSpawns.empty()) {
        const std::size_t si = static_cast<std::size_t>(
            std::clamp(ev.spawnIndex, 0, static_cast<int>(cfg.groundSpawns.size()) - 1));
        m_view.previewOrigin = cfg.groundSpawns[si];
    } else if (!cfg.airSpawns.empty()) {
        m_view.previewOrigin = cfg.airSpawns.front();
        m_view.previewFlying = true;
    }

    if (ev.pathMode == SpawnPathMode::Waypoints) {
        m_view.previewWaypoints = ev.waypoints;
    }

    const auto goals = cfg.EffectiveGoals();
    if (!goals.empty()) {
        if (ev.targetGoalIndex >= 0 && ev.targetGoalIndex < static_cast<int>(goals.size())) {
            m_view.previewGoal = goals[static_cast<std::size_t>(ev.targetGoalIndex)];
        } else {
            const TileCoord refCell = !m_view.previewWaypoints.empty()
                ? m_view.previewWaypoints.back().cell
                : m_view.previewOrigin.value_or(cfg.entryCell);
            const glm::vec3 refPos = m_draft->grid.CellCenter(refCell);
            TileCoord best = goals.front();
            float bestD2 = 1e9F;
            for (const auto g : goals) {
                const glm::vec3 gp = m_draft->grid.CellCenter(g);
                const float d2 = (gp.x - refPos.x) * (gp.x - refPos.x) + (gp.z - refPos.z) * (gp.z - refPos.z);
                if (d2 < bestD2) {
                    bestD2 = d2;
                    best = g;
                }
            }
            m_view.previewGoal = best;
        }
    }
}

LevelEditor::Refresh LevelEditor::RefreshPreview() {
    const auto refresh = std::exchange(m_refresh, Refresh::None);
    if (refresh != Refresh::None && m_draft) {
        SyncSpawnAndGoalLists();
        m_preview.SetLevel(*m_draft);
        m_preview.TogglePause();
        UpdateRoute();
    }
    SyncSelectionView();
    UpdatePathPreview();
    return refresh;
}

void LevelEditor::FinishStroke() {
    if (m_strokeBefore) {
        Record(std::move(*m_strokeBefore));
        m_strokeBefore.reset();
        Mark(Refresh::Full);
    }
    m_view.painting = false;
    m_strokeAllowed = false;
    m_lastCell.reset();
}

void LevelEditor::UpdatePointer(bool down, std::optional<TileCoord> hover, bool shift) {
    m_view.hover = hover;
    UpdatePastePreview();
    const bool pressed = down && !m_pointerDown;
    m_pointerDown = down;
    if (!down) {
        FinishStroke();
        m_marqueeAnchor.reset();
        m_marqueeBase.clear();
        m_marqueeDragged = false;
        return;
    }
    if (pressed) m_strokeAllowed = hover.has_value();
    if (!hover) {
        m_lastCell.reset();
        return;
    }
    if (m_pickingAirdrop) {
        if (!pressed || !m_draft || m_draft->config.spawnEvents.empty()) return;
        if (!CanAirdrop(m_draft->grid.At(*hover).kind)) {
            SetMessage("空降落点必须选在敌人可通行的地面上", true);
            return;
        }
        m_selectedEvent = std::clamp(m_selectedEvent, 0, static_cast<int>(m_draft->config.spawnEvents.size()) - 1);
        auto before = *m_draft;
        auto& ev = m_draft->config.spawnEvents[static_cast<std::size_t>(m_selectedEvent)];
        ev.spawnType = SpawnSourceType::Airdrop;
        ev.dropCell = *hover;
        Record(std::move(before));
        ShowToast("已设置空降落点（右键短点返回选择模式）", false, 2.2F);
        UpdatePathPreview();
        Mark(Refresh::Preview);
        return;
    }
    if (m_pickingWaypoints) {
        if (!pressed || !m_draft || m_draft->config.spawnEvents.empty()) return;
        m_selectedEvent = std::clamp(m_selectedEvent, 0, static_cast<int>(m_draft->config.spawnEvents.size()) - 1);
        const auto& cfg = m_draft->config;
        const auto& event = cfg.spawnEvents[static_cast<std::size_t>(m_selectedEvent)];
        const auto kind = m_draft->grid.At(*hover).kind;
        const bool flying = event.spawnType == SpawnSourceType::Air ||
            (event.templateIndex >= 0 && event.templateIndex < static_cast<int>(cfg.enemyTemplates.size()) &&
             cfg.enemyTemplates[static_cast<std::size_t>(event.templateIndex)].isFlying);
        if (kind == TileKind::NoDeployHighGround || (!flying && !IsGroundWalkable(kind))) {
            SetMessage("该地形不能作为当前敌人的路径点", true);
            return;
        }
        auto before = *m_draft;
        auto& ev = m_draft->config.spawnEvents[static_cast<std::size_t>(m_selectedEvent)];
        ev.pathMode = SpawnPathMode::Waypoints;
        ev.waypoints.push_back(PathWaypoint{*hover, std::max(0.0F, m_defaultWaypointWait)});
        Record(std::move(before));
        m_message.clear();
        UpdatePathPreview();
        Mark(Refresh::Preview);
        return;
    }
    if (m_toolMode == ToolMode::Select) {
        if (pressed) {
            m_showPastePreview = false;
            m_marqueeAnchor = *hover;
            m_marqueeBase = m_selection;
            m_marqueeShift = shift;
            m_marqueeDragged = false;
            if (shift) {
                auto it = std::find(m_selection.begin(), m_selection.end(), *hover);
                if (it != m_selection.end()) m_selection.erase(it);
                else m_selection.push_back(*hover);
            } else {
                m_selection = {*hover};
            }
            SyncSelectionView();
        } else if (m_marqueeAnchor) {
            if (*hover != *m_marqueeAnchor) {
                m_marqueeDragged = true;
            }
            if (m_marqueeDragged) {
                const int minX = std::min(m_marqueeAnchor->x, hover->x);
                const int maxX = std::max(m_marqueeAnchor->x, hover->x);
                const int minZ = std::min(m_marqueeAnchor->z, hover->z);
                const int maxZ = std::max(m_marqueeAnchor->z, hover->z);
                std::vector<TileCoord> next = m_marqueeShift ? m_marqueeBase : std::vector<TileCoord>{};
                for (int z = minZ; z <= maxZ; ++z) {
                    for (int x = minX; x <= maxX; ++x) {
                        const TileCoord c{x, z};
                        if (std::find(next.begin(), next.end(), c) == next.end()) {
                            next.push_back(c);
                        }
                    }
                }
                m_selection = std::move(next);
                SyncSelectionView();
            }
        }
        return;
    }
    const bool clickOnly = m_brush == Brush::Portal || m_brush == Brush::Marker;
    if (!m_strokeAllowed || m_lastCell == hover || (clickOnly && !pressed)) return;

    TileCoord cell = m_lastCell.value_or(*hover);
    m_lastCell = hover;
    const int dx = std::abs(hover->x - cell.x);
    const int dz = std::abs(hover->z - cell.z);
    const int sx = cell.x < hover->x ? 1 : -1;
    const int sz = cell.z < hover->z ? 1 : -1;
    int error = dx - dz;
    std::optional<LevelData> before;
    if (!m_strokeBefore) before = *m_draft;
    bool changed = false;
    for (;;) {
        changed |= Paint(cell);
        if (cell == *hover) break;
        const int twice = error * 2;
        if (twice > -dz) { error -= dz; cell.x += sx; }
        if (twice < dx) { error += dx; cell.z += sz; }
    }
    if (changed) {
        if (before) m_strokeBefore = std::move(before);
        m_message.clear();
        m_view.painting = true;
        MarkDirty();
        Mark(m_brush == Brush::Terrain || m_brush == Brush::Marker ? Refresh::Full :
             m_brush == Brush::Effect ? Refresh::Geometry : Refresh::Preview);
    }
}

bool LevelEditor::Paint(TileCoord cell) {
    switch (m_brush) {
        case Brush::Terrain: return PaintTerrain(cell);
        case Brush::Marker: return PaintMarker(cell);
        case Brush::Effect: return PaintEffect(cell);
        case Brush::Prop: return PaintProp(cell);
        case Brush::Portal: return PaintPortal(cell);
    }
    return false;
}

bool LevelEditor::PaintTerrain(TileCoord cell) {
    const auto kind = kTerrainKinds[m_terrain];
    return SetTerrain(cell, kind, TerrainBrushHeight(kind, m_height));
}

bool LevelEditor::PaintMarker(TileCoord cell) {
    auto& cfg = m_draft->config;
    auto& grid = m_draft->grid;
    auto tile = grid.At(cell);
    const bool isGoal = HasMarker(cfg.goals, cell);
    if (m_marker == 1) {
        if (HasMarker(cfg.airSpawns, cell)) {
            RemoveMarker(cfg.airSpawns, cell);
        } else {
            if (!CanPlaceAirSpawn(tile.kind) || isGoal) {
                SetMessage("该格不能放置飞行出怪口", true);
                return false;
            }
            cfg.airSpawns.push_back(cell);
        }
    } else {
        if (!IsGroundWalkable(tile.kind)) {
            SetMessage("地面出怪口和基地需要可通行的地面", true);
            return false;
        }
        auto& markers = m_marker == 0 ? cfg.groundSpawns : cfg.goals;
        const bool enabled = !HasMarker(markers, cell);
        RemoveMarker(cfg.groundSpawns, cell);
        RemoveMarker(cfg.goals, cell);
        if (enabled) markers.push_back(cell);
        if (tile.kind != TileKind::NoDeployGround) {
            tile.kind = !enabled ? TileKind::Path : m_marker == 0 ? TileKind::Start : TileKind::Goal;
            tile.boxAllowed = false;
            grid.SetTile(cell, tile);
        }
    }
    SyncSpawnAndGoalLists();
    return true;
}

bool LevelEditor::SetTerrain(TileCoord cell, TileKind kind, float height) {
    auto& grid = m_draft->grid;
    auto& cfg = m_draft->config;
    const auto old = grid.At(cell);
    if (kind == TileKind::Void) {
        // Void brush: clear all objects/markers on this cell and carve tile to Void.
        bool changed = (old.kind != TileKind::Void);
        changed |= cfg.RemovePillar(cell);
        const auto fBefore = cfg.fungiProps.size();
        cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(),
            [&](const FungiPropSpec& p) { return p.cell == cell; }), cfg.fungiProps.end());
        changed |= (cfg.fungiProps.size() != fBefore);
        for (auto& spring : cfg.springCells) {
            if (spring == cell) { spring = kNoCell; changed = true; }
        }
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        const auto portalBefore = cfg.portals.size();
        cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
            [&](const PortalPair& p) { return p.entryCell == cell || p.exitCell == cell; }), cfg.portals.end());
        changed |= (cfg.portals.size() != portalBefore);
        const auto airBefore = cfg.airSpawns.size();
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
        changed |= (cfg.airSpawns.size() != airBefore);
        const auto seedBefore = cfg.resonanceSeeds.size();
        cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), cell),
                                 cfg.resonanceSeeds.end());
        changed |= (cfg.resonanceSeeds.size() != seedBefore);
        if (!changed) return false;
        grid.SetTile(cell, {TileKind::Void, 0.0F, false, TileEffect::None});
        SyncSpawnAndGoalLists();
        return true;
    }

    if (!IsGroundWalkable(kind)) {
        cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
            [&](const PortalPair& p) { return p.entryCell == cell || p.exitCell == cell; }), cfg.portals.end());
    }
    auto tile = old;
    tile.kind = kind;
    tile.height = height;
    if (kind == TileKind::Path) {
        if (HasMarker(cfg.groundSpawns, cell)) tile.kind = TileKind::Start;
        if (HasMarker(cfg.goals, cell)) tile.kind = TileKind::Goal;
    }
    if (tile.kind != TileKind::Path) tile.boxAllowed = false;
    if (tile.kind == old.kind && tile.height == old.height && tile.boxAllowed == old.boxAllowed) return false;
    if (!CanPlaceAirSpawn(tile.kind)) RemoveMarker(cfg.airSpawns, cell);
    if (tile.height <= 0.0F) {
        for (auto& spring : cfg.springCells) if (spring == cell) spring = kNoCell;
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
    }
    if (IsGroundWalkable(tile.kind) || tile.kind == TileKind::Pit || tile.kind == TileKind::Fence) {
        cfg.RemovePillar(cell);
    }
    grid.SetTile(cell, tile);
    SyncSpawnAndGoalLists();
    return true;
}

bool LevelEditor::PaintEffect(TileCoord cell) {
    auto& grid = m_draft->grid;
    auto& seeds = m_draft->config.resonanceSeeds;
    auto tile = grid.At(cell);
    if (tile.kind == TileKind::Void) {
        SetMessage("虚空空位无法刷功能格，请先恢复地形", true);
        return false;
    }
    if (m_effect == 5) {
        if (tile.kind != TileKind::Path) {
            SetMessage("只有普通路格可以标记为允许放箱", true);
            return false;
        }
        if (tile.boxAllowed) return false;
        tile.boxAllowed = true;
    } else {
        const auto seed = std::find(seeds.begin(), seeds.end(), cell);
        if (m_effect == 4) {
            if (seed != seeds.end()) return false;
            seeds.push_back(cell);
            return true;
        }
        const auto effect = static_cast<TileEffect>(m_effect);
        if (tile.effect == effect && (m_effect != 0 || (seed == seeds.end() && !tile.boxAllowed))) return false;
        tile.effect = effect;
        if (m_effect == 0) {
            tile.boxAllowed = false;
            if (seed != seeds.end()) seeds.erase(seed);
        }
    }
    grid.SetTile(cell, tile);
    return true;
}

bool LevelEditor::PaintProp(TileCoord cell) {
    auto& cfg = m_draft->config;
    auto& fungi = cfg.fungiProps;
    const auto tile = m_draft->grid.At(cell);
    if (m_prop == 5) {
        const bool removedPillar = RemoveEditorPillar(*m_draft, cell);
        const auto before = fungi.size() + cfg.airSpawns.size();
        fungi.erase(std::remove_if(fungi.begin(), fungi.end(), [&](const FungiPropSpec& p) { return p.cell == cell; }), fungi.end());
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
        const bool hadSpring = std::find(cfg.springCells.begin(), cfg.springCells.end(), cell) != cfg.springCells.end();
        for (auto& spring : cfg.springCells) if (spring == cell) spring = kNoCell;
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        SyncSpawnAndGoalLists();
        return removedPillar || hadSpring || before != fungi.size() + cfg.airSpawns.size();
    }
    if (tile.kind == TileKind::Void) {
        SetMessage("虚空空位无法放置物件，请先恢复地形", true);
        return false;
    }
    if (m_prop == 0) {
        if (IsGroundWalkable(tile.kind) || tile.kind == TileKind::Pit) {
            SetMessage("石柱请放在路格和深坑以外", true);
            return false;
        }
        return cfg.AddPillar(cell, m_propPillarYaw);
    }
    if (m_prop == 1) {
        if (tile.height <= 0.0F || tile.kind == TileKind::Pit) {
            SetMessage("涌泉需要放在高台上", true);
            return false;
        }
        if (std::find(cfg.springCells.begin(), cfg.springCells.end(), cell) != cfg.springCells.end()) return false;
        auto empty = std::find(cfg.springCells.begin(), cfg.springCells.end(), kNoCell);
        if (empty == cfg.springCells.end()) {
            SetMessage("最多两个涌泉口，请用橡皮擦移除旧涌泉", true);
            return false;
        }
        *empty = cell;
        cfg.defaultAtmosphere.springsEnabled = true;
        return true;
    }
    if (tile.kind == TileKind::Pit) {
        SetMessage("蘑菇请种在深坑以外", true);
        return false;
    }
    const auto kind = m_prop == 2 ? FungiKind::StainedGlass : (m_prop == 3 ? FungiKind::Jelly : FungiKind::Cluster);
    if (std::any_of(fungi.begin(), fungi.end(), [&](const FungiPropSpec& p) { return p.cell == cell && p.kind == kind; })) return false;
    const auto color = m_randomColor ? std::uniform_int_distribution<int>{0, 6}(m_random) : m_color;
    FungiPropSpec spec{kind, cell, {}, kind == FungiKind::StainedGlass ? 1.22F : 0.75F, 0.0F,
                       kind == FungiKind::StainedGlass ? glm::vec3{1.0F, 0.85F, 0.70F} : kFungiColors[color],
                       kind != FungiKind::StainedGlass};
    spec.SetYawDegrees(m_propFungiYaw);
    fungi.push_back(spec);
    return true;
}

bool LevelEditor::PaintPortal(TileCoord cell) {
    auto& portals = m_draft->config.portals;
    if (!IsGroundWalkable(m_draft->grid.At(cell).kind)) {
        SetMessage("传送门入口和出口都必须在路格上", true);
        return false;
    }
    const bool used = std::any_of(portals.begin(), portals.end(), [&](const PortalPair& p) {
        return p.id != m_pair && (p.entryCell == cell || p.exitCell == cell);
    });
    if (used || (m_anchor && m_anchor->cell == cell)) {
        SetMessage("请选择未被占用的另一格", true);
        return false;
    }
    const auto facing = static_cast<Facing>(m_facing);
    if (!m_anchor) {
        m_anchor = PortalAnchor{cell, facing};
        SyncSelectionView();
        m_message.clear();
        ShowToast("已定传送门入口，点击另一路格放置出口（R 旋转）", false, 2.2F);
        return false;
    }
    const auto entry = *m_anchor;
    ClearPortal();
    portals.push_back({m_pair, entry.cell, cell, entry.facing, facing, PortalColorForPair(m_pair)});
    // Auto-advance to the next free slot so a full 8-pair layout can be painted
    // without touching the slot strip between pairs; a full layout keeps the slot.
    for (int step = 1; step <= kMaxPortalPairs; ++step) {
        const int candidate = (m_pair + step) % kMaxPortalPairs;
        const bool occupied = std::any_of(portals.begin(), portals.end(),
            [&](const PortalPair& p) { return p.id == candidate; });
        if (!occupied) {
            m_pair = candidate;
            break;
        }
    }
    SyncSelectionView();
    return true;
}

bool LevelEditor::ClearPortal() {
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    auto& portals = m_draft->config.portals;
    const auto before = portals.size();
    portals.erase(std::remove_if(portals.begin(), portals.end(), [&](const PortalPair& p) { return p.id == m_pair; }), portals.end());
    return before != portals.size();
}

void LevelEditor::RotatePortal() {
    HandleRotateKey();
}

void LevelEditor::MetadataControls() {
    auto& cfg = m_draft->config;
    if (!ImGui::CollapsingHeader("本关元数据", ImGuiTreeNodeFlags_DefaultOpen)) return;

    if (m_isReadOnly) {
        ImGui::TextColored(UiTheme::kAccentAmber, "当前为内置只读模板，按 Ctrl+S 可另存为自制关");
    }
    if (ImGui::InputText("中文标题", m_name.data(), m_name.size())) {
        if (m_name.front() != '\0') {
            cfg.displayName = m_name.data();
            cfg.name = m_name.data();
            MarkDirty();
            Mark(Refresh::Preview);
        }
    }
    ImGui::BeginDisabled(m_isReadOnly);
    ImGui::InputText("JSON 标识", m_filename.data(), m_filename.size(), ImGuiInputTextFlags_CharsNoBlank);
    ImGui::EndDisabled();

    int initCost = cfg.initialCost;
    int initHp = cfg.initialBaseHp;
    const float metaAvail = ImGui::GetContentRegionAvail().x;
    if (metaAvail >= 340.0F) {
        const float fieldW = std::max(76.0F, (metaAvail - 180.0F) * 0.5F);
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::SliderInt("开局费用", &initCost, 0, 99)) {
            cfg.initialCost = initCost;
            MarkDirty();
            Mark(Refresh::Preview);
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::SliderInt("基地生命", &initHp, 1, 100)) {
            cfg.initialBaseHp = initHp;
            MarkDirty();
            Mark(Refresh::Preview);
        }
    } else {
        if (ImGui::SliderInt("开局费用", &initCost, 0, 99)) {
            cfg.initialCost = initCost;
            MarkDirty();
            Mark(Refresh::Preview);
        }
        if (ImGui::SliderInt("基地生命", &initHp, 1, 100)) {
            cfg.initialBaseHp = initHp;
            MarkDirty();
            Mark(Refresh::Preview);
        }
    }
}

void LevelEditor::ModelControls() {
    if (ImGui::CollapsingHeader("地图尺寸 (列 x 行)")) {
        ImGui::SetNextItemWidth(105.0F);
        ImGui::SliderInt("列 (6..32)", &m_editCols, 6, 32);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(105.0F);
        ImGui::SliderInt("行 (6..24)", &m_editRows, 6, 24);
        if (ImGui::SmallButton("8×6")) { m_editCols = 8; m_editRows = 6; }
        ImGui::SameLine();
        if (ImGui::SmallButton("16×8")) { m_editCols = 16; m_editRows = 8; }
        ImGui::SameLine();
        if (ImGui::SmallButton("24×16")) { m_editCols = 24; m_editRows = 16; }
        ImGui::SameLine();
        if (ImGui::SmallButton("32×24")) { m_editCols = 32; m_editRows = 24; }
        if (ImGui::Button("应用尺寸 (保留重叠区)")) {
            ResizeMap(m_editCols, m_editRows, false);
        }
        ImGui::SameLine();
        if (ImGui::Button("重建空白图")) {
            ResizeMap(m_editCols, m_editRows, true);
        }
    }

    if (m_toolMode == ToolMode::Select) {
        ImGui::TextDisabled("选择模式：左键单选 / Shift 加选 / 拖拽框选");
        ImGui::TextDisabled("Ctrl+C 复制 | Ctrl+V 粘贴 | R 旋转 | X 清物件/删地形");
        if (!m_clipboard.Empty()) {
            ImGui::TextColored(UiTheme::kAccentCyan, "剪贴板：%d×%d（旋转 %d°）",
                               m_clipboard.width, m_clipboard.height, m_clipboard.rotationSteps * 90);
            ImGui::SameLine();
            if (ImGui::SmallButton("旋转90°(R)")) {
                m_clipboard.rotationSteps = (m_clipboard.rotationSteps + 1) % 4;
                m_showPastePreview = true;
                UpdatePastePreview();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("粘贴(Ctrl+V)")) {
                PasteClipboard();
            }
        }
        return;
    }

    ImGui::SeparatorText("当前笔刷参数（右键短点返回选择）");
    switch (m_brush) {
        case Brush::Terrain: {
            if (ImGui::Combo("地形类型", &m_terrain, kTerrainLabels, IM_ARRAYSIZE(kTerrainLabels))) {
                m_height = TerrainBrushHeight(kTerrainKinds[m_terrain], 0.0F);
            }
            const auto kind = kTerrainKinds[m_terrain];
            if (kind != TileKind::Void) {
                const float minHeight = kind == TileKind::Pit ? MapGrid::kMinPitHeight : 0.0F;
                const float maxHeight = kind == TileKind::Pit ? -0.01F : 2.40F;
                ImGui::SliderFloat("高度", &m_height, minHeight, maxHeight, "%.2f");
            }
            break;
        }
        case Brush::Marker:
            ImGui::Combo("标记类型", &m_marker, "地面出怪口\0飞行出怪口\0基地终点\0");
            ImGui::TextDisabled("点击格子放置或取消标记");
            break;
        case Brush::Effect:
            ImGui::Combo("功能地板", &m_effect, "清除功能\0源石\0治疗\0加速\0共鸣源\0允许放箱\0");
            break;
        case Brush::Prop:
            ImGui::Combo("场景物件", &m_prop, "石柱\0高台涌泉口\0大橙色果冻巨菇\0彩色发光果冻小蘑菇\0成簇小菌群\0橡皮擦\0");
            if (m_prop == 0) {
                ImGui::Text("放置朝向：%d°", static_cast<int>(std::round(m_propPillarYaw)));
                ImGui::SameLine();
                if (ImGui::SmallButton("旋转 90° (R)")) HandleRotateKey();
            } else if (m_prop == 2 || m_prop == 3 || m_prop == 4) {
                ImGui::Text("放置角度：%d°", static_cast<int>(std::round(m_propFungiYaw)));
                ImGui::SameLine();
                if (ImGui::SmallButton("旋转 45° (R)")) HandleRotateKey();
            }
            if (m_prop == 3 || m_prop == 4) {
                ImGui::Combo("配色", &m_color, kFungiColorLabels, 7);
                for (int i = 0; i < 7; ++i) {
                    if (i > 0) ImGui::SameLine();
                    ImGui::PushID(i);
                    const auto c = kFungiColors[i];
                    if (ImGui::ColorButton(kFungiColorLabels[i], {c.x, c.y, c.z, 1}, 0, {22, 18})) m_color = i;
                    ImGui::PopID();
                }
                ImGui::Checkbox("随机配色", &m_randomColor);
            }
            break;
        case Brush::Portal: {
            const auto& portals = m_draft->config.portals;
            int paired = 0;
            for (const auto& p : portals) {
                if (p.id >= 0 && p.id < kMaxPortalPairs) ++paired;
            }
            ImGui::Text("配对槽（%d/%d 对）", paired, kMaxPortalPairs);
            const float avail = ImGui::GetContentRegionAvail().x;
            const float spacing = ImGui::GetStyle().ItemSpacing.x;
            const int perRow = std::clamp(static_cast<int>((avail + spacing) / 66.0F), 2, kMaxPortalPairs);
            const float slotW = std::max(52.0F, (avail - spacing * static_cast<float>(perRow - 1)) /
                                                    static_cast<float>(perRow));
            for (int i = 0; i < kMaxPortalPairs; ++i) {
                if (i % perRow != 0) ImGui::SameLine();
                ImGui::PushID(3000 + i);
                const PortalPair* pair = nullptr;
                for (const auto& p : portals) {
                    if (p.id == i) {
                        pair = &p;
                        break;
                    }
                }
                const bool pending = m_anchor.has_value() && m_pair == i;
                const glm::vec3 color = pair ? pair->color : DefaultPortalColor(i);
                const bool active = (m_pair == i);
                if (active) {
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.0F);
                    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(color.x, color.y, color.z, 1.0F));
                }
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(color.x, color.y, color.z, 1.0F));
                char label[32]{};
                std::snprintf(label, sizeof(label), "■%d%s", i + 1, pair ? "✓" : (pending ? " A" : ""));
                if (ImGui::Button(label, {slotW, 26.0F}) && !active) {
                    m_anchor.reset();
                    m_pair = i;
                    SyncSelectionView();
                }
                ImGui::PopStyleColor();
                if (active) {
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar();
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("第 %d 对（%c）：%s\n点击切换当前要放置的配对", i + 1,
                                      static_cast<char>('A' + i),
                                      pair ? "已配对 ✓" : (pending ? "仅入口 A…" : "空"));
                }
                ImGui::PopID();
            }
            if (m_pair >= 0 && m_pair < kMaxPortalPairs) {
                const bool occupied = std::any_of(portals.begin(), portals.end(),
                    [&](const PortalPair& p) { return p.id == m_pair; });
                if (occupied) {
                    ImGui::TextDisabled("当前槽已配对，重新放置会覆盖；可在右侧属性栏改色");
                }
            }
            if (ImGui::Combo("门面朝向", &m_facing, kFacingAxisLabels, 4)) {
                SyncSelectionView();
            }
            UiTheme::PushCyanActiveButton();
            if (ImGui::Button("旋转 90° (R)")) HandleRotateKey();
            UiTheme::PopAccentButton();
            ImGui::SameLine();
            if (ImGui::Button("清空该对")) {
                auto before = *m_draft;
                if (ClearPortal()) {
                    Record(std::move(before));
                    Mark(Refresh::Full);
                }
            }
            ImGui::TextColored(UiTheme::kAccentCyan, "%s",
                               m_anchor ? "再次点击路格放置出口（3D 实时预览朝向）"
                                        : "悬停路格实时预览门框与箭头，点击放置入口");
            break;
        }
    }
}

void LevelEditor::SelectionControls() {
    if (!m_draft || m_selection.empty()) return;
    auto& cfg = m_draft->config;
    auto& grid = m_draft->grid;
    ImGui::Separator();

    if (m_selection.size() == 1U) {
        const TileCoord cell = m_selection.front();
        if (!grid.Contains(cell)) return;
        Tile tile = grid.At(cell);
        ImGui::TextColored(UiTheme::kAccentCyan, "单格精调：(%d, %d)", cell.x, cell.z);
        ImGui::SameLine();
        if (ImGui::SmallButton("删物件/地形(X)")) {
            DeleteSelectedObjects();
            return;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("取消选择")) {
            m_selection.clear();
            SyncSelectionView();
            return;
        }
        if (tile.kind != TileKind::Void && ImGui::SmallButton("删除地形格（设为虚空）")) {
            DeleteSelectedTerrainToVoid();
            return;
        }

        auto currentKind = tile.kind;
        if (currentKind == TileKind::Start || currentKind == TileKind::Goal) currentKind = TileKind::Path;
        const auto current = std::find(std::begin(kTerrainKinds), std::end(kTerrainKinds), currentKind);
        if (ImGui::BeginCombo("该格地形", current == std::end(kTerrainKinds) ?
                             "旧版地形" : kTerrainLabels[current - std::begin(kTerrainKinds)])) {
            for (int i = 0; i < IM_ARRAYSIZE(kTerrainKinds); ++i) {
                const auto kind = kTerrainKinds[i];
                if (!ImGui::Selectable(kTerrainLabels[i], currentKind == kind)) continue;
                auto before = *m_draft;
                if (SetTerrain(cell, kind, TerrainBrushHeight(kind, tile.height))) {
                    tile = grid.At(cell);
                    Record(std::move(before));
                    Mark(Refresh::Full);
                }
            }
            ImGui::EndCombo();
        }
        if (tile.kind == TileKind::Void) return;

        float h = tile.height;
        const float minH = tile.kind == TileKind::Pit ? MapGrid::kMinPitHeight : 0.0F;
        if (ImGui::SliderFloat("该格高度", &h, minH, 2.40F, "%.2f")) {
            if (!m_uiBefore) { m_uiBefore = *m_draft; m_uiBeforeOwner = 2; }
            tile.height = h;
            grid.SetTile(cell, tile);
            MarkDirty();
            Mark(Refresh::Full);
        }
        if (!ImGui::IsItemActive() && m_uiBefore && m_uiBeforeOwner == 2) {
            Record(std::move(*m_uiBefore));
            m_uiBefore.reset();
            m_uiBeforeOwner = 0;
            Mark(Refresh::Full);
        }

        int eff = static_cast<int>(tile.effect);
        if (ImGui::Combo("该格功能", &eff, "无\0源石\0治疗\0加速\0")) {
            auto before = *m_draft;
            tile.effect = static_cast<TileEffect>(eff);
            grid.SetTile(cell, tile);
            Record(std::move(before));
            Mark(Refresh::Full);
        }

        bool hasSeed = std::find(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), cell) != cfg.resonanceSeeds.end();
        if (ImGui::Checkbox("共鸣源", &hasSeed)) {
            auto before = *m_draft;
            if (hasSeed) cfg.resonanceSeeds.push_back(cell);
            else cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), cell),
                                          cfg.resonanceSeeds.end());
            Record(std::move(before));
            Mark(Refresh::Full);
        }
        ImGui::SameLine();
        bool boxOk = tile.boxAllowed;
        ImGui::BeginDisabled(tile.kind != TileKind::Path);
        if (ImGui::Checkbox("允许放箱", &boxOk)) {
            auto before = *m_draft;
            tile.boxAllowed = boxOk;
            grid.SetTile(cell, tile);
            Record(std::move(before));
            Mark(Refresh::Full);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        bool hasAir = std::find(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell) != cfg.airSpawns.end();
        ImGui::BeginDisabled(!CanPlaceAirSpawn(tile.kind) || HasMarker(cfg.goals, cell));
        if (ImGui::Checkbox("飞行口", &hasAir)) {
            auto before = *m_draft;
            if (hasAir) cfg.airSpawns.push_back(cell);
            else cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
            SyncSpawnAndGoalLists();
            Record(std::move(before));
            Mark(Refresh::Full);
        }
        ImGui::EndDisabled();

        bool anyObject = false;
        if (std::find(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell) != cfg.pillarCells.end()) {
            anyObject = true;
            ImGui::Text("  - 石柱（%d°）", static_cast<int>(std::round(cfg.PillarYawFor(cell))));
            ImGui::SameLine();
            if (ImGui::SmallButton("转90°(R)##pillar")) {
                auto before = *m_draft;
                cfg.RotatePillar(cell, 90.0F);
                Record(std::move(before));
                Mark(Refresh::Full);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("移除##pillar")) {
                auto before = *m_draft;
                RemoveEditorPillar(*m_draft, cell);
                Record(std::move(before));
                Mark(Refresh::Full);
            }
        }
        for (int si = 0; si < 2; ++si) {
            if (cfg.springCells[static_cast<std::size_t>(si)] == cell) {
                anyObject = true;
                ImGui::PushID(si);
                ImGui::Text("  - 高台涌泉 #%d", si + 1);
                ImGui::SameLine();
                if (ImGui::SmallButton("移除##spring")) {
                    auto before = *m_draft;
                    cfg.springCells[static_cast<std::size_t>(si)] = kNoCell;
                    if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
                    Record(std::move(before));
                    Mark(Refresh::Full);
                }
                ImGui::PopID();
            }
        }
        for (int pi = 0; pi < static_cast<int>(cfg.portals.size()); ++pi) {
            auto& p = cfg.portals[static_cast<std::size_t>(pi)];
            if (p.entryCell != cell && p.exitCell != cell) continue;
            anyObject = true;
            ImGui::PushID(pi);
            const bool isEntry = (p.entryCell == cell);
            Facing& fRef = isEntry ? p.entryFacing : p.exitFacing;
            ImGui::Text("  - 传送门 %c %s [%s]", static_cast<char>('A' + std::clamp(p.id, 0, kMaxPortalPairs - 1)),
                        isEntry ? "入口" : "出口", kFacingAxisLabels[static_cast<int>(fRef)]);
            ImGui::SameLine();
            if (ImGui::SmallButton("转90°(R)##portal")) {
                auto before = *m_draft;
                fRef = RotateFacingCw(fRef);
                Record(std::move(before));
                Mark(Refresh::Full);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("移除整对##portal")) {
                auto before = *m_draft;
                cfg.portals.erase(cfg.portals.begin() + pi);
                Record(std::move(before));
                Mark(Refresh::Full);
                ImGui::PopID();
                break;
            }
            // One swatch recolors the whole pair: entry and exit share PortalPair::color.
            ImGui::SetNextItemWidth(120.0F);
            glm::vec3 pairColor = p.color;
            if (ImGui::ColorEdit3("门体配色", &pairColor.x, ImGuiColorEditFlags_NoInputs)) {
                if (!m_uiBefore) {
                    m_uiBefore = *m_draft;
                    m_uiBeforeOwner = 2000 + pi;
                }
                p.color = pairColor;
                m_view.portalPreviewColor = pairColor;
                MarkDirty();
                Mark(Refresh::Full);
            }
            if (!ImGui::IsItemActive() && m_uiBefore && m_uiBeforeOwner == 2000 + pi) {
                Record(std::move(*m_uiBefore));
                m_uiBefore.reset();
                m_uiBeforeOwner = 0;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("默认色##portal")) {
                auto before = *m_draft;
                p.color = DefaultPortalColor(p.id);
                m_view.portalPreviewColor = p.color;
                Record(std::move(before));
                Mark(Refresh::Full);
            }
            ImGui::PopID();
        }
        for (int fi = 0; fi < static_cast<int>(cfg.fungiProps.size()); ++fi) {
            auto& f = cfg.fungiProps[static_cast<std::size_t>(fi)];
            if (f.cell != cell) continue;
            anyObject = true;
            ImGui::PushID(1000 + fi);
            const char* label = f.kind == FungiKind::StainedGlass ? "大橙色巨菇"
                              : (f.kind == FungiKind::Jelly ? "发光果冻菇" : "成簇小菌群");
            ImGui::Text("  - %s（%d°）", label, static_cast<int>(std::round(f.YawDegrees())));
            ImGui::SameLine();
            if (ImGui::SmallButton("转45°(R)##fungi")) {
                auto before = *m_draft;
                f.SetYawDegrees(f.YawDegrees() + 45.0F);
                Record(std::move(before));
                Mark(Refresh::Full);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("移除##fungi")) {
                auto before = *m_draft;
                cfg.fungiProps.erase(cfg.fungiProps.begin() + fi);
                Record(std::move(before));
                Mark(Refresh::Full);
                ImGui::PopID();
                break;
            }
            ImGui::SetNextItemWidth(130.0F);
            bool fChanged = ImGui::SliderFloat("缩放", &f.scale, 0.30F, 2.50F, "%.2f");
            const bool fActive = ImGui::IsItemActive();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110.0F);
            fChanged |= ImGui::ColorEdit3("颜色", &f.color.x, ImGuiColorEditFlags_NoInputs);
            if (fChanged) {
                if (!m_uiBefore) { m_uiBefore = *m_draft; m_uiBeforeOwner = 1000 + fi; }
                MarkDirty();
                Mark(Refresh::Full);
            }
            if (!fActive && m_uiBefore && m_uiBeforeOwner == 1000 + fi) {
                Record(std::move(*m_uiBefore));
                m_uiBefore.reset();
                m_uiBeforeOwner = 0;
            }
            ImGui::PopID();
        }
        if (!anyObject) {
            ImGui::TextDisabled("  (该格无放置物件)");
        }
        return;
    }

    // Multi-cell batch edit panel
    ImGui::TextColored(UiTheme::kAccentCyan, "已框选 %d 格（批量编辑）",
                       static_cast<int>(m_selection.size()));
    ImGui::SameLine();
    if (ImGui::SmallButton("清空选区")) {
        m_selection.clear();
        SyncSelectionView();
        return;
    }

    // Copy / Paste / Mirror rows (cleanly wrapped for all widths)
    if (ImGui::SmallButton("复制 (Ctrl+C)")) CopySelection();
    ImGui::SameLine();
    ImGui::BeginDisabled(m_clipboard.Empty());
    if (ImGui::SmallButton("粘贴 (Ctrl+V)")) PasteClipboard();
    ImGui::EndDisabled();
    if (ImGui::SmallButton("选区左右镜像")) MirrorSelection(true);
    ImGui::SameLine();
    if (ImGui::SmallButton("选区上下镜像")) MirrorSelection(false);

    auto applyBatch = [&](auto&& fn, const char* msg) {
        auto before = *m_draft;
        bool changed = false;
        for (const auto cell : m_selection) {
            if (grid.Contains(cell)) changed |= fn(cell);
        }
        if (changed) {
            SyncSpawnAndGoalLists();
            Record(std::move(before));
            Mark(Refresh::Full);
            ShowToast(msg, false, 2.0F);
        }
    };

    if (ImGui::BeginCombo("批量地形", "选择地形")) {
        for (int i = 0; i < IM_ARRAYSIZE(kTerrainKinds); ++i) {
            if (!ImGui::Selectable(kTerrainLabels[i])) continue;
            const auto kind = kTerrainKinds[i];
            applyBatch([&](TileCoord cell) {
                const float height = TerrainBrushHeight(kind, grid.At(cell).height);
                return SetTerrain(cell, kind, height);
            }, "已更新选区地形");
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(92.0F);
    ImGui::DragFloat("##BatchH", &m_batchHeight, 0.05F, 0.0F, 2.40F, "%.2f");
    ImGui::SameLine();
    if (ImGui::SmallButton("统一高度")) {
        applyBatch([&](TileCoord c) {
            Tile t = grid.At(c);
            const float target = t.kind == TileKind::Pit ? MapGrid::kPitDepth : std::clamp(m_batchHeight, 0.0F, 2.40F);
            t.height = target;
            grid.SetTile(c, t);
            return true;
        }, "已批量设置统一高度");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+0.25")) {
        applyBatch([&](TileCoord c) {
            Tile t = grid.At(c);
            if (t.kind == TileKind::Pit) return false;
            t.height = std::clamp(t.height + 0.25F, 0.0F, 2.40F);
            grid.SetTile(c, t);
            return true;
        }, "已批量抬升 +0.25");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("-0.25")) {
        applyBatch([&](TileCoord c) {
            Tile t = grid.At(c);
            if (t.kind == TileKind::Pit) return false;
            t.height = std::clamp(t.height - 0.25F, 0.0F, 2.40F);
            grid.SetTile(c, t);
            return true;
        }, "已批量降低 -0.25");
    }

    ImGui::TextUnformatted("批量功能：");
    ImGui::SameLine();
    if (ImGui::SmallButton("源石")) {
        applyBatch([&](TileCoord c) { Tile t = grid.At(c); t.effect = TileEffect::Originium; grid.SetTile(c, t); return true; }, "已批量刷源石地板");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("治疗")) {
        applyBatch([&](TileCoord c) { Tile t = grid.At(c); t.effect = TileEffect::Heal; grid.SetTile(c, t); return true; }, "已批量刷治疗地板");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("加速")) {
        applyBatch([&](TileCoord c) { Tile t = grid.At(c); t.effect = TileEffect::Haste; grid.SetTile(c, t); return true; }, "已批量刷加速地板");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("共鸣")) {
        applyBatch([&](TileCoord c) {
            if (std::find(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), c) != cfg.resonanceSeeds.end()) return false;
            cfg.resonanceSeeds.push_back(c);
            return true;
        }, "已批量添加共鸣源");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("放箱")) {
        applyBatch([&](TileCoord c) {
            Tile t = grid.At(c);
            if (t.kind != TileKind::Path) return false;
            t.boxAllowed = true;
            grid.SetTile(c, t);
            return true;
        }, "已批量标记允许放箱");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("清功能")) {
        applyBatch([&](TileCoord c) {
            Tile t = grid.At(c);
            t.effect = TileEffect::None;
            t.boxAllowed = false;
            grid.SetTile(c, t);
            cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), c),
                                     cfg.resonanceSeeds.end());
            return true;
        }, "已批量清除功能格");
    }

    if (ImGui::Button("智能删除：清物件 / 删地形 (X)", {-1.0F, 0.0F})) {
        DeleteSelectedObjects();
    }
    if (ImGui::Button("删除地形格（设为虚空）", {-1.0F, 0.0F})) {
        DeleteSelectedTerrainToVoid();
    }
}

void LevelEditor::AtmosphereControls() {
    if (!ImGui::CollapsingHeader("默认氛围")) return;
    auto& a = m_draft->config.defaultAtmosphere;
    const auto before = a;
    bool changed = ImGui::SliderFloat("默认太阳仰角", &a.sunElevation, -5.0F, 85.0F, "%.1f");
    const bool sunActive = ImGui::IsItemActive();
    int state = static_cast<int>(a.environment);
    if (ImGui::Combo("默认环境状态", &state, "常态\0涨潮\0黑暗\0低温\0源石风暴\0")) {
        a.environment = static_cast<EnvironmentState>(state);
        changed = true;
    }
    changed |= ImGui::Checkbox("默认开启涌泉", &a.springsEnabled);
    if (changed) {
        if (!m_uiBefore) {
            m_uiBefore = *m_draft;
            m_uiBefore->config.defaultAtmosphere = before;
            m_uiBeforeOwner = 1;
        }
        MarkDirty();
        Mark(Refresh::Preview);
    }
    if (!sunActive && m_uiBefore && m_uiBeforeOwner == 1) {
        Record(std::move(*m_uiBefore));
        m_uiBefore.reset();
        m_uiBeforeOwner = 0;
        Mark(Refresh::Full);
    }
}

void LevelEditor::TemplateControls() {
    auto& templates = m_draft->config.enemyTemplates;
    if (ImGui::Button("载入默认4套")) {
        auto before = *m_draft;
        templates = DefaultEnemyTemplates();
        m_selectedTemplate = 0;
        m_templateNameIndex = -1;
        Record(std::move(before));
        Mark(Refresh::Preview);
    }
    ImGui::SameLine();
    if (ImGui::Button("+ 新增模板")) {
        auto before = *m_draft;
        EnemyTemplate tpl;
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "自定义怪 %d", static_cast<int>(templates.size()) + 1);
        tpl.name = buf;
        templates.push_back(std::move(tpl));
        m_selectedTemplate = static_cast<int>(templates.size()) - 1;
        m_templateNameIndex = -1;
        Record(std::move(before));
        Mark(Refresh::Preview);
    }
    if (!templates.empty()) {
        m_selectedTemplate = std::clamp(m_selectedTemplate, 0, static_cast<int>(templates.size()) - 1);
        ImGui::SameLine();
        if (ImGui::Button("复制")) {
            auto before = *m_draft;
            auto copy = templates[static_cast<std::size_t>(m_selectedTemplate)];
            copy.name += " 副本";
            templates.push_back(std::move(copy));
            m_selectedTemplate = static_cast<int>(templates.size()) - 1;
            m_templateNameIndex = -1;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
        ImGui::SameLine();
        if (ImGui::Button("删除")) {
            auto before = *m_draft;
            templates.erase(templates.begin() + m_selectedTemplate);
            m_selectedTemplate = std::max(0, m_selectedTemplate - 1);
            m_templateNameIndex = -1;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
    }

    if (templates.empty()) {
        ImGui::TextWrapped("当前未定义怪物模板。点击「载入默认4套」或「+ 新增模板」即可自定义血量、移速、缩放、染色与飞行属性。");
        return;
    }

    if (ImGui::BeginChild("TemplateList", {0, 108}, true)) {
        for (int i = 0; i < static_cast<int>(templates.size()); ++i) {
            const auto& t = templates[static_cast<std::size_t>(i)];
            char row[160]{};
            std::snprintf(row, sizeof(row), "#%d %s  HP:%d 速:%.2f%s",
                          i, t.name.c_str(), t.maxHp, static_cast<double>(t.moveSpeed),
                          t.isFlying ? " [飞行]" : "");
            if (ImGui::Selectable(row, i == m_selectedTemplate)) {
                m_selectedTemplate = i;
                m_templateNameIndex = -1;
            }
        }
    }
    ImGui::EndChild();

    auto& tpl = templates[static_cast<std::size_t>(m_selectedTemplate)];
    if (m_templateNameIndex != m_selectedTemplate) {
        SetText(m_templateNameBuf, tpl.name);
        m_templateNameIndex = m_selectedTemplate;
    }
    bool changed = false;
    if (ImGui::InputText("模板名称", m_templateNameBuf.data(), m_templateNameBuf.size())) {
        if (m_templateNameBuf.front() != '\0') {
            tpl.name = m_templateNameBuf.data();
            changed = true;
        }
    }
    int variant = static_cast<int>(tpl.visualVariant);
    if (ImGui::Combo("外观模型", &variant, "红角怪\0黄毛重装\0粉羊装甲\0小白羊\0")) {
        tpl.visualVariant = static_cast<EnemyVisualVariant>(variant);
        changed = true;
    }
    changed |= ImGui::ColorEdit3("染色 Tint", &tpl.colorTint.x);
    changed |= ImGui::SliderFloat("模型缩放", &tpl.scale, 0.50F, 2.00F, "%.2f");
    changed |= ImGui::SliderInt("最大生命值", &tpl.maxHp, 1, 200);
    changed |= ImGui::SliderFloat("移动速度", &tpl.moveSpeed, 0.40F, 5.00F, "%.2f");
    changed |= ImGui::SliderInt("近战攻击力", &tpl.attackDamage, 1, 30);
    changed |= ImGui::SliderInt("重量 (1轻/2中/3重)", &tpl.baseWeight, 1, 3);
    changed |= ImGui::Checkbox("免疫深坑", &tpl.pitImmune);
    ImGui::SameLine();
    changed |= ImGui::Checkbox("飞行单位", &tpl.isFlying);
    changed |= ImGui::SliderInt("进基地扣血", &tpl.goalDamage, 1, 20);
    if (changed) {
        MarkDirty();
        Mark(Refresh::Preview);
    }
}

void LevelEditor::SpawnTimelineControls() {
    auto& cfg = m_draft->config;
    auto& events = cfg.spawnEvents;
    if (ImGui::Button("+ 新增出怪事件")) {
        auto before = *m_draft;
        if (cfg.enemyTemplates.empty()) {
            cfg.enemyTemplates = DefaultEnemyTemplates();
        }
        SpawnEvent ev;
        ev.spawnTime = events.empty() ? 0.5F : events.back().spawnTime + 2.5F;
        if (cfg.groundSpawns.empty() && !cfg.airSpawns.empty()) {
            ev.spawnType = SpawnSourceType::Air;
            ev.templateIndex = std::min(3, static_cast<int>(cfg.enemyTemplates.size()) - 1);
        }
        events.push_back(std::move(ev));
        m_selectedEvent = static_cast<int>(events.size()) - 1;
        Record(std::move(before));
        Mark(Refresh::Preview);
    }
    if (!events.empty()) {
        m_selectedEvent = std::clamp(m_selectedEvent, 0, static_cast<int>(events.size()) - 1);
        ImGui::SameLine();
        if (ImGui::Button("复制")) {
            auto before = *m_draft;
            auto copy = events[static_cast<std::size_t>(m_selectedEvent)];
            copy.spawnTime += 2.0F;
            events.push_back(std::move(copy));
            m_selectedEvent = static_cast<int>(events.size()) - 1;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
        ImGui::SameLine();
        if (ImGui::Button("删除")) {
            auto before = *m_draft;
            events.erase(events.begin() + m_selectedEvent);
            m_selectedEvent = std::max(0, m_selectedEvent - 1);
            if (events.empty()) {
                m_pickingWaypoints = false;
                m_pickingAirdrop = false;
            }
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
        ImGui::SameLine();
        if (ImGui::Button("清空")) {
            auto before = *m_draft;
            events.clear();
            m_pickingWaypoints = false;
            m_pickingAirdrop = false;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
    }

    if (events.empty()) {
        ImGui::TextWrapped("当前未配置自定义波次事件，试玩时沿用默认 2 波规则。点击「+ 新增出怪事件」即可按时间轴、出怪口、空降落点与路径点编排波次。");
        return;
    }

    if (ImGui::BeginChild("EventList", {0, 108}, true)) {
        for (int i = 0; i < static_cast<int>(events.size()); ++i) {
            const auto& e = events[static_cast<std::size_t>(i)];
            const char* tplName = (e.templateIndex >= 0 &&
                                   e.templateIndex < static_cast<int>(cfg.enemyTemplates.size()))
                ? cfg.enemyTemplates[static_cast<std::size_t>(e.templateIndex)].name.c_str()
                : "默认怪";
            char row[200]{};
            if (e.spawnType == SpawnSourceType::Airdrop) {
                std::snprintf(row, sizeof(row), "#%d %.1fs x%d 空降(%d,%d) %s [%s]",
                              i + 1, static_cast<double>(e.spawnTime), e.count,
                              e.dropCell.x, e.dropCell.z, tplName,
                              e.pathMode == SpawnPathMode::Waypoints ? "路径点" : "流场");
            } else {
                std::snprintf(row, sizeof(row), "#%d %.1fs x%d %s#%d %s [%s]",
                              i + 1, static_cast<double>(e.spawnTime), e.count,
                              e.spawnType == SpawnSourceType::Air ? "飞口" : "地口",
                              e.spawnIndex, tplName,
                              e.pathMode == SpawnPathMode::Waypoints ? "路径点" : "流场");
            }
            if (ImGui::Selectable(row, i == m_selectedEvent)) {
                m_selectedEvent = i;
                UpdatePathPreview();
            }
        }
    }
    ImGui::EndChild();

    auto& ev = events[static_cast<std::size_t>(m_selectedEvent)];
    bool changed = false;
    changed |= ImGui::DragFloat("出场时间 (秒)", &ev.spawnTime, 0.25F, 0.0F, 600.0F, "%.2f");
    changed |= ImGui::SliderInt("出怪数量", &ev.count, 1, 50);
    changed |= ImGui::SliderFloat("出怪间隔 (秒)", &ev.interval, 0.10F, 15.0F, "%.2f");

    int spawnType = static_cast<int>(ev.spawnType);
    if (ImGui::Combo("出怪来源", &spawnType, "地面出怪口\0高空飞行口\0空降落点 (Airdrop)\0")) {
        ev.spawnType = static_cast<SpawnSourceType>(spawnType);
        ev.spawnIndex = 0;
        if (ev.spawnType == SpawnSourceType::Airdrop &&
            (!m_draft->grid.Contains(ev.dropCell) || !CanAirdrop(m_draft->grid.At(ev.dropCell).kind))) {
            ev.dropCell = cfg.entryCell;
        }
        if (ev.spawnType != SpawnSourceType::Airdrop) m_pickingAirdrop = false;
        changed = true;
    }
    if (ev.spawnType == SpawnSourceType::Airdrop) {
        ImGui::Text("空降落点：(%d, %d)", ev.dropCell.x, ev.dropCell.z);
        ImGui::SameLine();
        if (m_pickingAirdrop) {
            UiTheme::PushAmberButton();
            if (ImGui::Button("正在选空降点 (右键退出)")) m_pickingAirdrop = false;
            UiTheme::PopAccentButton();
        } else {
            if (ImGui::Button("在地图上选空降点")) {
                m_pickingAirdrop = true;
                m_pickingWaypoints = false;
            }
        }
    } else {
        const auto& spawnList = ev.spawnType == SpawnSourceType::Air ? cfg.airSpawns : cfg.groundSpawns;
        if (spawnList.empty()) {
            ImGui::TextColored(UiTheme::kAccentAmber, "请先在「地图与物件」中放置对应类型的出怪口");
        } else {
            ev.spawnIndex = std::clamp(ev.spawnIndex, 0, static_cast<int>(spawnList.size()) - 1);
            char curSpawn[48]{};
            std::snprintf(curSpawn, sizeof(curSpawn), "#%d (%d, %d)",
                          ev.spawnIndex, spawnList[static_cast<std::size_t>(ev.spawnIndex)].x,
                          spawnList[static_cast<std::size_t>(ev.spawnIndex)].z);
            if (ImGui::BeginCombo("出怪口编号", curSpawn)) {
                for (int i = 0; i < static_cast<int>(spawnList.size()); ++i) {
                    char item[48]{};
                    std::snprintf(item, sizeof(item), "#%d (%d, %d)",
                                  i, spawnList[static_cast<std::size_t>(i)].x,
                                  spawnList[static_cast<std::size_t>(i)].z);
                    if (ImGui::Selectable(item, i == ev.spawnIndex)) {
                        ev.spawnIndex = i;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
        }
    }

    if (!cfg.enemyTemplates.empty()) {
        ev.templateIndex = std::clamp(ev.templateIndex, 0, static_cast<int>(cfg.enemyTemplates.size()) - 1);
        const char* curTpl = cfg.enemyTemplates[static_cast<std::size_t>(ev.templateIndex)].name.c_str();
        if (ImGui::BeginCombo("怪物模板", curTpl)) {
            for (int i = 0; i < static_cast<int>(cfg.enemyTemplates.size()); ++i) {
                char item[96]{};
                std::snprintf(item, sizeof(item), "#%d %s", i,
                              cfg.enemyTemplates[static_cast<std::size_t>(i)].name.c_str());
                if (ImGui::Selectable(item, i == ev.templateIndex)) {
                    ev.templateIndex = i;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
    }

    const auto goals = cfg.EffectiveGoals();
    char curGoal[48]{};
    if (ev.targetGoalIndex < 0 || ev.targetGoalIndex >= static_cast<int>(goals.size())) {
        ev.targetGoalIndex = -1;
        std::snprintf(curGoal, sizeof(curGoal), "最近基地 (自动)");
    } else {
        const auto g = goals[static_cast<std::size_t>(ev.targetGoalIndex)];
        std::snprintf(curGoal, sizeof(curGoal), "基地 #%d (%d, %d)", ev.targetGoalIndex, g.x, g.z);
    }
    if (ImGui::BeginCombo("目标基地", curGoal)) {
        if (ImGui::Selectable("最近基地 (自动)", ev.targetGoalIndex < 0)) {
            ev.targetGoalIndex = -1;
            changed = true;
        }
        for (int i = 0; i < static_cast<int>(goals.size()); ++i) {
            char item[48]{};
            std::snprintf(item, sizeof(item), "基地 #%d (%d, %d)", i,
                          goals[static_cast<std::size_t>(i)].x, goals[static_cast<std::size_t>(i)].z);
            if (ImGui::Selectable(item, ev.targetGoalIndex == i)) {
                ev.targetGoalIndex = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }

    int pathMode = static_cast<int>(ev.pathMode);
    if (ImGui::Combo("寻路模式", &pathMode, "自动流场 (FlowField)\0自定义路径点 (Waypoints)\0")) {
        ev.pathMode = static_cast<SpawnPathMode>(pathMode);
        if (ev.pathMode != SpawnPathMode::Waypoints) m_pickingWaypoints = false;
        changed = true;
    }

    if (ev.pathMode == SpawnPathMode::Waypoints) {
        if (m_pickingWaypoints) {
            UiTheme::PushCyanActiveButton();
            if (ImGui::Button("正在点选路径点 (右键退出)")) m_pickingWaypoints = false;
            UiTheme::PopAccentButton();
        } else {
            if (ImGui::Button("在地图上点选路径点")) {
                m_pickingWaypoints = true;
                m_pickingAirdrop = false;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("清空路径点") && !ev.waypoints.empty()) {
            auto before = *m_draft;
            ev.waypoints.clear();
            Record(std::move(before));
            changed = true;
        }
        ImGui::SetNextItemWidth(74.0F);
        ImGui::DragFloat("默认停留(秒)", &m_defaultWaypointWait, 0.25F, 0.0F, 30.0F, "%.1f");
        ImGui::SameLine();
        if (ImGui::SmallButton("0s")) m_defaultWaypointWait = 0.0F;
        ImGui::SameLine();
        if (ImGui::SmallButton("2s")) m_defaultWaypointWait = 2.0F;
        ImGui::SameLine();
        if (ImGui::SmallButton("5s")) m_defaultWaypointWait = 5.0F;
        for (int wi = 0; wi < static_cast<int>(ev.waypoints.size()); ++wi) {
            ImGui::PushID(wi);
            auto& wp = ev.waypoints[static_cast<std::size_t>(wi)];
            ImGui::Text("#%d (%d,%d)", wi + 1, wp.cell.x, wp.cell.z);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(68.0F);
            if (ImGui::DragFloat("停留", &wp.waitSeconds, 0.1F, 0.0F, 30.0F, "%.1f")) {
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("上") && wi > 0) {
                std::swap(ev.waypoints[static_cast<std::size_t>(wi)],
                          ev.waypoints[static_cast<std::size_t>(wi - 1)]);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("下") && wi + 1 < static_cast<int>(ev.waypoints.size())) {
                std::swap(ev.waypoints[static_cast<std::size_t>(wi)],
                          ev.waypoints[static_cast<std::size_t>(wi + 1)]);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("删")) {
                ev.waypoints.erase(ev.waypoints.begin() + wi);
                changed = true;
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
    }

    if (changed) {
        MarkDirty();
        UpdatePathPreview();
        Mark(Refresh::Preview);
    }
}

void LevelEditor::ExecutePending(Actions& actions) {
    const auto kind = std::exchange(m_pendingKind, PendingKind::None);
    switch (kind) {
        case PendingKind::LoadIndex:
            actions.load = m_pendingLoadIndex;
            break;
        case PendingKind::NewModal:
            m_modalSourceMode = m_pendingNewCopyCurrent ? 1 : 0;
            m_modalCols = m_draft ? m_draft->grid.CellsX() : 16;
            m_modalRows = m_draft ? m_draft->grid.CellsZ() : 8;
            SetText(m_modalTitle, m_pendingNewCopyCurrent && m_draft
                ? (m_draft->config.EffectiveDisplayName() + " 副本") : "新自制关卡");
            SetText(m_modalKey, "");
            m_modalError.clear();
            m_openNewModal = true;
            break;
        case PendingKind::ForkBuiltin:
            m_saveAsThenExecutePending = false;
            SetText(m_modalTitle, m_draft ? (m_draft->config.EffectiveDisplayName() + "（改）") : "派生关卡");
            SetText(m_modalKey, "");
            m_modalError.clear();
            m_openSaveAsModal = true;
            break;
        case PendingKind::ExitEditor:
            actions.exitToGame = true;
            break;
        case PendingKind::None:
            break;
    }
}

void LevelEditor::DrawTopToolbar(Actions& actions, float& topBarBottom) {
    const auto display = ImGui::GetIO().DisplaySize;
    const bool narrow = display.x < 920.0F;
    const float barMargin = 8.0F;
    ImGui::SetNextWindowPos({barMargin, barMargin}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({std::max(280.0F, display.x - barMargin * 2.0F), 0.0F}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, narrow ? ImVec2{8.0F, 6.0F} : ImVec2{12.0F, 8.0F});
    if (ImGui::Begin("##EditorTopBar", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoScrollbar)) {
        const auto& style = ImGui::GetStyle();
        const float maxX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        auto placeNext = [&](const char* label, bool first = false) {
            if (first) return;
            const float btnW = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0F + 6.0F;
            if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + btnW < maxX) {
                ImGui::SameLine();
            }
        };

        // Drawer toggle
        const bool drawerWasOpen = m_drawerOpen;
        if (drawerWasOpen) UiTheme::PushCyanActiveButton();
        if (ImGui::Button(drawerWasOpen ? "◀ 关卡库" : "▶ 关卡库")) {
            m_drawerOpen = !m_drawerOpen;
        }
        if (drawerWasOpen) UiTheme::PopAccentButton();

        // Tool buttons
        auto toolBtn = [&](const char* label, bool active, auto&& onClick) {
            placeNext(label);
            if (active) UiTheme::PushCyanActiveButton();
            if (ImGui::Button(label)) onClick();
            if (active) UiTheme::PopAccentButton();
        };

        toolBtn("选择/框选", m_toolMode == ToolMode::Select, [&] {
            FinishStroke();
            m_anchor.reset();
            m_pickingWaypoints = false;
            m_pickingAirdrop = false;
            m_toolMode = ToolMode::Select;
            SyncSelectionView();
        });
        toolBtn("地形", m_toolMode == ToolMode::Paint && m_brush == Brush::Terrain, [&] {
            FinishStroke();
            m_anchor.reset();
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Terrain;
            SyncSelectionView();
        });
        toolBtn("出入口", m_toolMode == ToolMode::Paint && m_brush == Brush::Marker, [&] {
            FinishStroke();
            m_anchor.reset();
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Marker;
            SyncSelectionView();
        });
        toolBtn("功能格", m_toolMode == ToolMode::Paint && m_brush == Brush::Effect, [&] {
            FinishStroke();
            m_anchor.reset();
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Effect;
            SyncSelectionView();
        });
        toolBtn("物件/蘑菇", m_toolMode == ToolMode::Paint && m_brush == Brush::Prop, [&] {
            FinishStroke();
            m_anchor.reset();
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Prop;
            SyncSelectionView();
        });
        toolBtn("传送门", m_toolMode == ToolMode::Paint && m_brush == Brush::Portal, [&] {
            FinishStroke();
            m_anchor.reset();
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Portal;
            SyncSelectionView();
        });

        // Undo / Redo / Save / Play
        placeNext("撤销");
        ImGui::BeginDisabled(m_undo.empty() && !m_anchor);
        if (ImGui::Button("撤销")) Undo();
        ImGui::EndDisabled();

        placeNext("重做");
        ImGui::BeginDisabled(m_redo.empty());
        if (ImGui::Button("重做")) Redo();
        ImGui::EndDisabled();

        const char* saveLabel = m_isReadOnly ? "另存自制 (Ctrl+S)" : "保存 (Ctrl+S)";
        placeNext(saveLabel);
        const bool wasDirty = m_dirty;
        if (wasDirty) UiTheme::PushAmberButton();
        if (ImGui::Button(saveLabel)) {
            RequestQuickSave();
        }
        if (wasDirty) UiTheme::PopAccentButton();

        placeNext("▶ 试玩");
        UiTheme::PushAmberButton();
        if (ImGui::Button("▶ 试玩")) {
            actions.play = true;
        }
        UiTheme::PopAccentButton();

        // Status badges (level title + dirty '*' + connected/missing/disconnected)
        const std::string title = m_draft->config.EffectiveDisplayName();
        const std::string titleBadge = title + (m_dirty ? " *" : "") + (m_isReadOnly ? " [只读]" : "");
        const float badgeW = ImGui::CalcTextSize(titleBadge.c_str()).x + 170.0F;
        if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + badgeW < maxX) {
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            ImGui::SameLine();
        }
        ImGui::TextColored(m_dirty ? UiTheme::kAccentAmber : UiTheme::kTextMain, "%s", titleBadge.c_str());
        ImGui::SameLine();
        switch (m_routeStatus) {
            case RouteStatus::Ready: {
                const auto& cfg = m_draft->config;
                if (cfg.groundSpawns.empty()) {
                    ImGui::TextColored(UiTheme::kAccentCyan, "[√ 飞行/空降就绪]");
                } else {
                    ImGui::TextColored(UiTheme::kSuccessGreen, "[√ 连通 %d步]", *m_routeSteps);
                }
                break;
            }
            case RouteStatus::MissingBoth:
                ImGui::TextColored(UiTheme::kAccentAmber, "[! 缺少起点与终点]");
                break;
            case RouteStatus::MissingSpawn:
                ImGui::TextColored(UiTheme::kAccentAmber, "[! 缺少起点]");
                break;
            case RouteStatus::MissingGoal:
                ImGui::TextColored(UiTheme::kAccentAmber, "[! 缺少终点]");
                break;
            case RouteStatus::Disconnected:
                ImGui::TextColored(UiTheme::kDangerRed, "[! 未连通]");
                break;
        }
        ImGui::SameLine();
        ImGui::Checkbox("流向", &m_view.showRoutes);

        topBarBottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void LevelEditor::DrawLibraryDrawer(const std::vector<LevelFile>& levels, bool hasAutosave,
                                    float topY, Actions& actions) {
    const auto display = ImGui::GetIO().DisplaySize;
    if (!m_drawerOpen || display.x < 700.0F) {
        m_leftDrawerWidth = 0.0F;
        return;
    }
    const float drawerW = std::clamp(display.x * 0.16F, 225.0F, 275.0F);
    const float drawerH = std::max(140.0F, display.y - topY - 16.0F);
    m_leftDrawerWidth = drawerW + 12.0F;

    ImGui::SetNextWindowPos({8.0F, topY + 8.0F}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({drawerW, drawerH}, ImGuiCond_Always);
    if (ImGui::Begin("关卡库###EditorLibraryDrawer", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        // Autosave recovery banner
        if (hasAutosave) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.24F, 0.16F, 0.07F, 0.96F});
            ImGui::PushStyleColor(ImGuiCol_Border, UiTheme::kAccentAmber);
            if (ImGui::BeginChild("AutosaveBanner", {0.0F, ImGui::GetTextLineHeightWithSpacing() * 3.1F}, true)) {
                ImGui::TextColored(UiTheme::kAccentAmber, "检测到未保存自动草稿");
                UiTheme::PushAmberButton();
                if (ImGui::SmallButton("恢复上次未保存草稿")) {
                    actions.restoreAutosave = true;
                }
                UiTheme::PopAccentButton();
                ImGui::SameLine();
                if (ImGui::SmallButton("忽略")) {
                    actions.dismissAutosave = true;
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);
        }

        // Section 1: Built-in templates [read-only]
        ImGui::SeparatorText("内置模板 [只读]");
        for (std::size_t i = 0; i < levels.size(); ++i) {
            const auto& lf = levels[i];
            if (!lf.readOnly) continue;
            const bool selected = (lf.key == m_selectedKey);
            ImGui::PushID(lf.key.c_str());
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Header, ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.36F});
            }
            char itemLabel[160]{};
            std::snprintf(itemLabel, sizeof(itemLabel), "%s  [%d×%d]", lf.displayName.c_str(), lf.cols, lf.rows);
            if (ImGui::Selectable(itemLabel, selected)) {
                if (lf.key != m_selectedKey) {
                    RequestSwitchLevel(i);
                }
            }
            if (selected) ImGui::PopStyleColor();
            ImGui::PopID();
        }
        if (ImGui::Button("派生为自制关", {-1.0F, 0.0F})) {
            SetText(m_modalTitle, m_draft->config.EffectiveDisplayName() + "（自制）");
            SetText(m_modalKey, MakeUniqueCustomKey(m_selectedKey + "_mod", levels));
            m_modalError.clear();
            m_saveAsThenExecutePending = false;
            m_openSaveAsModal = true;
        }

        // Section 2: My Custom Levels (assets/levels/custom/)
        ImGui::SeparatorText("我的自制关卡");
        UiTheme::PushCyanActiveButton();
        if (ImGui::Button("+ 新建关卡", {-1.0F, 0.0F})) {
            RequestNewLevelModal(false);
        }
        UiTheme::PopAccentButton();

        const LevelFile* currentCustom = nullptr;
        for (const auto& lf : levels) {
            if (!lf.readOnly && lf.key == m_selectedKey) {
                currentCustom = &lf;
                break;
            }
        }
        if (ImGui::SmallButton("复制副本")) {
            SetText(m_modalTitle, m_draft->config.EffectiveDisplayName() + " 副本");
            SetText(m_modalKey, MakeUniqueCustomKey(m_selectedKey + "_copy", levels));
            m_modalError.clear();
            m_saveAsThenExecutePending = false;
            m_openSaveAsModal = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(currentCustom == nullptr);
        if (ImGui::SmallButton("重命名") && currentCustom) {
            m_modalTargetPath = currentCustom->path;
            m_modalTargetLabel = currentCustom->displayName;
            SetText(m_modalTitle, m_draft->config.EffectiveDisplayName());
            SetText(m_modalKey, currentCustom->key);
            m_modalError.clear();
            m_openRenameModal = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("删除") && currentCustom) {
            m_modalTargetPath = currentCustom->path;
            m_modalTargetLabel = currentCustom->displayName + " (" + currentCustom->key + ".json)";
            m_openDeleteModal = true;
        }
        ImGui::EndDisabled();

        if (ImGui::BeginChild("CustomLevelList", {0.0F, 0.0F}, true)) {
            int customCount = 0;
            for (std::size_t i = 0; i < levels.size(); ++i) {
                const auto& lf = levels[i];
                if (lf.readOnly) continue;
                ++customCount;
                const bool selected = (lf.key == m_selectedKey);
                ImGui::PushID(lf.key.c_str());
                if (selected) {
                    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.40F});
                }
                char label[220]{};
                std::snprintf(label, sizeof(label), "%s%s\n%d×%d · %d 怪 · %s",
                              lf.displayName.c_str(),
                              (selected && m_dirty) ? " *" : "",
                              lf.cols, lf.rows, lf.enemyCount, lf.key.c_str());
                if (ImGui::Selectable(label, selected, 0, {0.0F, ImGui::GetTextLineHeight() * 2.25F})) {
                    if (lf.key != m_selectedKey) {
                        RequestSwitchLevel(i);
                    }
                }
                if (selected) ImGui::PopStyleColor();
                ImGui::PopID();
            }
            if (customCount == 0) {
                ImGui::TextDisabled("暂无自制关卡");
                ImGui::TextDisabled("点击「+ 新建关卡」或「派生为自制关」开始创作");
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void LevelEditor::DrawInspectorPanel(float topY, Actions& actions) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float panelW = display.x < 780.0F
        ? std::clamp(display.x * 0.44F, 260.0F, 340.0F)
        : std::clamp(display.x * 0.24F, 360.0F, 430.0F);
    const float panelH = std::max(140.0F, display.y - topY - 16.0F);

    ImGui::SetNextWindowPos({display.x - panelW - 8.0F, topY + 8.0F}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({panelW, panelH}, ImGuiCond_Always);
    if (ImGui::Begin("属性工作台###EditorInspector", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        const auto& cfg = m_draft->config;
        ImGui::Text("尺寸 %d×%d | 地口:%d 飞口:%d 基地:%d 事件:%d",
                    m_draft->grid.CellsX(), m_draft->grid.CellsZ(),
                    static_cast<int>(cfg.groundSpawns.size()),
                    static_cast<int>(cfg.airSpawns.size()),
                    static_cast<int>(cfg.goals.size()),
                    static_cast<int>(cfg.spawnEvents.size()));
        if (m_view.hover) {
            ImGui::TextDisabled("悬停格：(%d, %d)  |  R 旋转 / X 删除 / Ctrl+S 保存",
                                m_view.hover->x, m_view.hover->z);
        } else {
            ImGui::TextDisabled("快捷键：R 旋转 / X 清物件或删地形 / Ctrl+S 保存");
        }
        ImGui::Separator();

        if (ImGui::BeginTabBar("LevelEditorTabs")) {
            if (ImGui::BeginTabItem("地图与物件")) {
                m_pickingWaypoints = false;
                m_pickingAirdrop = false;
                MetadataControls();
                ModelControls();
                SelectionControls();
                AtmosphereControls();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("怪物模板")) {
                m_pickingWaypoints = false;
                m_pickingAirdrop = false;
                TemplateControls();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("波次与路径")) {
                SpawnTimelineControls();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        if (!m_message.empty()) {
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, m_messageError ? UiTheme::kDangerRed : UiTheme::kSuccessGreen);
            ImGui::TextWrapped("%s", m_message.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
    (void)actions;
}

void LevelEditor::DrawModals(const std::vector<LevelFile>& levels, Actions& actions) {
    const auto display = ImGui::GetIO().DisplaySize;
    const ImVec2 center{display.x * 0.5F, display.y * 0.5F};

    // 1) Unsaved changes interception modal
    if (m_openUnsavedModal) {
        ImGui::OpenPopup("未保存改动确认###UnsavedGuardModal");
        m_openUnsavedModal = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, {0.5F, 0.5F});
    if (ImGui::BeginPopupModal("未保存改动确认###UnsavedGuardModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(UiTheme::kAccentAmber, "当前关卡「%s」存在未保存改动！",
                           m_draft->config.EffectiveDisplayName().c_str());
        ImGui::TextWrapped("直接切换会丢失本次编辑内容，请选择：");
        if (!Connected()) {
            ImGui::TextColored(UiTheme::kAccentAmber, "提示：当前为未完成草稿，仍可先保存 JSON 稍后继续编辑。");
        }
        ImGui::Separator();

        UiTheme::PushAmberButton();
        if (ImGui::Button("保存并切换")) {
            ImGui::CloseCurrentPopup();
            if (m_isReadOnly || m_selectedKey.empty() || m_selectedKey == "classic" || m_selectedKey == "fungi_dam") {
                m_saveAsThenExecutePending = true;
                SetText(m_modalTitle, m_draft->config.EffectiveDisplayName() + "（自制）");
                SetText(m_modalKey, MakeUniqueCustomKey(m_selectedKey + "_mod", levels));
                m_modalError.clear();
                m_openSaveAsModal = true;
            } else {
                actions.save = SaveAction::Save;
                if (m_pendingKind == PendingKind::LoadIndex) {
                    actions.loadAfterSave = m_pendingLoadIndex;
                    m_pendingKind = PendingKind::None;
                } else if (m_pendingKind == PendingKind::ExitEditor) {
                    actions.exitAfterSave = true;
                    m_pendingKind = PendingKind::None;
                } else if (m_pendingKind == PendingKind::NewModal) {
                    ExecutePending(actions);
                }
            }
        }
        UiTheme::PopAccentButton();

        ImGui::SameLine();
        if (ImGui::Button("不保存切换")) {
            m_dirty = false;
            ImGui::CloseCurrentPopup();
            ExecutePending(actions);
        }
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            m_pendingKind = PendingKind::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // 2) New Custom Level modal
    if (m_openNewModal) {
        if (m_modalKey[0] == '\0') {
            SetText(m_modalKey, MakeUniqueCustomKey("custom_stage", levels));
        }
        ImGui::OpenPopup("新建自制关卡###NewLevelModal");
        m_openNewModal = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, {0.5F, 0.5F});
    if (ImGui::BeginPopupModal("新建自制关卡###NewLevelModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("中文标题", m_modalTitle.data(), m_modalTitle.size());
        ImGui::InputText("英文文件名", m_modalKey.data(), m_modalKey.size(), ImGuiInputTextFlags_CharsNoBlank);
        ImGui::RadioButton("空白平地", &m_modalSourceMode, 0);
        ImGui::SameLine();
        ImGui::RadioButton("复制当前关卡", &m_modalSourceMode, 1);
        if (m_modalSourceMode == 0) {
            ImGui::SliderInt("列 (6..32)", &m_modalCols, 6, 32);
            ImGui::SliderInt("行 (6..24)", &m_modalRows, 6, 24);
            if (ImGui::SmallButton("8×6")) { m_modalCols = 8; m_modalRows = 6; }
            ImGui::SameLine();
            if (ImGui::SmallButton("16×8")) { m_modalCols = 16; m_modalRows = 8; }
            ImGui::SameLine();
            if (ImGui::SmallButton("24×16")) { m_modalCols = 24; m_modalRows = 16; }
            ImGui::SameLine();
            if (ImGui::SmallButton("32×24")) { m_modalCols = 32; m_modalRows = 24; }
        }
        if (!m_modalError.empty()) {
            ImGui::TextColored(UiTheme::kDangerRed, "%s", m_modalError.c_str());
        }
        ImGui::Separator();
        UiTheme::PushCyanActiveButton();
        if (ImGui::Button("创建并保存")) {
            try {
                const auto validKey = CustomLevelKey(m_modalKey.data());
                const std::string title = m_modalTitle[0] != '\0' ? std::string(m_modalTitle.data()) : validKey;
                if (m_modalSourceMode == 0) {
                    NewBlank(m_modalCols, m_modalRows, title, validKey, true);
                } else {
                    auto copy = *m_draft;
                    copy.config.id = LevelId::Custom;
                    copy.config.customId = validKey;
                    copy.config.displayName = title;
                    copy.config.name = title;
                    Load(std::move(copy), validKey, false, true);
                }
                actions.save = SaveAction::Save;
                m_modalError.clear();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                m_modalError = std::string("文件名无效：") + e.what();
            }
        }
        UiTheme::PopAccentButton();
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            m_modalError.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // 3) Save-As / Fork Built-in / Duplicate modal
    if (m_openSaveAsModal) {
        if (m_modalKey[0] == '\0') {
            SetText(m_modalKey, MakeUniqueCustomKey("my_level", levels));
        }
        ImGui::OpenPopup("另存为新自制关###SaveAsModal");
        m_openSaveAsModal = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, {0.5F, 0.5F});
    if (ImGui::BeginPopupModal("另存为新自制关###SaveAsModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextDisabled("将保存到 assets/levels/custom/<文件名>.json（内置关卡保持只读）");
        ImGui::InputText("中文标题", m_modalTitle.data(), m_modalTitle.size());
        ImGui::InputText("英文文件名", m_modalKey.data(), m_modalKey.size(), ImGuiInputTextFlags_CharsNoBlank);
        if (!m_modalError.empty()) {
            ImGui::TextColored(UiTheme::kDangerRed, "%s", m_modalError.c_str());
        }
        ImGui::Separator();
        UiTheme::PushAmberButton();
        if (ImGui::Button("保存自制关")) {
            try {
                const auto validKey = CustomLevelKey(m_modalKey.data());
                const std::string title = m_modalTitle[0] != '\0' ? std::string(m_modalTitle.data()) : validKey;
                m_draft->config.id = LevelId::Custom;
                m_draft->config.customId = validKey;
                m_draft->config.displayName = title;
                m_draft->config.name = title;
                SetText(m_name, title);
                SetFilename(validKey);
                m_selectedKey = validKey;
                m_isReadOnly = false;
                actions.save = SaveAction::Save;
                if (m_saveAsThenExecutePending) {
                    m_saveAsThenExecutePending = false;
                    if (m_pendingKind == PendingKind::LoadIndex) {
                        actions.loadAfterSave = m_pendingLoadIndex;
                        m_pendingKind = PendingKind::None;
                    } else if (m_pendingKind == PendingKind::ExitEditor) {
                        actions.exitAfterSave = true;
                        m_pendingKind = PendingKind::None;
                    } else if (m_pendingKind == PendingKind::NewModal) {
                        ExecutePending(actions);
                    }
                }
                m_modalError.clear();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                m_modalError = std::string("文件名无效：") + e.what();
            }
        }
        UiTheme::PopAccentButton();
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            m_saveAsThenExecutePending = false;
            m_pendingKind = PendingKind::None;
            m_modalError.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // 4) Rename Custom Level modal
    if (m_openRenameModal) {
        ImGui::OpenPopup("重命名自制关卡###RenameModal");
        m_openRenameModal = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, {0.5F, 0.5F});
    if (ImGui::BeginPopupModal("重命名自制关卡###RenameModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("新中文标题", m_modalTitle.data(), m_modalTitle.size());
        ImGui::InputText("新英文文件名", m_modalKey.data(), m_modalKey.size(), ImGuiInputTextFlags_CharsNoBlank);
        if (!m_modalError.empty()) {
            ImGui::TextColored(UiTheme::kDangerRed, "%s", m_modalError.c_str());
        }
        ImGui::Separator();
        UiTheme::PushCyanActiveButton();
        if (ImGui::Button("确认重命名")) {
            try {
                const auto validKey = CustomLevelKey(m_modalKey.data());
                const std::string title = m_modalTitle[0] != '\0' ? std::string(m_modalTitle.data()) : validKey;
                actions.rename = RenameRequest{m_modalTargetPath, validKey, title};
                m_modalError.clear();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                m_modalError = std::string("文件名无效：") + e.what();
            }
        }
        UiTheme::PopAccentButton();
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            m_modalError.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // 5) Delete Custom Level confirmation modal
    if (m_openDeleteModal) {
        ImGui::OpenPopup("确认删除自制关卡###DeleteModal");
        m_openDeleteModal = false;
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, {0.5F, 0.5F});
    if (ImGui::BeginPopupModal("确认删除自制关卡###DeleteModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(UiTheme::kDangerRed, "确定要永久删除该自制关卡吗？");
        ImGui::TextUnformatted(m_modalTargetLabel.c_str());
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button, UiTheme::kDangerRed);
        if (ImGui::Button("确认删除")) {
            actions.deletePath = m_modalTargetPath;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

LevelEditor::Actions LevelEditor::DrawPanel(const std::vector<LevelFile>& levels, bool hasAutosave) {
    Actions actions;
    if (!m_draft) return actions;

    // Execute clean (non-dirty) pending transitions immediately.
    if (m_pendingKind != PendingKind::None && !m_dirty && !m_openUnsavedModal) {
        ExecutePending(actions);
    }
    if (std::exchange(m_quickSaveRequested, false)) {
        actions.save = SaveAction::Save;
    }

    float topBarBottom = 56.0F;
    DrawTopToolbar(actions, topBarBottom);
    DrawLibraryDrawer(levels, hasAutosave, topBarBottom, actions);
    DrawInspectorPanel(topBarBottom, actions);
    DrawModals(levels, actions);

    SyncSelectionView();
    UpdatePathPreview();
    return actions;
}
