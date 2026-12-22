#pragma once

#include "core/graphics_settings.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include "scene/planet.h"

#include <glad/glad.h>

#include <cstdint>

namespace Planets {

class CloudRenderer {
public:
    CloudRenderer();
    ~CloudRenderer();

    CloudRenderer(const CloudRenderer&) = delete;
    CloudRenderer& operator=(const CloudRenderer&) = delete;

    void RenderPlanetClouds(const Planet& planet,
                            const Camera& camera,
                            const glm::vec3& sunDir,
                            const GraphicsSettings& settings,
                            uint32_t sceneDepthTexId,
                            float elapsedTimeSec,
                            float nearClip = 0.5f);

private:
    void BuildIcosphere(int subdivisions);

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_ibo = 0;
    GLsizei m_indexCount = 0;
    Shader m_shader;
};

} // namespace Planets
