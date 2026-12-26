#include "LevelEditor.h"
#include "LevelEditorData.h"

#include <cmath>
#include <cstdio>

using namespace LevelEditorData;

namespace {
constexpr float kAutosaveIntervalSeconds = 30.0F;
constexpr float kWaveSnapSeconds = 0.5F;
float WrapYaw(float degrees) {
    return degrees - 360.0F * std::floor(degrees / 360.0F);
}

template <typename Items>
void CopyDecorationAt(const Items& source, Items& target, TileCoord cell) {
    const auto item = std::find_if(source.begin(), source.end(), [cell](const auto& value) {
        return value.cell == cell;
    });
    if (item != source.end()) target.push_back(*item);
}

template <typename Items, typename Transform>
void PlaceDecorations(const Items& copied, Items& destination, TileCoord cell, Transform yaw, bool reflect = false) {
    for (auto item : copied) {
        item.cell = cell;
        item.yawDegrees = WrapYaw(yaw(item.yawDegrees));
        if (reflect) item.mirrored = !item.mirrored;
        destination.push_back(item);
    }
}

template <typename Items>
bool PaintDecoration(Items& items, typename Items::value_type value) {
    auto item = std::find_if(items.begin(), items.end(), [&](const auto& entry) { return entry.cell == value.cell; });
    if (item == items.end()) {
        items.push_back(value);
        return true;
    }
    if (item->kind == value.kind && item->yawDegrees == value.yawDegrees && item->scale == value.scale) return false;
    *item = value;
    return true;
}

glm::vec3 PortalColorForPair(int pairId) {
    return DefaultPortalColor(pairId);
}

} // namespace

void LevelEditor::Open(const Game& game, std::string_view key, bool readOnly) {
    Load({game.Level(), game.Grid()}, key, readOnly, false);
}

void LevelEditor::Close() {
    m_numberBefore.reset();
    m_draft.reset();
    m_strokeBefore.reset();
    m_uiBefore.reset();
    m_templateBefore.reset();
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
    m_pick = Pick::None;
    m_selection.clear();
    m_marqueeAnchor.reset();
    m_marqueeBase.clear();
    m_marqueeDragged = false;
    m_showPastePreview = false;
    m_lastCell.reset();
    m_disconnectedSpawns.clear();
    m_view = {};
    m_refresh = Refresh::None;
    m_leftDrawerWidth = 0.0F;
    m_category = Category::Select;
    m_selectedWave = 0;
    m_selectedGroup = -1;
    m_waveDragGroup = -1;
    m_openTriggerPopup = false;
    m_openMonsterPicker = false;
    m_view.highlightPath.clear();
}

bool LevelEditor::Load(LevelData level, std::string_view key, bool readOnly, bool keepDirty) {
    try {
        level.config.NormalizeTimeline();
    } catch (const std::invalid_argument& error) {
        SetMessage(error.what(), true);
        return false;
    }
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
    m_preview.ApplyBattleSettings(level.config);
    level.config.SyncPillarYaws();
    SyncLevelSpawnsAndGoals(level);
    std::string error;
    if (!m_preview.TrySetLevel(level, &error)) {
        SetMessage("导入失败，保留原工作区：" + error, true);
        return false;
    }
    m_preview.TogglePause();
    m_isReadOnly = readOnly;
    m_previewInvalid = false;
    m_validationError.clear();
    m_sizeError.clear();
    m_numberBefore.reset();
    m_draft = std::move(level);
    m_editCols = m_draft->grid.CellsX();
    m_editRows = m_draft->grid.CellsZ();
    SyncSpawnAndGoalLists();
    m_selectedKey = std::string(key);
    SetFilename(m_draft->config.customId);
    SetText(m_name, m_draft->config.EffectiveDisplayName());
    m_templateBefore.reset();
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
    m_pick = Pick::None;
    m_selection.clear();
    m_marqueeAnchor.reset();
    m_marqueeBase.clear();
    m_marqueeDragged = false;
    m_showPastePreview = false;
    m_selectedWave = 0;
    m_selectedGroup = -1;
    m_waveDragGroup = -1;
    m_openTriggerPopup = false;
    m_openMonsterPicker = false;
    m_category = Category::Select;
    m_view.highlightPath.clear();
    m_view.highlightWave = -1;
    m_view.highlightGroup = -1;
    m_view.routeDimmed = false;
    m_dirty = keepDirty;
    m_autosaveAccum = 0.0F;
    m_autosavePending = false;
    m_quickSaveRequested = false;
    m_pendingKind = PendingKind::None;
    m_saveAsThenExecutePending = false;
    SyncSelectionView();
    m_selectedTemplate = 0;
    m_selectedEvent = 0;
    ResetTemplateSelection();
    m_pointerDown = false;
    m_strokeAllowed = false;
    m_message.clear();
    UpdateRoute();
    UpdatePathPreview();
    Mark(Refresh::Full);
    return true;
}

bool LevelEditor::NewBlank(int cols, int rows, std::string_view displayName, std::string_view key, bool markDirty) {
    cols = std::clamp(cols, 6, 32);
    rows = std::clamp(rows, 6, 24);
    LevelData flat{LevelConfig{}, MapGrid{cols, rows, 1.0F}};
    flat.config.id = LevelId::Custom;
    flat.config.customId = std::string(key);
    flat.config.name = displayName.empty() ? std::string(key) : std::string(displayName);
    flat.config.displayName = flat.config.name;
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
    return Load(std::move(flat), key, false, markDirty);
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
        const auto pruneDecorations = [&](auto& items) {
            items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& item) {
                return !nextGrid.Contains(item.cell);
            }), items.end());
        };
        pruneDecorations(cfg.sceneProps);
        pruneDecorations(cfg.surfaceDecals);

        for (auto& ev : cfg.spawnEvents) {
            ev.waypoints.erase(std::remove_if(ev.waypoints.begin(), ev.waypoints.end(), [&](const PathWaypoint& wp) {
                return !nextGrid.Contains(wp.cell);
            }), ev.waypoints.end());
            if (!nextGrid.Contains(ev.dropCell)) {
                ev.dropCell = {0, std::clamp(cfg.entryCell.z >= 0 ? cfg.entryCell.z : newRows / 2, 0, newRows - 1)};
            }
        }
        next.grid = std::move(nextGrid);
        if (const auto error = LevelEditorData::MapConflict(previous.config, next); !error.empty()) {
            SetMessage("无法缩图，请先移除越界物件或调整关联格：" + error, true);
            m_editCols = previous.grid.CellsX();
            m_editRows = previous.grid.CellsZ();
            return;
        }
        m_draft = std::move(next);
        PruneWaveCells();
        ShowToast("已无损调整尺寸为 " + std::to_string(newCols) + "×" + std::to_string(newRows));
    }
    m_editCols = newCols;
    m_editRows = newRows;
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    m_toolMode = ToolMode::Select;
    m_pick = Pick::None;
    m_selection.clear();
    SyncSpawnAndGoalLists();
    SyncSelectionView();
    ResetTemplateSelection();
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
    m_sizeError.clear();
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

void LevelEditor::ReportSaveError(std::string message, bool autosave) {
    m_sizeError = "超出 1 MiB · " + message;
    ShowToast((autosave ? "备份失败，旧备份已保留：" : "保存失败：") + m_sizeError, true);
}

bool LevelEditor::StashForPlaytest(Game& game) {
    if (!m_draft) return false;
    FinishWaveDrag();
    FinishNumber();
    FinishTemplateEdit();
    FinishStroke();
    RefreshPreview();
    if (m_previewInvalid) {
        SetMessage(m_validationError, true);
        return false;
    }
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
    try {
        game.SetPlayableLevel(snap.draft);
    } catch (const std::exception& error) {
        SetMessage(std::string("试玩失败：") + error.what(), true);
        return false;
    }
    m_playtestStash = std::move(snap);
    Close();
    return true;
}

bool LevelEditor::RestoreFromPlaytest() {
    if (!m_playtestStash) return false;
    auto& snap = *m_playtestStash;
    if (!Load(snap.draft, snap.selectedKey, snap.readOnly, snap.dirty)) return false;
    m_undo = std::move(snap.undo);
    m_redo = std::move(snap.redo);
    SetFilename(snap.filename);
    SetText(m_name, snap.displayName);
    m_editCols = snap.editCols;
    m_editRows = snap.editRows;
    m_playtestStash.reset();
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
    FinishWaveDrag();
    FinishNumber();
    FinishTemplateEdit();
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
    if (m_numberBefore) FinishNumber();
    AddSnapshot(m_undo, std::move(level));
    m_redo.clear();
    MarkDirty();
}

void LevelEditor::Undo() {
    if (!Active()) return;
    FinishWaveDrag();
    FinishTemplateEdit();
    FinishNumber();
    m_pick = Pick::None;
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
    ResetTemplateSelection();
    EnsureWaveSelection();
    MarkDirty();
    Mark(Refresh::Full);
}

void LevelEditor::Redo() {
    if (!Active()) return;
    FinishWaveDrag();
    FinishTemplateEdit();
    FinishNumber();
    m_pick = Pick::None;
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
    ResetTemplateSelection();
    EnsureWaveSelection();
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
    PruneWaveCells();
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
    m_view.selectMode = (m_toolMode == ToolMode::Select) && m_pick == Pick::None;
    m_view.portalBrushActive = (m_toolMode == ToolMode::Paint && m_brush == Brush::Portal &&
                                m_pick == Pick::None);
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
    if (m_pick != Pick::None) {
        m_pick = Pick::None;
        UpdatePathPreview();
        return true;
    }
    if (m_showPastePreview) {
        m_showPastePreview = false;
        SyncSelectionView();
        return true;
    }
    if (m_anchor || m_toolMode != ToolMode::Select) {
        m_pick = Pick::None;
        m_anchor.reset();
        m_view.portalAnchor.reset();
        m_view.portalAnchorFacing.reset();
        m_toolMode = ToolMode::Select;
        SyncSelectionView();
        UpdatePathPreview();
        return true;
    }
    if (m_category != Category::Select) {
        CollapseSubPanel();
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
        if (m_decalTab || m_prop >= kFirstScenePropBrush) {
            float& yaw = m_decalTab ? m_decalYaw : m_scenePropYaw;
            yaw = WrapYaw(yaw + (m_decalTab ? 90.0F : 45.0F));
            return true;
        }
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
        bool rotatedDecoration = false;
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
            const auto rotateDecorations = [&](auto& items, float delta) {
                for (auto& item : items) {
                    if (item.cell != cell) continue;
                    item.yawDegrees = WrapYaw(item.yawDegrees + delta);
                    rotatedDecoration = true;
                }
            };
            rotateDecorations(cfg.sceneProps, 45.0F);
            rotateDecorations(cfg.surfaceDecals, 90.0F);
        }
        if (rotatedPortal || rotatedPillar || rotatedFungi || rotatedDecoration) {
            Record(std::move(before));
            Mark(Refresh::Full);
            if (rotatedDecoration) {
                ShowToast("已旋转选中物件", false, 1.8F);
            } else if (rotatedPortal && !rotatedPillar && !rotatedFungi) {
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
        dst.rockHp = LevelEditorData::RockHp(cfg, c);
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
        CopyDecorationAt(cfg.sceneProps, dst.sceneProps, c);
        CopyDecorationAt(cfg.surfaceDecals, dst.surfaceDecals, c);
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
            LevelEditorData::RemoveRock(cfg, dst);
            if (src.rockHp) cfg.breachableRocks.push_back({dst, src.rockHp});
            RemoveDecorations(cfg, dst);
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
            const auto rotatedYaw = [extraYaw](float yaw) { return yaw - extraYaw; };
            PlaceDecorations(src.sceneProps, cfg.sceneProps, dst, rotatedYaw);
            PlaceDecorations(src.surfaceDecals, cfg.surfaceDecals, dst, rotatedYaw);
            pastedCells.push_back(dst);
            changed = true;
        }
    }

    if (changed) {
        SyncSpawnAndGoalLists();
        if (!CheckMapEdit(before)) return false;
        m_selection = std::move(pastedCells);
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
        int rockHp = 0;
        bool hasPillar = false;
        float pillarYaw = 0.0F;
        bool hasResonance = false;
        bool hasAirSpawn = false;
        bool hasGroundSpawn = false;
        bool hasGoal = false;
        std::vector<FungiPropSpec> fungi;
        std::vector<ScenePropSpec> sceneProps;
        std::vector<SurfaceDecalSpec> surfaceDecals;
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
        s.rockHp = LevelEditorData::RockHp(cfg, c);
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
        CopyDecorationAt(cfg.sceneProps, s.sceneProps, c);
        CopyDecorationAt(cfg.surfaceDecals, s.surfaceDecals, c);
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
        LevelEditorData::RemoveRock(cfg, m.dst);
        RemoveDecorations(cfg, m.dst);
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
        if (m.rockHp) cfg.breachableRocks.push_back({m.dst, m.rockHp});
        if (m.hasGroundSpawn) cfg.groundSpawns.push_back(m.dst);
        if (m.hasGoal) cfg.goals.push_back(m.dst);
        if (m.hasPillar && !IsGroundWalkable(m.tile.kind) && m.tile.kind != TileKind::Pit) {
            cfg.AddPillar(m.dst, m.pillarYaw);
        }
        if (m.hasResonance) cfg.resonanceSeeds.push_back(m.dst);
        if (m.hasAirSpawn && m.tile.kind != TileKind::Goal) cfg.airSpawns.push_back(m.dst);
        for (const auto& f : m.fungi) cfg.fungiProps.push_back(f);
        const auto reflectedYaw = [horizontal](float yaw) { return horizontal ? -yaw : 180.0F - yaw; };
        PlaceDecorations(m.sceneProps, cfg.sceneProps, m.dst, reflectedYaw, true);
        PlaceDecorations(m.surfaceDecals, cfg.surfaceDecals, m.dst, reflectedYaw, true);
    }

    SyncSpawnAndGoalLists();
    if (!CheckMapEdit(before)) return false;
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
    if (!CheckMapEdit(before)) return false;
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
        changed |= LevelEditorData::RemoveRock(cfg, cell);
        changed |= cfg.RemovePillar(cell);
        changed |= RemoveDecorations(cfg, cell);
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
        if (!CheckMapEdit(before)) return false;
        Record(std::move(before));
        Mark(Refresh::Full);
        ShowToast("已将选区设为虚空空位（可 Ctrl+Z 撤销）", false, 2.2F);
    }
    return changed;
}

void LevelEditor::UpdatePathPreview() {
    if (m_previewInvalid) return;
    UpdatePickView();
    m_view.selectMode = (m_toolMode == ToolMode::Select) && m_pick == Pick::None;
    m_view.pickingWaypoints = m_pick == Pick::Waypoint;
    m_view.pickingAirdrop = m_pick == Pick::Airdrop;
    m_view.previewOrigin.reset();
    m_view.previewAirdropCell.reset();
    m_view.previewGoal.reset();
    m_view.previewWaypoints.clear();
    m_view.previewFlying = false;
    if (!m_draft) return;
    const auto& cfg = m_draft->config;

    WaveSpawnGroup group;
    bool haveGroup = false;
    if (m_category == Category::Wave) {
        if (const auto* selectedGroup = SelectedWaveGroup()) {
            group = *selectedGroup;
            haveGroup = true;
        }
    } else if (!cfg.spawnEvents.empty()) {
        m_selectedEvent = std::clamp(m_selectedEvent, 0, static_cast<int>(cfg.spawnEvents.size()) - 1);
        const auto& ev = cfg.spawnEvents[static_cast<std::size_t>(m_selectedEvent)];
        group.offsetSeconds = ev.spawnTime;
        group.count = ev.count;
        group.intervalSeconds = ev.interval;
        group.enemyTemplateId = ev.templateIndex;
        group.spawnType = ev.spawnType;
        group.spawnIndex = ev.spawnIndex;
        group.dropCell = ev.dropCell;
        group.pathMode = ev.pathMode;
        group.targetGoalIndex = ev.targetGoalIndex;
        group.waypoints = ev.waypoints;
        haveGroup = true;
    }
    if (!haveGroup) return;

    bool flying = (group.spawnType == SpawnSourceType::Air);
    const auto& templates = LevelEditorData::Templates(cfg);
    const auto ti = static_cast<std::size_t>(std::clamp(group.enemyTemplateId, 0, static_cast<int>(templates.size()) - 1));
    flying = flying || templates[ti].isFlying;
    m_view.previewFlying = flying;

    if (group.spawnType == SpawnSourceType::Airdrop) {
        if (m_draft->grid.Contains(group.dropCell)) {
            m_view.previewAirdropCell = group.dropCell;
            m_view.previewOrigin = group.dropCell;
        }
    } else if (group.spawnType == SpawnSourceType::Air && !cfg.airSpawns.empty()) {
        const std::size_t si = static_cast<std::size_t>(
            std::clamp(group.spawnIndex, 0, static_cast<int>(cfg.airSpawns.size()) - 1));
        m_view.previewOrigin = cfg.airSpawns[si];
    } else if (!cfg.groundSpawns.empty()) {
        const std::size_t si = static_cast<std::size_t>(
            std::clamp(group.spawnIndex, 0, static_cast<int>(cfg.groundSpawns.size()) - 1));
        m_view.previewOrigin = cfg.groundSpawns[si];
    } else if (!cfg.airSpawns.empty()) {
        m_view.previewOrigin = cfg.airSpawns.front();
        m_view.previewFlying = true;
    }

    if (group.pathMode == SpawnPathMode::Waypoints) {
        m_view.previewWaypoints = group.waypoints;
    }

    const auto goals = cfg.EffectiveGoals();
    if (!goals.empty()) {
        if (group.targetGoalIndex >= 0 && group.targetGoalIndex < static_cast<int>(goals.size())) {
            m_view.previewGoal = goals[static_cast<std::size_t>(group.targetGoalIndex)];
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
    auto refresh = std::exchange(m_refresh, Refresh::None);
    if (refresh != Refresh::None && m_draft) {
        SyncSpawnAndGoalLists();
        std::string error;
        if (!m_preview.TrySetLevel(*m_draft, &error)) {
            m_validationError = "数据或运行时非法 · " + error + " · 保留上次有效预览";
            if (error.find("unloadCell") != std::string::npos || error.find("airdrop") != std::string::npos) {
                const bool unload = error.find("unloadCell") != std::string::npos;
                const auto& cfg = m_draft->config;
                for (std::size_t i = 0; i < cfg.waves.size(); ++i) {
                    const auto& groups = cfg.waves[i].groups;
                    for (std::size_t j = 0; j < groups.size(); ++j) {
                        const auto& g = groups[j];
                        if (unload ? (g.unloadCell == kInvalidCell || !LevelEditorData::Carrier(cfg, g))
                                   : g.spawnType != SpawnSourceType::Airdrop) continue;
                        m_validationError += " · 检查第 " + std::to_string(i + 1) + " 波第 " + std::to_string(j + 1) +
                            (unload ? " 组卸载格" : " 组空降格") + LevelEditorData::CellLabel(unload ? g.unloadCell : g.dropCell);
                        if (m_validationError.size() > 300) break;
                    }
                    if (m_validationError.size() > 300) break;
                }
            }
            m_view = {};
            m_previewInvalid = true;
            ShowToast(error, true);
            return Refresh::None;
        }
        if (m_previewInvalid) refresh = Refresh::Full;
        m_previewInvalid = false;
        m_validationError.clear();
        m_preview.TogglePause();
        UpdateRoute();
        UpdateWaveHighlight();
    }
    if (m_previewInvalid) return Refresh::None;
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

void LevelEditor::StartPick(Pick mode, int wave, int group) {
    FinishNumber();
    m_showPastePreview = false;
    m_pick = m_pick == mode && m_pickWave == wave && m_pickGroup == group ? Pick::None : mode;
    m_pickWave = m_selectedWave = wave;
    m_pickGroup = group;
    if (group >= 0) m_selectedGroup = group;
    EnsureWaveSelection();
    UpdateWaveHighlight();
}

std::string LevelEditor::PickError(TileCoord cell) const {
    const auto& cfg = m_draft->config;
    const auto& grid = m_draft->grid;
    if (!grid.Contains(cell)) return "地图范围外";
    const auto kind = grid.At(cell).kind;
    if (m_pick == Pick::Obstacle) {
        if (m_pickWave <= 0 || m_pickWave >= static_cast<int>(cfg.waves.size())) return "第一波不能监听障碍";
        if (LevelEditorData::FixedObstacle(cfg, cell)) return {};
        if (kind != TileKind::Path || !grid.At(cell).boxAllowed || HasMarker(cfg.groundSpawns, cell) ||
            HasMarker(cfg.airSpawns, cell) || HasMarker(cfg.goals, cell) ||
            std::any_of(cfg.portals.begin(), cfg.portals.end(), [cell](const auto& p) {
                return p.entryCell == cell || p.exitCell == cell;
            })) return "请选择石柱、破障石或可放箱的空路格";
        if (cfg.waves[static_cast<std::size_t>(m_pickWave)].trigger.maxWaitSeconds <= 0)
            return "动态箱格需要先在触发器中设置大于 0 秒的保底超时";
        return {};
    }
    const auto* group = SelectedWaveGroup();
    if (!group || m_pickWave != m_selectedWave || m_pickGroup != m_selectedGroup) return "请重新选择波组";
    if (m_pick == Pick::Unload && (!LevelEditorData::Carrier(cfg, *group) ||
        !IsGroundWalkable(kind) || LevelEditorData::FixedObstacle(cfg, cell))) return "请选择未被占用的地面卸载格";
    if (m_pick == Pick::Airdrop && (!CanAirdrop(kind) || LevelEditorData::FixedObstacle(cfg, cell)))
        return "空降落点必须是未被占用的可通行地面";
    if (m_pick == Pick::Waypoint) {
        const auto& list = LevelEditorData::Templates(cfg);
        const bool flying = group->spawnType == SpawnSourceType::Air || (group->enemyTemplateId >= 0 &&
            static_cast<std::size_t>(group->enemyTemplateId) < list.size() &&
            list[static_cast<std::size_t>(group->enemyTemplateId)].isFlying);
        if (kind == TileKind::NoDeployHighGround || (!flying && !IsGroundWalkable(kind)))
            return "该地形不能作为当前敌人的路径点";
    }
    return {};
}

void LevelEditor::UpdatePickView() {
    m_view.obstacleCell.reset();
    m_view.unloadCell.reset();
    if (m_pickWave != m_selectedWave || (m_pick != Pick::Obstacle && m_pickGroup != m_selectedGroup))
        m_pick = Pick::None;
    m_view.pickingCell = m_pick != Pick::None;
    m_view.validPick = m_view.pickingCell && m_view.hover && PickError(*m_view.hover).empty();
    if (m_toolMode == ToolMode::Paint && m_brush == Brush::Prop && !m_decalTab && m_prop == kRockBrush &&
        m_view.hover && m_draft && m_draft->grid.Contains(*m_view.hover)) {
        m_view.pickingCell = true;
        const auto cell = *m_view.hover;
        const auto& cfg = m_draft->config;
        const auto kind = m_draft->grid.At(cell).kind;
        const auto occupied = [&](const Wave& wave) {
            return std::any_of(wave.groups.begin(), wave.groups.end(), [&](const auto& group) {
                return (group.spawnType == SpawnSourceType::Airdrop && group.dropCell == cell) ||
                       (group.unloadCell == cell && LevelEditorData::Carrier(cfg, group));
            });
        };
        m_view.validPick = (kind == TileKind::Path || kind == TileKind::NoDeployGround) &&
            !LevelEditorData::FixedObstacle(cfg, cell) && !HasMarker(cfg.groundSpawns, cell) &&
            !HasMarker(cfg.airSpawns, cell) && !HasMarker(cfg.goals, cell) &&
            std::none_of(cfg.portals.begin(), cfg.portals.end(), [cell](const auto& portal) {
                return portal.entryCell == cell || portal.exitCell == cell;
            }) && std::none_of(cfg.waves.begin(), cfg.waves.end(), occupied);
    }
    if (m_category != Category::Wave || !m_draft) return;
    const auto& waves = m_draft->config.waves;
    if (m_selectedWave < 0 || m_selectedWave >= static_cast<int>(waves.size())) return;
    const auto& trigger = waves[static_cast<std::size_t>(m_selectedWave)].trigger;
    if (trigger.type == WaveTriggerType::ObstacleDestroyed) m_view.obstacleCell = trigger.obstacleCell;
    if (const auto* group = SelectedWaveGroup(); group && group->unloadCell != kInvalidCell)
        m_view.unloadCell = group->unloadCell;
}

void LevelEditor::UpdatePointer(bool down, std::optional<TileCoord> hover, bool shift) {
    m_view.hover = hover;
    m_view.gatePreviewCell.reset();
    m_view.gatePreviewMarker = -1;
    if (m_toolMode == ToolMode::Paint && m_brush == Brush::Marker && hover) {
        m_view.gatePreviewCell = hover;
        m_view.gatePreviewMarker = m_marker;
    }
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
    if (m_pick != Pick::None) {
        if (!pressed) return;
        if (const auto error = PickError(*hover); !error.empty()) {
            SetMessage(error, true);
            return;
        }
        auto before = *m_draft;
        if (m_pick == Pick::Obstacle) {
            auto& trigger = m_draft->config.waves[static_cast<std::size_t>(m_pickWave)].trigger;
            trigger.type = WaveTriggerType::ObstacleDestroyed;
            trigger.obstacleCell = *hover;
        } else {
            auto& group = *SelectedWaveGroup();
            if (m_pick == Pick::Unload) group.unloadCell = *hover;
            if (m_pick == Pick::Airdrop) {
                group.spawnType = SpawnSourceType::Airdrop;
                group.dropCell = *hover;
                group.spawnIndex = 0;
            }
            if (m_pick == Pick::Waypoint) {
                group.pathMode = SpawnPathMode::Waypoints;
                group.waypoints.push_back({*hover, m_defaultWaypointWait});
            }
        }
        if (!CheckMapEdit(before)) return;
        if (m_pick != Pick::Waypoint) m_pick = Pick::None;
        Record(std::move(before));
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
    auto before = *m_draft;
    bool changed = false;
    for (;;) {
        changed |= Paint(cell);
        if (cell == *hover) break;
        const int twice = error * 2;
        if (twice > -dz) { error -= dz; cell.x += sx; }
        if (twice < dx) { error += dx; cell.z += sz; }
    }
    if (changed) {
        if (!CheckMapEdit(before)) return;
        if (!m_strokeBefore) m_strokeBefore = std::move(before);
        m_message.clear();
        m_view.painting = true;
        MarkDirty();
        Mark(m_brush == Brush::Terrain || m_brush == Brush::Marker ? Refresh::Full :
             m_brush == Brush::Effect ? Refresh::Geometry : Refresh::Preview);
    }
}

bool LevelEditor::CheckMapEdit(LevelData& before) {
    const auto problem = LevelEditorData::MapConflict(before.config, *m_draft);
    if (problem.empty()) return true;
    *m_draft = std::move(before);
    SetMessage("操作被拦截：" + problem, true);
    return false;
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
    if (m_marker == 3) {
        auto* group = SelectedWaveGroup();
        if (!group) {
            SetMessage("请先在「6 波次轨道」选择一个出怪组，再放置空降落点", true);
            return false;
        }
        if (!CanAirdrop(tile.kind)) {
            SetMessage("空降落点必须位于敌人可通行的地面", true);
            return false;
        }
        group->spawnType = SpawnSourceType::Airdrop;
        group->dropCell = cell;
        group->spawnIndex = 0;
        UpdateWaveHighlight();
        ShowToast("空降组落点已更新；可继续点击修改", false, 1.8F);
        return true;
    }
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
        changed |= LevelEditorData::RemoveRock(cfg, cell);
        changed |= cfg.RemovePillar(cell);
        changed |= RemoveDecorations(cfg, cell);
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
    if (!SupportsDecoration(tile.kind)) RemoveDecorations(cfg, cell);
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
    if (m_decalTab || m_prop >= kFirstScenePropBrush) {
        if (!SupportsDecoration(tile.kind)) {
            SetMessage("摆件和贴花需要有实体表面", true);
            return false;
        }
        if (m_decalTab) {
            return PaintDecoration(cfg.surfaceDecals, {static_cast<SurfaceDecalKind>(m_decal), cell,
                                                       m_decalYaw, m_decalScale});
        }
        return PaintDecoration(cfg.sceneProps, {static_cast<ScenePropKind>(m_prop - kFirstScenePropBrush),
                                                cell, m_scenePropYaw, 1.0F, glm::vec3{1.0F}});
    }
    if (m_prop == kRockBrush) {
        if (LevelEditorData::RockHp(cfg, cell)) return false;
        cfg.breachableRocks.push_back({cell, m_rockHp});
        return true;
    }
    if (m_prop == 5) {
        const bool removedRock = LevelEditorData::RemoveRock(cfg, cell);
        const bool removedDecoration = RemoveDecorations(cfg, cell);
        const bool removedPillar = RemoveEditorPillar(*m_draft, cell);
        const auto before = fungi.size() + cfg.airSpawns.size();
        fungi.erase(std::remove_if(fungi.begin(), fungi.end(), [&](const FungiPropSpec& p) { return p.cell == cell; }), fungi.end());
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
        const bool hadSpring = std::find(cfg.springCells.begin(), cfg.springCells.end(), cell) != cfg.springCells.end();
        for (auto& spring : cfg.springCells) if (spring == cell) spring = kNoCell;
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        SyncSpawnAndGoalLists();
        return removedRock || removedDecoration || removedPillar || hadSpring || before != fungi.size() + cfg.airSpawns.size();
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
    if (LevelEditorData::RockHp(m_draft->config, cell)) {
        SetMessage("传送门不能占用破障石", true);
        return false;
    }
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

void LevelEditor::FinishWaveDrag() {
    if (m_waveDragGroup < 0) return;
    if (m_uiBefore && m_uiBeforeOwner == m_waveDragGroup) {
        if (m_waveDragChanged) {
            const auto key = m_waveDragGroup - 100000;
            auto& group = m_draft->config.waves[static_cast<std::size_t>(key / 256)].groups[static_cast<std::size_t>(key % 256)];
            group.offsetSeconds = std::round(group.offsetSeconds / kWaveSnapSeconds) * kWaveSnapSeconds;
            Record(std::move(*m_uiBefore));
            Mark(Refresh::Preview);
        }
        m_uiBefore.reset();
        m_uiBeforeOwner = 0;
    }
    m_waveDragGroup = -1;
    m_waveDragChanged = false;
}

void LevelEditor::FinishNumber() {
    if (!m_numberBefore) return;
    AddSnapshot(m_undo, std::move(*m_numberBefore));
    m_numberBefore.reset();
    m_redo.clear();
    MarkDirty();
}

void LevelEditor::FinishTemplateEdit() {
    if (!m_templateBefore) return;
    auto before = std::move(*m_templateBefore);
    m_templateBefore.reset();
    Record(std::move(before));
}

void LevelEditor::ResetTemplateSelection() {
    ++m_templateRevision;
    m_templateError.clear();
    const auto count = LevelEditorData::Templates(m_draft->config).size();
    m_selectedTemplate = std::clamp(m_selectedTemplate, 0, static_cast<int>(count) - 1);
}

void LevelEditor::CollapseSubPanel() {
    FinishWaveDrag();
    FinishNumber();
    FinishStroke();
    m_category = Category::Select;
    m_toolMode = ToolMode::Select;
    m_pick = Pick::None;
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    m_view.highlightPath.clear();
    m_view.highlightWave = -1;
    m_view.highlightGroup = -1;
    m_view.routeDimmed = false;
    SyncSelectionView();
    UpdatePathPreview();
}

bool LevelEditor::HandleCategoryKey(int oneBasedIndex) {
    if (!m_draft || oneBasedIndex < 1 || oneBasedIndex > 7) return false;
    SelectCategory(oneBasedIndex);
    return true;
}

void LevelEditor::SelectCategory(int oneBasedIndex) {
    FinishWaveDrag();
    FinishNumber();
    if (!m_draft || oneBasedIndex < 1 || oneBasedIndex > 7) return;
    FinishStroke();
    m_category = static_cast<Category>(oneBasedIndex - 1);
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.portalAnchorFacing.reset();
    m_pick = Pick::None;
    switch (m_category) {
        case Category::Terrain:
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Terrain;
            break;
        case Category::Marker:
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Marker;
            break;
        case Category::Portal:
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Portal;
            break;
        case Category::Prop:
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Prop;
            break;
        case Category::Wave:
            m_toolMode = ToolMode::Select;
            EnsureWaveSelection();
            break;
        case Category::Settings:
        case Category::Select:
            m_toolMode = ToolMode::Select;
            break;
    }
    if (m_category != Category::Wave) {
        m_view.highlightPath.clear();
        m_view.highlightWave = -1;
        m_view.highlightGroup = -1;
        m_view.routeDimmed = false;
    }
    SyncSelectionView();
    UpdatePathPreview();
    UpdateWaveHighlight();
}

bool LevelEditor::HandleHeightNudge(int direction) {
    if (!m_draft || direction == 0) return false;
    const float step = direction > 0 ? 0.25F : -0.25F;
    if (m_category == Category::Terrain && m_toolMode == ToolMode::Paint) {
        const auto kind = kTerrainKinds[std::clamp(m_terrain, 0, static_cast<int>(std::size(kTerrainKinds)) - 1)];
        float target = m_height + step;
        if (kind == TileKind::Pit) {
            target = std::clamp(target, MapGrid::kMinPitHeight, -0.01F);
        } else if (kind == TileKind::Void) {
            target = 0.0F;
        } else if (kind == TileKind::Build || kind == TileKind::NoDeployHighGround) {
            target = std::clamp(target, 0.25F, 2.40F);
        } else {
            target = std::clamp(target, 0.0F, 2.40F);
        }
        m_height = target;
        ShowToast("地形笔刷高度：" + std::to_string(static_cast<int>(std::round(m_height * 100.0F)) / 100.0F),
                  false, 1.4F);
        return true;
    }
    if (m_category == Category::Select && !m_selection.empty()) {
        auto before = *m_draft;
        bool changed = false;
        for (const auto cell : m_selection) {
            if (!m_draft->grid.Contains(cell)) continue;
            Tile tile = m_draft->grid.At(cell);
            if (tile.kind == TileKind::Void) continue;
            const float next = tile.kind == TileKind::Pit
                ? std::clamp(tile.height + step, MapGrid::kMinPitHeight, -0.01F)
                : std::clamp(tile.height + step, 0.0F, 2.40F);
            if (std::abs(next - tile.height) > 1e-4F) {
                tile.height = next;
                m_draft->grid.SetTile(cell, tile);
                changed = true;
            }
        }
        if (changed) {
            Record(std::move(before));
            Mark(Refresh::Full);
            ShowToast(direction > 0 ? "选区高度 +0.25" : "选区高度 -0.25", false, 1.6F);
        }
        return changed;
    }
    return false;
}

bool LevelEditor::HandleEyedropper(std::optional<TileCoord> cell) {
    if (!m_draft || !cell || !m_draft->grid.Contains(*cell)) return false;
    const Tile& tile = m_draft->grid.At(*cell);
    TileKind kind = tile.kind;
    if (kind == TileKind::Start || kind == TileKind::Goal || kind == TileKind::Obstacle ||
        kind == TileKind::Ground) {
        kind = TileKind::Path;
    }
    const auto found = std::find(std::begin(kTerrainKinds), std::end(kTerrainKinds), kind);
    m_terrain = found == std::end(kTerrainKinds) ? 0 : static_cast<int>(found - std::begin(kTerrainKinds));
    m_height = tile.height;
    m_toolMode = ToolMode::Paint;
    m_brush = Brush::Terrain;
    m_category = Category::Terrain;
    m_anchor.reset();
    m_pick = Pick::None;
    SyncSelectionView();
    UpdatePathPreview();
    ShowToast("吸管：已吸取 " + std::string(kTerrainLabels[m_terrain]) + " (高度 " +
                  std::to_string(static_cast<int>(std::round(m_height * 100.0F)) / 100.0F) + ")",
              false, 2.2F);
    return true;
}

WaveSpawnGroup* LevelEditor::SelectedWaveGroup() {
    if (!m_draft) return nullptr;
    auto& waves = m_draft->config.waves;
    if (m_selectedWave < 0 || m_selectedWave >= static_cast<int>(waves.size())) return nullptr;
    auto& groups = waves[static_cast<std::size_t>(m_selectedWave)].groups;
    if (m_selectedGroup < 0 || m_selectedGroup >= static_cast<int>(groups.size())) return nullptr;
    return &groups[static_cast<std::size_t>(m_selectedGroup)];
}

const WaveSpawnGroup* LevelEditor::SelectedWaveGroup() const {
    if (!m_draft) return nullptr;
    const auto& waves = m_draft->config.waves;
    if (m_selectedWave < 0 || m_selectedWave >= static_cast<int>(waves.size())) return nullptr;
    const auto& groups = waves[static_cast<std::size_t>(m_selectedWave)].groups;
    if (m_selectedGroup < 0 || m_selectedGroup >= static_cast<int>(groups.size())) return nullptr;
    return &groups[static_cast<std::size_t>(m_selectedGroup)];
}

void LevelEditor::EnsureWaveSelection() {
    if (!m_draft) return;
    const auto& waves = m_draft->config.waves;
    if (waves.empty()) {
        m_selectedWave = 0;
        m_selectedGroup = -1;
        return;
    }
    m_selectedWave = std::clamp(m_selectedWave, 0, static_cast<int>(waves.size()) - 1);
    const int groupCount = static_cast<int>(waves[static_cast<std::size_t>(m_selectedWave)].groups.size());
    if (groupCount == 0) {
        m_selectedGroup = -1;
    } else {
        m_selectedGroup = std::clamp(m_selectedGroup, 0, groupCount - 1);
    }
}

void LevelEditor::UpdateWaveHighlight() {
    m_view.highlightPath.clear();
    m_view.highlightWave = -1;
    m_view.highlightGroup = -1;
    m_view.routeDimmed = false;
    if (!m_draft || m_previewInvalid || m_category != Category::Wave) return;
    EnsureWaveSelection();
    const auto* group = SelectedWaveGroup();
    if (!group) return;
    const auto& cfg = m_draft->config;
    const auto& grid = m_draft->grid;
    TileCoord start = kNoCell;
    if (group->spawnType == SpawnSourceType::Airdrop) {
        if (grid.Contains(group->dropCell)) start = group->dropCell;
    } else if (!cfg.groundSpawns.empty()) {
        const int idx = std::clamp(group->spawnIndex, 0, static_cast<int>(cfg.groundSpawns.size()) - 1);
        start = cfg.groundSpawns[static_cast<std::size_t>(idx)];
    }
    if (group->spawnType == SpawnSourceType::Air && !cfg.airSpawns.empty()) {
        const int idx = std::clamp(group->spawnIndex, 0, static_cast<int>(cfg.airSpawns.size()) - 1);
        start = cfg.airSpawns[static_cast<std::size_t>(idx)];
    }
    if (start == kNoCell) return;

    std::vector<PathWaypoint> path;
    const auto pushCell = [&](TileCoord cell, float wait = 0.0F) {
        if (!grid.Contains(cell)) return;
        if (!path.empty() && path.back().cell == cell) return;
        path.push_back({cell, wait});
    };
    pushCell(start);
    if (group->pathMode == SpawnPathMode::Waypoints) {
        for (const auto& wp : group->waypoints) {
            pushCell(wp.cell, wp.waitSeconds);
        }
    }

    if (LevelEditorData::Carrier(cfg, *group) && group->unloadCell != kInvalidCell) pushCell(group->unloadCell);
    std::optional<RouteField> dedicated;
    if (group->targetGoalIndex >= 0 && group->targetGoalIndex < static_cast<int>(cfg.goals.size())) {
        dedicated.emplace(grid, cfg.goals[static_cast<std::size_t>(group->targetGoalIndex)],
                          std::vector<TileCoord>{}, std::nullopt, cfg.portals);
    }
    const RouteField& routes = dedicated ? *dedicated : m_preview.Routes();
    TileCoord cursor = path.empty() ? start : path.back().cell;
    for (int step = 0; step < 256; ++step) {
        const auto next = routes.Next(cursor);
        if (!next) break;
        pushCell(*next);
        if (m_preview.IsGoalCell(*next)) break;
        cursor = *next;
    }
    m_view.highlightPath = std::move(path);
    m_view.highlightWave = m_selectedWave;
    m_view.highlightGroup = m_selectedGroup;
    m_view.routeDimmed = !m_view.highlightPath.empty();
}

void LevelEditor::PruneWaveCells() {
    if (!m_draft) return;
    auto& cfg = m_draft->config;
    const auto& grid = m_draft->grid;
    for (auto& wave : cfg.waves) {
        for (auto& group : wave.groups) {
            group.waypoints.erase(std::remove_if(group.waypoints.begin(), group.waypoints.end(),
                [&](const PathWaypoint& wp) { return !grid.Contains(wp.cell); }), group.waypoints.end());
            if (!grid.Contains(group.dropCell)) {
                group.dropCell = grid.Contains(cfg.entryCell) ? cfg.entryCell : TileCoord{0, 0};
            }
        }
    }
}


void LevelEditor::AppendTemplate(EnemyTemplate value, bool copy) {
    if (!m_draft) return;
    auto& cfg = m_draft->config;
    if (!CanMaterialize(cfg) || cfg.enemyTemplates.size() >= 128) return;
    FinishTemplateEdit();
    auto before = *m_draft;
    Append(cfg, std::move(value), copy);
    m_selectedTemplate = static_cast<int>(cfg.enemyTemplates.size()) - 1;
    ResetTemplateSelection();
    Record(std::move(before));
    Mark(Refresh::Preview);
}

void LevelEditor::SelectRockBrush(int maxHp) {
    SelectCategory(5);
    m_decalTab = false;
    m_prop = kRockBrush;
    m_rockHp = std::clamp(maxHp, 1, 9999);
}
