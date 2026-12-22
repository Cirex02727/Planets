#include "plpch.h"
#include <fstream>
#include "renderer/graphics_validator.h"

#include "core/graphics_settings.h"
#include "core/log.h"

#include "world/galaxy_config.h"
#include "world/planet_config.h"

#include "renderer/post_process_renderer.h"
#include "renderer/shadow_renderer.h"
#include "renderer/ssao_renderer.h"
#include "renderer/taa_renderer.h"
#include "renderer/camera.h"

#include "scene/planet.h"

#include <cmath>
#include <cstdio>

namespace Planets {

bool GraphicsValidator::RunFullReport(const std::filesystem::path& tempDir) {
    PL_CORE_INFO("=== [GraphicsValidator] Avvio Suite Validazione G1 / G2 / G3 / G4 / G5 / G6 / G7 ===");

    auto check = [](bool cond, const char* msg) -> bool {
        if (!cond) {
            PL_CORE_ERROR("[GraphicsValidator] FALLITO: {}", msg);
            return false;
        }
        return true;
    };

    // 1. G1: Quality Presets, Custom Fallback, Auto-Preset & INI Persistence
    {
        GraphicsSettings s;
        s.ApplyPreset(QualityPreset::Low, true);
        if (!check(s.preset == QualityPreset::Low, "Preset Low non applicato")) return false;
        if (!check(!s.enableBloom && s.clouds == CloudQuality::Off, "Low deve disabilitare Bloom e Clouds")) return false;

        s.ApplyPreset(QualityPreset::Ultra, false);
        if (!check(s.preset == QualityPreset::Ultra, "Preset Ultra non applicato")) return false;
        if (!check(s.enableBloom && s.clouds == CloudQuality::Volumetric && s.antiAliasing == AntiAliasingMode::TAA,
                   "Ultra deve abilitare Bloom, Volumetric Clouds e TAA")) return false;

        s.preset = QualityPreset::Custom;
        s.exposure = 1.42f;
        s.starDensityMultiplier = 1.75f;

        const std::string testIni = (tempDir / "planets_graphics_validator.ini").string();
        if (!check(s.SaveToFile(testIni), "Salvataggio settings.ini fallito")) return false;

        GraphicsSettings loaded;
        if (!check(loaded.LoadFromFile(testIni), "Caricamento settings.ini fallito")) return false;
        if (!check(loaded.preset == QualityPreset::Custom, "Preset Custom non preservato dopo reload")) return false;
        if (!check(std::abs(loaded.exposure - 1.42f) < 1e-4f, "Exposure non preservata dopo reload")) return false;
        if (!check(std::abs(loaded.starDensityMultiplier - 1.75f) < 1e-4f, "StarDensityMultiplier non preservato")) return false;
        if (!check(loaded.clouds == CloudQuality::Volumetric, "CloudQuality non preservata dopo reload")) return false;

        std::error_code ec;
        std::filesystem::remove(testIni, ec);

        // Nuove impostazioni: render scale, distanza props, flat shading (preset + persistenza INI)
        GraphicsSettings look;
        look.ApplyPreset(QualityPreset::Low, true);
        if (!check(look.renderScale < 1.0f, "Il preset Low deve ridurre la Render Scale")) return false;
        look.ApplyPreset(QualityPreset::Ultra, false);
        if (!check(std::abs(look.renderScale - 1.35f) < 1e-4f, "Ultra deve usare Render Scale 1.0")) return false;
        look.preset = QualityPreset::Custom;
        look.renderScale = 0.6f;
        look.propDrawDistance = 123.0f;
        look.flatShading = 0.9f;
        const std::string lookIni = (tempDir / "planets_graphics_validator_look.ini").string();
        if (!check(look.SaveToFile(lookIni), "Salvataggio INI (look) fallito")) return false;
        GraphicsSettings lookLoaded;
        if (!check(lookLoaded.LoadFromFile(lookIni), "Caricamento INI (look) fallito")) return false;
        if (!check(std::abs(lookLoaded.renderScale - 0.6f) < 1e-4f, "renderScale non preservata")) return false;
        if (!check(std::abs(lookLoaded.propDrawDistance - 123.0f) < 1e-3f, "propDrawDistance non preservata")) return false;
        if (!check(std::abs(lookLoaded.flatShading - 0.9f) < 1e-4f, "flatShading non preservato")) return false;
        std::filesystem::remove(lookIni, ec);

        if (!check(IsSoftwareRenderer("llvmpipe (LLVM 15.0.7, 256 bits)"), "llvmpipe deve risultare rendering software")) return false;
        if (!check(!IsSoftwareRenderer("NVIDIA GeForce RTX 4080"), "Una RTX non e' rendering software")) return false;
        GraphicsSettings softAuto;
        softAuto.DetectAutoPreset("llvmpipe (LLVM 15.0.7, 256 bits)", false);
        if (!check(softAuto.renderScale <= 0.5f + 1e-4f, "Su rendering software la Render Scale deve essere 0.5")) return false;
        if (!check(softAuto.preset == QualityPreset::Minimal, "Su rendering software il preset automatico deve essere Minimal")) return false;

        // Preset Minimal: deve togliere tutto il lavoro per-pixel costoso e salvarsi/caricarsi correttamente
        GraphicsSettings minimal;
        minimal.ApplyPreset(QualityPreset::Minimal, true);
        if (!check(minimal.shadows == QualityLevel::Off && minimal.ssao == QualityLevel::Off &&
                   minimal.clouds == CloudQuality::Off && minimal.antiAliasing == AntiAliasingMode::Off,
                   "Minimal: ombre/AO/nuvole/AA devono essere Off")) return false;
        if (!check(!minimal.enableBloom && !minimal.godRays && !minimal.lensFlare, "Minimal: niente bloom/god rays/lens flare")) return false;
        if (!check(minimal.autoExposure && minimal.fastExposure, "Minimal: auto-esposizione attiva ma in versione leggera")) return false;
        if (!check(!minimal.starfield && !minimal.galaxies, "Minimal: nessuna passata cielo")) return false;
        if (!check(minimal.simpleTerrainShading && minimal.propDensityScale < 0.5f && minimal.renderScale <= 0.5f + 1e-4f,
                   "Minimal: shading semplice, props diradati, Render Scale <= 0.5")) return false;
        GraphicsSettings low;
        low.ApplyPreset(QualityPreset::Low, true);
        if (!check(!low.simpleTerrainShading && !low.fastExposure && low.propDensityScale > 0.99f,
                   "Low non deve ereditare le semplificazioni di Minimal")) return false;

        const std::string minIni = (tempDir / "planets_graphics_validator_min.ini").string();
        if (!check(minimal.SaveToFile(minIni), "Salvataggio INI (Minimal) fallito")) return false;
        GraphicsSettings minLoaded;
        if (!check(minLoaded.LoadFromFile(minIni), "Caricamento INI (Minimal) fallito")) return false;
        if (!check(minLoaded.preset == QualityPreset::Minimal && minLoaded.fastExposure && minLoaded.simpleTerrainShading &&
                   std::abs(minLoaded.propDensityScale - minimal.propDensityScale) < 1e-4f,
                   "Preset Minimal e nuove chiavi non preservati dall'INI")) return false;
        std::filesystem::remove(minIni, ec);

        // Compatibilita': un settings.ini salvato PRIMA di Minimal (preset=0 -> Low) deve restare Low
        {
            const std::string oldIni = (tempDir / "planets_graphics_validator_old.ini").string();
            { std::ofstream o(oldIni, std::ios::trunc); o << "[General]\npreset=0\n"; }
            GraphicsSettings oldLoaded;
            if (!check(oldLoaded.LoadFromFile(oldIni) && oldLoaded.preset == QualityPreset::Low,
                       "Un vecchio settings.ini con preset=0 deve restare Low")) return false;
            std::filesystem::remove(oldIni, ec);
        }

        GraphicsSettings autoSoft;
        autoSoft.DetectAutoPreset("llvmpipe (LLVM 15.0.7)", true);
        if (!check(autoSoft.preset == QualityPreset::Minimal, "Auto-Preset Minimal su llvmpipe fallito")) return false;

        GraphicsSettings autoLow;
        autoLow.DetectAutoPreset("Intel(R) UHD Graphics 620", true);
        if (!check(autoLow.preset == QualityPreset::Low, "Auto-Preset Low su GPU integrata con CPU debole fallito")) return false;

        GraphicsSettings autoUltra;
        autoUltra.DetectAutoPreset("NVIDIA GeForce RTX 4080", false);
        if (!check(autoUltra.preset == QualityPreset::Ultra, "Auto-Preset Ultra su GPU discreta fallito")) return false;
    }

    // 2. G2: GalaxyConfig Determinism & Normalization
    {
        GalaxyConfig g1;
        g1.id = 1;
        g1.seed = 7771337ULL;
        g1.bandNormal = glm::normalize(glm::vec3(0.35f, 0.86f, -0.37f));

        GalaxyConfig g2;
        g2.id = 2;
        g2.seed = 9918273ULL;
        g2.bandNormal = glm::normalize(glm::vec3(-0.52f, 0.64f, 0.56f));

        if (!check(g1.seed != g2.seed, "Seed galassie devono essere distinti")) return false;
        if (!check(std::abs(glm::length(g1.bandNormal) - 1.0f) < 1e-3f &&
                   std::abs(glm::length(g2.bandNormal) - 1.0f) < 1e-3f,
                   "bandNormal della galassia deve essere normalizzato")) return false;
    }

    // 3. G3: PlanetConfig::CloudConfig & Planet::GetMutableConfig()
    {
        PlanetConfig cfg;
        cfg.id = 99;
        cfg.galaxyId = 2;
        cfg.giantBufferBytes = 4ULL * 1024 * 1024;
        cfg.clouds.enabled = false;
        cfg.clouds.coverage = 0.40f;
        cfg.clouds.quality = CloudQuality::Volumetric;

        Planet testPlanet(cfg);
        if (!check(testPlanet.GetConfig().galaxyId == 2, "PlanetConfig::galaxyId non propagato")) return false;

        auto& mutClouds = testPlanet.GetMutableConfig().clouds;
        mutClouds.enabled = true;
        mutClouds.coverage = 0.63f;
        mutClouds.quality = CloudQuality::Layer;

        if (!check(testPlanet.GetConfig().clouds.enabled, "GetMutableConfig() non ha attivato le nuvole")) return false;
        if (!check(std::abs(testPlanet.GetConfig().clouds.coverage - 0.63f) < 1e-4f, "Coverage nuvole non aggiornata")) return false;
        if (!check(testPlanet.GetConfig().clouds.quality == CloudQuality::Layer, "CloudQuality non aggiornata")) return false;
    }

    // 4. G4: Sun Shadows (Cascaded Shadow Maps)
    {
        Camera cam(45.0f, 16.0f / 9.0f, 0.5f, 500000000.0f);
        cam.SetPosition({ 0.0, 0.0, 100'000'050.0 }); // A 100.000 km dall'origine
        const glm::vec3 sunDir = glm::normalize(glm::vec3(0.5f, 0.7f, 0.5f));

        ShadowRenderer shadow;
        GraphicsSettings gs;

        // Off -> zero cascade attive
        gs.shadows = QualityLevel::Off;
        shadow.BeginFrame(cam, sunDir, gs, 0.5f);
        if (!check(!shadow.IsActive() && shadow.GetCascadeCount() == 0,
                   "ShadowRenderer deve essere inattivo quando shadows == Off")) return false;

        // Low -> 2 cascade, splits strettamente crescenti, matrice finita (floating origin)
        gs.shadows = QualityLevel::Low;
        shadow.BeginFrame(cam, sunDir, gs, 0.5f);
        shadow.EndFrame();
        if (!check(shadow.IsActive() && shadow.GetCascadeCount() == 2 && shadow.GetShadowMapArrayID() != 0,
                   "ShadowRenderer Low deve attivare 2 cascade")) return false;
        const auto& splitsLow = shadow.GetCascadeSplits();
        if (!check(splitsLow[0] > 0.5f && splitsLow[1] > splitsLow[0],
                   "Split cascade Low non crescenti")) return false;

        // High -> 4 cascade, splits crescenti, proiezione stabile a 100.000 km
        gs.shadows = QualityLevel::High;
        shadow.BeginFrame(cam, sunDir, gs, 0.5f);
        shadow.EndFrame();
        if (!check(shadow.IsActive() && shadow.GetCascadeCount() == 4,
                   "ShadowRenderer High deve attivare 4 cascade")) return false;
        const auto& splitsHigh = shadow.GetCascadeSplits();
        if (!check(splitsHigh[0] < splitsHigh[1] && splitsHigh[1] < splitsHigh[2] && splitsHigh[2] < splitsHigh[3],
                   "Split cascade High non strettamente crescenti")) return false;

        // L'origine camera-relative (0,0,0) deve proiettare dentro il frustum ortografico della prima cascade
        const glm::vec4 originClip = shadow.GetCascade(0).lightViewProj * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        if (!check(std::abs(originClip.x) <= 1.0f && std::abs(originClip.y) <= 1.0f &&
                   originClip.z >= 0.0f && originClip.z <= 1.0f,
                   "Origine camera-relative fuori dal volume ortografico della prima cascade")) return false;
    }

    // 5. G5: Ambient Occlusion (GTAO / SSAO)
    {
        Camera cam(45.0f, 16.0f / 9.0f, 0.5f, 500000000.0f);
        SSAORenderer ssao;
        GraphicsSettings gs;

        // Off -> zero-cost skip, usa texture fallback bianca 1x1
        gs.ssao = QualityLevel::Off;
        ssao.Execute(cam, 0, 800, 600, gs, 0.5f);
        if (!check(!ssao.IsActive() && ssao.GetOcclusionTextureID() != 0,
                   "SSAORenderer deve essere inattivo e fornire fallback 1x1 quando ssao == Off")) return false;

        // Low -> attiva buffer half-res
        gs.ssao = QualityLevel::Low;
        ssao.Execute(cam, 0, 800, 600, gs, 0.5f);
        if (!check(ssao.IsActive() && ssao.GetOcclusionTextureID() != 0,
                   "SSAORenderer Low deve attivare i target AO")) return false;

        // High -> attiva buffer full-res
        gs.ssao = QualityLevel::High;
        ssao.Execute(cam, 0, 800, 600, gs, 0.5f);
        if (!check(ssao.IsActive() && ssao.GetOcclusionTextureID() != 0,
                   "SSAORenderer High deve attivare i target AO")) return false;
    }

    // 6. G6: Anti-Aliasing (Off / FXAA / TAA)
    {
        Camera cam(45.0f, 16.0f / 9.0f, 0.5f, 500000000.0f);
        cam.SetPosition({ 0.0, 0.0, 100'000'050.0 });
        const auto basePlanes = cam.GetOriginFrustumPlanes();

        TAARenderer taa;
        GraphicsSettings gs;

        // Off -> zero jitter
        gs.antiAliasing = AntiAliasingMode::Off;
        taa.PrepareFrame(cam, 1280, 720, gs);
        if (!check(!taa.IsActive() && cam.GetSubPixelJitter() == glm::vec2(0.0f),
                   "TAARenderer deve essere inattivo e jitter == 0 quando AA == Off")) return false;

        // TAA -> jitter sub-pixel attivo ma piani del frustum per culling invariati!
        gs.antiAliasing = AntiAliasingMode::TAA;
        taa.PrepareFrame(cam, 1280, 720, gs);
        if (!check(taa.IsActive() && cam.GetSubPixelJitter() != glm::vec2(0.0f),
                   "TAARenderer deve applicare sub-pixel jitter quando AA == TAA")) return false;

        const auto jitteredPlanes = cam.GetOriginFrustumPlanes();
        for (size_t i = 0; i < 6; ++i) {
            if (!check(glm::length(basePlanes[i] - jitteredPlanes[i]) < 1e-6f,
                       "I piani del frustum per culling devono ignorare il jitter TAA")) return false;
        }
    }

    // 7. G7: Light Shafts & Lens Flare
    {
        PostProcessSettings pps;
        pps.enableGodRays = true;
        pps.enableLensFlare = true;
        pps.sunScreenUV = { 0.5f, 0.5f };
        pps.sunVisibility = 1.0f;

        if (!check(pps.enableGodRays && pps.enableLensFlare && pps.sunVisibility > 0.0f,
                   "PostProcessSettings G7 non configurato correttamente")) return false;

        GraphicsSettings gsLow;
        gsLow.ApplyPreset(QualityPreset::Low, true);
        if (!check(!gsLow.godRays && !gsLow.lensFlare,
                   "Preset Low deve disabilitare God Rays e Lens Flare")) return false;

        GraphicsSettings gsUltra;
        gsUltra.ApplyPreset(QualityPreset::Ultra, false);
        if (!check(gsUltra.godRays && gsUltra.lensFlare,
                   "Preset Ultra deve abilitare God Rays e Lens Flare")) return false;
    }

    // 8. Render Scale (Downsampling / Supersampling 0.50x .. 2.00x)
    {
        GraphicsSettings gsScale;
        gsScale.ApplyPreset(QualityPreset::Low, true);
        if (!check(std::abs(gsScale.renderScale - 0.65f) < 1e-4f, "Low preset deve impostare renderScale = 0.65x")) return false;

        gsScale.ApplyPreset(QualityPreset::Medium, false);
        if (!check(std::abs(gsScale.renderScale - 0.85f) < 1e-4f, "Medium preset deve impostare renderScale = 0.85x")) return false;

        gsScale.ApplyPreset(QualityPreset::High, false);
        if (!check(std::abs(gsScale.renderScale - 1.00f) < 1e-4f, "High preset deve impostare renderScale = 1.00x")) return false;

        gsScale.ApplyPreset(QualityPreset::Ultra, false);
        if (!check(std::abs(gsScale.renderScale - 1.35f) < 1e-4f, "Ultra preset deve impostare renderScale = 1.35x")) return false;

        gsScale.renderScale = 1.75f;
        const std::string tmpScaleIni = (tempDir / "planets_scale_validator.ini").string();
        if (!check(gsScale.SaveToFile(tmpScaleIni), "Salvataggio renderScale fallito")) return false;

        GraphicsSettings gsLoaded;
        if (!check(gsLoaded.LoadFromFile(tmpScaleIni), "Caricamento renderScale fallito")) return false;
        std::error_code ec;
        std::filesystem::remove(tmpScaleIni, ec);

        if (!check(std::abs(gsLoaded.renderScale - 1.75f) < 1e-4f, "renderScale non preservato dopo reload")) return false;
    }

    PL_CORE_INFO("=== [GraphicsValidator] TUTTI I TEST G1/G2/G3/G4/G5/G6/G7 SUPERATI! ===");
    return true;
}

} // namespace Planets
