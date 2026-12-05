#include "SelectionCorners.h"

#include <array>

namespace {

constexpr GLsizei kBoxVertices = 8 * 3 * 2;
constexpr GLsizei kFlatVertices = 4 * 2 * 2;

auto MakeSegments() {
    std::array<glm::vec3, kBoxVertices + kFlatVertices> vertices{};
    std::size_t index = 0;
    const auto leg = [&](glm::vec3 corner, int axis) {
        vertices[index++] = corner;
        corner[axis] *= 0.48F;
        vertices[index++] = corner;
    };
    for (const float x : {-0.5F, 0.5F}) {
        for (const float y : {-0.5F, 0.5F}) {
            for (const float z : {-0.5F, 0.5F}) {
                for (int axis = 0; axis < 3; ++axis) {
                    leg({x, y, z}, axis);
                }
            }
        }
    }
    for (const float x : {-0.5F, 0.5F}) {
        for (const float z : {-0.5F, 0.5F}) {
            leg({x, 0.0F, z}, 0);
            leg({x, 0.0F, z}, 2);
        }
    }
    return vertices;
}

} // namespace

SelectionCorners::SelectionCorners(const std::filesystem::path& shaderDir)
    : m_shader(shaderDir / "selection.vert", shaderDir / "selection.frag") {
    const auto vertices = MakeSegments();
    glCreateBuffers(1, &m_vertices);
    glNamedBufferStorage(m_vertices, sizeof(vertices), vertices.data(), 0);
    glCreateVertexArrays(1, &m_vao);
    glVertexArrayVertexBuffer(m_vao, 0, m_vertices, 0, sizeof(glm::vec3));
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_vao, 0, 0);
    glEnableVertexArrayAttrib(m_vao, 0);
}

SelectionCorners::~SelectionCorners() {
    glDeleteVertexArrays(1, &m_vao);
    glDeleteBuffers(1, &m_vertices);
}

void SelectionCorners::Draw(const glm::mat4& transform, bool flat) const {
    const GLboolean depthTest = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean blending = glIsEnabled(GL_BLEND);
    GLboolean depthWrite = GL_TRUE;
    GLint program = 0, vao = 0;
    GLint srcRGB = 0, dstRGB = 0, srcAlpha = 0, dstAlpha = 0;
    GLint equationRGB = 0, equationAlpha = 0;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_BLEND_SRC_RGB, &srcRGB);
    glGetIntegerv(GL_BLEND_DST_RGB, &dstRGB);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRGB);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    m_shader.Use();
    m_shader.SetMat4("uTransform", transform);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_LINES, flat ? kBoxVertices : 0, flat ? kFlatVertices : kBoxVertices);

    glBindVertexArray(static_cast<GLuint>(vao));
    glUseProgram(static_cast<GLuint>(program));
    glBlendEquationSeparate(equationRGB, equationAlpha);
    glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha);
    if (!blending) glDisable(GL_BLEND);
    glDepthMask(depthWrite);
    if (depthTest) glEnable(GL_DEPTH_TEST);
}
