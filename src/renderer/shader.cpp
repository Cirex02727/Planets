#include "plpch.h"
#include "shader.h"

#include <fstream>
#include <sstream>

namespace Planets {

static GLenum ShaderTypeFromString(const std::string& type) {
    if (type == "vertex")                       return GL_VERTEX_SHADER;
    if (type == "fragment" || type == "pixel")  return GL_FRAGMENT_SHADER;
    if (type == "geometry")                     return GL_GEOMETRY_SHADER;
    if (type == "compute")                      return GL_COMPUTE_SHADER;

    PL_CORE_ERROR("Tipo di shader sconosciuto: '{}'", type);
    return 0;
}

Shader::Shader(const std::string& filepath)
    : m_FilePath(filepath) {
    std::string source = ReadFile(filepath);
    if (!source.empty()) {
        auto shaderSources = PreProcess(source);
        Compile(shaderSources);
    }
}

Shader::Shader(const std::string& vertexPath, const std::string& fragmentPath)
    : m_FilePath(vertexPath + " + " + fragmentPath) {
    std::unordered_map<GLenum, std::string> sources;
    sources[GL_VERTEX_SHADER] = ReadFile(vertexPath);
    sources[GL_FRAGMENT_SHADER] = ReadFile(fragmentPath);

    if (!sources[GL_VERTEX_SHADER].empty() && !sources[GL_FRAGMENT_SHADER].empty()) {
        Compile(sources);
    }
}

Shader::~Shader() {
    if (m_RendererID && glfwGetCurrentContext() != nullptr) {
        glDeleteProgram(m_RendererID);
    }
}

Shader::Shader(Shader&& other) noexcept
    : m_RendererID(other.m_RendererID),
      m_FilePath(std::move(other.m_FilePath)),
      m_UniformLocationCache(std::move(other.m_UniformLocationCache)) {
    other.m_RendererID = 0;
}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        if (m_RendererID && glfwGetCurrentContext() != nullptr) {
            glDeleteProgram(m_RendererID);
        }
        m_RendererID = other.m_RendererID;
        m_FilePath = std::move(other.m_FilePath);
        m_UniformLocationCache = std::move(other.m_UniformLocationCache);
        other.m_RendererID = 0;
    }
    return *this;
}

std::string Shader::ReadFile(const std::string& filepath) {
    std::ifstream in(filepath, std::ios::in | std::ios::binary);
    if (!in) {
        PL_CORE_ERROR("Impossibile aprire il file shader: '{}'", filepath);
        return "";
    }

    std::ostringstream contents;
    contents << in.rdbuf();
    return contents.str();
}

std::unordered_map<GLenum, std::string> Shader::PreProcess(const std::string& source) {
    std::unordered_map<GLenum, std::string> shaderSources;

    const char* typeToken = "#type";
    size_t typeTokenLength = strlen(typeToken);
    size_t pos = source.find(typeToken, 0);

    while (pos != std::string::npos) {
        size_t eol = source.find_first_of("\r\n", pos);
        if (eol == std::string::npos) {
            PL_CORE_ERROR("Errore di sintassi nella direttiva #type in '{}'", m_FilePath);
            break;
        }

        size_t begin = pos + typeTokenLength + 1;
        std::string type = source.substr(begin, eol - begin);
        // Rimuove eventuali spazi finali
        type.erase(type.find_last_not_of(" \t\r\n") + 1);

        GLenum shaderType = ShaderTypeFromString(type);
        if (shaderType == 0) break;

        size_t nextLinePos = source.find_first_not_of("\r\n", eol);
        pos = source.find(typeToken, nextLinePos);

        shaderSources[shaderType] = (pos == std::string::npos)
            ? source.substr(nextLinePos)
            : source.substr(nextLinePos, pos - nextLinePos);
    }

    return shaderSources;
}

void Shader::Compile(const std::unordered_map<GLenum, std::string>& shaderSources) {
    GLuint program = glCreateProgram();
    std::vector<GLuint> shaderIDs;
    shaderIDs.reserve(shaderSources.size());

    for (const auto& [type, source] : shaderSources) {
        GLuint shader = glCreateShader(type);
        const GLchar* sourceCStr = source.c_str();
        glShaderSource(shader, 1, &sourceCStr, nullptr);
        glCompileShader(shader);

        GLint isCompiled = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &isCompiled);
        if (isCompiled == GL_FALSE) {
            GLint maxLength = 0;
            glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &maxLength);

            std::vector<GLchar> infoLog(maxLength);
            glGetShaderInfoLog(shader, maxLength, &maxLength, infoLog.data());

            glDeleteShader(shader);
            for (GLuint id : shaderIDs) glDeleteShader(id);
            glDeleteProgram(program);

            PL_CORE_ERROR("Errore compilazione shader ({}):\n{}", m_FilePath, infoLog.data());
            return;
        }

        glAttachShader(program, shader);
        shaderIDs.push_back(shader);
    }

    glLinkProgram(program);

    GLint isLinked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &isLinked);
    if (isLinked == GL_FALSE) {
        GLint maxLength = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &maxLength);

        std::vector<GLchar> infoLog(maxLength);
        glGetProgramInfoLog(program, maxLength, &maxLength, infoLog.data());

        glDeleteProgram(program);
        for (GLuint id : shaderIDs) glDeleteShader(id);

        PL_CORE_ERROR("Errore linking shader ({}):\n{}", m_FilePath, infoLog.data());
        return;
    }

    for (GLuint id : shaderIDs) {
        glDetachShader(program, id);
        glDeleteShader(id);
    }

    m_RendererID = program;
}

void Shader::Bind() const {
    glUseProgram(m_RendererID);
}

void Shader::Unbind() const {
    glUseProgram(0);
}

GLint Shader::GetUniformLocation(const std::string& name) {
    if (auto it = m_UniformLocationCache.find(name); it != m_UniformLocationCache.end()) {
        return it->second;
    }

    GLint location = glGetUniformLocation(m_RendererID, name.c_str());
    if (location == -1) {
        PL_CORE_WARN("Uniform '{}' non trovato nello shader '{}'", name, m_FilePath);
    }
    m_UniformLocationCache[name] = location;
    return location;
}

void Shader::SetInt(const std::string& name, int value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform1i(m_RendererID, loc, value);
    else { Bind(); glUniform1i(loc, value); }
}

void Shader::SetIntArray(const std::string& name, int* values, uint32_t count) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform1iv(m_RendererID, loc, count, values);
    else { Bind(); glUniform1iv(loc, count, values); }
}

void Shader::SetFloat(const std::string& name, float value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform1f(m_RendererID, loc, value);
    else { Bind(); glUniform1f(loc, value); }
}

void Shader::SetFloat2(const std::string& name, const glm::vec2& value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform2f(m_RendererID, loc, value.x, value.y);
    else { Bind(); glUniform2f(loc, value.x, value.y); }
}

void Shader::SetFloat3(const std::string& name, const glm::vec3& value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform3f(m_RendererID, loc, value.x, value.y, value.z);
    else { Bind(); glUniform3f(loc, value.x, value.y, value.z); }
}

void Shader::SetFloat4(const std::string& name, const glm::vec4& value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform4f(m_RendererID, loc, value.x, value.y, value.z, value.w);
    else { Bind(); glUniform4f(loc, value.x, value.y, value.z, value.w); }
}

void Shader::SetDouble3(const std::string& name, const glm::dvec3& value) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniform3d(m_RendererID, loc, value.x, value.y, value.z);
    else { Bind(); glUniform3d(loc, value.x, value.y, value.z); }
}

void Shader::SetMat3(const std::string& name, const glm::mat3& matrix) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniformMatrix3fv(m_RendererID, loc, 1, GL_FALSE, glm::value_ptr(matrix));
    else { Bind(); glUniformMatrix3fv(loc, 1, GL_FALSE, glm::value_ptr(matrix)); }
}

void Shader::SetMat4(const std::string& name, const glm::mat4& matrix) {
    GLint loc = GetUniformLocation(name);
    if (GLAD_GL_VERSION_4_5) glProgramUniformMatrix4fv(m_RendererID, loc, 1, GL_FALSE, glm::value_ptr(matrix));
    else { Bind(); glUniformMatrix4fv(loc, 1, GL_FALSE, glm::value_ptr(matrix)); }
}

void Shader::DispatchCompute(uint32_t numGroupsX, uint32_t numGroupsY, uint32_t numGroupsZ) const {
    Bind();
    glDispatchCompute(numGroupsX, numGroupsY, numGroupsZ);
}

} // namespace Planets
