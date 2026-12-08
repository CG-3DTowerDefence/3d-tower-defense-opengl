#pragma once

#include <glm/glm.hpp>
#include <imgui.h>

#include <algorithm>
#include <array>

namespace UiTheme {

inline constexpr ImVec4 kBgPanel{18.0F / 255.0F, 22.0F / 255.0F, 29.0F / 255.0F, 0.94F};
inline constexpr ImVec4 kBgChild{25.0F / 255.0F, 31.0F / 255.0F, 41.0F / 255.0F, 0.96F};
inline constexpr ImVec4 kBgHeader{20.0F / 255.0F, 26.0F / 255.0F, 35.0F / 255.0F, 0.98F};
inline constexpr ImVec4 kBorder{60.0F / 255.0F, 74.0F / 255.0F, 94.0F / 255.0F, 0.72F};
inline constexpr ImVec4 kAccentCyan{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kAccentCyanHover{68.0F / 255.0F, 206.0F / 255.0F, 246.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kAccentCyanDim{32.0F / 255.0F, 134.0F / 255.0F, 170.0F / 255.0F, 0.90F};
inline constexpr ImVec4 kAccentAmber{242.0F / 255.0F, 153.0F / 255.0F, 56.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kAccentAmberHover{252.0F / 255.0F, 176.0F / 255.0F, 82.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kAccentAmberDim{196.0F / 255.0F, 118.0F / 255.0F, 38.0F / 255.0F, 0.94F};
inline constexpr ImVec4 kSuccessGreen{68.0F / 255.0F, 214.0F / 255.0F, 134.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kDangerRed{236.0F / 255.0F, 88.0F / 255.0F, 88.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kTextMain{236.0F / 255.0F, 242.0F / 255.0F, 248.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kTextMuted{148.0F / 255.0F, 164.0F / 255.0F, 184.0F / 255.0F, 1.00F};
inline constexpr ImVec4 kTextDark{14.0F / 255.0F, 18.0F / 255.0F, 24.0F / 255.0F, 1.00F};

inline void ApplyTacticalTheme(bool compact = false) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0F;
    style.ChildRounding = 6.0F;
    style.FrameRounding = 5.0F;
    style.PopupRounding = 6.0F;
    style.ScrollbarRounding = 6.0F;
    style.GrabRounding = 4.0F;
    style.TabRounding = 5.0F;
    style.WindowBorderSize = 1.0F;
    style.ChildBorderSize = 1.0F;
    style.PopupBorderSize = 1.0F;
    style.FrameBorderSize = 1.0F;
    style.TabBorderSize = 0.0F;
    style.WindowPadding = compact ? ImVec2{8.0F, 7.0F} : ImVec2{14.0F, 12.0F};
    style.FramePadding = compact ? ImVec2{6.0F, 4.0F} : ImVec2{10.0F, 6.0F};
    style.ItemSpacing = compact ? ImVec2{6.0F, 5.0F} : ImVec2{10.0F, 8.0F};
    style.ItemInnerSpacing = compact ? ImVec2{4.0F, 4.0F} : ImVec2{6.0F, 5.0F};
    style.ScrollbarSize = compact ? 11.0F : 13.0F;
    style.GrabMinSize = 10.0F;

    auto& c = style.Colors;
    c[ImGuiCol_Text] = kTextMain;
    c[ImGuiCol_TextDisabled] = kTextMuted;
    c[ImGuiCol_WindowBg] = kBgPanel;
    c[ImGuiCol_ChildBg] = kBgChild;
    c[ImGuiCol_PopupBg] = ImVec4{22.0F / 255.0F, 27.0F / 255.0F, 36.0F / 255.0F, 0.97F};
    c[ImGuiCol_Border] = kBorder;
    c[ImGuiCol_BorderShadow] = ImVec4{0.0F, 0.0F, 0.0F, 0.0F};
    c[ImGuiCol_FrameBg] = ImVec4{30.0F / 255.0F, 37.0F / 255.0F, 49.0F / 255.0F, 0.96F};
    c[ImGuiCol_FrameBgHovered] = ImVec4{39.0F / 255.0F, 51.0F / 255.0F, 68.0F / 255.0F, 1.00F};
    c[ImGuiCol_FrameBgActive] = ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.34F};
    c[ImGuiCol_TitleBg] = ImVec4{14.0F / 255.0F, 18.0F / 255.0F, 24.0F / 255.0F, 0.98F};
    c[ImGuiCol_TitleBgActive] = kBgHeader;
    c[ImGuiCol_TitleBgCollapsed] = ImVec4{14.0F / 255.0F, 18.0F / 255.0F, 24.0F / 255.0F, 0.86F};
    c[ImGuiCol_MenuBarBg] = kBgHeader;
    c[ImGuiCol_ScrollbarBg] = ImVec4{15.0F / 255.0F, 19.0F / 255.0F, 25.0F / 255.0F, 0.72F};
    c[ImGuiCol_ScrollbarGrab] = ImVec4{64.0F / 255.0F, 80.0F / 255.0F, 102.0F / 255.0F, 0.90F};
    c[ImGuiCol_ScrollbarGrabHovered] = kAccentCyanDim;
    c[ImGuiCol_ScrollbarGrabActive] = kAccentCyan;
    c[ImGuiCol_CheckMark] = kAccentCyan;
    c[ImGuiCol_SliderGrab] = kAccentCyan;
    c[ImGuiCol_SliderGrabActive] = kAccentCyanHover;
    c[ImGuiCol_Button] = ImVec4{34.0F / 255.0F, 43.0F / 255.0F, 57.0F / 255.0F, 0.96F};
    c[ImGuiCol_ButtonHovered] = ImVec4{44.0F / 255.0F, 60.0F / 255.0F, 82.0F / 255.0F, 1.00F};
    c[ImGuiCol_ButtonActive] = kAccentCyanDim;
    c[ImGuiCol_Header] = ImVec4{34.0F / 255.0F, 45.0F / 255.0F, 61.0F / 255.0F, 0.94F};
    c[ImGuiCol_HeaderHovered] = ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.34F};
    c[ImGuiCol_HeaderActive] = ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.52F};
    c[ImGuiCol_Separator] = ImVec4{60.0F / 255.0F, 74.0F / 255.0F, 94.0F / 255.0F, 0.58F};
    c[ImGuiCol_SeparatorHovered] = kAccentCyanDim;
    c[ImGuiCol_SeparatorActive] = kAccentCyan;
    c[ImGuiCol_ResizeGrip] = ImVec4{60.0F / 255.0F, 74.0F / 255.0F, 94.0F / 255.0F, 0.50F};
    c[ImGuiCol_ResizeGripHovered] = kAccentCyanDim;
    c[ImGuiCol_ResizeGripActive] = kAccentCyan;
    c[ImGuiCol_Tab] = ImVec4{26.0F / 255.0F, 33.0F / 255.0F, 44.0F / 255.0F, 0.95F};
    c[ImGuiCol_TabHovered] = ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.55F};
    c[ImGuiCol_TabActive] = ImVec4{34.0F / 255.0F, 148.0F / 255.0F, 188.0F / 255.0F, 0.96F};
    c[ImGuiCol_TabUnfocused] = ImVec4{22.0F / 255.0F, 28.0F / 255.0F, 37.0F / 255.0F, 0.90F};
    c[ImGuiCol_TabUnfocusedActive] = ImVec4{30.0F / 255.0F, 108.0F / 255.0F, 138.0F / 255.0F, 0.92F};
    c[ImGuiCol_PlotHistogram] = kAccentCyan;
    c[ImGuiCol_PlotHistogramHovered] = kAccentAmber;
    c[ImGuiCol_TextSelectedBg] = ImVec4{43.0F / 255.0F, 188.0F / 255.0F, 232.0F / 255.0F, 0.35F};
    c[ImGuiCol_NavHighlight] = kAccentCyan;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4{8.0F / 255.0F, 11.0F / 255.0F, 16.0F / 255.0F, 0.62F};
}

inline void PushCyanActiveButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccentCyan);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentCyanHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentCyanDim);
    ImGui::PushStyleColor(ImGuiCol_Text, kTextDark);
}

inline void PushAmberButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccentAmber);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentAmberHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentAmberDim);
    ImGui::PushStyleColor(ImGuiCol_Text, kTextDark);
}

inline void PopAccentButton() {
    ImGui::PopStyleColor(4);
}

inline void DrawOrientationGizmo(const glm::mat4& view, ImVec2 displaySize, float leftMarginPx, float bottomMarginPx = 22.0F) {
    if (displaySize.x < 320.0F || displaySize.y < 240.0F) return;
    const float radius = std::clamp(displaySize.y * 0.042F, 26.0F, 52.0F);
    const float bgRadius = radius + 24.0F;
    const float pad = bgRadius + 10.0F;
    const ImVec2 center{
        std::clamp(leftMarginPx + pad, pad, displaySize.x - pad),
        std::clamp(displaySize.y - bottomMarginPx - bgRadius, pad, displaySize.y - pad)};

    auto* draw = ImGui::GetBackgroundDrawList();
    draw->AddCircleFilled(center, bgRadius, IM_COL32(18, 22, 29, 218), 44);
    draw->AddCircle(center, bgRadius, IM_COL32(60, 74, 94, 215), 44, 1.5F);
    draw->AddCircle(center, radius * 0.36F, IM_COL32(60, 74, 94, 90), 28, 1.0F);

    struct AxisArm {
        glm::vec3 dir;
        const char* label;
        ImU32 lineColor;
        ImU32 dotColor;
        ImU32 textColor;
        bool positive;
        glm::vec3 viewVec{0.0F};
    };

    std::array<AxisArm, 5> arms{{
        {{ 1.0F,  0.0F,  0.0F}, "+X 东", IM_COL32(240, 84, 84, 245),  IM_COL32(240, 84, 84, 255),  IM_COL32(255, 136, 136, 255), true},
        {{ 0.0F,  1.0F,  0.0F}, "+Y 上", IM_COL32(74, 222, 128, 245), IM_COL32(74, 222, 128, 255), IM_COL32(134, 239, 172, 255), true},
        {{ 0.0F,  0.0F,  1.0F}, "+Z 南", IM_COL32(56, 189, 248, 245), IM_COL32(56, 189, 248, 255), IM_COL32(125, 211, 252, 255), true},
        {{-1.0F,  0.0F,  0.0F}, "-X 西", IM_COL32(168, 72, 72, 140),  IM_COL32(142, 62, 68, 200),  IM_COL32(198, 152, 152, 225), false},
        {{ 0.0F,  0.0F, -1.0F}, "-Z 北", IM_COL32(58, 126, 168, 140), IM_COL32(48, 108, 146, 200), IM_COL32(150, 190, 218, 225), false},
    }};

    const glm::mat3 rot = glm::mat3(view);
    for (auto& arm : arms) {
        arm.viewVec = rot * arm.dir;
    }
    std::sort(arms.begin(), arms.end(), [](const AxisArm& a, const AxisArm& b) {
        return a.viewVec.z < b.viewVec.z;
    });

    const float fontScale = std::clamp(radius / 42.0F, 0.78F, 1.0F);
    ImFont* font = ImGui::GetFont();
    const float labelPx = std::clamp(ImGui::GetFontSize() * 0.72F * fontScale, 11.0F, 16.0F);

    for (const auto& arm : arms) {
        const float len = arm.positive ? radius : radius * 0.80F;
        const ImVec2 tip{center.x + arm.viewVec.x * len, center.y - arm.viewVec.y * len};
        draw->AddLine(center, tip, arm.lineColor, arm.positive ? 2.6F : 1.4F);
        const float dotR = arm.positive ? 5.2F : 3.6F;
        draw->AddCircleFilled(tip, dotR, arm.dotColor, 16);
        if (!arm.positive) {
            draw->AddCircle(tip, dotR, IM_COL32(215, 228, 240, 145), 16, 1.0F);
        }

        const ImVec2 labelPos{
            center.x + arm.viewVec.x * (len + (arm.positive ? 14.0F : 12.0F)),
            center.y - arm.viewVec.y * (len + (arm.positive ? 14.0F : 12.0F))};
        const ImVec2 textSize = font->CalcTextSizeA(labelPx, 120.0F, 0.0F, arm.label);
        const ImVec2 drawPos{labelPos.x - textSize.x * 0.5F, labelPos.y - textSize.y * 0.5F};
        draw->AddText(font, labelPx, {drawPos.x + 1.0F, drawPos.y + 1.0F}, IM_COL32(8, 11, 16, 220), arm.label);
        draw->AddText(font, labelPx, drawPos, arm.textColor, arm.label);
    }

    draw->AddCircleFilled(center, 3.2F, IM_COL32(236, 242, 248, 245), 16);
}

} // namespace UiTheme
