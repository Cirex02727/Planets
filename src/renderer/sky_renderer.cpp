#include "plpch.h"
#include "renderer/sky_renderer.h"

#include <algorithm>

namespace Planets {

SkyRenderer::SkyRenderer()
    : m_shader("res/shaders/sky.glsl") {
    glCreateVertexArrays(1, &m_emptyVao);
}

SkyRenderer::~SkyRenderer() {
    if (m_emptyVao != 0) {
        glDeleteVertexArrays(1, &m_emptyVao);
    }
}

void SkyRenderer::UploadGalaxyUniforms(const std::string& prefix, const GalaxyConfig& gal) {
    const uint32_t seed32 = static_cast<uint32_t>(gal.seed ^ (gal.seed >> 32));
    m_shader.SetInt(prefix + ".seed", static_cast<int>(seed32));
    m_shader.SetFloat(prefix + ".starDensity", gal.starDensity);
    m_shader.SetFloat3(prefix + ".starColorCool", gal.starColorCool);
    m_shader.SetFloat3(prefix + ".starColorWarm", gal.starColorWarm);
    m_shader.SetFloat(prefix + ".starBrightness", gal.starBrightness);
    m_shader.SetFloat3(prefix + ".bandColor", gal.bandColor);
    m_shader.SetFloat(prefix + ".bandWidth", gal.bandWidth);
    m_shader.SetFloat3(prefix + ".bandNormal", glm::normalize(gal.bandNormal));
    m_shader.SetFloat(prefix + ".bandIntensity", gal.bandIntensity);
    m_shader.SetInt(prefix + ".visibleGalaxyCount", gal.visibleGalaxyCount);
    m_shader.SetFloat(prefix + ".galaxySizeScale", gal.galaxySizeScale);
    m_shader.SetFloat3(prefix + ".galaxyCoreColor", gal.galaxyCoreColor);
    m_shader.SetFloat3(prefix + ".galaxyArmColor", gal.galaxyArmColor);
    m_shader.SetFloat3(prefix + ".nebulaTint", gal.nebulaTint);
    m_shader.SetFloat(prefix + ".nebulaIntensity", gal.nebulaIntensity);
}

void SkyRenderer::Render(const Camera& camera,
                         const GalaxyConfig& galaxyA,
                         const GalaxyConfig& galaxyB,
                         float blendFactor,
                         const GraphicsSettings& settings,
                         uint32_t sceneDepthTexId) {
    // Zero-cost skip se sia starfield che galassie sono disattivati
    if (!settings.starfield && !settings.galaxies) {
        return;
    }

    // Matrice view con sola rotazione (mat3 -> mat4) per evitare qualsiasi problema di precisione
    const glm::mat4 rotView = glm::mat4(glm::mat3(camera.GetOriginViewMatrix()));
    const glm::mat4 invRotViewProj = glm::inverse(camera.GetProjectionMatrix() * rotView);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindTextureUnit(0, sceneDepthTexId);

    m_shader.Bind();
    m_shader.SetInt("uDepthTex", 0);
    m_shader.SetMat4("uInvRotViewProj", invRotViewProj);
    m_shader.SetInt("uEnableStars", settings.starfield ? 1 : 0);
    m_shader.SetFloat("uStarDensityMult", settings.starDensityMultiplier);
    m_shader.SetInt("uEnableGalaxies", settings.galaxies ? 1 : 0);

    const float clampedBlend = std::clamp(blendFactor, 0.0f, 1.0f);
    m_shader.SetFloat("uBlendFactor", clampedBlend);

    UploadGalaxyUniforms("uGalA", galaxyA);
    if (clampedBlend > 0.001f) {
        UploadGalaxyUniforms("uGalB", galaxyB);
    }

    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    m_shader.Unbind();

    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

} // namespace Planets
