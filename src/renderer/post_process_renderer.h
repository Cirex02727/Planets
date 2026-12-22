#pragma once

#include "renderer/shader.h"
#include "renderer/framebuffer.h"

#include <glad/glad.h>

#include <cstdint>

namespace Planets {

struct PostProcessSettings {
    bool  enableBloom       = true;
    float bloomIntensity    = 0.35f;  // 0..1.5 (quota di mix energetico = intensity * 0.25)
    float bloomRadius       = 1.0f;   // raggio del filtro tent in upsample
    float exposure          = 0.95f;  // esposizione manuale (moltiplica quella automatica)
    bool  autoExposure      = true;
    bool  fastExposure      = false;  // auto-esposizione leggera: campiona l'HDR senza costruire la catena bloom
    float autoExposureKey   = 0.18f;  // grigio medio target
    float exposureMin       = 0.5f;
    float exposureMax       = 4.0f;
    float saturation        = 1.08f;
    float chromaticAberration = 0.5f; // 0 = off
    float vignetteStrength  = 0.22f;
    bool  enableFXAA        = false;

    // Light Shafts (God Rays) & Lens Flare (G7)
    bool      enableGodRays       = true;
    float     godRaysIntensity    = 0.45f;
    bool      enableLensFlare     = true;
    float     lensFlareIntensity  = 0.35f;
    glm::vec2 sunScreenUV{ -1.0f, -1.0f }; // [0..1] sullo schermo
    float     sunVisibility       = 0.0f;  // 0 = dietro camera o tramontato, 1 = visibile frontalmente
    glm::vec3 sunColorTint{ 1.0f, 0.94f, 0.84f };

    float deltaTime         = 0.016f; // impostare ogni frame (serve all'adattamento dell'esposizione)
};

class PostProcessRenderer {
public:
    PostProcessRenderer();
    ~PostProcessRenderer();

    PostProcessRenderer(const PostProcessRenderer&) = delete;
    PostProcessRenderer& operator=(const PostProcessRenderer&) = delete;

    void Execute(const Framebuffer& hdrSource,
                 Framebuffer& ldrTarget,
                 const PostProcessSettings& settings,
                 uint32_t overrideHdrColorTexId = 0,
                 uint32_t sceneDepthTexId = 0);

private:
    static constexpr int kMaxLevels = 6;

    struct BloomLevel {
        GLuint tex = 0;
        GLuint fbo = 0;
        uint32_t w = 0;
        uint32_t h = 0;
    };

    void CreateTargets(uint32_t width, uint32_t height);
    void DestroyTargets();
    void DrawFullscreen() const;

    GLuint m_emptyVao = 0;
    Shader m_composite;
    Shader m_bloom;

    BloomLevel m_levels[kMaxLevels];
    int m_levelCount = 0;

    GLuint m_expTex[2] = { 0, 0 };
    GLuint m_expFbo[2] = { 0, 0 };
    int    m_expIdx = 0;

    uint32_t m_width = 0;
    uint32_t m_height = 0;
};

} // namespace Planets
