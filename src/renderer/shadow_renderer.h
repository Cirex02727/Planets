#pragma once

#include "core/graphics_settings.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>

namespace Planets {

struct ShadowCascadeData {
    glm::mat4 lightView{ 1.0f };
    glm::mat4 lightProj{ 1.0f };
    glm::mat4 lightViewProj{ 1.0f };
    glm::vec3 minBounds{ 0.0f };
    glm::vec3 maxBounds{ 0.0f };
    float     splitDepth = 0.0f;
};

class ShadowRenderer {
public:
    static constexpr int kMaxCascades = 4;

    ShadowRenderer();
    ~ShadowRenderer();

    ShadowRenderer(const ShadowRenderer&) = delete;
    ShadowRenderer& operator=(const ShadowRenderer&) = delete;

    // Aggiorna la risoluzione/numero cascade in base a GraphicsSettings e calcola le matrici camera-relative
    void BeginFrame(const Camera& camera,
                    const glm::vec3& sunDir,
                    const GraphicsSettings& settings,
                    float nearClip = 0.5f);

    void BindCascade(int cascadeIndex);
    void EndFrame();

    bool IsActive() const { return m_activeCascades > 0; }
    int GetCascadeCount() const { return m_activeCascades; }
    int GetQualityMode() const { return m_qualityMode; } // 0 = Off, 1 = Low, 2 = High
    uint32_t GetShadowMapArrayID() const { return m_depthArrayTex; }

    const ShadowCascadeData& GetCascade(int idx) const { return m_cascades[idx]; }
    const std::array<glm::mat4, kMaxCascades>& GetLightViewProjArray() const { return m_lightViewProjArray; }
    const std::array<float, kMaxCascades>& GetCascadeSplits() const { return m_cascadeSplits; }

    Shader& GetTerrainShader() { return m_terrainShader; }
    Shader& GetPropShader() { return m_propShader; }

private:
    void RebuildTargets(int cascadeCount, int resolution);
    void DestroyTargets();

    GLuint m_fbo = 0;
    GLuint m_depthArrayTex = 0;

    int m_activeCascades = 0;
    int m_resolution = 0;
    int m_qualityMode = 0;

    std::array<ShadowCascadeData, kMaxCascades> m_cascades{};
    std::array<glm::mat4, kMaxCascades> m_lightViewProjArray{};
    std::array<float, kMaxCascades> m_cascadeSplits{};

    Shader m_terrainShader;
    Shader m_propShader;
};

} // namespace Planets
