#include "GameUi.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

constexpr ImU32 kTextPrimary = IM_COL32(232, 238, 247, 255);
constexpr ImU32 kTextSecondary = IM_COL32(150, 166, 186, 255);
constexpr ImU32 kTextDanger = IM_COL32(240, 96, 84, 255);
constexpr ImU32 kCardBackground = IM_COL32(28, 36, 48, 255);
constexpr ImU32 kCardHovered = IM_COL32(38, 50, 66, 255);
constexpr ImU32 kCardDisabled = IM_COL32(22, 26, 34, 255);
constexpr ImU32 kCardBorder = IM_COL32(64, 78, 96, 255);
constexpr ImU32 kSelectedBorder = IM_COL32(255, 198, 72, 255);
constexpr ImU32 kBarBackground = IM_COL32(16, 21, 29, 248);
constexpr ImU32 kProgressBackground = IM_COL32(42, 52, 66, 255);
constexpr ImU32 kProgressFill = IM_COL32(92, 170, 255, 255);

constexpr float kCardWidth = 168.0F;
constexpr float kCardHeight = 88.0F;
constexpr float kCardGap = 12.0F;

void DrawCard(ImDrawList* drawList, const TowerSystem& towers, TowerType type,
              ImVec2 min, bool dragging, UiOutput& output) {
    const TowerDefinition& definition = towers.Definition(type);
    const ImVec2 max(min.x + kCardWidth, min.y + kCardHeight);

    const bool affordable = towers.CanAfford(type);
    const bool enabled = affordable;
    const bool hovered = ImGui::IsMouseHoveringRect(min, max) && enabled;
    const bool selected = dragging;

    ImU32 background = kCardBackground;
    if (!enabled) {
        background = kCardDisabled;
    } else if (hovered || selected) {
        background = kCardHovered;
    }

    drawList->AddRectFilled(min, max, background, 8.0F);
    drawList->AddRect(min, max, selected ? kSelectedBorder : kCardBorder, 8.0F,
                      0, selected ? 2.5F : 1.0F);

    // 左上角色块，代替塔的图标。
    const ImVec2 swatchMin(min.x + 14.0F, min.y + 16.0F);
    const ImVec2 swatchMax(swatchMin.x + 32.0F, swatchMin.y + 32.0F);
    const ImU32 color = IM_COL32(
        static_cast<int>(definition.color.r * 255.0F),
        static_cast<int>(definition.color.g * 255.0F),
        static_cast<int>(definition.color.b * 255.0F), 255);
    drawList->AddRectFilled(swatchMin, swatchMax, color, 6.0F);

    drawList->AddText(ImGui::GetFont(), 20.0F,
                      ImVec2(min.x + 56.0F, min.y + 14.0F), kTextPrimary,
                      definition.displayName);

    char costText[64];
    std::snprintf(costText, sizeof(costText), "费用 %d", definition.cost);
    drawList->AddText(ImGui::GetFont(), 18.0F,
                      ImVec2(min.x + 56.0F, min.y + 46.0F),
                      affordable ? kTextSecondary : kTextDanger, costText);

    const char* status = "按住拖到地图";
    ImU32 statusColor = kTextSecondary;
    if (selected) {
        status = "拖动中";
    } else if (!affordable) {
        status = "费用不足";
        statusColor = kTextDanger;
    }

    drawList->AddText(ImGui::GetFont(), 15.0F,
                      ImVec2(min.x + 56.0F, min.y + 66.0F), statusColor,
                      status);

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        output.pressedCard = type;
    }
}

} // namespace

bool GameUi::LoadChineseFont() {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    const char* candidates[] = {
        "C:/Windows/Fonts/msyh.ttc",    // 微软雅黑
        "C:/Windows/Fonts/msyhbd.ttc",  // 微软雅黑 Bold
        "C:/Windows/Fonts/simhei.ttf",  // 黑体
        "C:/Windows/Fonts/simsun.ttc",  // 宋体
    };

    for (const char* path : candidates) {
        if (!std::filesystem::exists(std::filesystem::u8path(path))) {
            continue;
        }

        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 2;
        config.PixelSnapH = true;

        ImFont* font = io.Fonts->AddFontFromFileTTF(
            path, 20.0F, &config,
            io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
        if (font != nullptr) {
            return true;
        }
    }

    io.Fonts->AddFontDefault();
    std::cerr << "警告：未找到可用中文字体，界面中文可能显示为问号。\n";
    return false;
}

void GameUi::ApplyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0F;
    style.WindowBorderSize = 0.0F;
    style.FrameRounding = 4.0F;
    style.ItemSpacing = ImVec2(8.0F, 6.0F);
}

UiOutput GameUi::Draw(const TowerSystem& towers,
                      std::optional<TowerType> draggingType) {
    UiOutput output;

    const ImGuiIO& io = ImGui::GetIO();
    const float barHeight = std::min(kBottomBarHeight, io.DisplaySize.y);

    ImGui::SetNextWindowPos(ImVec2(0.0F, io.DisplaySize.y - barHeight));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, barHeight));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kBarBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0F, 0.0F));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("TowerBar", nullptr, flags);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();

    // 左侧 DP 面板。
    const float panelX = origin.x + 24.0F;
    const float panelY = origin.y + 18.0F;
    drawList->AddText(ImGui::GetFont(), 17.0F, ImVec2(panelX, panelY),
                      kTextSecondary, "部署费用");

    char dpText[64];
    std::snprintf(dpText, sizeof(dpText), "%d / %d", towers.Dp(),
                  towers.DpCap());
    drawList->AddText(ImGui::GetFont(), 30.0F,
                      ImVec2(panelX, panelY + 22.0F), kTextPrimary, dpText);

    const float progressX = panelX;
    const float progressY = origin.y + barHeight - 26.0F;
    const float progressWidth = 200.0F;
    const float progressHeight = 8.0F;
    drawList->AddRectFilled(
        ImVec2(progressX, progressY),
        ImVec2(progressX + progressWidth, progressY + progressHeight),
        kProgressBackground, 4.0F);
    drawList->AddRectFilled(
        ImVec2(progressX, progressY),
        ImVec2(progressX + progressWidth * towers.RegenProgress(),
               progressY + progressHeight),
        kProgressFill, 4.0F);

    // 三张塔卡。
    float cardX = panelX + 250.0F;
    const float cardY = origin.y + (barHeight - kCardHeight) * 0.5F;
    for (int i = 0; i < TowerSystem::TypeCount(); ++i) {
        const TowerType type = static_cast<TowerType>(i);
        const bool selected = draggingType.has_value() && *draggingType == type;
        DrawCard(drawList, towers, type, ImVec2(cardX, cardY), selected,
                 output);
        cardX += kCardWidth + kCardGap;
    }

    // 右侧提示。
    drawList->AddText(
        ImGui::GetFont(), 16.0F, ImVec2(cardX + 20.0F, origin.y + 30.0F),
        kTextSecondary,
        draggingType.has_value() ? "拖动中：松开左键放置"
                                 : "按住塔卡拖到地图上放置");
    drawList->AddText(
        ImGui::GetFont(), 16.0F, ImVec2(cardX + 20.0F, origin.y + 56.0F),
        kTextSecondary,
        draggingType.has_value() ? "右键 / Esc 取消拖动"
                                 : "放置时相机保持全景不动");

    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    return output;
}
