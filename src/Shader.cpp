#include "Shader.h"

#include <glm/gtc/type_ptr.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

std::string ReadFile(const std::filesystem::path& path, int depth = 0) {
    if (depth > 12) {
        throw std::runtime_error("着色器 include 嵌套过深: " + path.u8string());
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("无法打开着色器文件: " + path.u8string());
    }

    std::string content;
    std::string line;
    while (std::getline(file, line)) {
        const auto start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line.compare(start, 8, "#include") == 0) {
            const auto quote = line.find('"', start + 8);
            const auto end = quote == std::string::npos ? quote : line.find('"', quote + 1);
            if (end == std::string::npos) {
                throw std::runtime_error("无效的着色器 include: " + path.u8string());
            }
            content += ReadFile(path.parent_path() / line.substr(quote + 1, end - quote - 1), depth + 1);
        } else {
            content += line + '\n';
        }
    }
    return content;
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

GLuint LinkStages(const std::vector<GLuint>& stages) {
    const GLuint program = glCreateProgram();
    for (const GLuint s : stages) {
        if (s != 0) {
            glAttachShader(program, s);
        }
    }
    glLinkProgram(program);
    GLint success = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (success != GL_TRUE) {
        const auto log = GetProgramLog(program);
        glDeleteProgram(program);
        throw std::runtime_error("着色器链接失败:\n" + log);
    }
    return program;
}

} // namespace

Shader* Shader::s_first = nullptr;
bool Shader::s_reloading = false;

Shader::Shader(const std::filesystem::path& vertexPath,
               const std::filesystem::path& fragmentPath,
               const std::string& fragmentDefines)
    : Shader({{GL_VERTEX_SHADER, vertexPath, {}}, {GL_FRAGMENT_SHADER, fragmentPath, fragmentDefines}}) {}

Shader::Shader(const std::filesystem::path& vertexPath,
               const std::filesystem::path& tessControlPath,
               const std::filesystem::path& tessEvalPath,
               const std::filesystem::path& fragmentPath)
    : Shader({{GL_VERTEX_SHADER, vertexPath, {}}, {GL_TESS_CONTROL_SHADER, tessControlPath, {}},
              {GL_TESS_EVALUATION_SHADER, tessEvalPath, {}}, {GL_FRAGMENT_SHADER, fragmentPath, {}}}) {}

Shader::Shader(const std::filesystem::path& computePath)
    : Shader(std::vector<Stage>{{GL_COMPUTE_SHADER, computePath, {}}}) {}

Shader::Shader(std::vector<Stage> stages) : m_stages(std::move(stages)), m_program(Build()) {
    Register();
}

GLuint Shader::Build() const {
    std::vector<GLuint> compiled;
    compiled.reserve(m_stages.size());
    try {
        for (const auto& stage : m_stages) {
            auto source = ReadFile(stage.path);
            if (!stage.defines.empty()) source.insert(source.find('\n') + 1, stage.defines);
            compiled.push_back(CompileStage(stage.type, source, stage.path));
        }
        const GLuint program = LinkStages(compiled);
        for (GLuint stage : compiled) glDeleteShader(stage);
        return program;
    } catch (...) {
        for (GLuint stage : compiled) glDeleteShader(stage);
        throw;
    }
}

void Shader::Register() noexcept {
    m_next = s_first;
    if (m_next) m_next->m_previous = this;
    s_first = this;
}

void Shader::Unregister() noexcept {
    if (m_previous) m_previous->m_next = m_next;
    else s_first = m_next;
    if (m_next) m_next->m_previous = m_previous;
}

Shader::~Shader() {
    Unregister();
    if (m_program != 0) glDeleteProgram(m_program);
}

Shader::Shader(Shader&& other) noexcept
    : m_stages(std::move(other.m_stages)), m_program(std::exchange(other.m_program, 0)),
      m_uniformLocations(std::move(other.m_uniformLocations)) {
    Register();
}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        if (m_program != 0) glDeleteProgram(m_program);
        m_program = std::exchange(other.m_program, 0);
        m_stages = std::move(other.m_stages);
        m_uniformLocations = std::move(other.m_uniformLocations);
    }
    return *this;
}

bool Shader::ReloadAll(std::string& error) {
    std::vector<std::pair<Shader*, GLuint>> pending;
    for (auto* shader = s_first; shader; shader = shader->m_next) {
        if (shader->m_program) pending.emplace_back(shader, 0);
    }
    s_reloading = true;
    try {
        for (auto& [shader, program] : pending) program = shader->Build();
    } catch (const std::exception& failure) {
        s_reloading = false;
        for (const auto& entry : pending) {
            if (entry.second) glDeleteProgram(entry.second);
        }
        error = failure.what();
        return false;
    }
    s_reloading = false;
    glUseProgram(0);
    for (auto& [shader, program] : pending) {
        glDeleteProgram(std::exchange(shader->m_program, program));
        shader->m_uniformLocations.clear();
    }
    error.clear();
    return true;
}

void Shader::Use() const {
    glUseProgram(m_program);
}

GLint Shader::Location(const char* name) const {
    const auto known = m_uniformLocations.find(name);
    if (known != m_uniformLocations.end()) {
        return known->second;
    }
    return m_uniformLocations.emplace(name, glGetUniformLocation(m_program, name)).first->second;
}

void Shader::SetInt(const char* name, int value) const {
    glUniform1i(Location(name), value);
}

void Shader::SetFloat(const char* name, float value) const {
    glUniform1f(Location(name), value);
}

void Shader::SetVec3(const char* name, const glm::vec3& value) const {
    glUniform3fv(Location(name), 1, glm::value_ptr(value));
}

void Shader::SetVec4(const char* name, const glm::vec4& value) const {
    glUniform4fv(Location(name), 1, glm::value_ptr(value));
}

void Shader::SetVec4Array(const char* name, const glm::vec4* values, int count) const {
    glUniform4fv(Location(name), count, glm::value_ptr(values[0]));
}

void Shader::SetMat4(const char* name, const glm::mat4& value) const {
    glUniformMatrix4fv(Location(name), 1, GL_FALSE,
                       glm::value_ptr(value));
}

void Shader::SetMat3(const char* name, const glm::mat3& value) const {
    glUniformMatrix3fv(Location(name), 1, GL_FALSE, glm::value_ptr(value));
}

void Shader::SetMat4Array(const char* name, const glm::mat4* values,
                          int count) const {
    if (count <= 0 || values == nullptr) {
        return;
    }
    glUniformMatrix4fv(Location(name), count, GL_FALSE,
                       glm::value_ptr(values[0]));
}
