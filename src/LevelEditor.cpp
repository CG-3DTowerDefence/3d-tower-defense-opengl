#include "LevelEditor.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {

constexpr TileCoord kNoCell{-1, -1};
constexpr glm::vec3 kFungiColors[]{
    {0.24F, 0.92F, 1.0F}, {1.0F, 0.22F, 0.72F}, {0.64F, 0.36F, 1.0F},
    {1.0F, 0.78F, 0.22F}, {0.24F, 1.0F, 0.56F}, {1.0F, 0.42F, 0.36F},
    {0.29F, 0.66F, 1.0F}};
constexpr const char* kFungiColorLabels[]{"青蓝", "品红", "紫罗兰", "琥珀", "薄荷绿", "珊瑚橙", "冰海蓝"};

template <std::size_t N>
void SetText(std::array<char, N>& target, std::string_view value) {
    const auto length = std::min(N - 1, value.size());
    std::copy_n(value.begin(), length, target.begin());
    target[length] = '\0';
}

} // namespace

void LevelEditor::Open(const Game& game, std::string_view key) {
    Load({game.Level(), game.Grid()}, key);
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
    m_lastCell.reset();
    m_view = {};
    m_refresh = Refresh::None;
}

void LevelEditor::Load(LevelData level, std::string_view key) {
    if (level.config.id != LevelId::Custom) {
        level.config.id = LevelId::Custom;
        level.config.customId = "custom";
    }
    m_draft = std::move(level);
    m_selectedKey = key;
    SetFilename(m_draft->config.customId);
    SetText(m_name, m_draft->config.name);
    m_undo.clear();
    m_redo.clear();
    m_strokeBefore.reset();
    m_uiBefore.reset();
    m_lastCell.reset();
    m_anchor.reset();
    m_view.portalAnchor.reset();
    m_view.hover.reset();
    m_view.painting = false;
    m_pointerDown = false;
    m_strokeAllowed = false;
    m_message.clear();
    Mark(Refresh::Full);
    RefreshPreview();
    Mark(Refresh::Full);
}

void LevelEditor::NewBlank() {
    FinishStroke();
    auto previous = *m_draft;
    LevelData flat{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    flat.config.id = LevelId::Custom;
    flat.config.customId = "custom";
    flat.config.name = "空白平地";
    for (int z = 0; z < flat.grid.CellsZ(); ++z) {
        for (int x = 0; x < flat.grid.CellsX(); ++x) {
            flat.grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    flat.grid.SetTile(flat.config.entryCell, {TileKind::Start, 0.0F});
    flat.grid.SetTile(flat.config.goalCell, {TileKind::Goal, 0.0F});
    m_draft = std::move(flat);
    SetText(m_name, m_draft->config.name);
    m_anchor.reset();
    m_view.portalAnchor.reset();
    Record(std::move(previous));
    Mark(Refresh::Full);
}

void LevelEditor::SetFilename(std::string_view name) {
    SetText(m_filename, name);
}

void LevelEditor::SetMessage(std::string message, bool error) {
    m_message = std::move(message);
    m_messageError = error;
}

void LevelEditor::AddSnapshot(std::deque<LevelData>& history, LevelData level) {
    constexpr std::size_t kMaxSteps = 20;
    if (history.size() == kMaxSteps) history.pop_front();
    history.push_back(std::move(level));
}

void LevelEditor::Record(LevelData level) {
    AddSnapshot(m_undo, std::move(level));
    m_redo.clear();
}

void LevelEditor::Undo() {
    if (!Active()) return;
    FinishStroke();
    if (m_anchor) {
        m_anchor.reset();
        m_view.portalAnchor.reset();
        return;
    }
    if (m_undo.empty()) return;
    AddSnapshot(m_redo, std::move(*m_draft));
    *m_draft = std::move(m_undo.back());
    m_undo.pop_back();
    SetText(m_name, m_draft->config.name);
    Mark(Refresh::Full);
}

void LevelEditor::Redo() {
    if (!Active()) return;
    FinishStroke();
    if (m_redo.empty()) return;
    m_anchor.reset();
    m_view.portalAnchor.reset();
    AddSnapshot(m_undo, std::move(*m_draft));
    *m_draft = std::move(m_redo.back());
    m_redo.pop_back();
    SetText(m_name, m_draft->config.name);
    Mark(Refresh::Full);
}

void LevelEditor::Mark(Refresh refresh) {
    m_refresh = std::max(m_refresh, refresh);
}

void LevelEditor::UpdateRoute() {
    m_routeSteps.reset();
    auto cell = m_preview.EntryCell();
    const auto goal = m_preview.GoalCell();
    const auto& route = m_preview.Routes();
    if (!route.ReachesGoal(cell)) return;
    const int maxSteps = m_preview.Grid().CellsX() * m_preview.Grid().CellsZ();
    for (int steps = 0; steps < maxSteps; ++steps) {
        if (cell == goal) {
            m_routeSteps = steps;
            return;
        }
        const auto next = route.Next(cell);
        if (!next) return;
        cell = *next;
    }
}

LevelEditor::Refresh LevelEditor::RefreshPreview() {
    const auto refresh = std::exchange(m_refresh, Refresh::None);
    if (refresh != Refresh::None) {
        m_preview.SetLevel(*m_draft);
        m_preview.TogglePause();
        UpdateRoute();
    }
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

void LevelEditor::UpdatePointer(bool down, std::optional<TileCoord> hover) {
    m_view.hover = hover;
    const bool pressed = down && !m_pointerDown;
    m_pointerDown = down;
    if (!down) {
        FinishStroke();
        return;
    }
    if (pressed) m_strokeAllowed = hover.has_value();
    if (!hover) {
        m_lastCell.reset();
        return;
    }
    if (!m_strokeAllowed || m_lastCell == hover || (m_brush == Brush::Portal && !pressed)) return;

    // Rasterize short mouse jumps in grid space so a stroke stays continuous.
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
        Mark(m_brush == Brush::Terrain || m_brush == Brush::Effect ? Refresh::Geometry : Refresh::Preview);
    }
}

bool LevelEditor::Paint(TileCoord cell) {
    switch (m_brush) {
        case Brush::Terrain: return PaintTerrain(cell);
        case Brush::Effect: return PaintEffect(cell);
        case Brush::Prop: return PaintProp(cell);
        case Brush::Portal: return PaintPortal(cell);
    }
    return false;
}

bool LevelEditor::PaintTerrain(TileCoord cell) {
    auto& grid = m_draft->grid;
    auto& cfg = m_draft->config;
    const auto old = grid.At(cell);
    const bool movingEntry = m_terrain == 4;
    const bool movingGoal = m_terrain == 5;
    if ((old.kind == TileKind::Start && !movingEntry) || (old.kind == TileKind::Goal && !movingGoal)) {
        SetMessage("请使用入口或终点笔刷移动该标记", true);
        return false;
    }
    if (m_terrain == 1 || m_terrain == 2 || m_terrain == 3) {
        const bool hasPortal = std::any_of(cfg.portals.begin(), cfg.portals.end(), [&](const PortalPair& p) {
            return p.entryCell == cell || p.exitCell == cell;
        });
        if (hasPortal) {
            SetMessage("请先清除该格的传送门", true);
            return false;
        }
    }
    auto tile = old;
    const auto aboveGround = std::max(0.0F, m_height);
    switch (m_terrain) {
        case 0: tile.kind = TileKind::Path; tile.height = aboveGround; break;
        case 1: tile.kind = TileKind::Build; tile.height = 0.0F; break;
        case 2: tile.kind = TileKind::Build; tile.height = m_height > 0.0F ? m_height : 0.75F; break;
        case 3: tile.kind = TileKind::Pit; tile.height = m_height < 0.0F ? m_height : MapGrid::kPitDepth; break;
        default: {
            auto& endpoint = movingEntry ? cfg.entryCell : cfg.goalCell;
            if (endpoint != cell) {
                auto former = grid.At(endpoint);
                former.kind = TileKind::Path;
                grid.SetTile(endpoint, former);
                endpoint = cell;
            }
            tile.kind = movingEntry ? TileKind::Start : TileKind::Goal;
            tile.height = aboveGround;
            break;
        }
    }
    if (tile.kind != TileKind::Path) tile.boxAllowed = false;
    if (tile.kind == old.kind && tile.height == old.height && tile.boxAllowed == old.boxAllowed) return false;
    if (tile.height <= 0.0F) {
        for (auto& spring : cfg.springCells) if (spring == cell) spring = kNoCell;
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
    }
    if (IsRouteTile(tile.kind) || tile.kind == TileKind::Pit) {
        cfg.pillarCells.erase(std::remove(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell), cfg.pillarCells.end());
    }
    grid.SetTile(cell, tile);
    return true;
}

bool LevelEditor::PaintEffect(TileCoord cell) {
    auto& grid = m_draft->grid;
    auto& seeds = m_draft->config.resonanceSeeds;
    auto tile = grid.At(cell);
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
        const auto before = cfg.pillarCells.size() + fungi.size();
        cfg.pillarCells.erase(std::remove(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell), cfg.pillarCells.end());
        fungi.erase(std::remove_if(fungi.begin(), fungi.end(), [&](const FungiPropSpec& p) { return p.cell == cell; }), fungi.end());
        const bool hadSpring = std::find(cfg.springCells.begin(), cfg.springCells.end(), cell) != cfg.springCells.end();
        for (auto& spring : cfg.springCells) if (spring == cell) spring = kNoCell;
        if (cfg.springCells[0] == kNoCell) std::swap(cfg.springCells[0], cfg.springCells[1]);
        return hadSpring || before != cfg.pillarCells.size() + fungi.size();
    }
    if (m_prop == 0) {
        if (IsRouteTile(tile.kind) || tile.kind == TileKind::Pit) {
            SetMessage("石柱请放在路格和深坑以外", true);
            return false;
        }
        if (std::find(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell) != cfg.pillarCells.end()) return false;
        cfg.pillarCells.push_back(cell);
        return true;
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
    fungi.push_back({kind, cell, {}, kind == FungiKind::StainedGlass ? 1.22F : 0.75F, 0.0F,
                     kind == FungiKind::StainedGlass ? glm::vec3{1.0F, 0.85F, 0.70F} : kFungiColors[color],
                     kind != FungiKind::StainedGlass});
    return true;
}

bool LevelEditor::PaintPortal(TileCoord cell) {
    auto& portals = m_draft->config.portals;
    if (!IsRouteTile(m_draft->grid.At(cell).kind)) {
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
        m_view.portalAnchor = cell;
        m_message.clear();
        return false;
    }
    const auto entry = *m_anchor;
    ClearPortal();
    const glm::vec3 color = m_pair == 0 ? glm::vec3{0.14F, 0.88F, 1.0F} : glm::vec3{0.82F, 0.34F, 1.0F};
    portals.push_back({m_pair, entry.cell, cell, entry.facing, facing, color});
    return true;
}

bool LevelEditor::ClearPortal() {
    m_anchor.reset();
    m_view.portalAnchor.reset();
    auto& portals = m_draft->config.portals;
    const auto before = portals.size();
    portals.erase(std::remove_if(portals.begin(), portals.end(), [&](const PortalPair& p) { return p.id == m_pair; }), portals.end());
    return before != portals.size();
}

void LevelEditor::RotatePortal() {
    if (m_brush == Brush::Portal) m_facing = (m_facing + 1) % 4;
}

void LevelEditor::ModelControls() {
    int brush = static_cast<int>(m_brush);
    if (ImGui::Combo("笔刷分组", &brush, "地形与高度\0功能格\0场景物件\0配对传送门\0")) {
        FinishStroke();
        m_anchor.reset();
        m_view.portalAnchor.reset();
        m_brush = static_cast<Brush>(brush);
    }
    switch (m_brush) {
        case Brush::Terrain: {
            ImGui::Combo("地形", &m_terrain, "路格\0可建地面\0可建高台\0深坑\0入口\0终点\0");
            constexpr float heights[]{0.0F, 0.75F, 0.90F, 1.60F, 2.20F};
            for (const float height : heights) {
                if (height > 0.0F) ImGui::SameLine();
                char label[24]{};
                std::snprintf(label, sizeof(label), "%.2f", static_cast<double>(height));
                if (ImGui::SmallButton(label)) m_height = height;
            }
            ImGui::SliderFloat("高度", &m_height, -0.90F, 2.40F, "%.2f");
            break;
        }
        case Brush::Effect:
            ImGui::Combo("功能", &m_effect, "清除功能\0源石\0治疗\0加速\0共鸣源\0允许放箱\0");
            break;
        case Brush::Prop:
            ImGui::Combo("物件", &m_prop, "石柱\0高台涌泉口\0大橙色果冻巨菇\0彩色发光果冻小蘑菇\0成簇小菌群\0橡皮擦\0");
            if (m_prop == 3 || m_prop == 4) {
                ImGui::Combo("配色", &m_color, kFungiColorLabels, 7);
                for (int i = 0; i < 7; ++i) {
                    if (i > 0) ImGui::SameLine();
                    ImGui::PushID(i);
                    const auto c = kFungiColors[i];
                    if (ImGui::ColorButton(kFungiColorLabels[i], {c.x, c.y, c.z, 1}, 0, {21, 17})) m_color = i;
                    ImGui::PopID();
                }
                ImGui::Checkbox("随机配色", &m_randomColor);
            }
            break;
        case Brush::Portal:
            if (ImGui::Combo("门对", &m_pair, "青蓝 A\0紫金 B\0")) {
                m_anchor.reset();
                m_view.portalAnchor.reset();
            }
            ImGui::Combo("朝向", &m_facing, "北\0东\0南\0西\0");
            if (ImGui::Button("旋转 (G)")) RotatePortal();
            ImGui::SameLine();
            if (ImGui::Button("清空该对")) {
                auto before = *m_draft;
                if (ClearPortal()) {
                    Record(std::move(before));
                    Mark(Refresh::Full);
                }
            }
            ImGui::TextUnformatted(m_anchor ? "再次点击路格，设置出口" : "点击路格，设置入口");
            break;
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
        }
        Mark(Refresh::Preview);
    }
    if (!sunActive && m_uiBefore) {
        Record(std::move(*m_uiBefore));
        m_uiBefore.reset();
        Mark(Refresh::Full);
    }
}

LevelEditor::Actions LevelEditor::DrawPanel(const std::vector<LevelFile>& levels) {
    Actions actions;
    ImGui::SetNextWindowPos({12, 12}, ImGuiCond_FirstUseEver);
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize({350, 0}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({std::min(330.0F, display.x - 12.0F), 60.0F},
                                        {std::max(120.0F, std::min(356.0F, display.x - 12.0F)),
                                         std::max(60.0F, display.y - 24.0F)});
    if (ImGui::Begin("关卡编辑器 (F3)", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (m_routeSteps) ImGui::TextColored({0.38F, 1.0F, 0.51F, 1}, "路径连通（步数：%d）", *m_routeSteps);
        else ImGui::TextColored({1.0F, 0.38F, 0.38F, 1}, "入口无法到达终点，请铺路或连接传送门");
        ImGui::Checkbox("显示流向箭头", &m_view.showRoutes);
        if (m_view.hover) ImGui::Text("格子：%d, %d", m_view.hover->x, m_view.hover->z);
        else ImGui::TextUnformatted("格子：—");

        if (ImGui::BeginCombo("载入关卡", m_draft->config.name.c_str())) {
            for (std::size_t i = 0; i < levels.size(); ++i) {
                ImGui::PushID(levels[i].key.c_str());
                if (ImGui::Selectable(levels[i].label.c_str(), levels[i].key == m_selectedKey)) actions.load = i;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        actions.copyActive = ImGui::Button("从当前关卡复制编辑");
        ImGui::SameLine();
        if (ImGui::Button("新建空白平地")) NewBlank();
        ImGui::Separator();
        ModelControls();
        AtmosphereControls();
        ImGui::Separator();

        ImGui::BeginDisabled(m_undo.empty() && !m_anchor);
        if (ImGui::Button("撤销 (Ctrl+Z)")) Undo();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_redo.empty());
        if (ImGui::Button("重做 (Ctrl+Y)")) Redo();
        ImGui::EndDisabled();
        ImGui::InputText("关卡名称", m_name.data(), m_name.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::InputText("JSON 文件名", m_filename.data(), m_filename.size(), ImGuiInputTextFlags_CharsNoBlank);
        ImGui::BeginDisabled(!Connected());
        if (ImGui::Button("保存 JSON")) actions.save = SaveAction::Save;
        ImGui::SameLine();
        if (ImGui::Button("保存并试玩")) actions.save = SaveAction::SaveAndPlay;
        ImGui::SameLine();
        actions.play = ImGui::Button("试玩 (F3)");
        ImGui::EndDisabled();
        if (m_name.data() != m_draft->config.name && m_name.front() != '\0') {
            m_draft->config.name = m_name.data();
            Mark(Refresh::Preview);
        }
        if (!m_message.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, m_messageError ? ImVec4{1.0F, 0.48F, 0.45F, 1.0F}
                                                              : ImVec4{0.55F, 1.0F, 0.62F, 1.0F});
            ImGui::TextWrapped("%s", m_message.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
    return actions;
}
