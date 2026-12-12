#include "HudRenderer.h"

#include <array>
#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

#define NOMINMAX
#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace {

constexpr int kFirst = 32;
constexpr int kColumns = 16;
constexpr int kGlyphWidth = 40;
constexpr int kGlyphHeight = 44;
constexpr int kAtlasWidth = kColumns * kGlyphWidth;
constexpr std::wstring_view kStatusGlyphs = L"基地波次击杀环境飞行单位";
constexpr int kGlyphCount = 95 + static_cast<int>(kStatusGlyphs.size());
constexpr int kAtlasHeight = ((kGlyphCount + kColumns - 1) / kColumns) * kGlyphHeight;
constexpr float kFontPixels = 32.0F;

constexpr glm::vec4 kPanel{0.037F, 0.064F, 0.102F, 0.94F};
constexpr glm::vec4 kTrack{0.14F, 0.20F, 0.29F, 1.0F};
constexpr glm::vec4 kText{0.92F, 0.95F, 1.0F, 1.0F};
constexpr glm::vec4 kMuted{0.65F, 0.74F, 0.84F, 1.0F};
constexpr glm::vec4 kGold{1.0F, 0.78F, 0.36F, 1.0F};
constexpr glm::vec4 kIce{0.49F, 0.87F, 1.0F, 1.0F};
constexpr glm::vec4 kDanger{1.0F, 0.59F, 0.45F, 1.0F};
constexpr glm::vec4 kBoxAccent{0.47F, 0.94F, 0.75F, 1.0F};
constexpr glm::vec4 kPadAccent{0.49F, 0.84F, 1.0F, 1.0F};
constexpr glm::vec4 kResonanceAccent{0.68F, 0.63F, 1.0F, 1.0F};

glm::vec4 Accent(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Fan: return {1.0F, 0.69F, 0.36F, 1.0F};
        case TowerPreset::Push: return {1.0F, 0.50F, 0.45F, 1.0F};
        case TowerPreset::Pull: return {0.75F, 0.61F, 1.0F, 1.0F};
        case TowerPreset::Slow: return {0.32F, 0.94F, 0.82F, 1.0F};
        case TowerPreset::Line: return {0.38F, 0.77F, 1.0F, 1.0F};
    }
    return kText;
}

const char* FacingName(Facing facing) {
    switch (facing) {
        case Facing::North: return "North";
        case Facing::East: return "East";
        case Facing::South: return "South";
        case Facing::West: return "West";
    }
    return "";
}

std::size_t GlyphIndex(wchar_t ch) {
    if (ch >= kFirst && ch < kFirst + 95) {
        return ch - kFirst;
    }
    const auto index = kStatusGlyphs.find(ch);
    return index == std::wstring_view::npos ? '?' - kFirst : 95 + index;
}

// Only glyph coverage is uploaded. The game owns the layout, colors, blending and hitboxes.
std::vector<std::uint8_t> RasterizeFont(std::vector<float>& advances) {
    advances.resize(kGlyphCount);
    std::vector<std::uint8_t> coverage(kAtlasWidth * kAtlasHeight);
    const HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) {
        throw std::runtime_error("Cannot create the HUD font rasterizer.");
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = kAtlasWidth;
    info.bmiHeader.biHeight = -kAtlasHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* buffer = nullptr;
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &buffer, nullptr, 0);
    const HFONT font = CreateFontW(-static_cast<int>(kFontPixels), 0, 0, 0, FW_SEMIBOLD,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const HFONT chinese = CreateFontW(-static_cast<int>(kFontPixels), 0, 0, 0, FW_SEMIBOLD,
        FALSE, FALSE, FALSE, GB2312_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    if (bitmap && font) {
        const auto oldBitmap = SelectObject(dc, bitmap);
        const auto oldFont = SelectObject(dc, font);
        PatBlt(dc, 0, 0, kAtlasWidth, kAtlasHeight, BLACKNESS);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        for (int i = 0; i < static_cast<int>(advances.size()); ++i) {
            if (i == 95 && chinese) {
                SelectObject(dc, chinese);
            }
            const auto ch = i < 95 ? static_cast<wchar_t>(kFirst + i) : kStatusGlyphs[i - 95];
            SIZE size{};
            GetTextExtentPoint32W(dc, &ch, 1, &size);
            advances[i] = static_cast<float>(size.cx);
            TextOutW(dc, i % kColumns * kGlyphWidth, i / kColumns * kGlyphHeight, &ch, 1);
        }
        GdiFlush();
        const auto* pixels = static_cast<const std::uint32_t*>(buffer);
        for (std::size_t i = 0; i < coverage.size(); ++i) {
            coverage[i] = static_cast<std::uint8_t>(pixels[i] & 0xff);
        }
        SelectObject(dc, oldFont);
        SelectObject(dc, oldBitmap);
    }
    if (font) {
        DeleteObject(font);
    }
    if (chinese) {
        DeleteObject(chinese);
    }
    if (bitmap) {
        DeleteObject(bitmap);
    }
    DeleteDC(dc);
    if (!bitmap || !font) {
        throw std::runtime_error("Cannot create the HUD font atlas.");
    }
    return coverage;
}

} // namespace

HudRenderer::HudRenderer(const std::filesystem::path& shaderDir)
    : m_shader(shaderDir / "hud.vert", shaderDir / "hud.frag") {
    const auto coverage = RasterizeFont(m_advances);
    m_vertices.reserve(2048);
    glCreateTextures(GL_TEXTURE_2D, 1, &m_font);
    glTextureStorage2D(m_font, 1, GL_R8, kAtlasWidth, kAtlasHeight);
    glTextureSubImage2D(m_font, 0, 0, 0, kAtlasWidth, kAtlasHeight, GL_RED, GL_UNSIGNED_BYTE,
                        coverage.data());
    glTextureParameteri(m_font, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_font, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_buffer);
    glVertexArrayVertexBuffer(m_vao, 0, m_buffer, 0, sizeof(Vertex));
    glVertexArrayAttribFormat(m_vao, 0, 2, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glVertexArrayAttribFormat(m_vao, 1, 2, GL_FLOAT, GL_FALSE, offsetof(Vertex, uv));
    glVertexArrayAttribFormat(m_vao, 2, 4, GL_FLOAT, GL_FALSE, offsetof(Vertex, color));
    for (GLuint attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexArrayAttrib(m_vao, attribute);
        glVertexArrayAttribBinding(m_vao, attribute, 0);
    }
}

HudRenderer::~HudRenderer() {
    glDeleteBuffers(1, &m_buffer);
    glDeleteVertexArrays(1, &m_vao);
    glDeleteTextures(1, &m_font);
}

void HudRenderer::Quad(HudRect rect, glm::vec4 color, glm::vec4 uv) {
    const Vertex tl{{rect.x, rect.y}, {uv.x, uv.y}, color};
    const Vertex tr{{rect.x + rect.width, rect.y}, {uv.z, uv.y}, color};
    const Vertex br{{rect.x + rect.width, rect.y + rect.height}, {uv.z, uv.w}, color};
    const Vertex bl{{rect.x, rect.y + rect.height}, {uv.x, uv.w}, color};
    m_vertices.insert(m_vertices.end(), {tl, tr, br, tl, br, bl});
}

void HudRenderer::Text(glm::vec2 position, std::string_view text, float size, glm::vec4 color) {
    const float ratio = size / kFontPixels;
    for (const unsigned char ch : text) {
        DrawGlyph(position, ch, ratio, color);
    }
}

void HudRenderer::Text(glm::vec2 position, std::wstring_view text, float size, glm::vec4 color) {
    for (const auto ch : text) {
        DrawGlyph(position, ch, size / kFontPixels, color);
    }
}

void HudRenderer::DrawGlyph(glm::vec2& position, wchar_t ch, float ratio, const glm::vec4& color) {
    const auto index = GlyphIndex(ch);
    const float x = static_cast<float>(index % kColumns * kGlyphWidth);
    const float y = static_cast<float>(index / kColumns * kGlyphHeight);
    const float width = m_advances[index];
    if (ch != L' ') {
        Quad({position.x, position.y, width * ratio, kGlyphHeight * ratio}, color,
             {x / kAtlasWidth, y / kAtlasHeight,
              (x + width) / kAtlasWidth, (y + kGlyphHeight - 0.5F) / kAtlasHeight});
    }
    position.x += width * ratio;
}

float HudRenderer::TextWidth(std::string_view text, float size) const {
    float width = 0.0F;
    for (const unsigned char ch : text) {
        width += m_advances[GlyphIndex(ch)];
    }
    return width * size / kFontPixels;
}

void HudRenderer::Draw(const Game& game, const Deployment& deployment, const HudLayout& layout,
                       glm::vec2 cursor, int width, int height, const char* partyStatus) {
    m_vertices.clear();
    const bool classes8 = game.GetTowerRuleset() == Game::TowerRuleset::Classes8;
    DrawCards(game, deployment, layout, cursor, classes8);
    DrawDetails(game, deployment, layout, cursor);
    const float s = layout.scale;
    const HudRect status{width * 0.5F - 185.0F * s, 18.0F * s, 370.0F * s, 51.0F * s};
    Quad(status, kPanel);
    Quad({status.x, status.y, status.width, 2.0F * s}, kIce);
    const char* environment = "Normal";
    switch (game.GetEnvironment().State()) {
        case EnvironmentState::Tide:
            environment = game.GetEnvironment().Tide() == TideDirection::Rising ? "Rising tide" : "Ebb tide";
            break;
        case EnvironmentState::Darkness: environment = "Darkness"; break;
        case EnvironmentState::Freeze: environment = "Freeze"; break;
        case EnvironmentState::OriginiumStorm: environment = "Storm"; break;
        default: break;
    }
    const std::array<std::wstring_view, 4> labels{L"基地", L"波次", L"击杀", L"环境"};
    const std::array<std::string, 4> values{
        std::to_string(game.BaseHealth()) + "/" + std::to_string(game.MaxBaseHealth()),
        std::to_string(game.WaveNumber()) + "/" + std::to_string(game.TotalWaves()),
        std::to_string(game.Kills()), environment,
    };
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const float x = status.x + (12.0F + 89.0F * static_cast<float>(i)) * s;
        Text({x, status.y + 4.0F * s}, labels[i], 13.0F * s, kMuted);
        Text({x, status.y + 23.0F * s}, values[i], 17.0F * s, kText);
    }
    if (partyStatus) {
        const float fontSize = 15.0F * s;
        const float badgeWidth = TextWidth(partyStatus, fontSize) + 24.0F * s;
        const HudRect badge{static_cast<float>(width) - badgeWidth - 18.0F * s, 24.0F * s,
                            badgeWidth, 33.0F * s};
        Quad(badge, kPanel);
        Quad({badge.x, badge.y, badge.width, 2.0F * s}, kGold);
        Text({badge.x + 12.0F * s, badge.y + 7.0F * s}, partyStatus, fontSize, kText);
    }
    glNamedBufferData(m_buffer, m_vertices.size() * sizeof(Vertex), m_vertices.data(), GL_STREAM_DRAW);
    m_shader.Use();
    m_shader.SetMat4("uProjection", glm::ortho(0.0F, static_cast<float>(width),
                                               static_cast<float>(height), 0.0F));
    glBindTextureUnit(1, m_font);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void HudRenderer::DrawCards(const Game& game, const Deployment& deployment, const HudLayout& layout,
                            glm::vec2 cursor, bool classes8) {
    const float s = layout.scale;
    const HudRect cost = layout.cost;
    Quad(cost, kPanel);
    Text({cost.x + 12.0F * s, cost.y + 5.0F * s}, classes8 ? "COST  |  8 CLASSES" : "COST", 14.0F * s, kGold);
    const std::string total = std::to_string(game.Cost()) + " / " + std::to_string(Game::kMaxCost);
    Text({cost.x + cost.width - 12.0F * s - TextWidth(total, 15.0F * s), cost.y + 4.0F * s},
         total, 15.0F * s, kText);
    const HudRect track{cost.x + 12.0F * s, cost.y + 27.0F * s, cost.width - 24.0F * s, 4.0F * s};
    Quad(track, kTrack);
    Quad({track.x, track.y, track.width * game.Cost() / Game::kMaxCost, track.height}, kGold);
    std::string time = game.Speed() == 1 ? "1x   [Space] Pause   [T] Speed"
                                         : "2x   [Space] Pause   [T] Speed";
    if (game.GetPhase() == Game::Phase::Build) {
        time = "[Space / Enter] Start wave   [T] Speed";
    } else if (game.GetPhase() == Game::Phase::Victory) {
        time = "VICTORY";
    } else if (game.GetPhase() == Game::Phase::Defeat) {
        time = "DEFEAT";
    } else if (game.GetPhase() == Game::Phase::Intermission) {
        time = std::string(game.IsPaused() ? "PAUSED   BUILD  " : "BUILD  ") +
               std::to_string(static_cast<int>(std::ceil(game.BuildSeconds()))) +
               (game.IsPaused() ? "s   [Space] Resume" : "s   [Enter] Start next wave   [Space] Pause");
    } else if (game.IsPaused()) {
        time = "PAUSED   [Space] Resume";
    }
    time += "   [R] Restart";
    Text({cost.x + (cost.width - TextWidth(time, 12.0F * s)) * 0.5F, cost.y - 17.0F * s},
         time, 12.0F * s, kText);

    if (classes8) {
        static constexpr std::array<const char*, 8> kClassNames{
            "Sniper", "Caster", "Guard", "Defender", "Vanguard", "Medic", "Supporter", "Specialist"};
        static constexpr std::array<const char*, 8> kClassKeys{
            "1", "2", "3", "4", "5", "6", "7", "8"};
        for (std::size_t i = 0; i < layout.classCards.size(); ++i) {
            const HudRect card = layout.classCards[i];
            const td::TowerClass cls = static_cast<td::TowerClass>(i);
            const td::ClassRedeploySnapshot snap = game.GetRedeploySnapshotM1(cls);
            const bool cooling = snap.remainingSec > 0.0F;
            const bool affordable = game.Cost() >= snap.deployCost;
            const bool available = !cooling && affordable &&
                game.GetPhase() != Game::Phase::Victory && game.GetPhase() != Game::Phase::Defeat;
            const bool selected = deployment.Class() == cls;
            const glm::vec4 tint = available ? kIce : glm::vec4{0.52F, 0.56F, 0.61F, 1.0F};
            Quad(card, selected ? kGold : kTrack);
            const float edge = (selected ? 2.0F : 1.0F) * s;
            Quad({card.x + edge, card.y + edge, card.width - 2.0F * edge, card.height - 2.0F * edge},
                 available && card.Contains(cursor) ? glm::vec4{0.12F, 0.19F, 0.27F, 0.97F} : kPanel);
            Text({card.x + 7.0F * s, card.y + 4.0F * s}, kClassKeys[i], 12.0F * s, kMuted);
            Text({card.x + 21.0F * s, card.y + 3.0F * s}, kClassNames[i], 15.0F * s, tint);
            const std::string price = std::to_string(snap.deployCost);
            Text({card.x + card.width - 8.0F * s - TextWidth(price, 18.0F * s), card.y + 20.0F * s},
                 price, 18.0F * s, affordable ? kGold : tint);
            // 冷却遮罩：按剩余冷却占基准 10s 的比例压暗下半部分
            if (cooling) {
                const float ratio = std::min(1.0F, snap.remainingSec / 10.0F);
                Quad({card.x + edge, card.y + card.height * (1.0F - ratio),
                      card.width - 2.0F * edge, card.height * ratio},
                     glm::vec4{0.03F, 0.05F, 0.08F, 0.72F});
            }
            // 先锋悬赏减 CD 角标
            if (snap.reducedSec > 0.0F) {
                char badge[16];
                std::snprintf(badge, sizeof(badge), "-%.1fs", static_cast<double>(snap.reducedSec));
                const float bw = TextWidth(badge, 11.0F * s) + 8.0F * s;
                Quad({card.x + card.width - bw - 4.0F * s, card.y + card.height - 20.0F * s,
                      bw, 15.0F * s}, kGold);
                Text({card.x + card.width - bw - 2.0F * s, card.y + card.height - 19.0F * s},
                     badge, 11.0F * s, glm::vec4{0.06F, 0.09F, 0.12F, 1.0F});
            }
            const std::string footer = cooling
                ? std::to_string(static_cast<int>(std::ceil(snap.remainingSec))) + "s"
                : (available ? "DEPLOY" : (affordable ? "UNAVAILABLE" : "LOW COST"));
            Text({card.x + 7.0F * s, card.y + card.height - 18.0F * s}, footer,
                 11.0F * s, available ? kMuted : tint);
        }
        const auto drawUtility = [&](HudRect rect, const char* name, const std::string& status,
                                     glm::vec4 accent, bool available, bool selected) {
            Quad(rect, selected ? accent : kTrack);
            Quad({rect.x + s, rect.y + s, rect.width - 2.0F * s, rect.height - 2.0F * s},
                 available && rect.Contains(cursor) ? glm::vec4{0.12F, 0.19F, 0.27F, 0.97F} : kPanel);
            Text({rect.x + 7.0F * s, rect.y + 4.0F * s}, name, 13.0F * s, available ? accent : kMuted);
            Text({rect.x + 7.0F * s, rect.y + 20.0F * s}, status, 11.0F * s, kMuted);
        };
        drawUtility(layout.box, "Route Box",
                    std::to_string(game.AvailableBoxes()) + " / " + std::to_string(Game::kMaxBoxes),
                    kBoxAccent, game.BoxAvailability() == Game::Placement::Allowed,
                    deployment.Stage() == DeploymentStage::BoxHover);
        const bool padAvailable = game.PadAvailability() == Game::Placement::Allowed;
        drawUtility(layout.pad, "Float Pad", padAvailable ? "PLACE" : "HIGH TIDE ONLY", kPadAccent,
                    padAvailable, deployment.Stage() == DeploymentStage::PadHover);
        return;
    }
    for (const auto preset : kTowerPresets) {
        const HudRect card = layout.cards[PresetIndex(preset)];
        const auto stats = StatsOf(preset);
        const bool available = game.CardAvailability(preset) == Game::Placement::Allowed;
        const bool selected = deployment.Preset() == preset;
        const glm::vec4 tint = available ? Accent(preset) : glm::vec4{0.52F, 0.56F, 0.61F, 1.0F};
        Quad(card, selected ? tint : kTrack);
        const float edge = (selected ? 2.0F : 1.0F) * s;
        Quad({card.x + edge, card.y + edge, card.width - 2.0F * edge, card.height - 2.0F * edge},
             available && card.Contains(cursor) ? glm::vec4{0.12F, 0.19F, 0.27F, 0.97F} : kPanel);
        Text({card.x + 8.0F * s, card.y + 4.0F * s}, stats.name, 14.0F * s, tint);
        const std::string price = std::to_string(stats.cost);
        Text({card.x + card.width - 8.0F * s - TextWidth(price, 18.0F * s), card.y + 25.0F * s},
             price, 18.0F * s, available ? kGold : tint);

        const TowerPlacement icon{{0, 0}, preset, Facing::North};
        for (int z = -4; z <= 0; ++z) {
            for (int x = -1; x <= 1; ++x) {
                const bool center = x == 0 && z == 0;
                if (center || CoversCell(icon, {x, z})) {
                    Quad({card.x + (29.0F + x * 8.0F) * s, card.y + (67.0F + z * 8.0F) * s,
                          6.0F * s, 6.0F * s}, center ? kText : tint);
                }
            }
        }
        const float cooldown = game.RedeployRemaining(preset);
        const std::string footer = cooldown > 0.0F ? "READY IN " +
            std::to_string(static_cast<int>(std::ceil(cooldown))) + "s" : (available ? "DEPLOY" :
                (game.Cost() < stats.cost ? "LOW COST" : "UNAVAILABLE"));
        Text({card.x + 8.0F * s, card.y + 77.0F * s}, footer, 11.0F * s,
             available ? kMuted : tint);
    }
    const auto box = layout.box;
    const bool selected = deployment.Stage() == DeploymentStage::BoxHover;
    const bool available = game.BoxAvailability() == Game::Placement::Allowed;
    const auto tint = available ? kBoxAccent : glm::vec4{0.52F, 0.56F, 0.61F, 1.0F};
    const float edge = (selected ? 2.0F : 1.0F) * s;
    Quad(box, selected ? tint : kTrack);
    Quad({box.x + edge, box.y + edge, box.width - 2.0F * edge, box.height - 2.0F * edge},
         available && box.Contains(cursor) ? glm::vec4{0.12F, 0.19F, 0.27F, 0.97F} : kPanel);
    Text({box.x + 8.0F * s, box.y + 4.0F * s}, "Route Box", 14.0F * s, tint);
    const std::string count = std::to_string(game.AvailableBoxes()) + " / " + std::to_string(Game::kMaxBoxes);
    Text({box.x + box.width - 8.0F * s - TextWidth(count, 17.0F * s), box.y + 25.0F * s},
         count, 17.0F * s, tint);
    Quad({box.x + 12.0F * s, box.y + 36.0F * s, 29.0F * s, 27.0F * s}, tint);
    Quad({box.x + 17.0F * s, box.y + 36.0F * s, 4.0F * s, 27.0F * s}, kPanel);
    Quad({box.x + 32.0F * s, box.y + 36.0F * s, 4.0F * s, 27.0F * s}, kPanel);
    Text({box.x + 8.0F * s, box.y + 77.0F * s},
         game.AvailableBoxes() == 0 ? "AT BOX LIMIT" : (available ? "PLACE" : "UNAVAILABLE"),
         11.0F * s, tint);

    const auto pad = layout.pad;
    const bool padSelected = deployment.Stage() == DeploymentStage::PadHover;
    const bool canUsePad = game.PadAvailability() == Game::Placement::Allowed;
    const auto padTint = canUsePad ? kPadAccent : glm::vec4{0.52F, 0.56F, 0.61F, 1.0F};
    const float padEdge = (padSelected ? 2.0F : 1.0F) * s;
    Quad(pad, padSelected ? padTint : kTrack);
    Quad({pad.x + padEdge, pad.y + padEdge, pad.width - 2.0F * padEdge, pad.height - 2.0F * padEdge},
         canUsePad && pad.Contains(cursor) ? glm::vec4{0.12F, 0.19F, 0.27F, 0.97F} : kPanel);
    Text({pad.x + 8.0F * s, pad.y + 4.0F * s}, "Float Pad", 14.0F * s, padTint);
    for (int i = 0; i < 3; ++i) {
        Quad({pad.x + 14.0F * s, pad.y + (36.0F + i * 8.0F) * s, 30.0F * s, 4.0F * s}, padTint);
    }
    Text({pad.x + 8.0F * s, pad.y + 77.0F * s}, canUsePad ? "PLACE" : "HIGH TIDE ONLY",
         11.0F * s, padTint);
}

void HudRenderer::DrawDetails(const Game& game, const Deployment& deployment, const HudLayout& layout,
                              glm::vec2 cursor) {
    if (const auto enemy = deployment.InspectedEnemy()) {
        if (const auto* target = game.FindEnemy(*enemy)) {
            DrawEnemyDetails(game, *target, layout);
        }
        return;
    }
    if (deployment.Stage() == DeploymentStage::BoxHover ||
        deployment.Stage() == DeploymentStage::InspectingBox) {
        DrawBoxDetails(game, deployment, layout, cursor);
        return;
    }
    if (deployment.Stage() == DeploymentStage::PadHover ||
        deployment.Stage() == DeploymentStage::InspectingPad ||
        deployment.Stage() == DeploymentStage::InspectingPillar ||
        deployment.Stage() == DeploymentStage::InspectingFloor ||
        deployment.Stage() == DeploymentStage::InspectingRock) {
        DrawTerrainDetails(game, deployment, layout, cursor);
        return;
    }
    const auto inspected = deployment.InspectedCell();
    const Game::Tower* tower = inspected ? game.FindTower(*inspected) : nullptr;
    if (tower != nullptr && tower->m1Combat) {
        DrawClassDetails(game, *tower, layout, cursor);
        return;
    }
    if (!tower && !deployment.Preset()) {
        return;
    }
    const auto preset = tower ? tower->placement.preset : *deployment.Preset();
    const auto stats = StatsOf(preset);
    const float s = layout.scale;
    const HudRect panel = layout.panel;
    const glm::vec4 accent = Accent(preset);
    const float left = panel.x + 14.0F * s;
    const auto line = [&](float y, std::string_view text, float size, glm::vec4 color) {
        Text({left, panel.y + y * s}, text, size * s, color);
    };
    Quad(panel, kPanel);
    Quad({panel.x, panel.y, panel.width, 3.0F * s}, accent);
    line(10, tower ? "DEPLOYED TOWER" : "DEPLOYMENT CARD", 12, accent);
    line(27, stats.name, 26, kText);
    line(63, stats.type, 15, kMuted);
    Quad({left, panel.y + 90.0F * s, panel.width - 28.0F * s, s}, kTrack);
    line(98, "Attack  " + std::to_string(tower ? game.TowerAttack(*tower) : stats.damage) + " per hit",
         16, kText);
    const std::string block = tower
        ? "Block  " + std::to_string(game.BlockedCount(tower->placement.cell)) + " / " +
            std::to_string(tower->IsStunned() ? 0 : stats.blockCount)
        : "Block  " + std::to_string(stats.blockCount);
    Text({panel.x + panel.width - 14.0F * s - TextWidth(block, 15.0F * s), panel.y + 98.0F * s},
         block, 15.0F * s, accent);
    line(120, stats.range, 15, kMuted);

    if (!tower) {
        line(145, "Deploy cost  " + std::to_string(stats.cost), 18, kGold);
        if (stats.displacementSign != 0) {
            line(174, stats.displacementSign > 0 ? "Pushes 1 tile along facing."
                                                 : "Pulls 1 tile toward the tower.", 15, accent);
            line(194, "Effective weight 1 only  |  L: lighten W2", 13, kMuted);
        } else {
            line(177, "Provides directional light in darkness.", 15, kMuted);
        }
        line(215, deployment.Locked() ? "Aim and click to deploy." : "Pick a highlighted build tile.",
             16, kText);
        line(242, "Right-click to go back.", 14, kMuted);
        return;
    }
    line(141, std::string("Facing  ") + FacingName(tower->placement.facing), 15, kText);
    if (stats.displacementSign != 0) {
        const int tenths = static_cast<int>(std::ceil(tower->skillCooldown * 10.0F));
        const std::string skill = tenths > 0 ? "Skill " + std::to_string(tenths / 10) + "." +
            std::to_string(tenths % 10) + "s" : "Skill ready";
        Text({panel.x + panel.width - 14.0F * s - TextWidth(skill, 14.0F * s), panel.y + 141.0F * s},
             skill, 14.0F * s, accent);
    }
    line(162, "HP  " + std::to_string(tower->health) + " / " + std::to_string(Game::kTowerHealth),
         16, kText);
    const HudRect health{left, panel.y + 187.0F * s, panel.width - 28.0F * s, 5.0F * s};
    Quad(health, kTrack);
    Quad({health.x, health.y, health.width * tower->health / Game::kTowerHealth, health.height},
         tower->health <= 3 ? kDanger : glm::vec4{0.42F, 0.86F, 0.66F, 1.0F});
    std::string status;
    if (tower->IsFrozen()) {
        status = "Frozen " + std::to_string(static_cast<int>(std::ceil(tower->effects.frozenRemaining))) + "s";
    }
    if (game.IsTowerSubmerged(*tower)) {
        status += status.empty() ? "Flooded: 50% fire rate" : " / Flooded: 50% fire rate";
    }
    if (game.GetEnvironment().State() == EnvironmentState::OriginiumStorm &&
        game.IsPlaying()) {
        status += status.empty() ? "Storm erosion" : " / Storm erosion";
    }
    const bool onResonance = game.HasResonance(tower->placement.cell);
    if (status.empty()) {
        if (onResonance) {
            status = "On resonance floor";
        } else {
            status = tower->onPad ? "Afloat" : (tower->landedFromPad ? "Landed from float pad" : "Normal");
        }
    }
    line(197, status, 13, tower->IsFrozen() ? kIce : kMuted);
    if (onResonance) {
        const float meter = tower->ResonanceMeter();
        const glm::vec4 color = tower->IsStunned() ? kGold : kResonanceAccent;
        const auto percent = std::to_string(static_cast<int>(std::lround(meter * 100.0F)));
        line(211, std::string(tower->IsStunned() ? "STUNNED  " : "Corruption  ") +
                  percent + "%  |  Spread suppressed", 13, color);
        const HudRect track{left, panel.y + 228.0F * s, panel.width - 28.0F * s, 4.0F * s};
        Quad(track, kTrack);
        Quad({track.x, track.y, track.width * meter, track.height}, color);
    } else {
        switch (game.TowerFloor(*tower)) {
            case TileEffect::Originium: line(214, "Originium  -1 HP/s  |  +1 attack", 12, kGold); break;
            case TileEffect::Heal: line(214, "Healing floor  +1 HP/s", 12, kBoxAccent); break;
            case TileEffect::Haste: line(214, "Haste floor  -35% shot interval", 12, kPadAccent); break;
            case TileEffect::None: break;
        }
    }

    const HudRect button = layout.retreat;
    const bool active = game.IsPlaying();
    Quad(button, !active ? kTrack : (button.Contains(cursor) ? glm::vec4{0.72F, 0.26F, 0.21F, 1.0F}
                                                           : glm::vec4{0.53F, 0.18F, 0.17F, 1.0F}));
    Text({button.x + 10.0F * s, button.y + 5.0F * s}, "Retreat  [X]", 17.0F * s, kText);
    const std::string refund = "+" + std::to_string(RetreatRefund(preset)) + " COST";
    Text({button.x + button.width - 10.0F * s - TextWidth(refund, 14.0F * s), button.y + 7.0F * s},
         refund, 14.0F * s, active ? kGold : kMuted);
}

void HudRenderer::DrawEnemyDetails(const Game& game, const Game::Enemy& enemy, const HudLayout& layout) {
    const float s = layout.scale;
    const auto panel = layout.panel;
    const float left = panel.x + 14.0F * s;
    const auto line = [&](float y, std::string_view text, float size, glm::vec4 color) {
        Text({left, panel.y + y * s}, text, size * s, color);
    };
    const int weight = game.EffectiveWeight(enemy);
    const auto type = EnemyStatsOf(enemy.archetype).name;
    Quad(panel, kPanel);
    Quad({panel.x, panel.y, panel.width, 3.0F * s}, enemy.isFlying ? kIce : kGold);
    line(10, "ENEMY RECON", 12, kGold);
    if (enemy.isFlying) {
        Text({panel.x + panel.width - 78.0F * s, panel.y + 8.0F * s}, L"飞行单位", 14.0F * s, kIce);
    }
    line(27, type, 26, kText);
    line(64, "HP  " + std::to_string(enemy.health) + " / " + std::to_string(enemy.MaxHealth()), 18, kText);
    const HudRect health{left, panel.y + 92.0F * s, panel.width - 28.0F * s, 5.0F * s};
    Quad(health, kTrack);
    Quad({health.x, health.y, health.width * enemy.health / enemy.MaxHealth(), health.height}, kDanger);
    line(107, "Weight  " + std::to_string(enemy.baseWeight) + " base / " + std::to_string(weight) + " effective", 15, kText);
    line(130, enemy.isFlying ? "Anti-air: Fan / Frost only"
                             : (weight == 1 ? "Lv. 1 push / pull: yes" : "Lv. 1 push / pull: blocked"), 15,
         enemy.isFlying ? kIce : kMuted);
    line(151, enemy.isFlying ? "Ignores ground & pits" : (weight < enemy.baseWeight ? "Lightened" : "Normal weight"), 14, kPadAccent);
    if (!enemy.isFlying && enemy.pitImmune) {
        Text({panel.x + 163.0F * s, panel.y + 151.0F * s}, "Pit immune", 14.0F * s, kGold);
    }
    line(177, enemy.isFlying ? (enemy.waypointWaitRemaining > 0.0F ? "Hovering / waiting" : "Flying")
                             : (enemy.blockedBy ? "Blocked / melee" : (enemy.forced ? "Displaced" :
                                (enemy.waypointWaitRemaining > 0.0F ? "Waiting at waypoint" : "Moving"))), 15, kText);
    const auto cell = game.Grid().WorldToCell(enemy.position);
    std::string environment;
    if (game.IsEmpowered(enemy)) {
        environment = "Dark boost";
    } else if (cell && game.IsFlooded(*cell)) {
        environment = "Flooded";
    } else if (game.GetEnvironment().State() == EnvironmentState::Freeze) {
        environment = "Cold slow";
    }
    if (enemy.slowedRemaining > 0.0F) {
        environment += environment.empty() ? "Slowed" : " / Slowed";
    }
    line(201, environment, 14, kPadAccent);
    switch (game.EnemyFloor(enemy)) {
        case TileEffect::Originium: line(223, "Originium  |  HP drain, attack +1", 14, kGold); break;
        case TileEffect::Haste: line(223, "Haste  |  +40% movement speed", 14, kPadAccent); break;
        default: break;
    }
}

void HudRenderer::DrawTerrainDetails(const Game& game, const Deployment& deployment,
                                     const HudLayout& layout, glm::vec2 cursor) {
    const float s = layout.scale;
    const auto panel = layout.panel;
    const auto stage = deployment.Stage();
    const float left = panel.x + 14.0F * s;
    const auto line = [&](float y, std::string_view text, float size, glm::vec4 color) {
        Text({left, panel.y + y * s}, text, size * s, color);
    };
    Quad(panel, kPanel);
    Quad({panel.x, panel.y, panel.width, 3.0F * s}, kPadAccent);
    line(10, stage == DeploymentStage::PadHover ? "DEPLOYMENT CARD" : "TERRAIN OBJECT", 12, kPadAccent);
    if (stage == DeploymentStage::InspectingFloor) {
        const auto cell = *deployment.InspectedCell();
        const auto& tile = game.Grid().At(cell);
        line(69, "Column " + std::to_string(cell.x + 1) + " / Row " + std::to_string(cell.z + 1), 15, kMuted);
        if (game.HasResonance(cell)) {
            line(27, "Resonance Floor", 26, kText);
            const bool suppressed = game.IsResonanceSuppressed(cell);
            const float progress = game.ResonanceSpreadProgress(cell);
            line(105, suppressed ? "Spread suppressed" : "Active spread", 17, kResonanceAccent);
            line(133, "Spread progress  " + std::to_string(static_cast<int>(progress * 100.0F)) + "%", 15, kText);
            const HudRect track{left, panel.y + 156.0F * s, panel.width - 28.0F * s, 5.0F * s};
            Quad(track, kTrack);
            Quad({track.x, track.y, track.width * progress, track.height}, kResonanceAccent);
            line(175, "A deployed tower stops the spread.", 15, kMuted);
            line(224, "Tide washes away covered resonance.", 15, kPadAccent);
        } else if (tile.kind == TileKind::Pit) {
            line(27, "Pit", 26, kText);
            line(108, "Lethal to enemies pushed or pulled in.", 16, kDanger);
            line(137, "Pit-immune enemies stop at the rim.", 15, kMuted);
            line(166, "Towers aboard a pad fall at low tide.", 15, kMuted);
        } else if (tile.effect == TileEffect::Originium) {
            line(27, "Originium Floor", 26, kText);
            line(108, "Tower: +1 attack, -1 HP per second.", 15, kGold);
            line(137, "Enemy: +1 attack and periodic HP loss.", 15, kMuted);
            line(166, "First enemy tick after 0.30 seconds.", 15, kMuted);
        } else if (tile.effect == TileEffect::Heal) {
            line(27, "Healing Floor", 26, kText);
            line(108, "Tower: +1 HP per second, up to max HP.", 15, kBoxAccent);
            line(137, "Works during darkness and storms.", 15, kMuted);
        } else if (tile.effect == TileEffect::Haste) {
            line(27, "Haste Floor", 26, kText);
            line(108, "Tower: 35% shorter shot interval.", 15, kPadAccent);
            line(137, "Enemy: +40% movement speed.", 15, kMuted);
        }
        line(203, game.IsFlooded(cell) ? "Flooded" : "Exposed", 15, kPadAccent);
    } else if (stage == DeploymentStage::InspectingPillar) {
        const auto* pillar = game.FindPillar(*deployment.InspectedCell());
        if (!pillar) {
            return;
        }
        line(27, "Stone Pillar", 26, kText);
        line(78, "HP  " + std::to_string(pillar->health) + " / " +
             std::to_string(Game::kPillarHealth), 19, kText);
        line(119, pillar->fallStep ? "Falling" : (pillar->health == 0 ? "Unstable: next hit topples it"
             : "Target with a tower facing this tile."), 15, kGold);
        line(151, "Falls away from the attacking tower.", 15, kMuted);
        line(176, "Impact crushes enemies across two tiles.", 15, kMuted);
    } else if (stage == DeploymentStage::InspectingRock) {
        line(27, "Fallen Rock", 26, kText);
        line(83, "Blocks its tile until removed.", 18, kText);
        line(118, "Removing it recalculates routes.", 15, kMuted);
        const auto button = layout.retreat;
        const bool active = game.IsPlaying();
        Quad(button, !active ? kTrack : (button.Contains(cursor) ? glm::vec4{0.72F, 0.26F, 0.21F, 1.0F}
                                                               : glm::vec4{0.53F, 0.18F, 0.17F, 1.0F}));
        Text({button.x + 10.0F * s, button.y + 5.0F * s}, "Remove Rock  [X]", 17.0F * s, kText);
    } else {
        line(27, "Float Pad", 26, kText);
        if (stage == DeploymentStage::InspectingPad) {
            line(55, "Afloat", 14, kPadAccent);
        }
        line(77, "Supports either tower type above water.", 16, kText);
        line(110, "Place only on flooded ground or a pit.", 15, kMuted);
        line(151, "Ebb: towers survive on buildable ground.", 15, kPadAccent);
        line(174, "Pits and unbuildable ground are lethal.", 15, kDanger);
    }
}

void HudRenderer::DrawBoxDetails(const Game& game, const Deployment& deployment,
                                 const HudLayout& layout, glm::vec2 cursor) {
    const float s = layout.scale;
    const HudRect panel = layout.panel;
    const bool placed = deployment.Stage() == DeploymentStage::InspectingBox;
    const float left = panel.x + 14.0F * s;
    const auto line = [&](float y, std::string_view text, float size, glm::vec4 color) {
        Text({left, panel.y + y * s}, text, size * s, color);
    };
    Quad(panel, kPanel);
    Quad({panel.x, panel.y, panel.width, 3.0F * s}, kBoxAccent);
    line(10, placed ? "PLACED OBSTACLE" : "DEPLOYMENT CARD", 12, kBoxAccent);
    line(27, "Route Box", 26, kText);
    line(64, "Blocks a road tile and redirects enemies.", 15, kMuted);
    Quad({left, panel.y + 90.0F * s, panel.width - 28.0F * s, s}, kTrack);
    line(101, "Available  " + std::to_string(game.AvailableBoxes()) + " / " +
         std::to_string(Game::kMaxBoxes), 19, kBoxAccent);
    line(140, placed ? "Retreat frees this tile and one slot." : "Place on a road tile with two gold marks.",
         15, kText);
    line(163, placed ? "Paths update immediately." : "Keep a route open for every enemy.", 15, kMuted);
    line(193, "V / Tab  Toggle enemy routes", 15, kMuted);
    if (placed) {
        const auto button = layout.retreat;
        const bool active = game.IsPlaying();
        Quad(button, !active ? kTrack : (button.Contains(cursor) ? glm::vec4{0.72F, 0.26F, 0.21F, 1.0F}
                                                               : glm::vec4{0.53F, 0.18F, 0.17F, 1.0F}));
        Text({button.x + 10.0F * s, button.y + 5.0F * s}, "Retreat  [X]", 17.0F * s, kText);
        const std::string refund = "+1 BOX";
        Text({button.x + button.width - 10.0F * s - TextWidth(refund, 14.0F * s), button.y + 7.0F * s},
             refund, 14.0F * s, active ? kBoxAccent : kMuted);
    }
}

namespace {

const char* ClassDisplayName(td::TowerClass cls) {
    switch (cls) {
        case td::TowerClass::Sniper:     return "Sniper";
        case td::TowerClass::Caster:     return "Caster";
        case td::TowerClass::Guard:      return "Guard";
        case td::TowerClass::Defender:   return "Defender";
        case td::TowerClass::Vanguard:   return "Vanguard";
        case td::TowerClass::Medic:      return "Medic";
        case td::TowerClass::Supporter:  return "Supporter";
        case td::TowerClass::Specialist: return "Specialist";
        case td::TowerClass::Count:      break;
    }
    return "Tower";
}

const char* ModeDisplayName(td::TowerMode mode) {
    switch (mode) {
        case td::TowerMode::Sniper_Precision:     return "Precision";
        case td::TowerMode::Sniper_Fan:           return "Fan";
        case td::TowerMode::Sniper_Pierce:        return "Pierce";
        case td::TowerMode::Caster_Focus:         return "Focus";
        case td::TowerMode::Caster_Disperse:      return "Disperse";
        case td::TowerMode::Supporter_Silence:    return "Silence";
        case td::TowerMode::Supporter_Weightless: return "Weightless";
        case td::TowerMode::Specialist_Push:      return "Push";
        case td::TowerMode::Specialist_Pull:      return "Pull";
        case td::TowerMode::Default:              break;
    }
    return "Default";
}

const char* SkillDisplayName(td::TowerClass cls, td::TowerMode mode) {
    switch (cls) {
        case td::TowerClass::Sniper:
            if (mode == td::TowerMode::Sniper_Fan) return "Fan Overload";
            if (mode == td::TowerMode::Sniper_Pierce) return "Pierce Overload";
            return "Precision Overload";
        case td::TowerClass::Caster:     return "Twin Beam";
        case td::TowerClass::Guard:      return "Blade Release";
        case td::TowerClass::Defender:   return "Barrier Surge";
        case td::TowerClass::Vanguard:   return "Stampede";
        case td::TowerClass::Medic:      return "Emerald Veil";
        case td::TowerClass::Supporter:  return "Snow Pulse";
        case td::TowerClass::Specialist:
            return mode == td::TowerMode::Specialist_Pull ? "Hard Pull" : "Hard Push";
        case td::TowerClass::Count:      break;
    }
    return "技能";
}

} // namespace

void HudRenderer::DrawClassDetails(const Game& game, const Game::Tower& tower, const HudLayout& layout,
                                   glm::vec2 cursor) {
    const float s = layout.scale;
    const HudRect panel = layout.panel;
    const float left = panel.x + 14.0F * s;
    const auto line = [&](float y, std::string_view text, float size, glm::vec4 color) {
        Text({left, panel.y + y * s}, text, size * s, color);
    };
    Quad(panel, kPanel);
    Quad({panel.x, panel.y, panel.width, 3.0F * s}, kIce);
    line(27, ClassDisplayName(tower.cls), 23, kText);
    const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
    const auto next = td::NextTowerMode(tower.cls, mode);
    if (next != td::TowerMode::Default) {
        line(58, ModeDisplayName(mode), 15, kGold);
    }
    Quad({left, panel.y + 82.0F * s, panel.width - 28.0F * s, s}, kTrack);
    line(90, "HP  " + std::to_string(tower.health) + " / " + std::to_string(Game::kTowerHealth), 16, kText);
    line(114, "Block  " + std::to_string(game.BlockedCount(tower.placement.cell)) + " / " +
              std::to_string(game.TowerBlockCapacity(tower)), 15, kText);
    if (tower.combat.emeraldVeilSec > 0.0F) {
        Text({panel.x + panel.width - 14.0F * s - TextWidth("VEIL", 12.0F * s),
              panel.y + 114.0F * s}, "VEIL", 12.0F * s, glm::vec4{0.42F, 0.86F, 0.66F, 1.0F});
    }
    const float ratio = tower.combat.maxSp > 0.0F
        ? std::clamp(tower.combat.sp / tower.combat.maxSp, 0.0F, 1.0F) : 0.0F;
    const HudRect spBar{left, panel.y + 142.0F * s, panel.width - 28.0F * s, 9.0F * s};
    Quad(spBar, kTrack);
    Quad({spBar.x, spBar.y, spBar.width * ratio, spBar.height}, kGold);
    if (tower.cls == td::TowerClass::Guard) {
        Quad({spBar.x + spBar.width * 0.4F, spBar.y - 3.0F * s, 2.0F * s, spBar.height + 6.0F * s}, kIce);
        line(156, "Blade " + std::to_string(static_cast<int>(ratio * 100.0F)) + "%  (40% = draw)", 14, kText);
    } else {
        line(156, "SP " + std::to_string(static_cast<int>(tower.combat.sp)) + " / " +
                  std::to_string(static_cast<int>(tower.combat.maxSp)), 14, kText);
    }
    if (next != td::TowerMode::Default) {
        if (tower.combat.modeSwitchCdSec > 0.0F) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "Switch cd %.1fs", static_cast<double>(tower.combat.modeSwitchCdSec));
            line(178, buf, 12, kDanger);
        } else {
            line(178, std::string("Next  ") + ModeDisplayName(next), 12, kMuted);
        }
    }
    const bool ready = td::CanActivateSkill(tower.combat);
    const bool active = tower.combat.skillActive || tower.combat.state == td::TowerState::SkillStart;
    line(200, std::string(SkillDisplayName(tower.cls, mode)) + (active ? "  ACTIVE" : ""), 14,
         active ? glm::vec4{0.42F, 0.86F, 0.66F, 1.0F} : (ready ? kGold : kMuted));
    line(219, "Retreat refund  +" + std::to_string(tower.paidCost / 2), 12, kMuted);
    const auto button = [&](HudRect rect, const char* label, glm::vec4 accent, bool enabled) {
        Quad(rect, enabled && rect.Contains(cursor) ? glm::vec4{0.16F, 0.25F, 0.34F, 1.0F} : kTrack);
        const float size = 12.0F * s;
        Text({rect.x + (rect.width - TextWidth(label, size)) * 0.5F, rect.y + 7.0F * s},
             label, size, enabled ? accent : kMuted);
    };
    if (next != td::TowerMode::Default) {
        button(layout.classMode, "Mode [C]", kIce, td::CanSwitchTowerMode(tower.combat, next));
    }
    button(layout.classSkill, "Skill [Z]", kGold, ready);
    button(layout.classRetreat, "Retreat [X]", kDanger, true);
}
