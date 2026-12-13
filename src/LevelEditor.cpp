#include "LevelEditor.h"
#include "LevelEditorData.h"

#include "UiTheme.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>
#include <utility>

namespace {

// ===========================================================================
// F3 layout constants — every bar height, card width, button size and gap is
// defined here so the RimWorld-style bottom architecture can be retuned cheaply.
// ===========================================================================
constexpr TileCoord kNoCell{-1, -1};
constexpr float kAutosaveIntervalSeconds = 30.0F;
constexpr float kUiMargin = 10.0F;
constexpr float kTopBarMargin = 8.0F;
constexpr float kTopBarHeight = 42.0F;
constexpr float kBottomBarHeight = 50.0F;
constexpr float kPanelGap = 8.0F;
constexpr float kCategoryGap = 6.0F;
constexpr float kCategoryMinW = 68.0F;
constexpr float kCategoryMaxW = 340.0F;
constexpr float kSubPanelPadding = 12.0F;
constexpr float kCardGap = 10.0F;
constexpr float kCardTitleScale = 0.98F;
constexpr float kCardSubScale = 0.88F;
constexpr float kCardIconScale = 1.02F;
constexpr float kSubPanelSettingsNarrowH = 440.0F;
constexpr float kWaveTrackH = 334.0F;
constexpr float kSelectionCardW = 380.0F;
constexpr float kSelectionCardMaxH = 460.0F;
constexpr float kTerrainCardW = 176.0F;
constexpr float kTerrainCardH = 72.0F;
constexpr float kMarkerCardW = 190.0F;
constexpr float kMarkerCardH = 72.0F;
constexpr float kPortalSlotW = 84.0F;
constexpr float kPortalSlotH = 52.0F;
constexpr float kPropCardW = 164.0F;
constexpr float kPropCardH = 72.0F;
constexpr float kWaveColumnW = 190.0F;
constexpr float kWaveGroupCardH = 68.0F;
constexpr float kWaveGroupCardGap = 6.0F;
constexpr float kWaveDiamondSize = 34.0F;
constexpr float kWaveDragPixelsPerSecond = 52.0F;
constexpr float kWaveSnapSeconds = 0.5F;
constexpr float kGizmoReserve = 178.0F;
constexpr float kLibraryMinW = 225.0F;
constexpr float kLibraryMaxW = 275.0F;

struct ToolPanelMetrics {
    float width = 0.0F;
    float height = 0.0F;
    float cardW = 0.0F;
    int perRow = 1;
};

struct CardRowLayout {
    int perRow = 1;
    float cardW = 0.0F;
    float contentW = 0.0F;
};

CardRowLayout FitCardRow(float inner, int count, float preferred, float minimum, float gap) {
    CardRowLayout layout;
    layout.perRow = std::clamp(static_cast<int>((inner + gap) / (preferred + gap)), 1, count);
    while (layout.perRow > 1 &&
           static_cast<float>(layout.perRow) * minimum + static_cast<float>(layout.perRow - 1) * gap > inner) {
        --layout.perRow;
    }
    layout.cardW = std::clamp((inner - static_cast<float>(layout.perRow - 1) * gap) /
                                  static_cast<float>(layout.perRow),
                              minimum, preferred);
    layout.contentW = static_cast<float>(layout.perRow) * layout.cardW +
                      static_cast<float>(layout.perRow - 1) * gap;
    return layout;
}

// Content-adaptive upward sub-panel metrics: the four tool panels stay as wide
// as their card row (never a full-screen empty wall) while cards shrink just
// enough to fit narrow 1280x720 windows without clipping.
ToolPanelMetrics ComputeToolPanelMetrics(LevelEditor::Category category, float available, bool decalTab) {
    ToolPanelMetrics metrics;
    const float pad = kSubPanelPadding;
    const float inner = std::max(1.0F, available - pad * 2.0F);
    auto fitSingleRow = [&](int count, float preferred, float minimum, float cardH, float extraH) {
        const CardRowLayout row = FitCardRow(inner, count, preferred, minimum, kCardGap);
        metrics.cardW = row.cardW;
        metrics.perRow = row.perRow;
        metrics.width = std::min(available, row.contentW + pad * 2.0F);
        metrics.height = pad * 2.0F + cardH + extraH;
    };
    switch (category) {
        case LevelEditor::Category::Terrain: {
            const CardRowLayout row = FitCardRow(inner, 7, kTerrainCardW, 150.0F, kCardGap);
            const int rows = (7 + row.perRow - 1) / row.perRow;
            metrics.cardW = row.cardW;
            metrics.perRow = row.perRow;
            metrics.width = std::min(available, row.contentW + pad * 2.0F);
            metrics.height = pad * 2.0F + static_cast<float>(rows) * kTerrainCardH +
                             static_cast<float>(rows - 1) * kCardGap + 44.0F;
            break;
        }
        case LevelEditor::Category::Marker:
            fitSingleRow(4, kMarkerCardW, 150.0F, kMarkerCardH, 44.0F);
            break;
        case LevelEditor::Category::Portal:
            fitSingleRow(8, kPortalSlotW, 78.0F, kPortalSlotH, 82.0F);
            break;
        case LevelEditor::Category::Prop:
            metrics.perRow = decalTab ? 5 : 7;
            metrics.width = std::min(available, static_cast<float>(metrics.perRow) * kPropCardW +
                                    static_cast<float>(metrics.perRow - 1) * kCardGap + pad * 2.0F);
            metrics.height = 2.0F * pad + (decalTab ? 1.0F : 2.0F) * (kPropCardH + kCardGap) +
                             2.0F * ImGui::GetFrameHeightWithSpacing() + 22.0F;
            break;
        case LevelEditor::Category::Wave:
            metrics.width = available;
            metrics.height = kWaveTrackH;
            break;
        case LevelEditor::Category::Settings: {
            metrics.width = available;
            const float halfColumn = (inner / 3.0F - 12.0F) * 0.5F;
            const bool compact = halfColumn > ImGui::CalcTextSize("晴朗高架日景").x + 34.0F;
            const float content = 2.0F * pad + ImGui::GetTextLineHeightWithSpacing() +
                                  (compact ? 7.0F : 11.0F) * ImGui::GetFrameHeightWithSpacing();
            const float heightLimit = std::max(220.0F, ImGui::GetIO().DisplaySize.y - 150.0F);
            metrics.height = std::min(heightLimit, std::max(compact ? 330.0F : kSubPanelSettingsNarrowH, content));
            break;
        }
        case LevelEditor::Category::Select:
            break;
    }
    return metrics;
}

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

constexpr const char* kScenePropLabels[]{
    "探照灯柱", "战术货箱", "防爆路障", "源石结晶簇", "冰晶柱", "风化碎石堆", "通讯信标塔"};
constexpr const char* kSurfaceDecalLabels[]{
    "黄黑警示带", "地面裂纹", "焦痕弹坑", "源石侵蚀印记", "战术方向箭头"};
constexpr int kRockBrush = 6;
constexpr int kFirstScenePropBrush = 7;
constexpr glm::vec3 kPaintCyan{0.169F, 0.737F, 0.910F};
constexpr glm::vec3 kPaintAmber{0.949F, 0.600F, 0.220F};
constexpr glm::vec3 kPaintViolet{0.714F, 0.361F, 1.0F};
constexpr glm::vec3 kPaintGreen{0.196F, 0.780F, 0.570F};
constexpr glm::vec3 kPaintSteel{0.355F, 0.570F, 0.760F};
constexpr glm::vec3 kPaintRed{0.851F, 0.290F, 0.357F};

ImU32 PaintColor(glm::vec3 color, float opacity = 1.0F) {
    return ImGui::ColorConvertFloat4ToU32({color.r, color.g, color.b, opacity});
}

bool TintedButton(const char* label, glm::vec3 color, bool small = false, ImVec2 size = {}) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{color.r * 0.28F, color.g * 0.28F, color.b * 0.28F, 1.0F});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{color.r * 0.42F, color.g * 0.42F, color.b * 0.42F, 1.0F});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{color.r * 0.53F, color.g * 0.53F, color.b * 0.53F, 1.0F});
    const bool clicked = small ? ImGui::SmallButton(label) : ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return clicked;
}

void LeadingLabel(const char* label, float width) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(0.0F, 5.0F);
    ImGui::SetNextItemWidth(width);
}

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
    std::string error;
    if (!game.TrySetLevel(snap.draft, &error)) {
        SetMessage("试玩失败：" + error, true);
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

template<class T>
void LevelEditor::EditNumber(const char* label, T& value, T low, T high) {
    T next = value;
    constexpr auto flags = ImGuiSliderFlags_AlwaysClamp;
    bool changed;
    if constexpr (std::is_same_v<T, int>)
        changed = ImGui::DragInt(label, &next, 1, low, high, "%d", flags);
    else
        changed = ImGui::DragFloat(label, &next, 0.05F, low, high, "%.3f", flags);
    const auto id = ImGui::GetItemID();
    if (changed && value != next) {
        if (id != m_numberId) FinishNumber();
        if (!m_numberBefore) m_numberBefore = *m_draft;
        m_numberId = id;
        value = std::clamp(next, low, high);
        MarkDirty();
        Mark(Refresh::Preview);
    }
    if (m_numberBefore && id == m_numberId && ImGui::IsItemActive()) m_numberActive = true;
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
        if (ImGui::SmallButton("取消")) {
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
                if (SetTerrain(cell, kind, TerrainBrushHeight(kind, tile.height)) && CheckMapEdit(before)) {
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
            if (CheckMapEdit(before)) Record(std::move(before));
            else tile = grid.At(cell);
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
            if (CheckMapEdit(before)) Record(std::move(before));
            Mark(Refresh::Full);
        }
        ImGui::EndDisabled();

        bool anyObject = false;
        for (auto& rock : cfg.breachableRocks) {
            if (rock.cell != cell) continue;
            anyObject = true;
            ImGui::PushID(cell.z * 32 + cell.x);
            ImGui::SetNextItemWidth(128);
            EditNumber("破障石生命", rock.maxHp, 1, 9999);
            ImGui::SameLine();
            const bool remove = ImGui::SmallButton("移除##rock");
            ImGui::PopID();
            if (remove) {
                auto before = *m_draft;
                LevelEditorData::RemoveRock(cfg, cell);
                if (CheckMapEdit(before)) {
                    Record(std::move(before));
                    Mark(Refresh::Full);
                }
                return;
            }
            break;
        }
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
                if (!CheckMapEdit(before)) return;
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
        const auto decorationControls = [&](auto& items, const char* const* labels, int owner) {
            const auto it = std::find_if(items.begin(), items.end(), [&](const auto& item) { return item.cell == cell; });
            if (it == items.end()) return;
            anyObject = true;
            ImGui::PushID(owner);
            ImGui::TextUnformatted(labels[static_cast<int>(it->kind)]);
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f°", it->yawDegrees);
            auto edited = *it;
            LeadingLabel("缩放", 115.0F);
            bool changed = ImGui::SliderFloat("##scale", &edited.scale, 0.25F, 2.5F, "%.2f");
            bool active = ImGui::IsItemActive();
            if constexpr (std::is_same_v<std::decay_t<decltype(edited)>, ScenePropSpec>) {
                ImGui::SameLine();
                LeadingLabel("颜色", 125.0F);
                changed |= ImGui::ColorEdit3("##tint", &edited.color.x, ImGuiColorEditFlags_NoInputs);
                active |= ImGui::IsItemActive();
            }
            if (changed) {
                if (!m_uiBefore) {
                    m_uiBefore = *m_draft;
                    m_uiBeforeOwner = owner;
                }
                *it = edited;
                MarkDirty();
                Mark(Refresh::Preview);
            }
            if (!active && m_uiBefore && m_uiBeforeOwner == owner) {
                Record(std::move(*m_uiBefore));
                m_uiBefore.reset();
                m_uiBeforeOwner = 0;
                Mark(Refresh::Full);
            }
            ImGui::PopID();
        };
        decorationControls(cfg.sceneProps, kScenePropLabels, 110);
        decorationControls(cfg.surfaceDecals, kSurfaceDecalLabels, 111);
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
            if (!CheckMapEdit(before)) return;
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

void LevelEditor::TemplateControls() {
    using namespace LevelEditorData;
    using F = EnemyField;
    auto& cfg = m_draft->config;
    const bool implicit = cfg.enemyTemplates.empty();
    const auto& list = Templates(cfg);
    const auto index = static_cast<std::size_t>(m_selectedTemplate);
    const bool validRefs = CanMaterialize(cfg);
    if (!validRefs) ImGui::TextColored(UiTheme::kDangerRed, "默认模板索引越界，请先修复波组引用");
    ImGui::BeginDisabled(!validRefs);
    const auto append = [&](EnemyTemplate value, bool copy) {
        FinishTemplateEdit();
        auto before = *m_draft;
        Append(cfg, std::move(value), copy);
        m_selectedTemplate = static_cast<int>(cfg.enemyTemplates.size()) - 1;
        ResetTemplateSelection();
        Record(std::move(before));
        Mark(Refresh::Preview);
    };
    ImGui::BeginDisabled(list.size() >= 128);
    if (ImGui::Button("从原型新建")) ImGui::OpenPopup("##catalog");
    if (ImGui::BeginPopup("##catalog")) {
        for (int i = 0; i < static_cast<int>(EnemyArchetypeId::Count); ++i) {
            const auto id = static_cast<EnemyArchetypeId>(i);
            if (i == 0 || id == EnemyArchetypeId::E1)
                ImGui::SeparatorText(i == 0 ? "普通" : "精英");
            for (const auto& spec : EnemyTemplateCatalog()) {
                if (spec.archetype != id) continue;
                const auto label = std::string(ArchetypeKey(id)) + "  " + std::string(spec.displayName);
                if (ImGui::Selectable(label.c_str())) append(MakeEnemyTemplate(spec.id), false);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("新增自由模板")) {
        EnemyTemplate value;
        value.name = "自定义怪";
        append(std::move(value), false);
    }
    ImGui::SameLine();
    if (ImGui::Button("复制")) {
        auto copy = list[index];
        copy.name += " 副本";
        append(std::move(copy), true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("删除")) {
        FinishTemplateEdit();
        auto candidate = cfg;
        Materialize(candidate);
        if (TryRemoveEnemyTemplate(candidate, m_selectedTemplate, &m_templateError)) {
            auto before = *m_draft;
            cfg = std::move(candidate);
            ResetTemplateSelection();
            Record(std::move(before));
            Mark(Refresh::Preview);
        } else {
            ShowToast(m_templateError, true);
        }
    }
    if (implicit) {
        if (ImGui::GetContentRegionAvail().x > 640.0F) ImGui::SameLine();
        if (ImGui::Button("载入默认4套")) {
            FinishTemplateEdit();
            auto before = *m_draft;
            Materialize(cfg);
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
    }
    ImGui::EndDisabled();
    if (!m_templateError.empty()) ImGui::TextColored(UiTheme::kDangerRed, "%s", m_templateError.c_str());

    const auto& current = Templates(cfg);
    const auto labelFor = [&](int i) {
        return "#" + std::to_string(i) + "  " + current[static_cast<std::size_t>(i)].name;
    };
    ImGui::SetNextItemWidth(-1.0F);
    if (ImGui::BeginCombo("##localTemplate", labelFor(m_selectedTemplate).c_str())) {
        for (int i = 0; i < static_cast<int>(current.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(labelFor(i).c_str(), i == m_selectedTemplate)) {
                FinishTemplateEdit();
                m_selectedTemplate = i;
                ResetTemplateSelection();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (!validRefs) return;
    const auto selected = static_cast<std::size_t>(m_selectedTemplate);
    auto t = current[selected];
    auto policy = DescribeEnemyFields(t);
    const bool identified = t.archetypeId || t.baseTemplateId;
    if (identified) {
        const auto a = t.baseTemplateId ? ArchetypeOf(*t.baseTemplateId) : *t.archetypeId;
        ImGui::TextDisabled("原型 %s   基础模板 %s   身份只读", ArchetypeKey(a).data(),
                            t.baseTemplateId ? DescribeEnemyTemplate(*t.baseTemplateId).jsonKey.data() : "未指定");
    } else {
        ImGui::TextDisabled(cfg.enemyTemplates.empty() ? "默认四套 · 首次修改时写入关卡" : "自由模板 · 无原型限制");
    }
    ImGui::PushID(m_templateRevision);
    if (ImGui::BeginChild("##templateFields", {0, 0})) {
        // Edit one local value. Snapshot the whole level only on the first real write.
        const auto edit = [&](F field, bool changed) {
            const bool active = ImGui::IsItemActive();
            const auto item = ImGui::GetItemID();
            const bool same = m_templateField == field && (field != F::tags || item == m_templateItem);
            if (changed) {
                if (m_templateBefore && !same) FinishTemplateEdit();
                if (!m_templateBefore) {
                    m_templateBefore = *m_draft;
                    m_templateField = field;
                    m_templateItem = item;
                }
                Materialize(cfg);
                cfg.enemyTemplates[selected] = t;
                m_templateError.clear();
                MarkDirty();
                Mark(Refresh::Preview);
            }
            if (m_templateBefore && (same || changed) && active) m_templateActive = true;
        };
        const auto number = [&](F field, const char* label, auto& value, auto low, auto high) {
            if (!policy.Allows(field)) return;
            constexpr auto flags = ImGuiSliderFlags_AlwaysClamp;
            if constexpr (std::is_same_v<std::decay_t<decltype(value)>, int>)
                edit(field, ImGui::SliderInt(label, &value, low, high, "%d", flags));
            else
                edit(field, ImGui::DragFloat(label, &value, 0.01F, low, high, "%.3f", flags));
        };
        const auto toggle = [&](F field, const char* label, bool& value) {
            if (!policy.Allows(field)) return;
            ImGui::BeginDisabled(policy.Locks(field));
            edit(field, ImGui::Checkbox(label, &value));
            ImGui::EndDisabled();
        };
        const auto choice = [&](F field, const char* label, auto& value, const char* items) {
            int i = static_cast<int>(value);
            if (ImGui::Combo(label, &i, items)) {
                value = static_cast<std::decay_t<decltype(value)>>(i);
                edit(field, true);
            }
        };
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.60F);
        edit(F::name, ImGui::InputText("模板名称", &t.name));
        if (t.name.empty()) ImGui::TextColored(UiTheme::kDangerRed, "模板名称不能为空");
        if (ImGui::CollapsingHeader("基础战斗", ImGuiTreeNodeFlags_DefaultOpen)) {
            number(F::maxHp, "最大生命", t.maxHp, 1, 10000);
            number(F::moveSpeed, "移动速度", t.moveSpeed, 0.25F, 8.0F);
            number(F::attackDamage, "攻击力", t.attackDamage, 1, 999);
            number(F::baseWeight, "重量", t.baseWeight, 0, 5);
            number(F::goalDamage, "进基地扣血", t.goalDamage, 1, 99);
            number(F::defense, "防御", t.defense, 0, 9999);
            number(F::artsResist, "法抗", t.artsResist, 0, 95);
            toggle(F::pitImmune, "免疫深坑", t.pitImmune);
        }
        if (ImGui::CollapsingHeader("外观与标签")) {
            choice(F::visualVariant, "外观模型", t.visualVariant, "红角怪\0黄毛重装\0粉羊装甲\0小白羊\0");
            edit(F::colorTint, ImGui::ColorEdit3("染色", &t.colorTint.x));
            number(F::scale, "模型缩放", t.scale, 0.5F, 2.0F);
            choice(F::iconKind, "徽章图标", t.iconKind, "自动\0步兵\0重装\0飞行\0法术\0精英\0");
            choice(F::tier, "分级边框", t.tier, "普通\0精英\0Boss\0");
            ImGui::TextDisabled("最多 8 个标签，每个 1 至 32 字节");
            for (std::size_t i = 0; i < t.tags.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                edit(F::tags, ImGui::InputText("##tag", &t.tags[i]));
                ImGui::SameLine();
                if (ImGui::SmallButton("移除")) {
                    t.tags.erase(t.tags.begin() + static_cast<std::ptrdiff_t>(i));
                    edit(F::tags, true);
                    ImGui::PopID();
                    break;
                }
                if (t.tags[i].empty() || t.tags[i].size() > 32)
                    ImGui::TextColored(UiTheme::kDangerRed, "标签长度无效");
                ImGui::PopID();
            }
            if (t.tags.size() < 8 && ImGui::SmallButton("新增标签")) {
                t.tags.emplace_back("新标签");
                edit(F::tags, true);
            }
        }
        if ((policy.Allows(F::attackRange) || policy.Allows(F::isFlying)) && ImGui::CollapsingHeader("飞行与远程")) {
            toggle(F::isFlying, "飞行单位", t.isFlying);
            number(F::flightHeight, "巡航高度", t.flightHeight, 0.0F, 20.0F);
            number(F::attackRange, "攻击范围", t.attackRange, identified ? 0.001F : 0.0F, 20.0F);
            number(F::attackInterval, "攻击间隔", t.attackInterval, 0.1F, 30.0F);
        }
        if ((policy.Allows(F::hitCountHp) || policy.Allows(F::selfBleedPctPerSec)) && ImGui::CollapsingHeader("特殊生命")) {
            number(F::hitCountHp, "次数生命", t.hitCountHp, identified ? 1 : 0, 999);
            number(F::selfBleedPctPerSec, "每秒自损比例", t.selfBleedPctPerSec, identified ? 0.001F : 0.0F, 1.0F);
        }
        if (policy.Allows(F::deathrattle) && ImGui::CollapsingHeader("死亡效果")) {
            ImGui::BeginDisabled(policy.Locks(F::deathrattle));
            int kind = static_cast<int>(t.deathrattle) - (identified ? 1 : 0);
            if (ImGui::Combo("死亡类型", &kind, identified ? "分裂\0爆炸\0" : "无\0分裂\0爆炸\0")) {
                t.deathrattle = static_cast<DeathrattleKind>(kind + (identified ? 1 : 0));
                if (identified) {
                    t.splitTemplateIndex = -1;
                    t.splitCount = t.deathrattle == DeathrattleKind::Split ? 3 : 0;
                    t.explodeRadius = EnemyTemplate{}.explodeRadius;
                    t.explodeDamage = t.splitCount ? 0 : 4;
                    t.burnDps = t.burnDuration = 0;
                }
                policy = DescribeEnemyFields(t);
                edit(F::deathrattle, true);
            }
            ImGui::EndDisabled();
            number(F::splitCount, "分裂数量", t.splitCount, 0, 16);
            if (policy.Allows(F::splitTemplateIndex)) {
                const auto child = t.splitTemplateIndex;
                const std::string fallback = "-1（默认小羊）";
                const auto preview = child < 0 ? fallback : labelFor(child);
                if (ImGui::BeginCombo("分裂子体", preview.c_str())) {
                    const int count = std::min(128, static_cast<int>(current.size()));
                    for (int i = -1; i < count; ++i) {
                        ImGui::PushID(i);
                        if (ImGui::Selectable(i < 0 ? fallback.c_str() : labelFor(i).c_str(), i == child) && i != child) {
                            t.splitTemplateIndex = i;
                            edit(F::splitTemplateIndex, true);
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            number(F::explodeRadius, "爆炸半径", t.explodeRadius, 0.1F, 10.0F);
            number(F::explodeDamage, "爆炸伤害", t.explodeDamage, 0, 9999);
            number(F::burnDps, "每秒燃烧伤害", t.burnDps, 0.0F, 999.0F);
            number(F::burnDuration, "燃烧时长", t.burnDuration, 0.0F, 60.0F);
        }
        if ((policy.Allows(F::intrinsicStealth) || policy.Allows(F::executeDamage)) && ImGui::CollapsingHeader("隐匿与处决")) {
            toggle(F::intrinsicStealth, "自身隐匿", t.intrinsicStealth);
            number(F::openingStrikeMultiplier, "首击倍率", t.openingStrikeMultiplier, identified ? 1.001F : 1.0F, 10.0F);
            number(F::executeChargeSeconds, "处决蓄力", t.executeChargeSeconds, identified ? 0.001F : 0.0F, 30.0F);
            number(F::executeDamage, "处决伤害", t.executeDamage, identified ? 1 : 0, 9999);
            number(F::executeCooldown, "处决冷却", t.executeCooldown, 0.5F, 60.0F);
        }
        if ((policy.Allows(F::refractionResistBonus) || policy.Allows(F::overloadWarmupSeconds)) && ImGui::CollapsingHeader("折射与过载")) {
            number(F::refractionResistBonus, "折射法抗加成", t.refractionResistBonus, identified ? 1 : 0, 95);
            number(F::overloadWarmupSeconds, "过载预热", t.overloadWarmupSeconds, identified ? 0.001F : 0.0F, 10.0F);
            number(F::overloadSpeedMult, "过载移速倍率", t.overloadSpeedMult, 1.0F, 5.0F);
            number(F::overloadAttackSpeedMult, "过载攻速倍率", t.overloadAttackSpeedMult, 1.0F, 5.0F);
        }
        if (policy.Allows(F::totemAura) && ImGui::CollapsingHeader("图腾光环")) {
            ImGui::BeginDisabled(policy.Locks(F::totemAura));
            int kind = static_cast<int>(t.totemAura) - (identified ? 1 : 0);
            if (ImGui::Combo("光环类型", &kind, identified ? "疾行\0匿踪\0偏折\0" : "无\0疾行\0匿踪\0偏折\0")) {
                t.totemAura = static_cast<TotemAuraKind>(kind + (identified ? 1 : 0));
                if (identified) {
                    const EnemyTemplate defaults;
                    t.auraHasteBonus = defaults.auraHasteBonus;
                    t.deflectDistance = defaults.deflectDistance;
                    t.deflectReduction = defaults.deflectReduction;
                    if (t.auraRadius == 0 && t.totemAura != TotemAuraKind::Haste) t.auraRadius = 2;
                }
                policy = DescribeEnemyFields(t);
                edit(F::totemAura, true);
            }
            ImGui::EndDisabled();
            number(F::auraRadius, "光环半径", t.auraRadius, identified && t.totemAura != TotemAuraKind::Haste ? 0.001F : 0.0F, 32.0F);
            number(F::auraHasteBonus, "疾行加成", t.auraHasteBonus, identified ? 0.001F : 0.0F, 3.0F);
            number(F::deflectDistance, "偏折距离", t.deflectDistance, 0.5F, 20.0F);
            number(F::deflectReduction, "偏折减伤", t.deflectReduction, identified ? 0.001F : 0.0F, 0.95F);
        }
        if (policy.Allows(F::canBreachObstacles) && ImGui::CollapsingHeader("破障与溅射")) {
            toggle(F::canBreachObstacles, "允许破障", t.canBreachObstacles);
            toggle(F::meleeSplashOrthogonal, "十字溅射", t.meleeSplashOrthogonal);
            number(F::meleeSplashMaxDeltaY, "溅射最大高度差", t.meleeSplashMaxDeltaY, 0.1F, 10.0F);
        }
        if ((policy.Allows(F::transportable) || policy.Allows(F::carrierCapacity)) && ImGui::CollapsingHeader("运载")) {
            toggle(F::transportable, "可被搭载", t.transportable);
            toggle(F::unblockable, "不可阻挡", t.unblockable);
            number(F::carrierCapacity, "搭载容量", t.carrierCapacity, identified ? 1 : 0, 4);
            number(F::carrierPickupRadius, "搭载半径", t.carrierPickupRadius, 0.2F, 3.0F);
        }
        ImGui::PopItemWidth();
    }
    ImGui::EndChild();
    ImGui::PopID();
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
                m_pick = Pick::None;
            }
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
        ImGui::SameLine();
        if (ImGui::Button("清空")) {
            auto before = *m_draft;
            events.clear();
            m_pick = Pick::None;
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
        if (ev.spawnType != SpawnSourceType::Airdrop) m_pick = Pick::None;
        changed = true;
    }
    if (ev.spawnType == SpawnSourceType::Airdrop) {
        ImGui::Text("空降落点：(%d, %d)", ev.dropCell.x, ev.dropCell.z);
        ImGui::SameLine();
        if (m_pick == Pick::Airdrop) {
            UiTheme::PushAmberButton();
            if (ImGui::Button("正在选空降点 (右键退出)")) m_pick = Pick::None;
            UiTheme::PopAccentButton();
        } else {
            if (ImGui::Button("在地图上选空降点")) {
                StartPick(Pick::Airdrop, m_selectedWave, m_selectedGroup);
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
        if (ev.pathMode != SpawnPathMode::Waypoints) m_pick = Pick::None;
        changed = true;
    }

    if (ev.pathMode == SpawnPathMode::Waypoints) {
        if (m_pick == Pick::Waypoint) {
            UiTheme::PushCyanActiveButton();
            if (ImGui::Button("正在点选路径点 (右键退出)")) m_pick = Pick::None;
            UiTheme::PopAccentButton();
        } else {
            if (ImGui::Button("在地图上点选路径点")) {
                StartPick(Pick::Waypoint, m_selectedWave, m_selectedGroup);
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
    const float barMargin = kTopBarMargin;
    ImGui::SetNextWindowPos({barMargin, barMargin}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({std::max(320.0F, display.x - barMargin * 2.0F), kTopBarHeight}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{10.0F, 6.0F});
    if (ImGui::Begin("##EditorTopBar", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
        const auto& style = ImGui::GetStyle();
        const float maxX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        const bool drawerWasOpen = m_drawerOpen;
        if (drawerWasOpen) UiTheme::PushCyanActiveButton();
        if (ImGui::Button(drawerWasOpen ? "◀ 关卡库" : "▶ 关卡库")) {
            m_drawerOpen = !m_drawerOpen;
        }
        if (drawerWasOpen) UiTheme::PopAccentButton();

        ImGui::SameLine(0.0F, 12.0F);
        const std::string title = m_draft->config.EffectiveDisplayName();
        ImGui::TextColored(m_dirty ? UiTheme::kAccentAmber : UiTheme::kTextMain, "%s%s%s",
                           title.c_str(), m_dirty ? " *" : "", m_isReadOnly ? " [只读]" : "");
        ImGui::SameLine(0.0F, 8.0F);
        if (m_previewInvalid || !m_sizeError.empty()) {
            const auto& problem = m_previewInvalid ? m_validationError : m_sizeError;
            ImGui::TextColored(UiTheme::kDangerRed, "%s", m_previewInvalid ? "[数据非法]" : "[超出 1 MiB]");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", problem.c_str());
        } else switch (m_routeStatus) {
            case RouteStatus::Ready: {
                const auto& cfg = m_draft->config;
                if (cfg.groundSpawns.empty()) {
                    ImGui::TextColored(UiTheme::kAccentCyan, "[√ 飞行/空降就绪]");
                } else {
                    ImGui::TextColored(UiTheme::kSuccessGreen, "[可试玩 · 连通 %d 步]", *m_routeSteps);
                }
                break;
            }
            case RouteStatus::MissingBoth:
                ImGui::TextColored(UiTheme::kAccentAmber, "[草稿 · 缺少起点与终点]");
                break;
            case RouteStatus::MissingSpawn:
                ImGui::TextColored(UiTheme::kAccentAmber, "[草稿 · 缺少起点]");
                break;
            case RouteStatus::MissingGoal:
                ImGui::TextColored(UiTheme::kAccentAmber, "[草稿 · 缺少终点]");
                break;
            case RouteStatus::Disconnected:
                ImGui::TextColored(UiTheme::kDangerRed, "[! 未连通]");
                break;
        }

        // Right-aligned action cluster: undo / redo / save / play.
        const char* saveLabel = m_isReadOnly ? "另存自制 (Ctrl+S)" : "保存 (Ctrl+S)";
        const float actionsW = ImGui::CalcTextSize("撤销").x + ImGui::CalcTextSize("重做").x +
                               ImGui::CalcTextSize(saveLabel).x + ImGui::CalcTextSize("▶ 试玩").x +
                               style.FramePadding.x * 8.0F + style.ItemSpacing.x * 6.0F + 12.0F;
        if (maxX - ImGui::GetItemRectMax().x > actionsW) {
            ImGui::SameLine(maxX - actionsW);
        } else {
            ImGui::SameLine();
        }
        ImGui::BeginDisabled(m_undo.empty() && !m_anchor);
        if (ImGui::Button("撤销")) Undo();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_redo.empty());
        if (ImGui::Button("重做")) Redo();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (m_dirty) UiTheme::PushAmberButton();
        if (ImGui::Button(saveLabel)) RequestQuickSave();
        if (m_dirty) UiTheme::PopAccentButton();
        ImGui::SameLine();
        UiTheme::PushAmberButton();
        if (ImGui::Button("▶ 试玩")) actions.play = true;
        UiTheme::PopAccentButton();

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
            std::snprintf(itemLabel, sizeof(itemLabel), "%s  [%d×%d]", lf.label.c_str(), lf.cols, lf.rows);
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
            SetText(m_modalKey, MakeUniqueCustomKey(m_draft->config.customId + "_mod", levels));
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
            SetText(m_modalKey, MakeUniqueCustomKey(m_draft->config.customId + "_copy", levels));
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

float LevelEditor::EditorGizmoBottomInset() const {
    return kBottomBarHeight + kUiMargin * 2.0F +
           (SubPanelVisible() ? SubPanelHeight() + kPanelGap + 24.0F : 0.0F);
}

float LevelEditor::SubPanelHeight() const {
    if (m_category == Category::Select) return 0.0F;
    return ComputeToolPanelMetrics(m_category, SubPanelMaxAvailableWidth(), m_decalTab).height;
}

float LevelEditor::SubPanelWidth() const {
    if (m_category == Category::Select) return 0.0F;
    return ComputeToolPanelMetrics(m_category, SubPanelMaxAvailableWidth(), m_decalTab).width;
}

float LevelEditor::SubPanelMaxAvailableWidth() const {
    const auto display = ImGui::GetIO().DisplaySize;
    const float x = kUiMargin + (m_drawerOpen ? m_leftDrawerWidth : 0.0F);
    return std::max(420.0F, display.x - x - kUiMargin);
}

bool LevelEditor::SubPanelVisible() const {
    return SubPanelHeight() > 0.0F;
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
        const auto kind = kTerrainKinds[std::clamp(m_terrain, 0, IM_ARRAYSIZE(kTerrainKinds) - 1)];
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

namespace {
constexpr const char* kTriggerNames[]{"计时开始", "上一波清空", "场上剩余 ≤", "关键目标击败", "障碍物摧毁"};
static_assert(IM_ARRAYSIZE(kTriggerNames) == static_cast<int>(WaveTriggerType::Count));

std::string TriggerSummary(const WaveTrigger& trigger) {
    std::string label = kTriggerNames[static_cast<int>(trigger.type)];
    if (trigger.type == WaveTriggerType::ObstacleDestroyed)
        label += LevelEditorData::CellLabel(trigger.obstacleCell);
    if (trigger.type == WaveTriggerType::RemainingAtMost)
        label += std::to_string(trigger.remainingThreshold);
    return label;
}
}

void LevelEditor::DrawTrigger(int wave) {
    auto& cfg = m_draft->config;
    auto& trigger = cfg.waves[static_cast<std::size_t>(wave)].trigger;
    ImGui::PushID(wave);
    ImGui::TextColored(UiTheme::kAccentAmber, "第 %d 波 · %s", wave + 1, TriggerSummary(trigger).c_str());
    for (int i = 0; i < IM_ARRAYSIZE(kTriggerNames); ++i) {
        const auto type = static_cast<WaveTriggerType>(i);
        const bool obstacle = type == WaveTriggerType::ObstacleDestroyed;
        if (i % 2) ImGui::SameLine();
        ImGui::BeginDisabled(obstacle && wave == 0);
        if (ImGui::Button(kTriggerNames[i], {210, 34})) {
            if (obstacle) {
                StartPick(Pick::Obstacle, wave);
                ImGui::CloseCurrentPopup();
            } else if (trigger.type != type) {
                auto before = *m_draft;
                trigger.type = type;
                trigger.obstacleCell = kInvalidCell;
                m_pick = Pick::None;
                Record(std::move(before));
                Mark(Refresh::Preview);
            }
        }
        ImGui::EndDisabled();
    }
    if (!wave) ImGui::TextDisabled("第一波不能监听障碍");
    else {
        ImGui::TextDisabled("点障碍物摧毁后在地图选格，右键取消");
        ImGui::TextColored(UiTheme::kAccentAmber, "动态阻路箱格必须设置保底超时 > 0 秒");
    }
    if (trigger.type == WaveTriggerType::RemainingAtMost)
        EditNumber("剩余阈值", trigger.remainingThreshold, 0, 999);
    EditNumber("延迟 (秒)", trigger.delaySeconds, 0.0F, 3600.0F);
    const bool dynamic = trigger.type == WaveTriggerType::ObstacleDestroyed &&
                         !LevelEditorData::FixedObstacle(cfg, trigger.obstacleCell);
    EditNumber("保底超时 (秒)", trigger.maxWaitSeconds, dynamic ? 0.001F : 0.0F, 3600.0F);
    ImGui::TextDisabled("保底到时强制推进，0 表示关闭");
    ImGui::PopID();
}

void LevelEditor::DrawGroupDetails(WaveSpawnGroup& group) {
    const auto& cfg = m_draft->config;
    ImGui::TextDisabled("关卡时钟 (秒) · 负值为出生即激活");
    const auto activation = [&](const char* label, float& value) {
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(180);
        // Keep -1 reserved for the explicit reset. Imported fractions are untouched until edited.
        EditNumber(label, value, std::nextafter(-1.0F, 0.0F), 3600.0F);
        ImGui::SameLine();
        if (ImGui::SmallButton("恢复默认") && value != -1.0F) {
            auto before = *m_draft;
            value = -1.0F;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
        ImGui::PopID();
    };
    activation("移动激活", group.moveActivationTime);
    activation("攻击激活", group.attackActivationTime);
    activation("能力激活", group.abilityActivationTime);
    const auto goalLabel = [&](int index) {
        if (index < 0) return std::string{"自动"};
        const auto n = static_cast<std::size_t>(index);
        return "#" + std::to_string(index) + (n < cfg.goals.size() ? LevelEditorData::CellLabel(cfg.goals[n]) : " 已失效");
    };
    if (ImGui::BeginCombo("目标基地", goalLabel(group.targetGoalIndex).c_str())) {
        for (int i = -1; i < std::min(128, static_cast<int>(cfg.goals.size())); ++i) {
            if (ImGui::Selectable(goalLabel(i).c_str(), i == group.targetGoalIndex) && i != group.targetGoalIndex) {
                auto before = *m_draft;
                group.targetGoalIndex = i;
                Record(std::move(before));
                Mark(Refresh::Preview);
            }
        }
        ImGui::EndCombo();
    }
    const bool carrier = LevelEditorData::Carrier(cfg, group);
    ImGui::Text("卸载格 %s", group.unloadCell == kInvalidCell ? "未指定" : LevelEditorData::CellLabel(group.unloadCell).c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(!carrier);
    if (ImGui::SmallButton("点选卸载格")) {
        StartPick(Pick::Unload, m_selectedWave, m_selectedGroup);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    if (group.unloadCell != kInvalidCell) {
        ImGui::SameLine();
        if (ImGui::SmallButton("清除卸载格")) {
            auto before = *m_draft;
            group.unloadCell = kInvalidCell;
            Record(std::move(before));
            Mark(Refresh::Preview);
        }
    }
    if (!carrier) ImGui::TextDisabled("仅搭载容量大于 0 的模板可指定卸载格");
    ImGui::SeparatorText("路径点 · 停留秒数");
    ImGui::SetNextItemWidth(140);
    ImGui::DragFloat("新增点默认停留", &m_defaultWaypointWait, 0.1F, 0, 60, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    auto& points = group.waypoints;
    if (!points.empty() && ImGui::SmallButton("清空路径点")) {
        auto before = *m_draft;
        points.clear();
        Record(std::move(before));
        Mark(Refresh::Preview);
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::Text("%zu  (%d,%d)", i + 1, points[i].cell.x, points[i].cell.z);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(112);
        EditNumber("##wait", points[i].waitSeconds, 0.0F, 60.0F);
        ImGui::SameLine();
        const bool up = ImGui::SmallButton("上移") && i > 0;
        ImGui::SameLine();
        const bool down = ImGui::SmallButton("下移") && i + 1 < points.size();
        ImGui::SameLine();
        const bool remove = ImGui::SmallButton("删除");
        ImGui::PopID();
        if (up || down || remove) {
            auto before = *m_draft;
            if (remove) points.erase(points.begin() + static_cast<std::ptrdiff_t>(i));
            else std::swap(points[i], points[up ? i - 1 : i + 1]);
            Record(std::move(before));
            Mark(Refresh::Preview);
            break;
        }
    }
}

void LevelEditor::DrawWaveTrackPanel(float bottomY) {
    auto& cfg = m_draft->config;
    auto& waves = cfg.waves;
    const auto& templates = LevelEditorData::Templates(cfg);
    const float x = kUiMargin + (m_drawerOpen ? m_leftDrawerWidth : 0.0F);
    const float w = SubPanelWidth();
    const float panelH = SubPanelHeight();
    ImGui::SetNextWindowPos({x, bottomY - panelH}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({w, panelH}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{kSubPanelPadding, 6.0F});
    if (ImGui::Begin("波次轨道###WaveTrack", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoScrollWithMouse)) {
        EnsureWaveSelection();
        int totalGroups = 0;
        for (const auto& wave : waves) totalGroups += static_cast<int>(wave.groups.size());
        ImGui::TextColored(UiTheme::kAccentCyan, "波次轨道");
        ImGui::SameLine(0.0F, 10.0F);
        ImGui::TextDisabled("%d 波 · %d 组 · %d 怪",
                            static_cast<int>(waves.size()), totalGroups, cfg.TotalEnemyCount());
        ImGui::SameLine(0.0F, 12.0F);
        if (waves.size() < 64 && TintedButton("+ 波次", kPaintGreen)) {
            auto before = *m_draft;
            Wave wave;
            wave.name = "第 " + std::to_string(waves.size() + 1) + " 波";
            wave.trigger.type = waves.empty() ? WaveTriggerType::AfterTime : WaveTriggerType::PreviousWaveCleared;
            wave.trigger.delaySeconds = 0.0F;
            WaveSpawnGroup group;
            group.count = 1;
            group.intervalSeconds = 1.2F;
            group.enemyTemplateId = 0;
            if (cfg.groundSpawns.empty() && !cfg.airSpawns.empty()) {
                group.spawnType = SpawnSourceType::Air;
            }
            wave.groups.push_back(group);
            waves.push_back(std::move(wave));
            m_selectedWave = static_cast<int>(waves.size()) - 1;
            m_selectedGroup = 0;
            Record(std::move(before));
            Mark(Refresh::Preview);
            UpdateWaveHighlight();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(waves.empty());
        if (waves.size() < 64 && TintedButton("复制整波", kPaintSteel)) {
            auto before = *m_draft;
            m_selectedWave = std::clamp(m_selectedWave, 0, static_cast<int>(waves.size()) - 1);
            Wave copy = waves[static_cast<std::size_t>(m_selectedWave)];
            copy.name += " 副本";
            waves.insert(waves.begin() + m_selectedWave + 1, std::move(copy));
            ++m_selectedWave;
            m_selectedGroup = 0;
            Record(std::move(before));
            Mark(Refresh::Preview);
            UpdateWaveHighlight();
        }
        ImGui::SameLine();
        const bool canDelete = LevelEditorData::CanDeleteWave(cfg, m_selectedWave);
        const bool deleteWave = TintedButton("删除波次", kPaintRed);
        if (deleteWave && !canDelete) SetMessage("请先修改第 2 波的障碍触发器，第一波不能监听障碍", true);
        if (deleteWave && canDelete) {
            m_pick = Pick::None;
            auto before = *m_draft;
            m_selectedWave = std::clamp(m_selectedWave, 0, static_cast<int>(waves.size()) - 1);
            waves.erase(waves.begin() + m_selectedWave);
            EnsureWaveSelection();
            Record(std::move(before));
            Mark(Refresh::Preview);
            UpdateWaveHighlight();
        }
        ImGui::EndDisabled();

        if (m_pick != Pick::None) {
            ImGui::SameLine();
            const char* mode = m_pick == Pick::Obstacle ? "监听格" : m_pick == Pick::Unload ? "卸载格" :
                               m_pick == Pick::Waypoint ? "路径点" : "空降格";
            ImGui::TextColored(UiTheme::kAccentAmber, "点选%s · 右键取消", mode);
        } else if (!waves.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", TriggerSummary(waves[static_cast<std::size_t>(m_selectedWave)].trigger).c_str());
        }
        const float editorH = ImGui::GetFrameHeight() * 3.0F + ImGui::GetTextLineHeight() + 35.0F;
        const float scrollH = panelH - 44.0F - editorH - 10.0F;
        auto* draw = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const float fontSize = ImGui::GetFontSize();

        const auto addGroup = [&](std::size_t waveIndex) {
            auto before = *m_draft;
            WaveSpawnGroup group;
            group.count = 1;
            group.intervalSeconds = 1.2F;
            group.enemyTemplateId = 0;
            if (cfg.groundSpawns.empty() && !cfg.airSpawns.empty()) group.spawnType = SpawnSourceType::Air;
            auto& groups = cfg.waves[waveIndex].groups;
            if (!groups.empty()) group.offsetSeconds = std::min(3600.0F, groups.back().offsetSeconds + 2.0F);
            groups.push_back(group);
            m_selectedWave = static_cast<int>(waveIndex);
            m_selectedGroup = static_cast<int>(groups.size()) - 1;
            Record(std::move(before));
            Mark(Refresh::Preview);
            UpdateWaveHighlight();
        };

        if (ImGui::BeginChild("##waveScroll", {0.0F, scrollH}, false,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            if (waves.empty()) {
                ImGui::TextWrapped("当前没有自定义波次。点击「+ 波次」开始编排；"
                                   "不添加时试玩会沿用默认 2 波规则。");
            }
            const auto shorten = [](const std::string& text, std::size_t maxCodepoints) {
                std::string out;
                std::size_t cp = 0;
                for (std::size_t i = 0; i < text.size() && cp < maxCodepoints;) {
                    const unsigned char lead = static_cast<unsigned char>(text[i]);
                    const std::size_t len = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
                    out.append(text, i, std::min(len, text.size() - i));
                    i += len;
                    ++cp;
                }
                if (cp < maxCodepoints && out.size() < text.size()) out += "…";
                return out;
            };
            for (std::size_t wi = 0; wi < waves.size(); ++wi) {
                auto& wave = waves[wi];
                ImGui::PushID(static_cast<int>(wi));
                const ImVec2 colTop = ImGui::GetCursorScreenPos();
                ImGui::BeginGroup();
                ImGui::TextColored(m_selectedWave == static_cast<int>(wi) ? UiTheme::kAccentCyan
                                                                         : UiTheme::kTextMain,
                                   "波次 %d", static_cast<int>(wi) + 1);
                ImGui::SameLine(0.0F, 5.0F);
                if (wave.groups.size() < 128 && TintedButton("+ 组", kPaintGreen, true)) addGroup(wi);
                ImGui::SameLine(0.0F, 3.0F);
                if (TintedButton("触发", kPaintAmber, true)) {
                    m_triggerWave = static_cast<int>(wi);
                    m_openTriggerPopup = true;
                }
                if (wave.groups.empty()) {
                    ImGui::TextDisabled("空波");
                }
                for (std::size_t gi = 0; gi < wave.groups.size(); ++gi) {
                    auto& group = wave.groups[gi];
                    ImGui::PushID(static_cast<int>(gi));
                    const int dragKey = 100000 + static_cast<int>(wi) * 256 + static_cast<int>(gi);
                    const bool selected = (m_selectedWave == static_cast<int>(wi) &&
                                           m_selectedGroup == static_cast<int>(gi));
                    const glm::vec3 spawnColor = group.spawnType == SpawnSourceType::Ground
                        ? glm::vec3{0.17F, 0.74F, 0.91F}
                        : group.spawnType == SpawnSourceType::Air ? glm::vec3{0.71F, 0.36F, 1.0F}
                                                                  : glm::vec3{0.95F, 0.37F, 0.18F};
                    const EnemyTier tier = (group.enemyTemplateId >= 0 &&
                                            group.enemyTemplateId < static_cast<int>(templates.size()))
                        ? templates[static_cast<std::size_t>(group.enemyTemplateId)].tier
                        : EnemyTier::Normal;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    const ImVec2 cardSize{kWaveColumnW - 8.0F, kWaveGroupCardH};
                    ImGui::InvisibleButton("##waveGroup", cardSize);
                    const bool hovered = ImGui::IsItemHovered();
                    if (ImGui::IsItemActivated()) {
                        m_waveDragGroup = dragKey;
                        m_waveDragChanged = false;
                        if (!m_uiBefore) {
                            m_uiBefore = *m_draft;
                            m_uiBeforeOwner = dragKey;
                        }
                    }
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && m_waveDragGroup == dragKey) {
                        const float delta = ImGui::GetIO().MouseDelta.x / kWaveDragPixelsPerSecond;
                        if (std::abs(delta) > 1e-5F) {
                            group.offsetSeconds = std::clamp(group.offsetSeconds + delta, 0.0F, 3600.0F);
                            m_waveDragChanged = true;
                            MarkDirty();
                            Mark(Refresh::Preview);
                        }
                    }
                    if (ImGui::IsItemDeactivated() && m_waveDragGroup == dragKey) FinishWaveDrag();
                    if (ImGui::IsItemClicked()) {
                        m_selectedWave = static_cast<int>(wi);
                        m_selectedGroup = static_cast<int>(gi);
                        UpdateWaveHighlight();
                    }
                    const ImVec2 q{p.x + cardSize.x, p.y + cardSize.y};
                    const ImU32 spawnCol = IM_COL32(static_cast<int>(spawnColor.x * 255.0F),
                                                    static_cast<int>(spawnColor.y * 255.0F),
                                                    static_cast<int>(spawnColor.z * 255.0F), 255);
                    const ImU32 border = tier == EnemyTier::Boss ? IM_COL32(186, 92, 255, 255)
                                       : tier == EnemyTier::Elite ? IM_COL32(242, 184, 74, 255)
                                                                  : IM_COL32(60, 74, 94, 220);
                    draw->AddRectFilled(p, q, selected || hovered ? IM_COL32(38, 50, 66, 250)
                                                                  : IM_COL32(25, 31, 41, 245), 6.0F);
                    draw->AddRectFilled(p, {p.x + 6.0F, q.y}, spawnCol, 6.0F, ImDrawFlags_RoundCornersLeft);
                    draw->AddRect(p, q, selected ? IM_COL32(43, 188, 232, 255) : border, 6.0F, 0,
                                  (tier == EnemyTier::Boss || selected) ? 2.0F : 1.0F);
                    const EnemyTemplate* tpl = (group.enemyTemplateId >= 0 &&
                                                group.enemyTemplateId < static_cast<int>(templates.size()))
                        ? &templates[static_cast<std::size_t>(group.enemyTemplateId)] : nullptr;
                    const EnemyIconKind icon = tpl ? ResolveEnemyIcon(*tpl) : EnemyIconKind::Infantry;
                    const std::string tplName = tpl ? shorten(tpl->name, 4) : std::string("默认怪");
                    draw->AddText(font, fontSize * kCardIconScale, {p.x + 13.0F, p.y + 8.0F},
                                  IM_COL32(226, 240, 250, 255), EnemyIconGlyph(icon));
                    draw->AddText(font, fontSize * kCardTitleScale, {p.x + 34.0F, p.y + 7.0F},
                                  IM_COL32(236, 242, 248, 255), tplName.c_str());
                    char countLabel[32]{};
                    std::snprintf(countLabel, sizeof(countLabel), "×%d", std::max(1, group.count));
                    draw->AddText(font, fontSize * kCardTitleScale, {q.x - 40.0F, p.y + 7.0F},
                                  IM_COL32(242, 153, 56, 255), countLabel);
                    char offsetLabel[48]{};
                    std::snprintf(offsetLabel, sizeof(offsetLabel), "%.1fs · %s", static_cast<double>(group.offsetSeconds),
                                  group.spawnType == SpawnSourceType::Ground ? "地面"
                                  : group.spawnType == SpawnSourceType::Air ? "飞行" : "空降");
                    draw->AddText(font, fontSize * kCardSubScale, {p.x + 13.0F, p.y + 38.0F},
                                  IM_COL32(164, 180, 200, 255), offsetLabel);
                    if (group.isKeyTarget) {
                        draw->AddText(font, fontSize * kCardSubScale, {q.x - 30.0F, p.y + 38.0F},
                                      IM_COL32(242, 184, 74, 255), "◆");
                    }
                    if (hovered) {
                        if (tpl) {
                            std::string tags;
                            for (const auto& tag : tpl->tags) {
                                if (!tags.empty()) tags += " / ";
                                tags += tag;
                            }
                            ImGui::SetTooltip("%s\nHP %d · 速度 %.2f · 重量 %d · 扣血 %d\n%s%s%s\n"
                                              "组：%.1fs 起 · %d 只 × %.2fs · %s",
                                              tpl->name.c_str(), tpl->maxHp, static_cast<double>(tpl->moveSpeed),
                                              tpl->baseWeight, tpl->goalDamage,
                                              tpl->isFlying ? "[飞行] " : "",
                                              tpl->pitImmune ? "[免疫深坑] " : "",
                                              group.isKeyTarget ? "[关键目标]" : "",
                                              static_cast<double>(group.offsetSeconds), std::max(1, group.count),
                                              static_cast<double>(group.intervalSeconds),
                                              tags.empty() ? "无标签" : tags.c_str());
                        } else {
                            ImGui::SetTooltip("默认怪物模板（未定义 enemyTemplates 时使用内置 4 套）");
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndGroup();
                const ImVec2 colMin = ImGui::GetItemRectMin();
                const ImVec2 colMax = ImGui::GetItemRectMax();
                ImGui::PopID();
                if (wi + 1 < waves.size()) {
                    ImGui::SameLine(0.0F, kPanelGap);
                    const ImVec2 before = ImGui::GetCursorScreenPos();
                    ImGui::SetCursorScreenPos({before.x, (colMin.y + colMax.y) * 0.5F - kWaveDiamondSize * 0.5F});
                    ImGui::PushID(9000 + static_cast<int>(wi));
                    const ImVec2 dp = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("##waveTriggerDiamond", {kWaveDiamondSize, kWaveDiamondSize});
                    const bool dh = ImGui::IsItemHovered();
                    const ImVec2 c{dp.x + kWaveDiamondSize * 0.5F, dp.y + kWaveDiamondSize * 0.5F};
                    const float r = kWaveDiamondSize * 0.5F - 1.0F;
                    const ImU32 dcol = dh ? IM_COL32(252, 194, 88, 255) : IM_COL32(242, 153, 56, 245);
                    draw->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, dcol);
                    draw->AddQuad({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y},
                                  IM_COL32(22, 27, 36, 255), 1.5F);
                    draw->AddText(font, fontSize * 0.88F, {c.x - fontSize * 0.28F, c.y - fontSize * 0.48F},
                                  IM_COL32(22, 27, 36, 255), "◆");
                    if (dh) {
                        const auto& trig = waves[wi + 1].trigger;
                        ImGui::SetTooltip("触发判定点：%s\n延迟 %.3fs · 保底 %.3fs", TriggerSummary(trig).c_str(),
                                          static_cast<double>(trig.delaySeconds), static_cast<double>(trig.maxWaitSeconds));
                    }
                    if (ImGui::IsItemClicked()) {
                        m_triggerWave = static_cast<int>(wi) + 1;
                        m_openTriggerPopup = true;
                    }
                    ImGui::PopID();
                }
                ImGui::SameLine(0.0F, kPanelGap);
                const ImVec2 resetPos = ImGui::GetCursorScreenPos();
                ImGui::SetCursorScreenPos({resetPos.x, colTop.y});
            }
            if (!waves.empty()) {
                ImGui::SameLine(0.0F, kPanelGap);
                if (waves.size() < 64 && TintedButton("+ 波次", kPaintGreen, false, {90.0F, 30.0F})) {
                    auto before = *m_draft;
                    Wave wave;
                    wave.name = "第 " + std::to_string(waves.size() + 1) + " 波";
                    wave.trigger.type = WaveTriggerType::PreviousWaveCleared;
                    WaveSpawnGroup group;
                    group.intervalSeconds = 1.2F;
                    if (cfg.groundSpawns.empty() && !cfg.airSpawns.empty()) group.spawnType = SpawnSourceType::Air;
                    wave.groups.push_back(group);
                    waves.push_back(std::move(wave));
                    m_selectedWave = static_cast<int>(waves.size()) - 1;
                    m_selectedGroup = 0;
                    Record(std::move(before));
                    Mark(Refresh::Preview);
                }
            }
        }
        ImGui::EndChild();

        // Compact selected-group editor directly under the track.
        if (WaveSpawnGroup* group = SelectedWaveGroup()) {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{6.0F, 4.0F});
            if (ImGui::BeginChild("##waveGroupEditor", {0.0F, editorH}, false,
                                  ImGuiWindowFlags_HorizontalScrollbar)) {
                ImGui::PushID(m_selectedWave * 256 + m_selectedGroup);
                auto* groupDraw = ImGui::GetWindowDrawList();
                ImDrawListSplitter layers;
                layers.Split(groupDraw, 2);
                layers.SetCurrentChannel(groupDraw, 1);
                const auto beginCapsule = [] {
                    ImGui::BeginGroup();
                    ImGui::Indent(15.0F);
                    ImGui::Dummy({0.0F, 1.0F});
                };
                const auto endCapsule = [&](glm::vec3 color) {
                    ImGui::Unindent(15.0F);
                    ImGui::EndGroup();
                    const ImVec2 p = ImGui::GetItemRectMin(), q = ImGui::GetItemRectMax();
                    layers.SetCurrentChannel(groupDraw, 0);
                    groupDraw->AddRectFilled({p.x, p.y + 1.0F}, {q.x + 10.0F, q.y + 1.0F},
                                             PaintColor(color, 0.115F), 7.0F);
                    groupDraw->AddRectFilled({p.x + 4.0F, p.y + 4.0F}, {p.x + 7.0F, q.y - 2.0F},
                                             PaintColor(color, 0.78F), 2.0F);
                    layers.SetCurrentChannel(groupDraw, 1);
                };
                ImGui::TextColored(UiTheme::kAccentCyan, "波 %d · 组 %d", m_selectedWave + 1, m_selectedGroup + 1);
                ImGui::SameLine();
                if (TintedButton("激活 / 卸载 / 路点", kPaintCyan, true)) ImGui::OpenPopup("##details");
                ImGui::SetNextWindowSizeConstraints({480, 0}, {660, ImGui::GetIO().DisplaySize.y * 0.78F});
                if (ImGui::BeginPopup("##details")) {
                    DrawGroupDetails(*group);
                    ImGui::EndPopup();
                }
                ImGui::SameLine();
                ImGui::TextDisabled("拖动色块改相对时间 · 0.5s 吸附");
                beginCapsule();
                LeadingLabel("相对时间", 94.0F);
                EditNumber("##offset", group->offsetSeconds, 0.0F, 3600.0F);
                ImGui::SameLine();
                LeadingLabel("数量", 72.0F);
                EditNumber("##count", group->count, 1, 200);
                ImGui::SameLine();
                LeadingLabel("间隔", 86.0F);
                EditNumber("##interval", group->intervalSeconds, 0.05F, 120.0F);
                endCapsule(kPaintCyan);
                beginCapsule();
                int spawnType = static_cast<int>(group->spawnType);
                LeadingLabel("来源", 104.0F);
                if (ImGui::Combo("##source", &spawnType, "地面\0飞行\0空降\0")) {
                    auto before = *m_draft;
                    m_pick = Pick::None;
                    group->spawnType = static_cast<SpawnSourceType>(spawnType);
                    group->spawnIndex = 0;
                    if (group->spawnType == SpawnSourceType::Airdrop &&
                        (!m_draft->grid.Contains(group->dropCell) ||
                         !CanAirdrop(m_draft->grid.At(group->dropCell).kind))) {
                        group->dropCell = cfg.entryCell;
                    }
                    Record(std::move(before));
                    MarkDirty();
                    Mark(Refresh::Preview);
                }
                ImGui::SameLine();
                const auto& spawnList = group->spawnType == SpawnSourceType::Air ? cfg.airSpawns
                                                                                 : cfg.groundSpawns;
                if (group->spawnType != SpawnSourceType::Airdrop) {
                    char cur[48]{};
                    if (spawnList.empty()) {
                        std::snprintf(cur, sizeof(cur), "无可用出怪口");
                    } else {
                        const int si = std::clamp(group->spawnIndex, 0, static_cast<int>(spawnList.size()) - 1);
                        const auto c = spawnList[static_cast<std::size_t>(si)];
                        std::snprintf(cur, sizeof(cur), "#%d (%d,%d)", si, c.x, c.z);
                    }
                    LeadingLabel("出怪口", std::max(116.0F, ImGui::CalcTextSize(cur).x + ImGui::GetFrameHeight() + 10.0F));
                    if (ImGui::BeginCombo("##spawn", cur)) {
                        for (int si = 0; si < std::min(128, static_cast<int>(spawnList.size())); ++si) {
                            char item[48]{};
                            std::snprintf(item, sizeof(item), "#%d (%d,%d)", si,
                                          spawnList[static_cast<std::size_t>(si)].x,
                                          spawnList[static_cast<std::size_t>(si)].z);
                            if (ImGui::Selectable(item, si == group->spawnIndex)) {
                                auto before = *m_draft;
                                group->spawnIndex = si;
                                Record(std::move(before));
                                MarkDirty();
                                Mark(Refresh::Preview);
                            }
                        }
                        ImGui::EndCombo();
                    }
                } else {
                    ImGui::Text("落点 (%d,%d)", group->dropCell.x, group->dropCell.z);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(m_pick == Pick::Airdrop ? "点选中…" : "在地图选点")) {
                        StartPick(Pick::Airdrop, m_selectedWave, m_selectedGroup);
                    }
                }
                ImGui::SameLine();
                bool keyTarget = group->isKeyTarget;
                LeadingLabel("关键目标", 0.0F);
                if (ImGui::Checkbox("##keyTarget", &keyTarget)) {
                    auto before = *m_draft;
                    group->isKeyTarget = keyTarget;
                    Record(std::move(before));
                    MarkDirty();
                    Mark(Refresh::Preview);
                }
                endCapsule(kPaintAmber);
                beginCapsule();
                if (TintedButton("选择怪物", kPaintViolet)) {
                    m_openMonsterPicker = true;
                }
                ImGui::SameLine();
                int pathMode = static_cast<int>(group->pathMode);
                LeadingLabel("寻路", 106.0F);
                if (ImGui::Combo("##pathMode", &pathMode, "流场\0路径点\0")) {
                    auto before = *m_draft;
                    group->pathMode = static_cast<SpawnPathMode>(pathMode);
                    if (group->pathMode != SpawnPathMode::Waypoints) m_pick = Pick::None;
                    Record(std::move(before));
                    MarkDirty();
                    UpdateWaveHighlight();
                    Mark(Refresh::Preview);
                }
                ImGui::SameLine();
                if (TintedButton(m_pick == Pick::Waypoint ? "点选路径点中" : "在地图点选路径点", kPaintGreen)) {
                    StartPick(Pick::Waypoint, m_selectedWave, m_selectedGroup);
                }
                ImGui::SameLine();
                if (waves[static_cast<std::size_t>(m_selectedWave)].groups.size() < 128 && TintedButton("复制组", kPaintSteel)) {
                    auto before = *m_draft;
                    WaveSpawnGroup copy = *group;
                    copy.offsetSeconds = std::min(3600.0F, copy.offsetSeconds + 0.5F);
                    auto& groups = cfg.waves[static_cast<std::size_t>(m_selectedWave)].groups;
                    groups.insert(groups.begin() + m_selectedGroup + 1, std::move(copy));
                    ++m_selectedGroup;
                    Record(std::move(before));
                    MarkDirty();
                    Mark(Refresh::Preview);
                    UpdateWaveHighlight();
                }
                ImGui::SameLine();
                if (TintedButton("删除组", kPaintRed)) {
                    auto before = *m_draft;
                    auto& groups = cfg.waves[static_cast<std::size_t>(m_selectedWave)].groups;
                    m_pick = Pick::None;
                    groups.erase(groups.begin() + m_selectedGroup);
                    EnsureWaveSelection();
                    Record(std::move(before));
                    MarkDirty();
                    Mark(Refresh::Preview);
                    UpdateWaveHighlight();
                }
                endCapsule(kPaintViolet);
                layers.Merge(groupDraw);
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
    }

    // Popups are opened outside the per-column ID stacks.
    if (m_openTriggerPopup) {
        ImGui::OpenPopup("触发判定点###WaveTriggerPopup");
        m_openTriggerPopup = false;
    }
    if (ImGui::BeginPopup("触发判定点###WaveTriggerPopup")) {
        const int wi = std::clamp(m_triggerWave, 0, std::max(0, static_cast<int>(waves.size()) - 1));
        if (wi < static_cast<int>(waves.size())) DrawTrigger(wi);
        ImGui::EndPopup();
    }
    DrawMonsterPicker();
    ImGui::End();
    ImGui::PopStyleVar();
}

void LevelEditor::DrawMonsterPicker() {
    auto& cfg = m_draft->config;
    const auto& templates = LevelEditorData::Templates(cfg);
    if (m_openMonsterPicker) {
        ImGui::OpenPopup("选择怪物###MonsterPicker");
        m_openMonsterPicker = false;
    }
    ImGui::SetNextWindowSize({720.0F, 560.0F}, ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("选择怪物###MonsterPicker")) return;

    std::vector<std::string> tags;
    for (const auto& tpl : templates) {
        for (const auto& tag : tpl.tags) {
            if (std::find(tags.begin(), tags.end(), tag) == tags.end()) tags.push_back(tag);
        }
    }
    m_monsterTagFilter = std::clamp(m_monsterTagFilter, 0, static_cast<int>(tags.size()));
    ImGui::TextColored(UiTheme::kAccentCyan, "怪物图标卡片");
    ImGui::SameLine();
    ImGui::TextDisabled("按标签筛选，点击卡片直接写入当前出怪组");
    ImGui::SetNextItemWidth(220.0F);
    ImGui::InputTextWithHint("##monsterSearch", "搜索名称/标签…", m_monsterSearch.data(), m_monsterSearch.size());
    ImGui::SameLine();
    if (ImGui::Button("全部")) m_monsterTagFilter = 0;
    for (int i = 0; i < static_cast<int>(tags.size()); ++i) {
        if (i % 6 != 0) ImGui::SameLine();
        ImGui::PushID(6000 + i);
        const bool active = m_monsterTagFilter == i + 1;
        if (active) UiTheme::PushCyanActiveButton();
        if (ImGui::SmallButton(tags[static_cast<std::size_t>(i)].c_str())) m_monsterTagFilter = i + 1;
        if (active) UiTheme::PopAccentButton();
        ImGui::PopID();
    }
    const std::string search = m_monsterSearch.data();
    auto matches = [&](const EnemyTemplate& tpl) {
        bool tagOk = true;
        if (m_monsterTagFilter > 0) {
            const std::string& wanted = tags[static_cast<std::size_t>(m_monsterTagFilter - 1)];
            tagOk = std::find(tpl.tags.begin(), tpl.tags.end(), wanted) != tpl.tags.end();
        }
        if (!tagOk) return false;
        if (search.empty()) return true;
        if (tpl.name.find(search) != std::string::npos) return true;
        return std::any_of(tpl.tags.begin(), tpl.tags.end(),
                           [&](const std::string& tag) { return tag.find(search) != std::string::npos; });
    };
    WaveSpawnGroup* group = SelectedWaveGroup();
    auto* draw = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float cardW = 168.0F;
    const float cardH = 80.0F;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cardW + spacing)));
    int shown = 0;
    if (ImGui::BeginChild("##monsterGrid", {0.0F, 0.0F}, true)) {
        for (int ti = 0; ti < static_cast<int>(templates.size()); ++ti) {
            const auto& tpl = templates[static_cast<std::size_t>(ti)];
            if (!matches(tpl)) continue;
            if (shown % columns != 0) ImGui::SameLine(0.0F, spacing);
            ++shown;
            ImGui::PushID(7000 + ti);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##monsterCard", {cardW, cardH});
            const bool hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked() && group) {
                auto before = *m_draft;
                group->enemyTemplateId = ti;
                Record(std::move(before));
                MarkDirty();
                Mark(Refresh::Preview);
                ImGui::CloseCurrentPopup();
            }
            const ImVec2 q{p.x + cardW, p.y + cardH};
            const ImU32 border = tpl.tier == EnemyTier::Boss ? IM_COL32(186, 92, 255, 255)
                               : tpl.tier == EnemyTier::Elite ? IM_COL32(242, 184, 74, 255)
                                                              : IM_COL32(60, 74, 94, 220);
            draw->AddRectFilled(p, q, hovered ? IM_COL32(38, 50, 66, 250) : IM_COL32(24, 30, 40, 245), 6.0F);
            draw->AddRect(p, q, border, 6.0F, 0, tpl.tier == EnemyTier::Boss ? 2.0F : 1.0F);
            draw->AddText(font, fontSize * 1.15F, {p.x + 10.0F, p.y + 8.0F},
                          IM_COL32(226, 240, 250, 255), EnemyIconGlyph(ResolveEnemyIcon(tpl)));
            draw->AddText(font, fontSize * kCardTitleScale, {p.x + 38.0F, p.y + 7.0F},
                          IM_COL32(236, 242, 248, 255), tpl.name.c_str());
            char stats[64]{};
            std::snprintf(stats, sizeof(stats), "HP %d · %.2f", tpl.maxHp, static_cast<double>(tpl.moveSpeed));
            draw->AddText(font, fontSize * kCardSubScale, {p.x + 10.0F, p.y + 38.0F},
                          IM_COL32(164, 180, 200, 255), stats);
            const char* tierLabel = tpl.tier == EnemyTier::Boss ? "BOSS"
                                  : tpl.tier == EnemyTier::Elite ? "ELITE" : EnemyIconLabel(ResolveEnemyIcon(tpl));
            draw->AddText(font, fontSize * kCardSubScale, {p.x + 10.0F, p.y + 58.0F},
                          tpl.tier == EnemyTier::Boss ? IM_COL32(200, 130, 255, 255)
                          : tpl.tier == EnemyTier::Elite ? IM_COL32(242, 184, 74, 255)
                                                         : IM_COL32(120, 190, 220, 255), tierLabel);
            ImGui::PopID();
        }
        if (shown == 0) ImGui::TextDisabled("没有匹配的怪物模板；可在「关卡设置 → 怪物模板管理」新增");
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

void LevelEditor::DrawBottomBar(float& bottomBarTop) {
    const auto display = ImGui::GetIO().DisplaySize;
    const ImVec2 pos{kUiMargin, display.y - kBottomBarHeight - kUiMargin};
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize({std::max(460.0F, display.x - kUiMargin * 2.0F), kBottomBarHeight},
                             ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{8.0F, 5.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{kCategoryGap, 4.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2{0.5F, 0.5F});
    if (ImGui::Begin("##EditorBottomBar", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoScrollWithMouse)) {
        static constexpr const char* kLabels[]{
            "1 选择", "2 地形", "3 出入口", "4 传送门", "5 摆件", "6 波次轨道", "7 关卡设置"};
        static constexpr glm::vec3 kColors[]{
            {0.78F, 0.89F, 0.92F}, kPaintGreen, kPaintRed, kPaintViolet, kPaintAmber, kPaintCyan, kPaintSteel};
        const float avail = ImGui::GetContentRegionAvail().x;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float buttonW = std::clamp((avail - spacing * 6.0F) / 7.0F, kCategoryMinW, kCategoryMaxW);
        const float buttonH = kBottomBarHeight - 12.0F;
        for (int i = 0; i < 7; ++i) {
            if (i > 0) ImGui::SameLine();
            const bool active = (static_cast<int>(m_category) == i);
            ImGui::PushID(i);
            if (active) UiTheme::PushCyanActiveButton();
            if (ImGui::Button(kLabels[i], {buttonW, buttonH})) {
                SelectCategory(i + 1);
            }
            if (active) UiTheme::PopAccentButton();
            const ImVec2 p = ImGui::GetItemRectMin(), q = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled({p.x + 4.0F, p.y + 5.0F}, {p.x + 8.0F, q.y - 5.0F},
                                                     PaintColor(kColors[i], active ? 1.0F : 0.78F), 2.0F);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("快捷键 %d", i + 1);
            }
            ImGui::PopID();
        }
        bottomBarTop = pos.y;
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void LevelEditor::DrawTerrainCards() {
    const CardRowLayout row = FitCardRow(ImGui::GetContentRegionAvail().x, 7, kTerrainCardW, 150.0F, kCardGap);
    const float cardW = row.cardW;
    const int perRow = row.perRow;
    const float cardH = kTerrainCardH;
    static constexpr const char* kCardLabels[]{
        "可部署地面", "不可部署地面", "可部署高台", "不可部署高台", "围栏", "深坑", "虚空"};
    static const glm::vec3 kColors[]{
        {0.22F, 0.72F, 0.58F}, {0.44F, 0.48F, 0.42F}, {0.25F, 0.63F, 0.86F},
        {0.61F, 0.47F, 0.88F}, {0.88F, 0.68F, 0.26F}, {0.62F, 0.25F, 0.30F},
        {0.13F, 0.15F, 0.20F}};
    auto* draw = ImGui::GetWindowDrawList();
    const float fontSize = ImGui::GetFontSize();
    ImFont* font = ImGui::GetFont();
    for (int i = 0; i < IM_ARRAYSIZE(kTerrainKinds); ++i) {
        if (i > 0 && i % perRow != 0) ImGui::SameLine(0.0F, kCardGap);
        ImGui::PushID(100 + i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##terrainCard", {cardW, cardH});
        const bool hovered = ImGui::IsItemHovered();
        const bool active = (m_toolMode == ToolMode::Paint && m_brush == Brush::Terrain && m_terrain == i);
        if (ImGui::IsItemClicked()) {
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Terrain;
            m_terrain = i;
            m_height = TerrainBrushHeight(kTerrainKinds[i], m_height);
            SyncSelectionView();
        }
        const ImVec2 q{p.x + cardW, p.y + cardH};
        draw->AddRectFilled(p, q, IM_COL32(24, 30, 40, 245), 6.0F);
        draw->AddRectFilled({p.x, p.y}, {p.x + 8.0F, q.y},
                            IM_COL32(static_cast<int>(kColors[i].x * 255.0F),
                                     static_cast<int>(kColors[i].y * 255.0F),
                                     static_cast<int>(kColors[i].z * 255.0F), 255), 6.0F,
                            ImDrawFlags_RoundCornersLeft);
        draw->AddRect(p, q, active ? IM_COL32(43, 188, 232, 255)
                                  : (hovered ? IM_COL32(120, 160, 190, 255) : IM_COL32(60, 74, 94, 220)),
                      6.0F, 0, active ? 2.0F : 1.0F);
        draw->AddText(font, fontSize * kCardTitleScale, {p.x + 16.0F, p.y + 10.0F},
                      active ? IM_COL32(236, 248, 255, 255) : IM_COL32(220, 230, 240, 255),
                      kCardLabels[i]);
        char sub[32]{};
        if (kTerrainKinds[i] == TileKind::Fence) {
            std::snprintf(sub, sizeof(sub), "敌不可达");
        } else {
            std::snprintf(sub, sizeof(sub), "高度 %.2f",
                          static_cast<double>(TerrainBrushHeight(kTerrainKinds[i], m_height)));
        }
        draw->AddText(font, fontSize * kCardSubScale, {p.x + 16.0F, p.y + 40.0F},
                      IM_COL32(164, 180, 200, 255), sub);
        ImGui::PopID();
    }
}

void LevelEditor::DrawMarkerCards() {
    static constexpr const char* kLabels[]{"地面出怪口", "飞行出怪口", "基地终点", "空降落点"};
    static const glm::vec3 kColors[]{{0.95F, 0.28F, 0.36F}, {1.0F, 0.48F, 0.22F},
                                     {0.17F, 0.74F, 0.91F}, {0.95F, 0.60F, 0.16F}};
    const float available = ImGui::GetContentRegionAvail().x;
    const float cardW = std::clamp((available - 3.0F * kCardGap) / 4.0F, 150.0F, kMarkerCardW);
    const float cardH = kMarkerCardH;
    auto* draw = ImGui::GetWindowDrawList();
    const float fontSize = ImGui::GetFontSize();
    ImFont* font = ImGui::GetFont();
    for (int i = 0; i < 4; ++i) {
        if (i > 0) ImGui::SameLine(0.0F, kCardGap);
        ImGui::PushID(200 + i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##markerCard", {cardW, cardH});
        const bool hovered = ImGui::IsItemHovered();
        const bool active = (m_toolMode == ToolMode::Paint && m_brush == Brush::Marker && m_marker == i);
        if (ImGui::IsItemClicked()) {
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Marker;
            m_marker = i;
            if (i == 3) {
                EnsureWaveSelection();
                if (m_draft->config.waves.empty()) {
                    ShowToast("请先在「6 波次轨道」创建波次，再放置空降落点", true, 2.6F);
                }
            }
            SyncSelectionView();
        }
        const ImVec2 q{p.x + cardW, p.y + cardH};
        draw->AddRectFilled(p, q, IM_COL32(24, 30, 40, 245), 6.0F);
        draw->AddCircleFilled({p.x + 24.0F, p.y + cardH * 0.5F}, 12.0F,
                              IM_COL32(static_cast<int>(kColors[i].x * 255.0F),
                                       static_cast<int>(kColors[i].y * 255.0F),
                                       static_cast<int>(kColors[i].z * 255.0F), 255));
        draw->AddRect(p, q, active ? IM_COL32(43, 188, 232, 255)
                                  : (hovered ? IM_COL32(120, 160, 190, 255) : IM_COL32(60, 74, 94, 220)),
                      6.0F, 0, active ? 2.0F : 1.0F);
        draw->AddText(font, fontSize * kCardTitleScale, {p.x + 46.0F, p.y + 12.0F},
                      IM_COL32(236, 242, 248, 255), kLabels[i]);
        draw->AddText(font, fontSize * kCardSubScale, {p.x + 46.0F, p.y + 40.0F},
                      IM_COL32(164, 180, 200, 255),
                      i == 3 ? "需先建波次" : "点击放置");
        ImGui::PopID();
    }
}

void LevelEditor::DrawPortalSlots() {
    auto& portals = m_draft->config.portals;
    int paired = 0;
    for (const auto& p : portals) {
        if (p.id >= 0 && p.id < kMaxPortalPairs) ++paired;
    }
    ImGui::TextColored(UiTheme::kAccentCyan, "配对槽 %d/%d", paired, kMaxPortalPairs);
    ImGui::SameLine(0.0F, 12.0F);
    ImGui::TextDisabled("点击切换当前要放置的配对；重新放置会覆盖");
    const float available = ImGui::GetContentRegionAvail().x;
    const float spacing = kCardGap;
    const float slotW = std::clamp((available - 7.0F * spacing) / 8.0F, 78.0F, kPortalSlotW);
    const float slotH = kPortalSlotH;
    const int perRow = std::clamp(static_cast<int>((available + spacing) / (slotW + spacing)), 2, kMaxPortalPairs);
    auto* draw = ImGui::GetWindowDrawList();
    const float fontSize = ImGui::GetFontSize();
    ImFont* font = ImGui::GetFont();
    for (int i = 0; i < kMaxPortalPairs; ++i) {
        if (i % perRow != 0) ImGui::SameLine(0.0F, spacing);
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
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##portalSlot", {slotW, slotH});
        if (ImGui::IsItemClicked() && !active) {
            m_anchor.reset();
            m_pair = i;
            SyncSelectionView();
        }
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 q{p.x + slotW, p.y + slotH};
        draw->AddRectFilled(p, q, active ? IM_COL32(38, 52, 68, 250) : IM_COL32(24, 30, 40, 245), 6.0F);
        draw->AddRectFilled({p.x, p.y}, {p.x + 8.0F, q.y},
                            IM_COL32(static_cast<int>(color.x * 255.0F),
                                     static_cast<int>(color.y * 255.0F),
                                     static_cast<int>(color.z * 255.0F), 255), 6.0F,
                            ImDrawFlags_RoundCornersLeft);
        draw->AddRect(p, q, active ? IM_COL32(43, 188, 232, 255)
                                  : (hovered ? IM_COL32(120, 160, 190, 255) : IM_COL32(60, 74, 94, 220)),
                      6.0F, 0, active ? 2.0F : 1.0F);
        char label[8]{};
        std::snprintf(label, sizeof(label), "%c", static_cast<char>('A' + i));
        draw->AddText(font, fontSize * kCardTitleScale, {p.x + 16.0F, p.y + 8.0F},
                      IM_COL32(236, 242, 248, 255), label);
        const char* state = pair ? "已配对" : (pending ? "仅A" : "空");
        draw->AddText(font, fontSize * kCardSubScale, {p.x + 16.0F, p.y + 28.0F},
                      pair ? IM_COL32(120, 230, 170, 255) : IM_COL32(164, 180, 200, 255), state);
        if (hovered) {
            ImGui::SetTooltip("第 %d 对（%c）：%s", i + 1, static_cast<char>('A' + i),
                              pair ? "已配对 ✓" : (pending ? "仅入口 A…" : "空"));
        }
        ImGui::PopID();
    }
    ImGui::SetNextItemWidth(120.0F);
    if (ImGui::Combo("门面朝向", &m_facing, kFacingAxisLabels, 4)) SyncSelectionView();
    ImGui::SameLine();
    if (ImGui::Button("旋转 90° (R)")) HandleRotateKey();
    ImGui::SameLine();
    if (ImGui::Button("清空该对")) {
        auto before = *m_draft;
        if (ClearPortal()) {
            Record(std::move(before));
            Mark(Refresh::Full);
        }
    }
    ImGui::SameLine();
    ImGui::TextColored(UiTheme::kAccentCyan, "%s",
                       m_anchor ? "再次点击路格放置出口"
                                : "悬停预览 · 点击放门");
}

void LevelEditor::DrawPropCards() {
    const auto chooseTab = [&](bool decals) {
        FinishStroke();
        m_decalTab = decals;
        m_toolMode = ToolMode::Paint;
        m_brush = Brush::Prop;
        SyncSelectionView();
    };
    if (TintedButton("3D 摆件", m_decalTab ? kPaintSteel : kPaintAmber)) chooseTab(false);
    ImGui::SameLine();
    if (TintedButton("地表贴花", m_decalTab ? kPaintAmber : kPaintSteel)) chooseTab(true);

    static constexpr const char* kLegacyLabels[]{"石柱", "高台涌泉", "大橙巨菇", "发光果冻菇", "成簇菌群", "橡皮擦", "破障石"};
    static constexpr glm::vec3 kLegacyColors[]{
        {0.66F, 0.58F, 0.45F}, {0.15F, 0.66F, 0.95F}, {0.95F, 0.58F, 0.22F},
        {0.24F, 0.92F, 0.88F}, {0.72F, 0.46F, 0.92F}, kPaintRed, kPaintAmber};
    static constexpr glm::vec3 kPropColors[]{
        {0.65F, 0.67F, 0.56F}, {0.40F, 0.59F, 0.55F}, {0.67F, 0.54F, 0.32F},
        {0.81F, 0.34F, 0.19F}, {0.50F, 0.76F, 0.85F}, {0.51F, 0.47F, 0.38F},
        {0.73F, 0.52F, 0.26F}};
    static constexpr glm::vec3 kDecalColors[]{
        {0.71F, 0.50F, 0.16F}, {0.36F, 0.32F, 0.28F}, {0.34F, 0.22F, 0.16F},
        {0.68F, 0.32F, 0.19F}, {0.55F, 0.68F, 0.61F}};
    const int columns = m_decalTab ? IM_ARRAYSIZE(kSurfaceDecalLabels) : 7;
    const int count = m_decalTab ? columns : kFirstScenePropBrush + IM_ARRAYSIZE(kScenePropLabels);
    const float cardW = (ImGui::GetContentRegionAvail().x - static_cast<float>(columns - 1) * kCardGap) /
                        static_cast<float>(columns);
    auto* draw = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    for (int i = 0; i < count; ++i) {
        if (i % columns != 0) ImGui::SameLine(0.0F, kCardGap);
        ImGui::PushID(i);
        const bool legacy = i < kFirstScenePropBrush;
        const auto* label = m_decalTab ? kSurfaceDecalLabels[i]
            : legacy ? kLegacyLabels[i] : kScenePropLabels[i - kFirstScenePropBrush];
        const auto color = m_decalTab ? kDecalColors[i]
            : legacy ? kLegacyColors[i] : kPropColors[i - kFirstScenePropBrush];
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##propCard", {cardW, kPropCardH})) {
            m_toolMode = ToolMode::Paint;
            m_brush = Brush::Prop;
            (m_decalTab ? m_decal : m_prop) = i;
            SyncSelectionView();
        }
        const bool active = m_toolMode == ToolMode::Paint && m_brush == Brush::Prop &&
                            i == (m_decalTab ? m_decal : m_prop);
        const ImVec2 q{p.x + cardW, p.y + kPropCardH};
        const float mid = (p.x + q.x) * 0.5F;
        draw->AddRectFilled(p, q, IM_COL32(24, 30, 40, 245), 6.0F);
        draw->AddRectFilled({mid - 15.0F, p.y + 10.0F}, {mid + 15.0F, p.y + 29.0F}, PaintColor(color), 3.0F);
        if (m_decalTab) {
            const ImU32 ink = IM_COL32(30, 25, 20, 225);
            const float y = p.y + 19.0F;
            if (i == 0) {
                for (float x : {-10.0F, 0.0F, 10.0F}) {
                    draw->AddLine({mid + x - 2.5F, y + 5.0F}, {mid + x + 2.5F, y - 5.0F}, ink, 2.4F);
                }
            } else if (i == 2) {
                draw->AddEllipse({mid, y}, {8.0F, 5.0F}, ink, 0.0F, 0, 2.2F);
            } else if (i == 4) {
                draw->AddTriangleFilled({mid + 9.0F, y}, {mid + 1.0F, y - 5.0F}, {mid + 1.0F, y + 5.0F}, ink);
                draw->AddLine({mid - 8.0F, y}, {mid + 2.0F, y}, ink, 2.0F);
            } else {
                const ImVec2 crack[]{{mid - 10.0F, y + 3.0F}, {mid - 4.0F, y - 2.0F},
                                     {mid + 1.0F, y + 2.0F}, {mid + 9.0F, y - 4.0F}};
                draw->AddPolyline(crack, IM_ARRAYSIZE(crack), ink, 0, i == 1 ? 1.7F : 2.7F);
            }
        }
        const float desiredWidth = ImGui::CalcTextSize(label).x;
        const float textScale = std::min(1.0F, (cardW - 10.0F) / std::max(desiredWidth, 1.0F));
        draw->AddText(font, fontSize * textScale, {mid - desiredWidth * textScale * 0.5F, p.y + 45.0F - fontSize * textScale * 0.20F},
                      IM_COL32(236, 242, 248, 255), label);
        draw->AddRect(p, q, active ? PaintColor(kPaintCyan) :
                      ImGui::IsItemHovered() ? IM_COL32(120, 160, 190, 255) : IM_COL32(60, 74, 94, 220),
                      6.0F, 0, active ? 2.0F : 1.0F);
        ImGui::PopID();
    }

    if (m_decalTab) {
        ImGui::Text("R 转 90° · 当前 %.0f°", m_decalYaw);
        ImGui::SameLine();
        LeadingLabel("笔刷缩放", 112.0F);
        ImGui::SliderFloat("##decalBrushScale", &m_decalScale, 0.25F, 2.5F, "%.2f");
        ImGui::SameLine();
        ImGui::TextDisabled("单选格可微调 · X 删除");
        return;
    }
    if (m_prop == 3 || m_prop == 4) {
        for (int i = 0; i < IM_ARRAYSIZE(kFungiColors); ++i) {
            if (i > 0) ImGui::SameLine(0.0F, 3.0F);
            ImGui::PushID(500 + i);
            const auto c = kFungiColors[i];
            if (ImGui::ColorButton(kFungiColorLabels[i], {c.x, c.y, c.z, 1}, 0, {22, 18})) m_color = i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kFungiColorLabels[i]);
            ImGui::PopID();
        }
        ImGui::SameLine();
        ImGui::Checkbox("随机配色", &m_randomColor);
    }
    if (m_prop == kRockBrush) {
        ImGui::SetNextItemWidth(200);
        ImGui::DragInt("破障石默认生命", &m_rockHp, 1, 1, 9999, "%d", ImGuiSliderFlags_AlwaysClamp);
        return;
    }
    const bool rotatable = m_prop != 1 && m_prop != 5;
    if (rotatable) {
        const float angle = m_prop == 0 ? m_propPillarYaw
                            : m_prop >= kFirstScenePropBrush ? m_scenePropYaw : m_propFungiYaw;
        ImGui::Text("R 转 %d° · 当前 %.0f°", m_prop == 0 ? 90 : 45, angle);
    }
}

void LevelEditor::DrawSettingsSubPanel() {
    auto& cfg = m_draft->config;
    const int columns = 3;
    if (ImGui::BeginTable("##settingsCols", columns,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings |
                              ImGuiTableFlags_PadOuterX)) {
        ImGui::TableNextRow();
        // ---- Left column: level metadata ---------------------------------
        ImGui::TableSetColumnIndex(0);
        ImGui::TextColored(UiTheme::kAccentCyan, "本关元数据");
        if (m_isReadOnly) {
            ImGui::TextColored(UiTheme::kAccentAmber, "内置只读：Ctrl+S 另存为自制关");
        }
        ImGui::TextDisabled("中文标题 · JSON 标识");
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::InputTextWithHint("##metaTitle", "中文标题", m_name.data(), m_name.size())) {
            if (m_name.front() != '\0') {
                cfg.displayName = m_name.data();
                cfg.name = m_name.data();
                MarkDirty();
                Mark(Refresh::Preview);
            }
        }
        ImGui::BeginDisabled(m_isReadOnly);
        ImGui::SetNextItemWidth(-1.0F);
        ImGui::InputTextWithHint("##metaKey", "JSON 标识（只读）", m_filename.data(), m_filename.size(),
                                 ImGuiInputTextFlags_CharsNoBlank);
        ImGui::EndDisabled();
        int initCost = cfg.initialCost;
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::SliderInt("##metaCost", &initCost, 0, 99, "开局费用 %d")) {
            cfg.initialCost = initCost;
            MarkDirty();
            Mark(Refresh::Preview);
        }
        int initHp = cfg.initialBaseHp;
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::SliderInt("##metaHp", &initHp, 1, 100, "基地生命 %d")) {
            cfg.initialBaseHp = initHp;
            MarkDirty();
            Mark(Refresh::Preview);
        }
        ImGui::Checkbox("显示敌人流向", &m_view.showRoutes);

        // ---- Middle column: map size -------------------------------------
        ImGui::TableSetColumnIndex(1);
        ImGui::TextColored(UiTheme::kAccentCyan, "地图尺寸（列 × 行）");
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5F;
        ImGui::SetNextItemWidth(half);
        ImGui::SliderInt("##mapCols", &m_editCols, 6, 32, "%d 列");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(half);
        ImGui::SliderInt("##mapRows", &m_editRows, 6, 24, "%d 行");
        if (ImGui::SmallButton("8×6")) { m_editCols = 8; m_editRows = 6; }
        ImGui::SameLine();
        if (ImGui::SmallButton("16×8")) { m_editCols = 16; m_editRows = 8; }
        ImGui::SameLine();
        if (ImGui::SmallButton("24×16")) { m_editCols = 24; m_editRows = 16; }
        ImGui::SameLine();
        if (ImGui::SmallButton("32×24")) { m_editCols = 32; m_editRows = 24; }
        if (ImGui::Button("应用尺寸（保留重叠区）", {-1.0F, 0.0F})) {
            ResizeMap(m_editCols, m_editRows, false);
        }
        if (ImGui::Button("重建空白图", {-1.0F, 0.0F})) {
            ResizeMap(m_editCols, m_editRows, true);
        }
        if (ImGui::Button("怪物模板管理…", {-1.0F, 0.0F})) ImGui::OpenPopup("怪物模板管理");
        const auto viewport = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowSize({std::min(860.0F, viewport.x * 0.94F), std::min(760.0F, viewport.y * 0.88F)});
        if (ImGui::BeginPopup("怪物模板管理")) {
            TemplateControls();
            ImGui::EndPopup();
        }

        // ---- Right column: default atmosphere ----------------------------
        ImGui::TableSetColumnIndex(2);
        ImGui::TextColored(UiTheme::kAccentCyan, "默认氛围");
        auto& atmosphere = cfg.defaultAtmosphere;
        static constexpr const char* kLabels[]{
            "晴朗高架日景", "霓虹雨夜", "潮汐水坝", "极寒雪原", "黄昏废墟"};
        static constexpr glm::vec3 kSwatches[]{
            {0.57F, 0.79F, 0.92F}, {0.30F, 0.38F, 0.76F}, {0.31F, 0.57F, 0.58F},
            {0.74F, 0.86F, 0.95F}, {0.86F, 0.49F, 0.23F}};
        const float halfWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5F;
        const bool sideBySide = halfWidth > ImGui::CalcTextSize(kLabels[0]).x + 34.0F;
        for (int i = 0; i < IM_ARRAYSIZE(kLabels); ++i) {
            if (sideBySide && i % 2 != 0) ImGui::SameLine();
            const auto preset = static_cast<AtmospherePreset>(i + 1);
            const auto tint = atmosphere.preset == preset ? kSwatches[i] : kSwatches[i] * 0.78F;
            const float width = sideBySide && i < IM_ARRAYSIZE(kLabels) - 1 ? halfWidth : -1.0F;
            if (TintedButton(kLabels[i], tint, false, {width, 0.0F})) {
                auto previous = *m_draft;
                atmosphere = MakeAtmospherePreset(preset);
                Record(std::move(previous));
                Mark(Refresh::Full);
            }
            const auto p = ImGui::GetItemRectMin(), q = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled({p.x + 6.0F, p.y + 5.0F}, {p.x + 18.0F, q.y - 5.0F},
                                                     PaintColor(kSwatches[i]), 2.0F);
        }
        const auto before = atmosphere;
        ImGui::SetNextItemWidth(sideBySide ? halfWidth : -1.0F);
        bool changed = ImGui::SliderFloat("##sunElevation", &atmosphere.sunElevation, -5.0F, 85.0F,
                                          "太阳仰角 %.1f°");
        bool active = ImGui::IsItemActive();
        if (sideBySide) ImGui::SameLine();
        ImGui::SetNextItemWidth(sideBySide ? halfWidth : -1.0F);
        changed |= ImGui::SliderFloat("##sunAzimuth", &atmosphere.sunAzimuth, 0.0F, 360.0F,
                                      "太阳方位 %.0f°");
        active |= ImGui::IsItemActive();
        float fog = atmosphere.fogDensity;
        const bool showWater = atmosphere.environment == EnvironmentState::Tide;
        ImGui::SetNextItemWidth(sideBySide && showWater ? halfWidth : -1.0F);
        if (ImGui::SliderFloat("##fogDensity", &fog, 0.0F, 1.5F, "雾密度 %.2f")) {
            atmosphere.fogDensity = fog;
            atmosphere.overrideFogDensity = true;
            changed = true;
        }
        active |= ImGui::IsItemActive();
        if (showWater) {
            float water = atmosphere.tideLevel.value_or(Environment::kHighWater);
            if (sideBySide) ImGui::SameLine();
            ImGui::SetNextItemWidth(sideBySide ? halfWidth : -1.0F);
            if (ImGui::SliderFloat("##tideLevel", &water, Environment::kLowWater, 0.80F, "潮汐水位 %.2f")) {
                atmosphere.tideLevel = water;
                changed = true;
            }
            active |= ImGui::IsItemActive();
        }
        int environment = static_cast<int>(atmosphere.environment);
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::Combo("##defaultEnv", &environment, "常态\0涨潮\0黑暗\0低温\0源石风暴\0")) {
            atmosphere.environment = static_cast<EnvironmentState>(environment);
            changed = true;
        }
        changed |= ImGui::Checkbox("默认开启涌泉", &atmosphere.springsEnabled);
        if (changed) {
            if (!m_uiBefore) {
                m_uiBefore = *m_draft;
                m_uiBefore->config.defaultAtmosphere = before;
                m_uiBeforeOwner = 1;
            }
            MarkDirty();
            Mark(Refresh::Preview);
        }
        if (!active && m_uiBefore && m_uiBeforeOwner == 1) {
            Record(std::move(*m_uiBefore));
            m_uiBefore.reset();
            m_uiBeforeOwner = 0;
            Mark(Refresh::Full);
        }
        ImGui::EndTable();
    }
    if (!m_message.empty()) {
        ImGui::TextColored(m_messageError ? UiTheme::kDangerRed : UiTheme::kSuccessGreen, "%s",
                           m_message.c_str());
    }
}

void LevelEditor::DrawSubPanel(float bottomY) {
    const float panelH = SubPanelHeight();
    const float x = kUiMargin + (m_drawerOpen ? m_leftDrawerWidth : 0.0F);
    const float w = SubPanelWidth();
    ImGui::SetNextWindowPos({x, bottomY - panelH}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({w, panelH}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{kSubPanelPadding, kSubPanelPadding - 2.0F});
    const char* title = m_category == Category::Terrain ? "地形笔刷###TerrainPanel"
                      : m_category == Category::Marker ? "出入口 / 空降###MarkerPanel"
                      : m_category == Category::Portal ? "传送门配对###PortalPanel"
                      : m_category == Category::Prop ? "场景摆件###PropPanel"
                                                     : "关卡设置###SettingsPanel";
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (m_category != Category::Settings) flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin(title, nullptr, flags)) {
        if (m_category == Category::Terrain) {
            DrawTerrainCards();
            ImGui::SetNextItemWidth(180.0F);
            const auto kind = kTerrainKinds[std::clamp(m_terrain, 0, IM_ARRAYSIZE(kTerrainKinds) - 1)];
            if (kind != TileKind::Void) {
                const float minH = kind == TileKind::Pit ? MapGrid::kMinPitHeight : 0.0F;
                const float maxH = kind == TileKind::Pit ? -0.01F : 2.40F;
                ImGui::SliderFloat("笔刷高度", &m_height, minH, maxH, "%.2f");
            } else {
                ImGui::TextDisabled("虚空：无高度");
            }
            ImGui::SameLine();
            if (ImGui::Button("-0.25 ([)")) HandleHeightNudge(-1);
            ImGui::SameLine();
            if (ImGui::Button("+0.25 (])")) HandleHeightNudge(1);
            ImGui::SameLine();
            ImGui::TextDisabled("Alt+左键 吸管 · R 旋转 · X 删除");
        } else if (m_category == Category::Marker) {
            DrawMarkerCards();
            ImGui::TextDisabled("地面口 / 飞行口 / 基地：点击格子放置或取消");
        } else if (m_category == Category::Portal) {
            DrawPortalSlots();
        } else if (m_category == Category::Prop) {
            DrawPropCards();
        } else {
            DrawSettingsSubPanel();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void LevelEditor::DrawSelectionCard(float bottomY) {
    if (!m_draft || m_selection.empty() || m_category != Category::Select) return;
    const auto display = ImGui::GetIO().DisplaySize;
    const float x = kUiMargin + (m_drawerOpen ? m_leftDrawerWidth : 0.0F) + kGizmoReserve;
    const float maxH = std::min(kSelectionCardMaxH, display.y * 0.52F);
    const float cardW = std::clamp(display.x * 0.20F, kSelectionCardW, 520.0F);
    ImGui::SetNextWindowPos({x, bottomY}, ImGuiCond_Always, {0.0F, 1.0F});
    ImGui::SetNextWindowSize({cardW, 0.0F}, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints({cardW, 84.0F}, {cardW, maxH});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{10.0F, 8.0F});
    if (ImGui::Begin("##EditorSelectionCard", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string header = m_selection.size() == 1U
            ? ("选中格 (" + std::to_string(m_selection.front().x) + ", " +
               std::to_string(m_selection.front().z) + ")")
            : ("框选 " + std::to_string(m_selection.size()) + " 格 · 批量工具");
        ImGui::TextColored(UiTheme::kAccentCyan, "%s", header.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("清空")) {
            m_selection.clear();
            SyncSelectionView();
            ImGui::End();
            ImGui::PopStyleVar();
            return;
        }
        ImGui::Separator();
        SelectionControls();
    }
    ImGui::End();
    ImGui::PopStyleVar();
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
                SetText(m_modalKey, MakeUniqueCustomKey(m_draft->config.customId + "_mod", levels));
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
                bool created = false;
                if (m_modalSourceMode == 0) {
                    created = NewBlank(m_modalCols, m_modalRows, title, validKey, true);
                } else {
                    auto copy = *m_draft;
                    copy.config.id = LevelId::Custom;
                    copy.config.customId = validKey;
                    copy.config.displayName = title;
                    copy.config.name = title;
                    created = Load(std::move(copy), validKey, false, true);
                }
                if (created) {
                    actions.save = SaveAction::Save;
                    m_modalError.clear();
                    ImGui::CloseCurrentPopup();
                } else {
                    m_modalError = m_message;
                }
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

    m_numberActive = false;
    m_templateActive = false;
    float topBarBottom = 56.0F;
    DrawTopToolbar(actions, topBarBottom);
    if (!m_validationError.empty() || !m_sizeError.empty()) {
        ImGui::SetNextWindowPos({kUiMargin, topBarBottom + 3.0F});
        ImGui::SetNextWindowSize({std::min(850.0F, ImGui::GetIO().DisplaySize.x - 2 * kUiMargin), 0});
        if (ImGui::Begin("##draftError", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
            for (const auto* text : {&m_validationError, &m_sizeError})
                if (!text->empty()) ImGui::TextWrapped("%s", text->c_str());
        }
        ImGui::End();
    }
    DrawLibraryDrawer(levels, hasAutosave, topBarBottom, actions);
    float bottomBarTop = ImGui::GetIO().DisplaySize.y - kBottomBarHeight - kUiMargin;
    DrawBottomBar(bottomBarTop);
    const float subBottom = bottomBarTop - kPanelGap;
    if (m_category == Category::Wave) {
        DrawWaveTrackPanel(subBottom);
    } else if (SubPanelVisible()) {
        DrawSubPanel(subBottom);
    }
    const float cardBottom = subBottom - (SubPanelVisible() ? SubPanelHeight() + kPanelGap : 0.0F);
    DrawSelectionCard(cardBottom);
    if (!m_numberActive) FinishNumber();
    if (!m_templateActive) FinishTemplateEdit();
    DrawModals(levels, actions);

    SyncSelectionView();
    UpdatePathPreview();
    return actions;
}
