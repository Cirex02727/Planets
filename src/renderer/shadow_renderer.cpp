#include "plpch.h"
#include "renderer/shadow_renderer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Planets {

ShadowRenderer::ShadowRenderer()
    : m_terrainShader("res/shaders/shadow_terrain.glsl"),
      m_propShader("res/shaders/shadow_prop.glsl") {}

ShadowRenderer::~ShadowRenderer() {
    DestroyTargets();
}

void ShadowRenderer::DestroyTargets() {
    if (m_fbo != 0) {
        glDeleteFramebuffers(1, &m_fbo);
        m_fbo = 0;
    }
    if (m_depthArrayTex != 0) {
        glDeleteTextures(1, &m_depthArrayTex);
        m_depthArrayTex = 0;
    }
    m_resolution = 0;
}

void ShadowRenderer::RebuildTargets(int cascadeCount, int resolution) {
    DestroyTargets();
    m_resolution = resolution;

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_depthArrayTex);
    glTextureStorage3D(m_depthArrayTex, 1, GL_DEPTH_COMPONENT32F,
                       resolution, resolution, cascadeCount);

    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTextureParameteri(m_depthArrayTex, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    const float borderColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTextureParameterfv(m_depthArrayTex, GL_TEXTURE_BORDER_COLOR, borderColor);

    glCreateFramebuffers(1, &m_fbo);
    glNamedFramebufferDrawBuffer(m_fbo, GL_NONE);
    glNamedFramebufferReadBuffer(m_fbo, GL_NONE);
}

void ShadowRenderer::BeginFrame(const Camera& camera,
                                const glm::vec3& sunDir,
                                const GraphicsSettings& settings,
                                float nearClip) {
    if (settings.shadows == QualityLevel::Off) {
        m_activeCascades = 0;
        m_qualityMode = 0;
        return;
    }

    const bool isHigh = (settings.shadows == QualityLevel::High);
    const int targetCascades = isHigh ? 4 : 2;
    const int targetRes      = isHigh ? 2048 : 1024;
    m_qualityMode            = isHigh ? 2 : 1;

    if (m_depthArrayTex == 0 || m_activeCascades != targetCascades || m_resolution != targetRes) {
        RebuildTargets(targetCascades, targetRes);
    }
    m_activeCascades = targetCascades;

    // Split logaritmico-pratico nello spazio camera-relative (in metri)
    if (isHigh) {
        m_cascadeSplits = { 18.0f, 75.0f, 260.0f, 750.0f };
    } else {
        m_cascadeSplits = { 24.0f, 140.0f, 140.0f, 140.0f };
    }

    const glm::vec3 L = glm::normalize(sunDir);
    const glm::vec3 worldUp = (std::abs(L.y) < 0.95f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);

    // Estraiamo FOV verticale e aspect ratio dalla matrice di proiezione della camera
    const glm::mat4& camProj = camera.GetProjectionMatrix();
    const glm::mat4& camView = camera.GetOriginViewMatrix();
    const glm::mat4 invCamView = glm::inverse(camView);

    const float fY = camProj[1][1];
    const float fX = camProj[0][0];
    const float tanHalfFovY = 1.0f / std::max(fY, 1e-4f);
    const float tanHalfFovX = 1.0f / std::max(fX, 1e-4f);

    float prevSplit = std::max(0.1f, nearClip);

    for (int c = 0; c < m_activeCascades; ++c) {
        const float farSplit = m_cascadeSplits[c];

        // 8 vertici del sub-frustum nello spazio camera-relative
        const float xn = prevSplit * tanHalfFovX;
        const float yn = prevSplit * tanHalfFovY;
        const float xf = farSplit  * tanHalfFovX;
        const float yf = farSplit  * tanHalfFovY;

        const std::array<glm::vec3, 8> viewCorners = {
            glm::vec3(-xn, -yn, -prevSplit),
            glm::vec3( xn, -yn, -prevSplit),
            glm::vec3( xn,  yn, -prevSplit),
            glm::vec3(-xn,  yn, -prevSplit),
            glm::vec3(-xf, -yf, -farSplit),
            glm::vec3( xf, -yf, -farSplit),
            glm::vec3( xf,  yf, -farSplit),
            glm::vec3(-xf,  yf, -farSplit)
        };

        glm::vec3 center(0.0f);
        std::array<glm::vec3, 8> relCorners{};
        for (int i = 0; i < 8; ++i) {
            relCorners[i] = glm::vec3(invCamView * glm::vec4(viewCorners[i], 1.0f));
            center += relCorners[i];
        }
        center /= 8.0f;

        // Raggio della sfera circoscritta: mantiene la dimensione del frustum costante durante la rotazione
        float radius = 0.0f;
        for (int i = 0; i < 8; ++i) {
            radius = std::max(radius, glm::length(relCorners[i] - center));
        }
        radius = std::ceil(radius * 16.0f) / 16.0f;

        // Matrice vista della luce centrata nell'origine camera-relative
        const glm::mat4 lightView = glm::lookAt(L * (radius + 450.0f), glm::vec3(0.0f), worldUp);

        // Proiezione del centro del sub-frustum in spazio luce + texel snapping (zero shimmering)
        const glm::vec3 centerLS = glm::vec3(lightView * glm::vec4(center, 1.0f));
        const float texelSize = (2.0f * radius) / static_cast<float>(m_resolution);

        const float snappedX = std::floor(centerLS.x / texelSize) * texelSize;
        const float snappedY = std::floor(centerLS.y / texelSize) * texelSize;

        const float minX = snappedX - radius;
        const float maxX = snappedX + radius;
        const float minY = snappedY - radius;
        const float maxY = snappedY + radius;

        // Estendiamo Z verso il sole per catturare montagne e creste fuori dal frustum visibile
        const float zPullBack = 650.0f;
        const float minZ = -centerLS.z - radius - zPullBack;
        const float maxZ = -centerLS.z + radius + 120.0f;

        // Proiezione ortografica OpenGL standard [0..1] (con glClipControl GL_ZERO_TO_ONE attivo)
        glm::mat4 lightProj(1.0f);
        lightProj[0][0] = 2.0f / (maxX - minX);
        lightProj[1][1] = 2.0f / (maxY - minY);
        lightProj[2][2] = -1.0f / (maxZ - minZ);
        lightProj[3][0] = -(maxX + minX) / (maxX - minX);
        lightProj[3][1] = -(maxY + minY) / (maxY - minY);
        lightProj[3][2] = -minZ / (maxZ - minZ);

        ShadowCascadeData& cd = m_cascades[c];
        cd.lightView     = lightView;
        cd.lightProj     = lightProj;
        cd.lightViewProj = lightProj * lightView;
        cd.minBounds     = glm::vec3(minX, minY, centerLS.z - radius - 120.0f);
        cd.maxBounds     = glm::vec3(maxX, maxY, centerLS.z + radius + zPullBack);
        cd.splitDepth    = farSplit;

        m_lightViewProjArray[c] = cd.lightViewProj;
        prevSplit = farSplit;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, m_resolution, m_resolution);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    // Polygon offset per prevenire shadow acne sulle superfici voxel
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.8f, 3.0f);
}

void ShadowRenderer::BindCascade(int cascadeIndex) {
    glNamedFramebufferTextureLayer(m_fbo, GL_DEPTH_ATTACHMENT, m_depthArrayTex, 0, cascadeIndex);
    glClearDepth(1.0f);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void ShadowRenderer::EndFrame() {
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Ripristina Reverse-Z globale del motore
    glDepthFunc(GL_GREATER);
    glClearDepth(0.0f);
}

} // namespace Planets
