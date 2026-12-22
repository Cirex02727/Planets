#include "plpch.h"
#include "renderer/taa_renderer.h"

#include <algorithm>

namespace Planets {

TAARenderer::TAARenderer()
    : m_shader("res/shaders/taa.glsl") {
    glCreateVertexArrays(1, &m_emptyVao);
}

TAARenderer::~TAARenderer() {
    DestroyTargets();
    if (m_emptyVao != 0) glDeleteVertexArrays(1, &m_emptyVao);
}

float TAARenderer::Halton(uint32_t index, uint32_t base) {
    float f = 1.0f;
    float r = 0.0f;
    while (index > 0) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(index % base);
        index /= base;
    }
    return r;
}

void TAARenderer::DestroyTargets() {
    for (int i = 0; i < 2; ++i) {
        if (m_histFbo[i] != 0) {
            glDeleteFramebuffers(1, &m_histFbo[i]);
            m_histFbo[i] = 0;
        }
        if (m_histTex[i] != 0) {
            glDeleteTextures(1, &m_histTex[i]);
            m_histTex[i] = 0;
        }
    }
    m_width = 0;
    m_height = 0;
    m_hasHistory = false;
}

void TAARenderer::RebuildTargets(uint32_t width, uint32_t height) {
    DestroyTargets();
    m_width = std::max(1u, width);
    m_height = std::max(1u, height);

    for (int i = 0; i < 2; ++i) {
        glCreateTextures(GL_TEXTURE_2D, 1, &m_histTex[i]);
        glTextureStorage2D(m_histTex[i], 1, GL_RGBA16F, static_cast<GLsizei>(m_width), static_cast<GLsizei>(m_height));
        glTextureParameteri(m_histTex[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(m_histTex[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(m_histTex[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(m_histTex[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glCreateFramebuffers(1, &m_histFbo[i]);
        glNamedFramebufferTexture(m_histFbo[i], GL_COLOR_ATTACHMENT0, m_histTex[i], 0);
    }
}

void TAARenderer::PrepareFrame(Camera& camera,
                               uint32_t viewportWidth,
                               uint32_t viewportHeight,
                               const GraphicsSettings& settings) {
    if (settings.antiAliasing != AntiAliasingMode::TAA || viewportWidth == 0 || viewportHeight == 0) {
        if (m_active) {
            camera.SetSubPixelJitter({ 0.0f, 0.0f });
            m_active = false;
            m_hasHistory = false;
        }
        m_currentJitterUV = { 0.0f, 0.0f };
        return;
    }

    m_active = true;
    m_frameIndex = (m_frameIndex + 1u) % 8u;
    const uint32_t sampleIdx = m_frameIndex + 1u; // 1..8

    // Offset sub-pixel in [-0.5 .. +0.5] pixel
    const float jx = Halton(sampleIdx, 2u) - 0.5f;
    const float jy = Halton(sampleIdx, 3u) - 0.5f;

    m_currentJitterUV = glm::vec2(jx / static_cast<float>(viewportWidth),
                                  jy / static_cast<float>(viewportHeight));

    // In NDC [-1..1] la larghezza dello schermo e' 2.0, quindi ndcJitter = 2.0 * uvJitter
    camera.SetSubPixelJitter(m_currentJitterUV * 2.0f);
}

uint32_t TAARenderer::Resolve(const Camera& camera,
                              uint32_t hdrColorTexId,
                              uint32_t sceneDepthTexId,
                              uint32_t viewportWidth,
                              uint32_t viewportHeight,
                              const GraphicsSettings& settings) {
    if (settings.antiAliasing != AntiAliasingMode::TAA || viewportWidth == 0 || viewportHeight == 0) {
        return hdrColorTexId;
    }

    if (m_histTex[0] == 0 || m_width != viewportWidth || m_height != viewportHeight) {
        RebuildTargets(viewportWidth, viewportHeight);
    }

    const glm::dvec3 currCamPos = camera.GetPosition();
    const glm::dvec3 camDeltaD  = currCamPos - m_prevCamPos;

    // Reset automatico storia in caso di teletrasporto / cambio pianeta (> 150 m in un solo frame)
    const bool teleported = glm::dot(camDeltaD, camDeltaD) > (150.0 * 150.0);
    const bool resetHistory = (!m_hasHistory || teleported);

    const glm::mat4 currUnjitteredVP    = camera.GetUnjitteredOriginViewProjectionMatrix();
    const glm::mat4 invCurrUnjitteredVP = glm::inverse(currUnjitteredVP);

    const int readIdx  = m_histIdx;
    const int writeIdx = 1 - m_histIdx;

    glBindFramebuffer(GL_FRAMEBUFFER, m_histFbo[writeIdx]);
    glViewport(0, 0, static_cast<GLsizei>(viewportWidth), static_cast<GLsizei>(viewportHeight));
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindVertexArray(m_emptyVao);
    glBindTextureUnit(0, hdrColorTexId);
    glBindTextureUnit(1, m_histTex[readIdx]);
    glBindTextureUnit(2, sceneDepthTexId);

    m_shader.Bind();
    m_shader.SetInt("uCurrentColor", 0);
    m_shader.SetInt("uHistoryColor", 1);
    m_shader.SetInt("uDepthTex", 2);
    m_shader.SetMat4("uInvCurrUnjitteredVP", invCurrUnjitteredVP);
    m_shader.SetMat4("uPrevUnjitteredVP", resetHistory ? currUnjitteredVP : m_prevUnjitteredVP);
    m_shader.SetFloat3("uCamDelta", resetHistory ? glm::vec3(0.0f) : glm::vec3(camDeltaD));
    m_shader.SetFloat2("uJitterUV", m_currentJitterUV);
    m_shader.SetFloat2("uInvRes", { 1.0f / static_cast<float>(viewportWidth), 1.0f / static_cast<float>(viewportHeight) });
    m_shader.SetInt("uFirstFrame", resetHistory ? 1 : 0);

    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    m_shader.Unbind();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    m_histIdx        = writeIdx;
    m_prevCamPos     = currCamPos;
    m_prevUnjitteredVP = currUnjitteredVP;
    m_hasHistory     = true;

    return m_histTex[writeIdx];
}

} // namespace Planets
