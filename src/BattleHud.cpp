#include "BattleHud.h"

#include "UiTheme.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

struct ClassHudMeta {
    const char* name;
    const char* siteBadge;
    const char* summaryLine1;
    const char* summaryLine2;
    ImVec4 accent;
    ImVec4 siteBg;
};

const ClassHudMeta& MetaOf(td::TowerClass cls) {
    static constexpr std::array<ClassHudMeta, 8> kMeta{{
        // Sniper (#01)
        {"狙击", "高台",
         "狙击 · 高台 · 阻挡 0 · 可对空",
         "可切精准 / 扇射 / 贯穿三形态，技能期按当前形态进入超载强袭。",
         {0.17F, 0.74F, 0.91F, 1.0F}, {0.42F, 0.28F, 0.12F, 0.92F}},
        // Caster (#02)
        {"术士", "高台",
         "术士 · 高台 · 阻挡 0 · 法术对空",
         "前方 3×4 射程伴随浮游猫协同法伤，可切集火 / 分散，技能双束齐发。",
         {0.71F, 0.42F, 1.00F, 1.0F}, {0.42F, 0.28F, 0.12F, 0.92F}},
        // Guard (#03)
        {"近卫", "地面",
         "近卫 · 地面 / 围栏 · 阻挡 0→2",
         "蛰伏蓄势不攻击，剑意满 40% 可拔刀解放，前方 3×3 剑气横扫并获 2 阻挡。",
         {0.95F, 0.36F, 0.40F, 1.0F}, {0.13F, 0.30F, 0.38F, 0.92F}},
        // Defender (#04)
        {"重装", "地面",
         "重装 · 地面 / 围栏 · 阻挡 3",
         "高阻挡坚盾并向周边 3×3 蔓延禾田；技能展开护盾并治疗周围 3×3 友方。",
         {0.30F, 0.84F, 0.54F, 1.0F}, {0.13F, 0.30F, 0.38F, 0.92F}},
        // Vanguard (#05)
        {"先锋", "地面",
         "先锋 · 地面 / 围栏 · 阻挡 2",
         "前方 2 格近战；技能唤四匹千骑沿路冲锋，击杀返费并缩减全队再部署冷却。",
         {0.95F, 0.71F, 0.22F, 1.0F}, {0.13F, 0.30F, 0.38F, 0.92F}},
        // Medic (#06)
        {"医疗", "高台",
         "医疗 · 高台 · 阻挡 0 · 治疗友方",
         "后 1 前 2 共 3×4 范围持续治疗友方，技能展开翠幕庇护抵御伤害。",
         {0.20F, 0.88F, 0.72F, 1.0F}, {0.42F, 0.28F, 0.12F, 0.92F}},
        // Supporter (#07)
        {"辅助", "高台",
         "辅助 · 高台 · 阻挡 0 · 可对空",
         "13 格菱形祈愿削弱，可切禁律 / 浮律；技能释放全图凛冬脉冲冻结敌群。",
         {0.41F, 0.66F, 1.00F, 1.0F}, {0.42F, 0.28F, 0.12F, 0.92F}},
        // Specialist (#08)
        {"特种", "全位",
         "特种 · 地面 / 围栏 / 高台 · 地面阻挡 2",
         "可切换推离 / 牵引操控敌军位移坠坑，技能触发周围 3×3 强力位移。",
         {1.00F, 0.51F, 0.28F, 1.0F}, {0.34F, 0.20F, 0.44F, 0.92F}},
    }};
    const std::size_t idx = static_cast<std::size_t>(cls);
    return kMeta[idx < kMeta.size() ? idx : 0];
}

const char* FacingZh(Facing facing) {
    switch (facing) {
        case Facing::North: return "北";
        case Facing::East:  return "东";
        case Facing::South: return "南";
        case Facing::West:  return "西";
    }
    return "北";
}

const char* ModeZh(td::TowerMode mode) {
    switch (mode) {
        case td::TowerMode::Sniper_Precision:     return "精准";
        case td::TowerMode::Sniper_Fan:           return "扇射";
        case td::TowerMode::Sniper_Pierce:        return "贯穿";
        case td::TowerMode::Caster_Focus:         return "集火";
        case td::TowerMode::Caster_Disperse:      return "分散";
        case td::TowerMode::Supporter_Silence:    return "禁律";
        case td::TowerMode::Supporter_Weightless: return "浮律";
        case td::TowerMode::Specialist_Push:      return "推离";
        case td::TowerMode::Specialist_Pull:      return "牵引";
        case td::TowerMode::Default:              break;
    }
    return "默认";
}

const char* SkillZh(td::TowerClass cls, td::TowerMode mode) {
    switch (cls) {
        case td::TowerClass::Sniper:
            if (mode == td::TowerMode::Sniper_Fan) return "扇射超载";
            if (mode == td::TowerMode::Sniper_Pierce) return "贯穿超载";
            return "精准超载";
        case td::TowerClass::Caster:     return "双束协鸣";
        case td::TowerClass::Guard:      return "拔刀解放";
        case td::TowerClass::Defender:   return "禾田护盾";
        case td::TowerClass::Vanguard:   return "铁骑冲锋";
        case td::TowerClass::Medic:      return "翠幕庇护";
        case td::TowerClass::Supporter:  return "凛冬脉冲";
        case td::TowerClass::Specialist:
            return mode == td::TowerMode::Specialist_Pull ? "强力牵引" : "强力推离";
        case td::TowerClass::Count:      break;
    }
    return "技能";
}

ImU32 ToU32(const ImVec4& c, float alphaScale = 1.0F) {
    return ImGui::ColorConvertFloat4ToU32({c.x, c.y, c.z, c.w * alphaScale});
}

// 硬表面矢量职业徽标（零外部贴图、零额外 FBO）
void DrawClassEmblem(ImDrawList* dl, td::TowerClass cls, ImVec2 center, float r, ImU32 col, ImU32 dimCol) {
    const float stroke = std::max(1.5F, r * 0.14F);
    const auto pt = [&](float nx, float ny) {
        return ImVec2{center.x + nx * r, center.y + ny * r};
    };
    switch (cls) {
        case td::TowerClass::Vanguard: {
            // 双锋长矛尖 + 突击横杠
            const ImVec2 spear[4]{pt(0.0F, -0.95F), pt(0.58F, 0.25F), pt(0.0F, -0.08F), pt(-0.58F, 0.25F)};
            dl->AddQuadFilled(spear[0], spear[1], spear[2], spear[3], col);
            dl->AddLine(pt(-0.62F, 0.62F), pt(0.0F, 0.28F), dimCol, stroke);
            dl->AddLine(pt(0.62F, 0.62F), pt(0.0F, 0.28F), dimCol, stroke);
            dl->AddLine(pt(0.0F, -0.10F), pt(0.0F, 0.90F), col, stroke);
            break;
        }
        case td::TowerClass::Guard: {
            // 斜切太刀刃 + 护手 + 斩光弧
            dl->AddLine(pt(-0.72F, 0.72F), pt(0.78F, -0.78F), col, stroke * 1.35F);
            dl->AddTriangleFilled(pt(0.84F, -0.84F), pt(0.44F, -0.74F), pt(0.74F, -0.44F), col);
            dl->AddLine(pt(-0.46F, 0.12F), pt(-0.12F, 0.46F), col, stroke * 1.15F);
            dl->AddLine(pt(-0.82F, -0.25F), pt(-0.22F, -0.78F), dimCol, stroke);
            dl->AddLine(pt(0.22F, 0.78F), pt(0.82F, 0.25F), dimCol, stroke);
            break;
        }
        case td::TowerClass::Defender: {
            // 六边形塔盾 + 中央脊线
            const ImVec2 shield[6]{
                pt(0.0F, -0.92F), pt(0.78F, -0.52F), pt(0.70F, 0.26F),
                pt(0.0F, 0.94F),  pt(-0.70F, 0.26F), pt(-0.78F, -0.52F)
            };
            dl->AddConvexPolyFilled(shield, 6, dimCol);
            dl->AddPolyline(shield, 6, col, ImDrawFlags_Closed, stroke * 1.15F);
            dl->AddLine(pt(0.0F, -0.68F), pt(0.0F, 0.68F), col, stroke);
            dl->AddLine(pt(-0.42F, -0.14F), pt(0.42F, -0.14F), col, stroke);
            break;
        }
        case td::TowerClass::Sniper: {
            // 战术准星：外环 + 四向刻线 + 菱心
            dl->AddCircle(center, r * 0.68F, col, 24, stroke);
            dl->AddLine(pt(0.0F, -0.98F), pt(0.0F, -0.42F), col, stroke);
            dl->AddLine(pt(0.0F, 0.42F), pt(0.0F, 0.98F), col, stroke);
            dl->AddLine(pt(-0.98F, 0.0F), pt(-0.42F, 0.0F), col, stroke);
            dl->AddLine(pt(0.42F, 0.0F), pt(0.98F, 0.0F), col, stroke);
            const ImVec2 core[4]{pt(0.0F, -0.24F), pt(0.24F, 0.0F), pt(0.0F, 0.24F), pt(-0.24F, 0.0F)};
            dl->AddConvexPolyFilled(core, 4, col);
            break;
        }
        case td::TowerClass::Caster: {
            // 浮游星盘环 + 四芒星核 + 轨道点
            dl->AddCircle(center, r * 0.78F, dimCol, 24, stroke);
            const ImVec2 star[8]{
                pt(0.0F, -0.84F), pt(0.18F, -0.18F), pt(0.84F, 0.0F),  pt(0.18F, 0.18F),
                pt(0.0F, 0.84F),  pt(-0.18F, 0.18F), pt(-0.84F, 0.0F), pt(-0.18F, -0.18F)
            };
            dl->AddPolyline(star, 8, col, ImDrawFlags_Closed, stroke);
            dl->AddCircleFilled(center, r * 0.20F, col, 12);
            dl->AddCircleFilled(pt(0.62F, -0.56F), r * 0.16F, col, 10);
            break;
        }
        case td::TowerClass::Medic: {
            // 切角八边框 + 粗医疗十字
            const float a = 0.26F;
            const float b = 0.74F;
            dl->AddRectFilled(pt(-a, -b), pt(a, b), col, 1.5F);
            dl->AddRectFilled(pt(-b, -a), pt(b, a), col, 1.5F);
            const ImVec2 oct[8]{
                pt(-0.46F, -0.92F), pt(0.46F, -0.92F), pt(0.92F, -0.46F), pt(0.92F, 0.46F),
                pt(0.46F, 0.92F),   pt(-0.46F, 0.92F), pt(-0.92F, 0.46F), pt(-0.92F, -0.46F)
            };
            dl->AddPolyline(oct, 8, dimCol, ImDrawFlags_Closed, stroke * 0.9F);
            break;
        }
        case td::TowerClass::Supporter: {
            // 六瓣冰晶祈愿星
            for (int k = 0; k < 3; ++k) {
                const float angle = static_cast<float>(k) * 1.04719755F;
                const float c = std::cos(angle);
                const float s = std::sin(angle);
                dl->AddLine(pt(-c * 0.88F, -s * 0.88F), pt(c * 0.88F, s * 0.88F), col, stroke);
            }
            const ImVec2 hex[6]{
                pt(0.0F, -0.52F), pt(0.45F, -0.26F), pt(0.45F, 0.26F),
                pt(0.0F, 0.52F),  pt(-0.45F, 0.26F), pt(-0.45F, -0.26F)
            };
            dl->AddConvexPolyFilled(hex, 6, dimCol);
            dl->AddPolyline(hex, 6, col, ImDrawFlags_Closed, stroke);
            break;
        }
        case td::TowerClass::Specialist: {
            // 双向推拉箭头 + 折扇骨
            dl->AddLine(pt(-0.84F, 0.0F), pt(0.84F, 0.0F), dimCol, stroke);
            const ImVec2 leftArr[3]{pt(-0.94F, 0.0F), pt(-0.36F, -0.46F), pt(-0.36F, 0.46F)};
            const ImVec2 rightArr[3]{pt(0.94F, 0.0F), pt(0.36F, -0.46F), pt(0.36F, 0.46F)};
            dl->AddTriangleFilled(leftArr[0], leftArr[1], leftArr[2], col);
            dl->AddTriangleFilled(rightArr[0], rightArr[1], rightArr[2], col);
            dl->AddLine(pt(0.0F, -0.68F), pt(0.0F, 0.68F), col, stroke * 1.1F);
            break;
        }
        case td::TowerClass::Count:
            break;
    }
}

void DrawUtilityEmblem(ImDrawList* dl, bool isBox, ImVec2 center, float r, ImU32 col, ImU32 dimCol) {
    const float stroke = std::max(1.5F, r * 0.14F);
    const auto pt = [&](float nx, float ny) {
        return ImVec2{center.x + nx * r, center.y + ny * r};
    };
    if (isBox) {
        dl->AddRectFilled(pt(-0.74F, -0.68F), pt(0.74F, 0.68F), dimCol, 2.0F);
        dl->AddRect(pt(-0.74F, -0.68F), pt(0.74F, 0.68F), col, 2.0F, 0, stroke);
        dl->AddLine(pt(-0.72F, -0.66F), pt(0.72F, 0.66F), col, stroke);
        dl->AddLine(pt(0.72F, -0.66F), pt(-0.72F, 0.66F), col, stroke);
    } else {
        for (int i = -1; i <= 1; ++i) {
            const float y = static_cast<float>(i) * 0.46F;
            dl->AddRectFilled(pt(-0.78F, y - 0.14F), pt(0.78F, y + 0.14F), col, 1.5F);
        }
        dl->AddRect(pt(-0.84F, -0.70F), pt(0.84F, 0.70F), dimCol, 2.0F, 0, stroke * 0.85F);
    }
}

void DrawTooltipCard(const ClassHudMeta& meta, ImVec2 anchorCenter, float anchorTopY,
                     float screenW, float s) {
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float fontSize1 = std::clamp(14.5F * s, 13.0F, 20.5F);
    const float fontSize2 = std::clamp(13.0F * s, 12.0F, 18.0F);
    const float maxWrapW = std::clamp(340.0F * s, 260.0F, 480.0F);
    const ImVec2 sz1 = font->CalcTextSizeA(fontSize1, maxWrapW, maxWrapW, meta.summaryLine1);
    const ImVec2 sz2 = font->CalcTextSizeA(fontSize2, maxWrapW, maxWrapW, meta.summaryLine2);
    const float padX = 12.0F * s;
    const float padY = 8.0F * s;
    const float lineGap = 4.0F * s;
    const float boxW = std::max(sz1.x, sz2.x) + padX * 2.0F;
    const float boxH = sz1.y + lineGap + sz2.y + padY * 2.0F;

    float x0 = anchorCenter.x - boxW * 0.5F;
    x0 = std::clamp(x0, 10.0F, std::max(10.0F, screenW - boxW - 10.0F));
    const float y0 = std::max(10.0F, anchorTopY - boxH - 10.0F * s);
    const ImVec2 p0{x0, y0};
    const ImVec2 p1{x0 + boxW, y0 + boxH};

    fg->AddRectFilled(p0, p1, IM_COL32(16, 21, 29, 246), 6.0F);
    fg->AddRectFilled(p0, {p1.x, p0.y + 2.5F * s}, ToU32(meta.accent), 6.0F, ImDrawFlags_RoundCornersTop);
    fg->AddRect(p0, p1, ToU32(meta.accent, 0.78F), 6.0F, 0, 1.2F);
    fg->AddText(font, fontSize1, {x0 + padX, y0 + padY}, ToU32(meta.accent),
                meta.summaryLine1, nullptr, maxWrapW);
    fg->AddText(font, fontSize2, {x0 + padX, y0 + padY + sz1.y + lineGap}, ToU32(UiTheme::kTextMain),
                meta.summaryLine2, nullptr, maxWrapW);
}

std::string PhaseHintZh(const Game& game, const Deployment& deployment) {
    if (deployment.Stage() == DeploymentStage::ChoosingDirection) {
        return "拖拽或点击选向落塔  ·  [右键 / Esc] 取消";
    }
    if (deployment.Stage() == DeploymentStage::HoverGhost) {
        return "点击合法高亮格部署  ·  [右键 / Esc] 取消";
    }
    if (game.GetPhase() == Game::Phase::Build) {
        return "准备阶段  ·  [Space / Enter] 开波  ·  [T] 倍速  ·  [R] 重开";
    }
    if (game.GetPhase() == Game::Phase::Victory) {
        return "战斗胜利  ·  [R] 重新开始";
    }
    if (game.GetPhase() == Game::Phase::Defeat) {
        return "防线失守  ·  [R] 重新开始";
    }
    if (game.GetPhase() == Game::Phase::Intermission) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s休整 %ds  ·  [Enter] 提前开波  ·  [Space] %s",
                      game.IsPaused() ? "已暂停 · " : "",
                      static_cast<int>(std::ceil(game.BuildSeconds())),
                      game.IsPaused() ? "继续" : "暂停");
        return buf;
    }
    if (game.IsPaused()) {
        return "已暂停  ·  [Space] 继续  ·  [R] 重开";
    }
    return game.Speed() == 1 ? "1x 战斗中  ·  [Space] 暂停  ·  [T] 切换 2x  ·  [R] 重开"
                             : "2x 战斗中  ·  [Space] 暂停  ·  [T] 切换 1x  ·  [R] 重开";
}

void DrawInspectedTowerCard(const Game& game, const Game::Tower& tower, float s,
                            bool dragAimLocked, BattleHudActions& actions) {
    const ClassHudMeta& meta = MetaOf(tower.cls);
    const float panelW = std::clamp(316.0F * s, 288.0F, 432.0F);
    ImGui::SetNextWindowPos({14.0F, 52.0F}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({panelW, 0.0F}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.0F * s, 10.0F * s});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 7.0F);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{16.0F / 255.0F, 21.0F / 255.0F, 29.0F / 255.0F, 0.94F});
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{meta.accent.x, meta.accent.y, meta.accent.z, 0.65F});

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (dragAimLocked) {
        flags |= ImGuiWindowFlags_NoInputs;
    }

    if (ImGui::Begin("##BattleInspectCard", nullptr, flags)) {
        if (!dragAimLocked && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            actions.hoveredAny = true;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        dl->AddRectFilled(winPos, {winPos.x + winSize.x, winPos.y + 3.0F * s},
                          ToU32(meta.accent), 7.0F, ImDrawFlags_RoundCornersTop);

        // 标题行：小徽标 + 中文职业名 + 朝向徽章
        const float emblemR = 11.0F * s;
        const ImVec2 cursorStart = ImGui::GetCursorScreenPos();
        DrawClassEmblem(dl, tower.cls, {cursorStart.x + emblemR, cursorStart.y + emblemR + 2.0F},
                        emblemR, ToU32(meta.accent), ToU32(meta.accent, 0.30F));
        ImGui::Dummy({emblemR * 2.0F + 6.0F * s, emblemR * 2.0F + 4.0F});
        ImGui::SameLine();
        ImGui::TextColored(meta.accent, "%s", meta.name);
        ImGui::SameLine();
        ImGui::TextColored(UiTheme::kTextMuted, "[%s]", meta.siteBadge);

        char facingBuf[32];
        std::snprintf(facingBuf, sizeof(facingBuf), "朝向：%s", FacingZh(tower.placement.facing));
        const float facingW = ImGui::CalcTextSize(facingBuf).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 6.0F,
                                 ImGui::GetWindowWidth() - facingW - 14.0F * s));
        ImGui::TextColored(UiTheme::kTextMain, "%s", facingBuf);

        // 形态行
        const td::TowerMode mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
        const td::TowerMode next = td::NextTowerMode(tower.cls, mode);
        if (next != td::TowerMode::Default) {
            ImGui::TextColored(UiTheme::kTextMuted, "形态：");
            ImGui::SameLine(0.0F, 2.0F);
            ImGui::TextColored(UiTheme::kAccentAmber, "%s", ModeZh(mode));
            ImGui::SameLine();
            if (tower.combat.modeSwitchCdSec > 0.0F) {
                ImGui::TextColored(UiTheme::kDangerRed, "(切换冷却 %.1fs)",
                                   static_cast<double>(tower.combat.modeSwitchCdSec));
            } else {
                ImGui::TextColored(UiTheme::kTextMuted, "→ %s", ModeZh(next));
            }
        }

        ImGui::Separator();

        // 生命与阻挡
        const float hpRatio = std::clamp(
            static_cast<float>(tower.health) / static_cast<float>(tower.maxHealth), 0.0F, 1.0F);
        ImGui::Text("生命 %d / %d", tower.health, tower.maxHealth);
        ImGui::SameLine();
        ImGui::TextColored(UiTheme::kAccentCyan, "  阻挡 %d / %d",
                           game.BlockedCount(tower.placement.cell), game.TowerBlockCapacity(tower));
        if (tower.combat.emeraldVeilSec > 0.0F) {
            ImGui::SameLine();
            ImGui::TextColored(UiTheme::kSuccessGreen, "  翠幕");
        }
        const ImVec4 hpColor = hpRatio <= 0.3F ? UiTheme::kDangerRed : UiTheme::kSuccessGreen;
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hpColor);
        ImGui::ProgressBar(hpRatio, {-1.0F, 6.0F * s}, "");
        ImGui::PopStyleColor();

        // 技力 / 剑意条
        const float spRatio = tower.combat.maxSp > 0.0F
            ? std::clamp(tower.combat.sp / tower.combat.maxSp, 0.0F, 1.0F) : 0.0F;
        const bool skillReady = td::CanActivateSkill(tower.combat);
        const bool skillActive = tower.combat.skillActive || tower.combat.state == td::TowerState::SkillStart;
        if (tower.cls == td::TowerClass::Guard) {
            ImGui::Text("剑意 %d%%", static_cast<int>(spRatio * 100.0F));
            ImGui::SameLine();
            ImGui::TextColored(UiTheme::kTextMuted, "(40%% 可拔刀)");
        } else {
            ImGui::Text("技力 %d / %d",
                        static_cast<int>(tower.combat.sp), static_cast<int>(tower.combat.maxSp));
        }
        ImGui::SameLine();
        ImGui::TextColored(skillActive ? UiTheme::kSuccessGreen
                                       : (skillReady ? UiTheme::kAccentAmber : UiTheme::kTextMuted),
                           "  %s%s", SkillZh(tower.cls, mode),
                           skillActive ? " · 生效中" : (skillReady ? " · 就绪" : ""));

        const ImVec2 spBarMin = ImGui::GetCursorScreenPos();
        const float spBarW = ImGui::GetContentRegionAvail().x;
        const float spBarH = 7.0F * s;
        dl->AddRectFilled(spBarMin, {spBarMin.x + spBarW, spBarMin.y + spBarH},
                          IM_COL32(36, 48, 66, 255), 3.0F);
        dl->AddRectFilled(spBarMin, {spBarMin.x + spBarW * spRatio, spBarMin.y + spBarH},
                          ToU32(skillActive ? UiTheme::kSuccessGreen : UiTheme::kAccentAmber), 3.0F);
        if (tower.cls == td::TowerClass::Guard) {
            const float tickX = spBarMin.x + spBarW * 0.40F;
            dl->AddLine({tickX, spBarMin.y - 2.0F}, {tickX, spBarMin.y + spBarH + 2.0F},
                        ToU32(UiTheme::kAccentCyan), 2.0F);
        }
        ImGui::Dummy({spBarW, spBarH + 2.0F});

        // 环境/地块状态标签
        std::string status;
        if (tower.IsFrozen()) {
            status = "冻结 " + std::to_string(static_cast<int>(std::ceil(tower.effects.frozenRemaining))) + "s";
        }
        if (game.IsTowerSubmerged(tower)) {
            status += status.empty() ? "浸水：攻速减半" : " · 浸水";
        }
        if (game.HasResonance(tower.placement.cell)) {
            status += status.empty() ? "共鸣压制" : " · 共鸣";
        } else {
            switch (game.TowerFloor(tower)) {
                case TileEffect::Originium: status += status.empty() ? "源石地砖 (+攻/-血)" : " · 源石"; break;
                case TileEffect::Heal:      status += status.empty() ? "治疗地砖 (+1血/s)" : " · 治疗"; break;
                case TileEffect::Haste:     status += status.empty() ? "加速地砖 (-35%间隔)" : " · 加速"; break;
                case TileEffect::None: break;
            }
        }
        if (!status.empty()) {
            ImGui::TextColored(tower.IsFrozen() ? UiTheme::kAccentCyan : UiTheme::kTextMuted,
                               "%s", status.c_str());
        }
        ImGui::TextColored(UiTheme::kTextMuted, "撤退返费：+%d 费用", tower.paidCost / 2);

        ImGui::Spacing();

        // 底部三按钮：[C] 形态 / [Z] 技能 / [X] 撤退
        const bool hasMode = next != td::TowerMode::Default;
        const bool canSwitch = hasMode && td::CanSwitchTowerMode(tower.combat, next);
        const bool playing = game.IsPlaying();
        const int colCount = hasMode ? 3 : 2;
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float btnW = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(colCount - 1)) /
                           static_cast<float>(colCount);
        const float btnH = 28.0F * s;

        if (hasMode) {
            ImGui::BeginDisabled(!canSwitch || !playing);
            if (canSwitch && playing) UiTheme::PushCyanActiveButton();
            if (ImGui::Button("切换 [C]", {btnW, btnH})) {
                actions.switchMode = true;
            }
            if (canSwitch && playing) UiTheme::PopAccentButton();
            ImGui::EndDisabled();
            ImGui::SameLine();
        }

        ImGui::BeginDisabled(!skillReady || !playing);
        if (skillReady && playing) UiTheme::PushAmberButton();
        if (ImGui::Button("技能 [Z]", {btnW, btnH})) {
            actions.activateSkill = true;
        }
        if (skillReady && playing) UiTheme::PopAccentButton();
        ImGui::EndDisabled();
        ImGui::SameLine();

        ImGui::BeginDisabled(!playing);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.56F, 0.18F, 0.18F, 0.96F});
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.74F, 0.25F, 0.24F, 1.00F});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.44F, 0.13F, 0.13F, 1.00F});
        if (ImGui::Button("撤退 [X]", {btnW, btnH})) {
            actions.retreat = true;
        }
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace

BattleHud::CheatAction BattleHud::DrawCheatConsole(const Game& game, bool& open) const {
    CheatAction action = CheatAction::None;
    const float em = ImGui::GetFontSize();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({display.x - em, 3.5F * em}, ImGuiCond_Appearing, {1.0F, 0.0F});
    ImGui::SetNextWindowSize({14.0F * em, 0.0F});
    constexpr auto flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("作弊台  [F2]", &open, flags)) {
        int deployed = 0, full = 0;
        for (const auto& tower : game.Towers()) {
            if (!tower.m1Combat) continue;
            ++deployed;
            if (tower.combat.sp >= tower.combat.maxSp) ++full;
        }
        const ImVec2 button{-1.0F, 2.1F * em};
        ImGui::TextColored(UiTheme::kAccentAmber, "费用  %d / %d", game.Cost(), Game::kMaxCost);
        ImGui::BeginDisabled(game.Cost() >= Game::kMaxCost);
        UiTheme::PushAmberButton();
        if (ImGui::Button("费用 +99", button)) action = CheatAction::AddCost;
        UiTheme::PopAccentButton();
        ImGui::EndDisabled();
        ImGui::Separator();
        ImGui::TextColored(UiTheme::kAccentCyan, "满技力干员  %d / %d", full, deployed);
        ImGui::BeginDisabled(full == deployed);
        UiTheme::PushCyanActiveButton();
        if (ImGui::Button("全体干员满技力", button)) action = CheatAction::FillSp;
        UiTheme::PopAccentButton();
        ImGui::EndDisabled();
        ImGui::Separator();
        if (display.y >= 500.0F) {
            ImGui::TextColored(UiTheme::kAccentCyan, "蓝门生命  %d / %d", game.BaseHealth(), game.MaxBaseHealth());
        }
        ImGui::BeginDisabled(game.BaseHealth() >= Game::kCheatBaseHealth);
        UiTheme::PushCyanActiveButton();
        if (ImGui::Button("蓝门 99 血", button)) action = CheatAction::RestoreBaseHealth;
        UiTheme::PopAccentButton();
        ImGui::EndDisabled();
    }
    ImGui::End();
    return action;
}

BattleHudActions BattleHud::Draw(const Game& game, const Deployment& deployment,
                                 int windowWidth, int windowHeight, bool dragAimLocked) const {
    BattleHudActions actions{};
    if (windowWidth <= 0 || windowHeight <= 0) {
        return actions;
    }

    const float w = static_cast<float>(windowWidth);
    const float h = static_cast<float>(windowHeight);
    const float s = std::clamp(std::min(w / 1280.0F, h / 720.0F), 0.72F, 1.42F);

    // 1. 左侧点选已部署 8 职业塔详情面板
    if (deployment.Stage() == DeploymentStage::InspectingTower) {
        if (const auto cell = deployment.InspectedCell()) {
            if (const Game::Tower* tower = game.FindTower(*cell); tower && tower->m1Combat) {
                DrawInspectedTowerCard(game, *tower, s, dragAimLocked, actions);
            }
        }
    }

    // 2. 底部 8 职业中文选卡栏 + 费用条 + 阻路箱/浮板
    const float padX = 10.0F * s;
    const float padY = 7.0F * s;
    const float gap = 5.0F * s;
    const float sepW = 10.0F * s;
    const float maxDockW = std::max(460.0F, w - 24.0F);
    float cardW = 94.0F * s;
    float utilW = 76.0F * s;
    const float rawDockW = padX * 2.0F + cardW * 8.0F + gap * 7.0F + sepW + utilW * 2.0F + gap;
    if (rawDockW > maxDockW) {
        const float shrink = (maxDockW - padX * 2.0F - gap * 8.0F - sepW) / (cardW * 8.0F + utilW * 2.0F);
        cardW *= shrink;
        utilW *= shrink;
    }
    const float cardH = 86.0F * s;
    const float floatRise = 7.0F * s;
    const float topBarH = 26.0F * s;
    const float dockW = padX * 2.0F + cardW * 8.0F + gap * 7.0F + sepW + utilW * 2.0F + gap;
    const float dockH = padY + topBarH + floatRise + cardH + padY;
    const float bottomMargin = 8.0F * s;
    const float dockX = (w - dockW) * 0.5F;
    const float dockY = h - dockH - bottomMargin;

    ImGui::SetNextWindowPos({dockX, dockY}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({dockW, dockH}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0F);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{14.0F / 255.0F, 18.0F / 255.0F, 25.0F / 255.0F, 0.92F});
    ImGui::PushStyleColor(ImGuiCol_Border, UiTheme::kBorder);

    ImGuiWindowFlags dockFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing;
    if (dragAimLocked) {
        dockFlags |= ImGuiWindowFlags_NoInputs;
    }

    std::optional<td::TowerClass> hoveredTooltipClass;
    ImVec2 hoveredTooltipCenter{0.0F, 0.0F};
    float hoveredTooltipTopY = dockY;

    if (ImGui::Begin("##BattleDeployDock", nullptr, dockFlags)) {
        if (!dragAimLocked && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            actions.hoveredAny = true;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const ImVec2 origin = ImGui::GetWindowPos();

        // 顶部状态与费用条（先锋 24f +3 费脉冲严格消费 Game 只读广播，绝不猜 Cost 差值）
        const float headerY = origin.y + padY;
        const float costFontPx = std::clamp(14.5F * s, 12.5F, 20.0F);
        const float hintFontPx = std::clamp(12.5F * s, 11.0F, 17.5F);
        const float costPulseAge = (game.VanguardCostPulseSeq() > 0 &&
                                    game.SimTime() >= game.VanguardCostPulseSimTime())
            ? (game.SimTime() - game.VanguardCostPulseSimTime()) : 10.0F;
        constexpr float kCostPulseDur = 0.78F;
        const float costPulse = costPulseAge < kCostPulseDur
            ? (1.0F - costPulseAge / kCostPulseDur) : 0.0F;
        char costText[48];
        std::snprintf(costText, sizeof(costText), "部署费用  %d / %d", game.Cost(), Game::kMaxCost);
        const ImVec4 costTextCol = costPulse > 0.0F
            ? ImVec4{
                UiTheme::kAccentAmber.x + (1.0F - UiTheme::kAccentAmber.x) * (0.55F * costPulse),
                UiTheme::kAccentAmber.y + (0.97F - UiTheme::kAccentAmber.y) * (0.65F * costPulse),
                UiTheme::kAccentAmber.z + (0.72F - UiTheme::kAccentAmber.z) * (0.55F * costPulse),
                1.0F}
            : UiTheme::kAccentAmber;
        dl->AddText(font, costFontPx, {origin.x + padX, headerY}, ToU32(costTextCol), costText);

        const float costTextW = font->CalcTextSizeA(costFontPx, 400.0F, 0.0F, costText).x;
        const float barX = origin.x + padX + costTextW + 10.0F * s;
        const float barW = std::clamp(132.0F * s, 72.0F, 180.0F);
        const float barH = 6.0F * s;
        const float barY = headerY + (costFontPx - barH) * 0.5F + 1.0F;
        dl->AddRectFilled({barX, barY}, {barX + barW, barY + barH}, IM_COL32(36, 48, 66, 255), 3.0F);
        const float costFill = std::clamp(
            static_cast<float>(game.Cost()) / static_cast<float>(Game::kMaxCost), 0.0F, 1.0F);
        dl->AddRectFilled({barX, barY}, {barX + barW * costFill, barY + barH},
                          ToU32(costTextCol), 3.0F);
        if (costPulse > 0.01F) {
            const float expand = (1.0F + 2.5F * (1.0F - costPulse)) * s;
            dl->AddRect({barX - expand, barY - expand}, {barX + barW + expand, barY + barH + expand},
                        IM_COL32(255, 224, 112, static_cast<int>(220.0F * costPulse)), 4.0F, 0, 1.8F * s);
            const char* plusBadge = "+3";
            const float badgePx = std::clamp(13.0F * s, 11.0F, 18.0F);
            const ImVec2 badgeSz = font->CalcTextSizeA(badgePx, 60.0F, 0.0F, plusBadge);
            const float bx = barX + barW + 6.0F * s;
            const float by = headerY - 2.0F * s - (1.0F - costPulse) * 4.5F * s;
            dl->AddRectFilled({bx - 3.0F * s, by}, {bx + badgeSz.x + 5.0F * s, by + badgeSz.y + 2.0F * s},
                              IM_COL32(248, 178, 44, static_cast<int>(215.0F * costPulse)), 3.0F);
            dl->AddText(font, badgePx, {bx + 1.0F * s, by + 1.0F * s},
                        IM_COL32(20, 26, 36, static_cast<int>(255.0F * costPulse)), plusBadge);
        }

        const std::string hint = PhaseHintZh(game, deployment);
        const ImVec2 hintSize = font->CalcTextSizeA(hintFontPx, 800.0F, 0.0F, hint.c_str());
        const float hintX = std::max(barX + barW + 14.0F * s, origin.x + dockW - padX - hintSize.x);
        dl->AddText(font, hintFontPx, {hintX, headerY + (costFontPx - hintSize.y) * 0.5F},
                    ToU32(UiTheme::kTextMuted), hint.c_str());

        // 8 张职业卡牌（按 kHudClassOrder 排序：1 先锋 .. 8 特种）
        const float cardBaseY = origin.y + padY + topBarH + floatRise;
        const bool matchOver = game.GetPhase() == Game::Phase::Victory ||
                               game.GetPhase() == Game::Phase::Defeat;
        const float tagFontPx = std::clamp(11.0F * s, 10.0F, 15.0F);
        const float priceFontPx = std::clamp(15.5F * s, 13.0F, 21.0F);
        const float nameFontPx = std::clamp(15.0F * s, 12.5F, 20.5F);
        const float keyFontPx = std::clamp(11.5F * s, 10.0F, 15.5F);

        for (std::size_t slot = 0; slot < kHudClassOrder.size(); ++slot) {
            const td::TowerClass cls = kHudClassOrder[slot];
            const ClassHudMeta& meta = MetaOf(cls);
            const td::ClassRedeploySnapshot snap = game.GetRedeploySnapshotM1(cls);
            const bool cooling = snap.remainingSec > 0.0F;
            const bool affordable = game.Cost() >= snap.deployCost;
            const bool available = !cooling && affordable && !matchOver;
            const bool selected = deployment.Class() == cls;

            const float cx = origin.x + padX + static_cast<float>(slot) * (cardW + gap);
            const float cy = cardBaseY - (selected ? floatRise : 0.0F);
            const ImVec2 p0{cx, cy};
            const ImVec2 p1{cx + cardW, cy + cardH};

            ImGui::SetCursorScreenPos(p0);
            char btnId[32];
            std::snprintf(btnId, sizeof(btnId), "##ClassCard_%zu", slot);
            const bool clicked = ImGui::InvisibleButton(btnId, {cardW, cardH});
            const bool hovered = !dragAimLocked && ImGui::IsItemHovered();
            if (hovered) {
                actions.hoveredAny = true;
                hoveredTooltipClass = cls;
                hoveredTooltipCenter = {(p0.x + p1.x) * 0.5F, p0.y};
                hoveredTooltipTopY = std::min(p0.y, dockY);
            }
            if (clicked && !dragAimLocked) {
                actions.selectClass = cls;
            }

            // 卡面底色与边框
            const ImU32 bgCol = selected ? IM_COL32(30, 44, 62, 250)
                                         : (hovered ? IM_COL32(28, 38, 52, 248) : IM_COL32(20, 26, 36, 244));
            const ImU32 borderCol = selected ? ToU32(UiTheme::kAccentCyan)
                                             : (hovered ? ToU32(meta.accent, 0.85F) : IM_COL32(58, 72, 92, 200));
            dl->AddRectFilled(p0, p1, bgCol, 5.0F);
            // 顶部职业识别色条
            const float stripH = 3.5F * s;
            dl->AddRectFilled(p0, {p1.x, p0.y + stripH},
                              available || selected ? ToU32(meta.accent) : ToU32(meta.accent, 0.40F),
                              5.0F, ImDrawFlags_RoundCornersTop);
            dl->AddRect(p0, p1, borderCol, 5.0F, 0, selected ? 2.0F : 1.0F);

            // 左上部署位徽标（地面 / 高台 / 全位）
            const ImVec2 tagSz = font->CalcTextSizeA(tagFontPx, 100.0F, 0.0F, meta.siteBadge);
            const ImVec2 tagP0{p0.x + 4.0F * s, p0.y + stripH + 3.0F * s};
            const ImVec2 tagP1{tagP0.x + tagSz.x + 6.0F * s, tagP0.y + tagSz.y + 2.0F * s};
            dl->AddRectFilled(tagP0, tagP1, ToU32(meta.siteBg, available ? 1.0F : 0.55F), 3.0F);
            dl->AddText(font, tagFontPx, {tagP0.x + 3.0F * s, tagP0.y + 1.0F * s},
                        available ? IM_COL32(232, 240, 248, 255) : IM_COL32(150, 162, 178, 220),
                        meta.siteBadge);

            // 右上部署费用（费用不足标红）
            char priceBuf[16];
            std::snprintf(priceBuf, sizeof(priceBuf), "%d", snap.deployCost);
            const ImVec2 priceSz = font->CalcTextSizeA(priceFontPx, 100.0F, 0.0F, priceBuf);
            const ImU32 priceCol = affordable ? ToU32(UiTheme::kAccentAmber) : ToU32(UiTheme::kDangerRed);
            dl->AddText(font, priceFontPx, {p1.x - priceSz.x - 5.0F * s, p0.y + stripH + 1.0F * s},
                        priceCol, priceBuf);

            // 中央硬表面矢量职业徽标
            const float emblemR = std::min(cardW, cardH) * 0.195F;
            const ImVec2 emblemCenter{(p0.x + p1.x) * 0.5F, p0.y + cardH * 0.50F};
            const float iconAlpha = available || selected ? 1.0F : 0.42F;
            DrawClassEmblem(dl, cls, emblemCenter, emblemR,
                            ToU32(meta.accent, iconAlpha), ToU32(meta.accent, iconAlpha * 0.28F));

            // 底部居中中文职业名
            const ImVec2 nameSz = font->CalcTextSizeA(nameFontPx, cardW, 0.0F, meta.name);
            dl->AddText(font, nameFontPx,
                        {(p0.x + p1.x - nameSz.x) * 0.5F, p1.y - nameSz.y - 4.0F * s},
                        available || selected ? ToU32(UiTheme::kTextMain) : IM_COL32(146, 158, 174, 220),
                        meta.name);

            // 左下快捷键 1–8
            char keyBuf[8];
            std::snprintf(keyBuf, sizeof(keyBuf), "%zu", slot + 1);
            dl->AddText(font, keyFontPx, {p0.x + 5.0F * s, p1.y - keyFontPx - 4.0F * s},
                        selected ? ToU32(UiTheme::kAccentCyan) : ToU32(UiTheme::kTextMuted, 0.85F),
                        keyBuf);

            // 费用不足轻压暗（保持费用红字清晰）
            if (!cooling && !affordable) {
                dl->AddRectFilled({p0.x + 1.0F, p0.y + stripH + 18.0F * s}, {p1.x - 1.0F, p1.y - 1.0F},
                                  IM_COL32(10, 14, 20, 118), 4.0F, ImDrawFlags_RoundCornersBottom);
            }

            // 再部署冷却进度遮罩与倒计时
            if (cooling) {
                const float ratio = std::clamp(snap.remainingSec / Game::kRedeploySeconds, 0.0F, 1.0F);
                const float maskTop = p1.y - cardH * ratio;
                dl->AddRectFilled({p0.x + 1.0F, maskTop}, {p1.x - 1.0F, p1.y - 1.0F},
                                  IM_COL32(8, 12, 18, 192), 4.0F, ImDrawFlags_RoundCornersBottom);
                char cdBuf[16];
                std::snprintf(cdBuf, sizeof(cdBuf), "%ds", static_cast<int>(std::ceil(snap.remainingSec)));
                const float cdPx = std::clamp(19.0F * s, 15.0F, 26.0F);
                const ImVec2 cdSz = font->CalcTextSizeA(cdPx, cardW, 0.0F, cdBuf);
                dl->AddText(font, cdPx, {(p0.x + p1.x - cdSz.x) * 0.5F, (p0.y + p1.y - cdSz.y) * 0.5F},
                            ToU32(UiTheme::kTextMain), cdBuf);
            }

            // 先锋悬赏减 CD 金色角标
            if (snap.reducedSec > 0.0F) {
                char bonusBuf[16];
                std::snprintf(bonusBuf, sizeof(bonusBuf), "-%.1fs", static_cast<double>(snap.reducedSec));
                const ImVec2 bSz = font->CalcTextSizeA(tagFontPx, 80.0F, 0.0F, bonusBuf);
                const ImVec2 bp0{p1.x - bSz.x - 8.0F * s, p1.y - bSz.y - 5.0F * s};
                const ImVec2 bp1{p1.x - 3.0F * s, p1.y - 3.0F * s};
                dl->AddRectFilled(bp0, bp1, ToU32(UiTheme::kAccentAmber), 3.0F);
                dl->AddText(font, tagFontPx, {bp0.x + 2.5F * s, bp0.y + 0.5F * s},
                            ToU32(UiTheme::kTextDark), bonusBuf);
            }
        }

        // 分隔线
        const float divX = origin.x + padX + 8.0F * cardW + 7.0F * gap + sepW * 0.5F;
        dl->AddLine({divX, cardBaseY + 6.0F * s}, {divX, cardBaseY + cardH - 6.0F * s},
                    IM_COL32(66, 82, 104, 170), 1.0F);

        // 右侧两个战术道具卡：阻路箱 / 浮板
        const auto drawUtilityCard = [&](int idx, const char* title, const std::string& sub,
                                         const ImVec4& accent, bool available, bool selected,
                                         bool isBox, bool& outClicked) {
            const float ux = origin.x + padX + 8.0F * cardW + 7.0F * gap + sepW +
                             static_cast<float>(idx) * (utilW + gap);
            const float uy = cardBaseY - (selected ? floatRise * 0.75F : 0.0F);
            const ImVec2 p0{ux, uy};
            const ImVec2 p1{ux + utilW, uy + cardH};

            ImGui::SetCursorScreenPos(p0);
            char idBuf[24];
            std::snprintf(idBuf, sizeof(idBuf), "##UtilCard_%d", idx);
            const bool clicked = ImGui::InvisibleButton(idBuf, {utilW, cardH});
            const bool hovered = !dragAimLocked && ImGui::IsItemHovered();
            if (hovered) actions.hoveredAny = true;
            if (clicked && !dragAimLocked) outClicked = true;

            const ImU32 bg = selected ? IM_COL32(28, 44, 58, 250)
                                      : (hovered ? IM_COL32(26, 36, 48, 246) : IM_COL32(20, 26, 36, 244));
            dl->AddRectFilled(p0, p1, bg, 5.0F);
            dl->AddRectFilled(p0, {p1.x, p0.y + 3.0F * s},
                              available || selected ? ToU32(accent) : ToU32(accent, 0.35F),
                              5.0F, ImDrawFlags_RoundCornersTop);
            dl->AddRect(p0, p1, selected ? ToU32(accent) : IM_COL32(58, 72, 92, 200),
                        5.0F, 0, selected ? 2.0F : 1.0F);

            const float er = std::min(utilW, cardH) * 0.175F;
            DrawUtilityEmblem(dl, isBox, {(p0.x + p1.x) * 0.5F, p0.y + cardH * 0.36F}, er,
                              ToU32(accent, available || selected ? 1.0F : 0.42F),
                              ToU32(accent, available || selected ? 0.28F : 0.15F));

            const float titlePx = std::clamp(13.5F * s, 11.5F, 18.5F);
            const ImVec2 tSz = font->CalcTextSizeA(titlePx, utilW, 0.0F, title);
            dl->AddText(font, titlePx, {(p0.x + p1.x - tSz.x) * 0.5F, p0.y + cardH * 0.60F},
                        available || selected ? ToU32(UiTheme::kTextMain) : IM_COL32(142, 154, 170, 220),
                        title);

            const ImVec2 sSz = font->CalcTextSizeA(tagFontPx, utilW, 0.0F, sub.c_str());
            dl->AddText(font, tagFontPx, {(p0.x + p1.x - sSz.x) * 0.5F, p1.y - sSz.y - 5.0F * s},
                        available ? ToU32(accent) : ToU32(UiTheme::kTextMuted, 0.85F), sub.c_str());
        };

        const bool boxAvail = game.BoxAvailability() == Game::Placement::Allowed;
        drawUtilityCard(0, "阻路箱",
                        std::to_string(game.AvailableBoxes()) + " / " + std::to_string(Game::kMaxBoxes),
                        {0.47F, 0.94F, 0.75F, 1.0F}, boxAvail,
                        deployment.Stage() == DeploymentStage::BoxHover, true, actions.selectBox);

        const bool padAvail = game.PadAvailability() == Game::Placement::Allowed;
        drawUtilityCard(1, "浮板", padAvail ? "可放置" : "涨潮限定",
                        {0.49F, 0.84F, 1.0F, 1.0F}, padAvail,
                        deployment.Stage() == DeploymentStage::PadHover, false, actions.selectPad);
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    // 悬停 1–2 行中文战术简述浮卡
    if (hoveredTooltipClass) {
        DrawTooltipCard(MetaOf(*hoveredTooltipClass), hoveredTooltipCenter, hoveredTooltipTopY, w, s);
    }

    return actions;
}
