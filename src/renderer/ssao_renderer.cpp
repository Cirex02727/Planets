#include "plpch.h"
#include "renderer/ssao_renderer.h"

#include <algorithm>

namespace Planets {

SSAORenderer::SSAORenderer()
    : m_shader("res/shaders/ssao.glsl"), m_applyShader("res/shaders/ssao_apply.glsl") {
    glCreateVertexArrays(1, &m_emptyVao);

    // Texture fallback 1x1 bianca (AO = 1.0 -> zero occlusione quando SSAO == Off)
    glCreateTextures(GL_TEXTURE_2D, 1, &m_whiteFallbackTex);
    glTextureStorage2D(m_whiteFallbackTex, 1, GL_R8, 1, 1);
    glTextureParameteri(m_whiteFallbackTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_whiteFallbackTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    const float one = 1.0f;
    glClearTexImage(m_whiteFallbackTex, 0, GL_RED, GL_FLOAT, &one);
}

SSAORenderer::~SSAORenderer() {
    DestroyTargets();
    if (m_whiteFallbackTex != 0) glDeleteTextures(1, &m_whiteFallbackTex);
    if (m_emptyVao != 0) glDeleteVertexArrays(1, &m_emptyVao);
}

void SSAORenderer::DestroyTargets() {
    for (int i = 0; i < 2; ++i) {
        if (m_aoFbo[i] != 0) {
            glDeleteFramebuffers(1, &m_aoFbo[i]);
            m_aoFbo[i] = 0;
        }
        if (m_aoTex[i] != 0) {
            glDeleteTextures(1, &m_aoTex[i]);
            m_aoTex[i] = 0;
        }
    }
    m_width = 0;
    m_height = 0;
}

void SSAORenderer::RebuildTargets(uint32_t width, uint32_t height) {
    DestroyTargets();
    m_width = std::max(1u, width);
    m_height = std::max(1u, height);

    for (int i = 0; i < 2; ++i) {
        glCreateTextures(GL_TEXTURE_2D, 1, &m_aoTex[i]);
        glTextureStorage2D(m_aoTex[i], 1, GL_R8, static_cast<GLsizei>(m_width), static_cast<GLsizei>(m_height));
        glTextureParameteri(m_aoTex[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(m_aoTex[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(m_aoTex[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(m_aoTex[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glCreateFramebuffers(1, &m_aoFbo[i]);
        glNamedFramebufferTexture(m_aoFbo[i], GL_COLOR_ATTACHMENT0, m_aoTex[i], 0);
    }
}

void SSAORenderer::DrawFullscreen() const {
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void SSAORenderer::Execute(const Camera& camera,
                           uint32_t sceneDepthTexId,
                           uint32_t viewportWidth,
                           uint32_t viewportHeight,
                           const GraphicsSettings& settings,
                           float nearClip) {
    if (settings.ssao == QualityLevel::Off || viewportWidth == 0 || viewportHeight == 0) {
        m_active = false;
        return;
    }

    const bool isHigh = (settings.ssao == QualityLevel::High);
    const uint32_t targetW = isHigh ? viewportWidth : std::max(1u, viewportWidth / 2);
    const uint32_t targetH = isHigh ? viewportHeight : std::max(1u, viewportHeight / 2);

    if (m_aoTex[0] == 0 || m_width != targetW || m_height != targetH) {
        RebuildTargets(targetW, targetH);
    }
    m_active = true;

    const glm::mat4& proj = camera.GetProjectionMatrix();
    const glm::vec2 focalLen(proj[0][0], proj[1][1]);
    const glm::vec2 invRes(1.0f / static_cast<float>(targetW), 1.0f / static_cast<float>(targetH));

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindVertexArray(m_emptyVao);
    glBindTextureUnit(0, sceneDepthTexId);

    m_shader.Bind();
    m_shader.SetInt("uDepthTex", 0);
    m_shader.SetInt("uAoSource", 1);
    m_shader.SetInt("uQuality", isHigh ? 2 : 1);
    m_shader.SetFloat("uNearClip", nearClip);
    m_shader.SetFloat2("uFocalLen", focalLen);
    m_shader.SetFloat2("uInvRes", invRes);

    // 1. Raw GTAO / SSAO -> m_aoTex[0]
    glBindFramebuffer(GL_FRAMEBUFFER, m_aoFbo[0]);
    glViewport(0, 0, static_cast<GLsizei>(targetW), static_cast<GLsizei>(targetH));
    m_shader.SetInt("uMode", 0);
    DrawFullscreen();

    // 2. Bilateral Blur Orizzontale: m_aoTex[0] -> m_aoTex[1]
    glBindFramebuffer(GL_FRAMEBUFFER, m_aoFbo[1]);
    glBindTextureUnit(1, m_aoTex[0]);
    m_shader.SetInt("uMode", 1);
    DrawFullscreen();

    // 3. Bilateral Blur Verticale: m_aoTex[1] -> m_aoTex[0]
    glBindFramebuffer(GL_FRAMEBUFFER, m_aoFbo[0]);
    glBindTextureUnit(1, m_aoTex[1]);
    m_shader.SetInt("uMode", 2);
    DrawFullscreen();

    glBindVertexArray(0);
    m_shader.Unbind();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void SSAORenderer::ApplyToHDR(uint32_t sceneDepthTexId,
                              uint32_t viewportWidth,
                              uint32_t viewportHeight,
                              float strength) {
    if (!m_active || viewportWidth == 0 || viewportHeight == 0) return;

    glViewport(0, 0, static_cast<GLsizei>(viewportWidth), static_cast<GLsizei>(viewportHeight));
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    // Blending moltiplicativo: hdrColor *= aoFactor
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);

    glBindVertexArray(m_emptyVao);
    glBindTextureUnit(0, sceneDepthTexId);
    glBindTextureUnit(1, m_aoTex[0]);

    m_applyShader.Bind();
    m_applyShader.SetInt("uDepthTex", 0);
    m_applyShader.SetInt("uAoTex", 1);
    m_applyShader.SetFloat("uStrength", strength);

    DrawFullscreen();

    glBindVertexArray(0);
    m_applyShader.Unbind();

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

} // namespace Planets
