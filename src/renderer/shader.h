#pragma once

#include <string>
#include <unordered_map>
#include <glad/glad.h>
#include <glm/glm.hpp>

namespace Planets {

class Shader {
public:
    // Carica da un singolo file con direttive "#type vertex", "#type fragment", ecc.
    explicit Shader(const std::string& filepath);
    // Carica da file separati
    Shader(const std::string& vertexPath, const std::string& fragmentPath);
    ~Shader();

    // Disabilita copia, abilita move
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    void Bind() const;
    void Unbind() const;

    // Uniform setters
    void SetInt(const std::string& name, int value);
    void SetIntArray(const std::string& name, int* values, uint32_t count);
    void SetFloat(const std::string& name, float value);
    void SetFloat2(const std::string& name, const glm::vec2& value);
    void SetFloat3(const std::string& name, const glm::vec3& value);
    void SetFloat4(const std::string& name, const glm::vec4& value);
    void SetDouble3(const std::string& name, const glm::dvec3& value);
    void SetMat3(const std::string& name, const glm::mat3& matrix);
    void SetMat4(const std::string& name, const glm::mat4& matrix);

    // Helper per Compute Shader (utile per generare voxel / frustum culling su GPU)
    void DispatchCompute(uint32_t numGroupsX, uint32_t numGroupsY, uint32_t numGroupsZ) const;

    GLuint GetRendererID() const { return m_RendererID; }

private:
    std::string ReadFile(const std::string& filepath);
    std::unordered_map<GLenum, std::string> PreProcess(const std::string& source);
    void Compile(const std::unordered_map<GLenum, std::string>& shaderSources);
    GLint GetUniformLocation(const std::string& name);

private:
    GLuint m_RendererID = 0;
    std::string m_FilePath;
    std::unordered_map<std::string, GLint> m_UniformLocationCache;
};

} // namespace Planets
