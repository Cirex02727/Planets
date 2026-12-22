#include "plpch.h"
#include "post_process_renderer.h"

#include <algorithm>
#include <string>

namespace Planets {

PostProcessRenderer::PostProcessRenderer()
    : m_composite("res/shaders/post_process.glsl"),
      m_bloom("res/shaders/bloom.glsl") {
    glCreateVertexArrays(1, &m_emptyVao);

    // Due texture 1x1 RG32F in ping-pong per l'esposizione automatica (inizializzate a 1.0)
    for (int i = 0; i < 2; ++i) {
        glCreateTextures(GL_TEXTURE_2D, 1, &m_expTex[i]);
        glTextureStorage2D(m_expTex[i], 1, GL_RG32F, 1, 1);
        glTextureParameteri(m_expTex[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(m_expTex[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        const float init[2] = { 1.0f, 0.18f };
        glClearTexImage(m_expTex[i], 0, GL_RG, GL_FLOAT, init);

        glCreateFramebuffers(1, &m_expFbo[i]);
        glNamedFramebufferTexture(m_expFbo[i], GL_COLOR_ATTACHMENT0, m_expTex[i], 0);
    }
}

PostProcessRenderer::~PostProcessRenderer() {
    DestroyTargets();
    for (int i = 0; i < 2; ++i) {
        if (m_expFbo[i]) glDeleteFramebuffers(1, &m_expFbo[i]);
        if (m_expTex[i]) glDeleteTextures(1, &m_expTex[i]);
    }
    glDeleteVertexArrays(1, &m_emptyVao);
}

void PostProcessRenderer::DestroyTargets() {
    for (auto& lvl : m_levels) {
        if (lvl.fbo) glDeleteFramebuffers(1, &lvl.fbo);
        if (lvl.tex) glDeleteTextures(1, &lvl.tex);
        lvl = BloomLevel{};
    }
    m_levelCount = 0;
}

void PostProcessRenderer::CreateTargets(uint32_t width, uint32_t height) {
    DestroyTargets();
    m_width = width;
    m_height = height;

    uint32_t w = std::max(1u, width / 2);
    uint32_t h = std::max(1u, height / 2);

    for (int i = 0; i < kMaxLevels; ++i) {
        BloomLevel& lvl = m_levels[i];
        lvl.w = w;
        lvl.h = h;

        glCreateTextures(GL_TEXTURE_2D, 1, &lvl.tex);
        glTextureStorage2D(lvl.tex, 1, GL_R11F_G11F_B10F, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
        glTextureParameteri(lvl.tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(lvl.tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(lvl.tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(lvl.tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glCreateFramebuffers(1, &lvl.fbo);
        glNamedFramebufferTexture(lvl.fbo, GL_COLOR_ATTACHMENT0, lvl.tex, 0);

        m_levelCount = i + 1;
        if (w <= 4 || h <= 4) break;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
}

void PostProcessRenderer::DrawFullscreen() const {
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void PostProcessRenderer::Execute(const Framebuffer& hdrSource,
                                  Framebuffer& ldrTarget,
                                  const PostProcessSettings& settings,
                                  uint32_t overrideHdrColorTexId,
                                  uint32_t sceneDepthTexId) {
    const auto& spec = hdrSource.GetSpecification();
    if (spec.Width != m_width || spec.Height != m_height || m_levelCount == 0) {
        CreateTargets(spec.Width, spec.Height);
    }

    const uint32_t sceneColorTex = (overrideHdrColorTexId != 0)
        ? overrideHdrColorTexId
        : hdrSource.GetColorAttachmentRendererID();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(m_emptyVao);

    const bool sunEffectActive = (settings.sunVisibility > 0.001f) &&
                                 (settings.enableGodRays || settings.enableLensFlare);
    // Con fastExposure l'auto-esposizione NON richiede la catena bloom (prefilter 13-tap + 6 downsample a risoluzione piena)
    const bool needBloomChain = settings.enableBloom || (settings.autoExposure && !settings.fastExposure) || sunEffectActive;

    if (needBloomChain) {
        m_bloom.Bind();
        m_bloom.SetInt("uSource", 0);
        m_bloom.SetInt("uPrev", 1);
        m_bloom.SetFloat("uBloomRadius", settings.bloomRadius);

        // 1. Prefilter (Karis) + catena di downsample 13-tap
        for (int i = 0; i < m_levelCount; ++i) {
            const BloomLevel& dst = m_levels[i];
            glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
            glViewport(0, 0, static_cast<GLsizei>(dst.w), static_cast<GLsizei>(dst.h));

            if (i == 0) {
                glBindTextureUnit(0, sceneColorTex);
                m_bloom.SetFloat2("uTexelSize", { 1.0f / static_cast<float>(spec.Width), 1.0f / static_cast<float>(spec.Height) });
                m_bloom.SetInt("uMode", 0);
            } else {
                const BloomLevel& src = m_levels[i - 1];
                glBindTextureUnit(0, src.tex);
                m_bloom.SetFloat2("uTexelSize", { 1.0f / static_cast<float>(src.w), 1.0f / static_cast<float>(src.h) });
                m_bloom.SetInt("uMode", 1);
            }
            DrawFullscreen();
        }

        // 2. Esposizione automatica: luminanza media log del livello piu' piccolo + adattamento temporale
        if (settings.autoExposure) {
            const int readIdx = m_expIdx;
            const int writeIdx = 1 - m_expIdx;
            glBindFramebuffer(GL_FRAMEBUFFER, m_expFbo[writeIdx]);
            glViewport(0, 0, 1, 1);
            glBindTextureUnit(0, m_levels[m_levelCount - 1].tex);
            glBindTextureUnit(1, m_expTex[readIdx]);
            m_bloom.SetInt("uMode", 3);
            m_bloom.SetInt("uGrid", 8);
            m_bloom.SetFloat("uDeltaTime", std::clamp(settings.deltaTime, 0.0005f, 0.25f));
            m_bloom.SetFloat("uKey", settings.autoExposureKey);
            m_bloom.SetFloat("uExpMin", settings.exposureMin);
            m_bloom.SetFloat("uExpMax", settings.exposureMax);
            DrawFullscreen();
            m_expIdx = writeIdx;
        }

        // 3. Upsample additivo (tent 3x3): ogni livello accumula quello piu' piccolo
        if (settings.enableBloom) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            m_bloom.SetInt("uMode", 2);
            for (int i = m_levelCount - 2; i >= 0; --i) {
                const BloomLevel& dst = m_levels[i];
                const BloomLevel& src = m_levels[i + 1];
                glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
                glViewport(0, 0, static_cast<GLsizei>(dst.w), static_cast<GLsizei>(dst.h));
                glBindTextureUnit(0, src.tex);
                m_bloom.SetFloat2("uTexelSize", { 1.0f / static_cast<float>(src.w), 1.0f / static_cast<float>(src.h) });
                DrawFullscreen();
            }
            glDisable(GL_BLEND);
        }
        m_bloom.Unbind();
    }

    // 3b. Auto-esposizione leggera: una sola passata 1x1 che campiona 144 punti dell'HDR (nessuna catena bloom)
    if (!needBloomChain && settings.autoExposure) {
        const int readIdx = m_expIdx;
        const int writeIdx = 1 - m_expIdx;
        m_bloom.Bind();
        m_bloom.SetInt("uSource", 0);
        m_bloom.SetInt("uPrev", 1);
        glBindFramebuffer(GL_FRAMEBUFFER, m_expFbo[writeIdx]);
        glViewport(0, 0, 1, 1);
        glBindTextureUnit(0, sceneColorTex);
        glBindTextureUnit(1, m_expTex[readIdx]);
        m_bloom.SetInt("uMode", 3);
        m_bloom.SetInt("uGrid", 12);
        m_bloom.SetFloat("uDeltaTime", std::clamp(settings.deltaTime, 0.0005f, 0.25f));
        m_bloom.SetFloat("uKey", settings.autoExposureKey);
        m_bloom.SetFloat("uExpMin", settings.exposureMin);
        m_bloom.SetFloat("uExpMax", settings.exposureMax);
        DrawFullscreen();
        m_expIdx = writeIdx;
        m_bloom.Unbind();
    }

    // 4. Composite: bloom + god rays + lens flare + esposizione + ACES (Hill) + grading + FXAA + dithering -> LDR
    ldrTarget.Bind();
    glBindTextureUnit(0, sceneColorTex);
    glBindTextureUnit(1, needBloomChain ? m_levels[0].tex : sceneColorTex);
    glBindTextureUnit(2, m_expTex[m_expIdx]);
    glBindTextureUnit(3, (sceneDepthTexId != 0) ? sceneDepthTexId : hdrSource.GetDepthAttachmentRendererID());

    m_composite.Bind();
    m_composite.SetInt("uSceneColor", 0);
    m_composite.SetInt("uBloom", 1);
    m_composite.SetInt("uExposureTex", 2);
    m_composite.SetInt("uDepthTex", 3);
    m_composite.SetInt("uEnableBloom", settings.enableBloom ? 1 : 0);
    m_composite.SetFloat("uBloomMix", std::clamp(settings.bloomIntensity * 0.25f, 0.0f, 0.9f));
    m_composite.SetFloat("uBloomNorm", 1.0f / static_cast<float>(std::max(1, m_levelCount)));
    m_composite.SetFloat("uExposure", settings.exposure);
    m_composite.SetInt("uAutoExposure", settings.autoExposure ? 1 : 0);
    m_composite.SetFloat("uVignetteStrength", settings.vignetteStrength);
    m_composite.SetFloat("uSaturation", settings.saturation);
    m_composite.SetFloat("uChromatic", settings.chromaticAberration);
    m_composite.SetInt("uEnableFXAA", settings.enableFXAA ? 1 : 0);
    m_composite.SetFloat2("uInvRes", { 1.0f / static_cast<float>(std::max(1u, spec.Width)),
                                       1.0f / static_cast<float>(std::max(1u, spec.Height)) });

    // Light Shafts & Lens Flare (G7)
    m_composite.SetInt("uEnableGodRays", (settings.enableGodRays && settings.sunVisibility > 0.001f) ? 1 : 0);
    m_composite.SetFloat("uGodRaysIntensity", settings.godRaysIntensity);
    m_composite.SetInt("uEnableLensFlare", (settings.enableLensFlare && settings.sunVisibility > 0.001f) ? 1 : 0);
    m_composite.SetFloat("uLensFlareIntensity", settings.lensFlareIntensity);
    m_composite.SetFloat2("uSunScreenUV", settings.sunScreenUV);
    m_composite.SetFloat("uSunVisibility", settings.sunVisibility);
    m_composite.SetFloat3("uSunColorTint", settings.sunColorTint);

    DrawFullscreen();
    glBindVertexArray(0);
    m_composite.Unbind();

    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    ldrTarget.Unbind();
}

} // namespace Planets
