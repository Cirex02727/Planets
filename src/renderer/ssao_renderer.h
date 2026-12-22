#pragma once

#include "core/graphics_settings.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <cstdint>

namespace Planets {

class SSAORenderer {
public:
    SSAORenderer();
    ~SSAORenderer();

    SSAORenderer(const SSAORenderer&) = delete;
    SSAORenderer& operator=(const SSAORenderer&) = delete;

    // Esegue il calcolo GTAO/SSAO + bilateral blur dalla depth buffer Reverse-Z.
    // Se settings.ssao == Off non fa nulla e GetOcclusionTextureID() ritorna una texture bianca 1x1 (AO = 1.0).
        void Execute(const Camera& camera,
                 uint32_t sceneDepthTexId,
                 uint32_t viewportWidth,
                 uint32_t viewportHeight,
                 const GraphicsSettings& settings,
                 float nearClip = 0.5f);

    // Applica l'AO al framebuffer HDR gia' bindato (solo su pixel con depth > 0.0, prima di Sky/Clouds/Atmosphere)
    void ApplyToHDR(uint32_t sceneDepthTexId, uint32_t viewportWidth, uint32_t viewportHeight, float strength = 0.70f);

    bool IsActive() const { return m_active; }
    uint32_t GetOcclusionTextureID() const { return m_active ? m_aoTex[0] : m_whiteFallbackTex; }

private:
    void RebuildTargets(uint32_t width, uint32_t height);
    void DestroyTargets();
    void DrawFullscreen() const;

    GLuint m_emptyVao = 0;
    GLuint m_whiteFallbackTex = 0;

    GLuint m_aoTex[2] = { 0, 0 };
    GLuint m_aoFbo[2] = { 0, 0 };

    uint32_t m_width = 0;
    uint32_t m_height = 0;
    bool m_active = false;

    Shader m_shader;
    Shader m_applyShader;
};

} // namespace Planets
