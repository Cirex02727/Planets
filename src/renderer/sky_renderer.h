#pragma once

#include "core/graphics_settings.h"

#include "renderer/camera.h"
#include "renderer/shader.h"

#include "world/galaxy_config.h"

#include <glad/glad.h>

#include <cstdint>
#include <string>

namespace Planets {

class SkyRenderer {
public:
    SkyRenderer();
    ~SkyRenderer();

    SkyRenderer(const SkyRenderer&) = delete;
    SkyRenderer& operator=(const SkyRenderer&) = delete;

    void Render(const Camera& camera,
                const GalaxyConfig& galaxyA,
                const GalaxyConfig& galaxyB,
                float blendFactor,
                const GraphicsSettings& settings,
                uint32_t sceneDepthTexId);

private:
    void UploadGalaxyUniforms(const std::string& prefix, const GalaxyConfig& gal);

    GLuint m_emptyVao = 0;
    Shader m_shader;
};

} // namespace Planets
