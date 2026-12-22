#include "plpch.h"
#include "atmosphere_renderer.h"

#include <unordered_map>

namespace Planets {

AtmosphereRenderer::AtmosphereRenderer()
    : m_shader("res/shaders/atmosphere.glsl") {
    BuildIcosphere(4); // 5120 triangoli: silhouette liscia anche a distanza orbitale
}

AtmosphereRenderer::~AtmosphereRenderer() {
    glDeleteBuffers(1, &m_ibo);
    glDeleteBuffers(1, &m_vbo);
    glDeleteVertexArrays(1, &m_vao);
}

void AtmosphereRenderer::BuildIcosphere(int subdivisions) {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;

    std::vector<glm::vec3> vertices = {
        {-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
        { 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
        { t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
    };
    for (auto& v : vertices) v = glm::normalize(v);

    std::vector<uint32_t> indices = {
        0,11,5,  0,5,1,   0,1,7,   0,7,10,  0,10,11,
        1,5,9,   5,11,4,  11,10,2, 10,7,6,  7,1,8,
        3,9,4,   3,4,2,   3,2,6,   3,6,8,   3,8,9,
        4,9,5,   2,4,11,  6,2,10,  8,6,7,   9,8,1
    };

    for (int s = 0; s < subdivisions; ++s) {
        std::vector<uint32_t> nextIndices;
        nextIndices.reserve(indices.size() * 4);
        std::unordered_map<uint64_t, uint32_t> midCache;

        auto getMidpoint = [&](uint32_t i0, uint32_t i1) -> uint32_t {
            uint64_t key = (static_cast<uint64_t>(std::min(i0, i1)) << 32) | std::max(i0, i1);
            auto it = midCache.find(key);
            if (it != midCache.end()) return it->second;

            glm::vec3 mid = glm::normalize((vertices[i0] + vertices[i1]) * 0.5f);
            uint32_t idx = static_cast<uint32_t>(vertices.size());
            vertices.push_back(mid);
            midCache[key] = idx;
            return idx;
        };

        for (size_t i = 0; i < indices.size(); i += 3) {
            uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
            uint32_t ab = getMidpoint(a, b);
            uint32_t bc = getMidpoint(b, c);
            uint32_t ca = getMidpoint(c, a);

            nextIndices.insert(nextIndices.end(), { a, ab, ca });
            nextIndices.insert(nextIndices.end(), { b, bc, ab });
            nextIndices.insert(nextIndices.end(), { c, ca, bc });
            nextIndices.insert(nextIndices.end(), { ab, bc, ca });
        }
        indices = std::move(nextIndices);
    }

    m_indexCount = static_cast<GLsizei>(indices.size());

    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_vbo);
    glCreateBuffers(1, &m_ibo);

    glNamedBufferData(m_vbo, vertices.size() * sizeof(glm::vec3), vertices.data(), GL_STATIC_DRAW);
    glNamedBufferData(m_ibo, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);

    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, sizeof(glm::vec3));
    glVertexArrayElementBuffer(m_vao, m_ibo);

    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_vao, 0, 0);
}

void AtmosphereRenderer::RenderPlanetAtmosphere(const Planet& planet,
                                                const Camera& camera,
                                                const glm::vec3& sunDir,
                                                uint32_t sceneDepthTexId,
                                                float nearClip) {
    const auto& cfg = planet.GetConfig();
    if (!cfg.hasAtmosphere) return;

    float planetRadius = static_cast<float>(cfg.planetRadius);
    float atmoRadius   = planetRadius * (1.0f + cfg.atmosphereHeightRatio);
    glm::vec3 relCenter = glm::vec3(cfg.worldPosition - camera.GetPosition());

    // Dual-source blending: dst = in-scattering + dst * trasmittanza(per canale)
    // -> aerial perspective sul terreno lontano + cielo/alone dalla stessa passata.
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_SRC1_COLOR);
    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glCullFace(GL_FRONT);

    glBindTextureUnit(0, sceneDepthTexId);

    m_shader.Bind();
    m_shader.SetInt("uDepthTex", 0);
    m_shader.SetFloat("uNearClip", nearClip);
    m_shader.SetMat4("uViewProj", camera.GetOriginViewProjectionMatrix());
    m_shader.SetFloat3("uPlanetRelCenter", relCenter);
    m_shader.SetFloat("uPlanetRadius", planetRadius);
    m_shader.SetFloat("uAtmoRadius", atmoRadius);
    m_shader.SetFloat3("uSunDir", glm::normalize(sunDir));
    m_shader.SetFloat3("uRayleighColor", cfg.rayleighColor);
    m_shader.SetFloat3("uSunsetColor", cfg.sunsetColor);

    glBindVertexArray(m_vao);
    glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    m_shader.Unbind();

    glCullFace(GL_BACK);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

} // namespace Planets
