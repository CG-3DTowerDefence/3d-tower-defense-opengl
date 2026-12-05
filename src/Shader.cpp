#include "Shader.h"

#include <glm/gtc/type_ptr.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("无法打开着色器文件: " + path.u8string());
    }

    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

std::string GetShaderLog(GLuint shader) {
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    if (length <= 0) {
        return {};
    }

    std::string log(static_cast<std::size_t>(length), '\0');
    glGetShaderInfoLog(shader, length, nullptr, log.data());
    return log;
}

std::string GetProgramLog(GLuint program) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    if (length <= 0) {
        return {};
    }

    std::string log(static_cast<std::size_t>(length), '\0');
    glGetProgramInfoLog(program, length, nullptr, log.data());
    return log;
}

GLuint CompileStage(GLenum stage, const std::string& source,
                    const std::filesystem::path& path) {
    const GLuint shader = glCreateShader(stage);
    const char* sourcePtr = source.c_str();
    glShaderSource(shader, 1, &sourcePtr, nullptr);
    glCompileShader(shader);

    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success != GL_TRUE) {
        const std::string log = GetShaderLog(shader);
        glDeleteShader(shader);
        throw std::runtime_error("着色器编译失败 (" + path.u8string() + "):\n" + log);
    }

    return shader;
}

} // namespace

Shader::Shader(const std::filesystem::path& vertexPath,
               const std::filesystem::path& fragmentPath) {
    const std::string vertexSource = ReadFile(vertexPath);
    const std::string fragmentSource = ReadFile(fragmentPath);

    const GLuint vertexShader = CompileStage(GL_VERTEX_SHADER, vertexSource, vertexPath);
    GLuint fragmentShader = 0;

    try {
        fragmentShader = CompileStage(GL_FRAGMENT_SHADER, fragmentSource, fragmentPath);

        m_program = glCreateProgram();
        glAttachShader(m_program, vertexShader);
        glAttachShader(m_program, fragmentShader);
        glLinkProgram(m_program);

        GLint success = GL_FALSE;
        glGetProgramiv(m_program, GL_LINK_STATUS, &success);
        if (success != GL_TRUE) {
            throw std::runtime_error("着色器链接失败:\n" + GetProgramLog(m_program));
        }
    } catch (...) {
        glDeleteShader(vertexShader);
        if (fragmentShader != 0) {
            glDeleteShader(fragmentShader);
        }
        if (m_program != 0) {
            glDeleteProgram(m_program);
            m_program = 0;
        }
        throw;
    }

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
}

Shader::~Shader() {
    if (m_program != 0) {
        glDeleteProgram(m_program);
    }
}

Shader::Shader(Shader&& other) noexcept
    : m_program(std::exchange(other.m_program, 0)) {}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        if (m_program != 0) {
            glDeleteProgram(m_program);
        }
        m_program = std::exchange(other.m_program, 0);
    }
    return *this;
}

void Shader::Use() const {
    glUseProgram(m_program);
}

void Shader::SetInt(const char* name, int value) const {
    glUniform1i(glGetUniformLocation(m_program, name), value);
}

void Shader::SetFloat(const char* name, float value) const {
    glUniform1f(glGetUniformLocation(m_program, name), value);
}

void Shader::SetVec3(const char* name, const glm::vec3& value) const {
    glUniform3fv(glGetUniformLocation(m_program, name), 1, glm::value_ptr(value));
}

void Shader::SetVec4(const char* name, const glm::vec4& value) const {
    glUniform4fv(glGetUniformLocation(m_program, name), 1, glm::value_ptr(value));
}

void Shader::SetMat4(const char* name, const glm::mat4& value) const {
    glUniformMatrix4fv(glGetUniformLocation(m_program, name), 1, GL_FALSE,
                       glm::value_ptr(value));
}

void Shader::SetMat4Array(const char* name, const glm::mat4* values,
                          int count) const {
    if (count <= 0 || values == nullptr) {
        return;
    }
    glUniformMatrix4fv(glGetUniformLocation(m_program, name), count, GL_FALSE,
                       glm::value_ptr(values[0]));
}
