#pragma once

#include "Deployment.h"
#include "HudLayout.h"
#include "Shader.h"

#include <string_view>
#include <vector>

class HudRenderer {
public:
    explicit HudRenderer(const std::filesystem::path& shaderDir);
    ~HudRenderer();

    HudRenderer(const HudRenderer&) = delete;
    HudRenderer& operator=(const HudRenderer&) = delete;

    void Draw(const Game& game, const Deployment& deployment, const HudLayout& layout,
              glm::vec2 cursor, int width, int height, const char* partyStatus);

private:
    struct Vertex {
        glm::vec2 position;
        glm::vec2 uv;
        glm::vec4 color;
    };

    void Quad(HudRect rect, glm::vec4 color, glm::vec4 uv = glm::vec4{-1.0F});
    void Text(glm::vec2 position, std::string_view text, float size, glm::vec4 color);
    void Text(glm::vec2 position, std::wstring_view text, float size, glm::vec4 color);
    void DrawGlyph(glm::vec2& position, wchar_t ch, float ratio, const glm::vec4& color);
    float TextWidth(std::string_view text, float size) const;
    void DrawCards(const Game& game, const Deployment& deployment, const HudLayout& layout,
                   glm::vec2 cursor, bool classes8);
    void DrawClassDetails(const Game& game, const Game::Tower& tower, const HudLayout& layout,
                          glm::vec2 cursor);
    void DrawDetails(const Game& game, const Deployment& deployment, const HudLayout& layout,
                     glm::vec2 cursor);
    void DrawBoxDetails(const Game& game, const Deployment& deployment, const HudLayout& layout,
                        glm::vec2 cursor);
    void DrawTerrainDetails(const Game& game, const Deployment& deployment, const HudLayout& layout,
                            glm::vec2 cursor);
    void DrawEnemyDetails(const Game& game, const Game::Enemy& enemy, const HudLayout& layout);

    Shader m_shader;
    GLuint m_font = 0;
    GLuint m_vao = 0;
    GLuint m_buffer = 0;
    std::vector<float> m_advances;
    std::vector<Vertex> m_vertices;
};
