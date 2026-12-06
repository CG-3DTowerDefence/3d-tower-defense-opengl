#pragma once

#include <glad/glad.h>

#include <cstdint>
#include <vector>

struct Vertex {
    float position[3];
    float color[3];
    float normal[3];
    float uv[2]{0.0F, 0.0F};
    float tangent[4]{1.0F, 0.0F, 0.0F, 1.0F};
};

// 拥有 VAO/VBO/EBO 的索引网格。
// 构造函数上传数据；析构函数释放显存对象。只能移动，不能拷贝。
class Mesh {
public:
    Mesh(std::vector<Vertex> vertices, std::vector<std::uint32_t> indices,
         GLenum primitive);
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    void Draw() const;

private:
    GLuint m_vertexArray = 0;
    GLuint m_vertexBuffer = 0;
    GLuint m_indexBuffer = 0;
    GLsizei m_indexCount = 0;
    GLenum m_primitive = GL_TRIANGLES;
};
