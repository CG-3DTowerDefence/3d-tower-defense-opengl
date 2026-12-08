#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

// 管理图形或计算着色器的编译、链接和 uniform 设置。
// 构造失败会抛出 std::runtime_error，并把驱动的编译日志带在异常信息里。
class Shader {
public:
    Shader(const std::filesystem::path& vertexPath,
           const std::filesystem::path& fragmentPath,
           const std::string& fragmentDefines = {});
    Shader(const std::filesystem::path& vertexPath,
           const std::filesystem::path& tessControlPath,
           const std::filesystem::path& tessEvalPath,
           const std::filesystem::path& fragmentPath);
    explicit Shader(const std::filesystem::path& computePath);
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    // 设置 uniform 前必须先调用 Use()。
    void Use() const;

    void SetInt(const char* name, int value) const;
    void SetFloat(const char* name, float value) const;
    void SetVec3(const char* name, const glm::vec3& value) const;
    void SetVec4(const char* name, const glm::vec4& value) const;
    void SetVec4Array(const char* name, const glm::vec4* values, int count) const;
    void SetMat4(const char* name, const glm::mat4& value) const;
    void SetMat3(const char* name, const glm::mat3& value) const;
    void SetMat4Array(const char* name, const glm::mat4* values, int count) const;

    GLuint Id() const { return m_program; }
    // Render-thread transaction: commit only when every program links.
    static bool ReloadAll(std::string& error);
    static bool IsReloading() { return s_reloading; }

private:
    struct Stage {
        GLenum type;
        std::filesystem::path path;
        std::string defines;
    };
    explicit Shader(std::vector<Stage> stages);
    GLuint Build() const;
    void Register() noexcept;
    void Unregister() noexcept;

    static Shader* s_first;
    static bool s_reloading;
    Shader* m_next = nullptr;
    Shader* m_previous = nullptr;
    std::vector<Stage> m_stages;
    GLint Location(const char* name) const;
    GLuint m_program = 0;
    mutable std::map<std::string, GLint, std::less<>> m_uniformLocations;
};
