#pragma once

#include "core/graphics_settings.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <cstdint>

namespace Planets {

class TAARenderer {
public:
    TAARenderer();
    ~TAARenderer();

    TAARenderer(const TAARenderer&) = delete;
    TAARenderer& operator=(const TAARenderer&) = delete;

    // Da chiamare PRIMA di renderizzare la scena 3D: imposta il jitter sub-pixel su Camera se TAA attivo (0,0 altrimenti)
    void PrepareFrame(Camera& camera,
                      uint32_t viewportWidth,
                      uint32_t viewportHeight,
                      const GraphicsSettings& settings);

    // Risolve TAA combinando hdrColorTexId con la storia ping-pong (GL_RGBA16F).
    // Ritorna l'ID della texture HDR risolta (oppure hdrColorTexId invariato se TAA == Off).
    uint32_t Resolve(const Camera& camera,
                     uint32_t hdrColorTexId,
                     uint32_t sceneDepthTexId,
                     uint32_t viewportWidth,
                     uint32_t viewportHeight,
                     const GraphicsSettings& settings);

    void ResetHistory() { m_hasHistory = false; }
    bool IsActive() const { return m_active; }
    uint32_t GetFrameIndex() const { return m_frameIndex; }

private:
    void RebuildTargets(uint32_t width, uint32_t height);
    void DestroyTargets();
    static float Halton(uint32_t index, uint32_t base);

    GLuint m_emptyVao = 0;
    GLuint m_histTex[2] = { 0, 0 };
    GLuint m_histFbo[2] = { 0, 0 };
    int    m_histIdx = 0;

    uint32_t m_width = 0;
    uint32_t m_height = 0;
    uint32_t m_frameIndex = 0;
    bool     m_active = false;
    bool     m_hasHistory = false;

    glm::vec2  m_currentJitterUV{ 0.0f, 0.0f };
    glm::dvec3 m_prevCamPos{ 0.0 };
    glm::mat4  m_prevUnjitteredVP{ 1.0f };

    Shader m_shader;
};

} // namespace Planets
