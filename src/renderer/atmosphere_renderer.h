#pragma once

#include "scene/planet.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <vector>

namespace Planets {

class AtmosphereRenderer {
public:
    AtmosphereRenderer();
    ~AtmosphereRenderer();

    void RenderPlanetAtmosphere(const Planet& planet,
                                const Camera& camera,
                                const glm::vec3& sunDir,
                                uint32_t sceneDepthTexId,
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
