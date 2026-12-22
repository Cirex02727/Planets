#pragma once

#include <cstdint>
#include <string>

namespace Planets {

enum class QualityPreset : uint8_t {
    Low = 0,
    Medium,
    High,
    Ultra,
    Custom,
    Minimal   // aggiunto dopo Custom: gli indici salvati in settings.ini (0..4) restano validi
};

enum class QualityLevel : uint8_t {
    Off = 0,
    Low,
    High
};

enum class CloudQuality : uint8_t {
    Off = 0,
    Layer,
    Volumetric
};

enum class AntiAliasingMode : uint8_t {
    Off = 0,
    FXAA,
    TAA
};

struct GraphicsSettings {
    QualityPreset preset = QualityPreset::High;

    // --- Graphics (G3, G4, G5, G6) ---
    QualityLevel     shadows      = QualityLevel::High;
    QualityLevel     ssao         = QualityLevel::High;
    CloudQuality     clouds       = CloudQuality::Volumetric;
    AntiAliasingMode antiAliasing = AntiAliasingMode::FXAA;

    // --- Post-Process (G1 & G7) ---
    bool  enableBloom         = true;
    float bloomIntensity      = 0.35f;
    float bloomRadius         = 1.0f;
    bool  autoExposure        = true;
    float exposure            = 0.95f;
    float saturation          = 1.08f;
    bool  enableChromaticAb   = true;
    float chromaticAberration = 0.50f;
    bool  enableVignette      = true;
    float vignetteStrength    = 0.22f;
    bool  godRays             = true;
    float godRaysIntensity    = 0.45f;
    bool  lensFlare           = true;
    float lensFlareIntensity  = 0.35f;

    // --- Sky (G2) ---
    bool  starfield              = true;
    float starDensityMultiplier  = 1.0f;
    bool  galaxies               = true;

    // --- Performance & Rendering ---
    float  renderScale        = 1.0f; // 0.25x (downsampling estremo) .. 2.00x (supersampling)
    bool   enableCulling      = true;
    bool   enableComputeCulling = true;  // GPU compute shader per frustum culling (Phase 2)
    bool   enableOcclusionCulling = false; // Occlusion culling GPU (Phase 2, opt-in)
    bool   showProps          = true;
    float  lodDistanceBias    = 3.8f;
    int    maxUploadsPerFrame = 48;
    bool   vsync              = true;
    float  propDrawDistance   = 240.0f;  // distanza massima (m) a cui vengono disegnati alberi/rocce

    // --- Look ---
    float  flatShading        = 0.5f;    // 0 = normali morbide, 1 = facce piatte low-poly stile Astroneer

    // --- Risparmio estremo (preset Minimal: PC senza GPU) ---
    bool   fastExposure         = false; // auto-esposizione leggera: 144 campioni dell'HDR invece dell'intera catena bloom
    float  propDensityScale     = 1.0f;  // 0..1: frazione dei props mostrata (stabile: sono sempre gli stessi alberi)
    bool   simpleTerrainShading = false; // terreno senza micro-dettaglio procedurale, atmosfera e speculare semplificati
    void ApplyPreset(QualityPreset targetPreset, bool isLowEndHardware = false);
    void DetectAutoPreset(const std::string& glRenderer, bool isLowEndHardware);

    bool SaveToFile(const std::string& filepath = "settings.ini") const;
    bool LoadFromFile(const std::string& filepath = "settings.ini");
};

// True per rasterizzatori software (llvmpipe, swrast, SwiftShader, Basic Render Driver): nessuna GPU reale
bool IsSoftwareRenderer(const std::string& glRenderer);

const char* ToString(QualityPreset preset);
const char* ToString(QualityLevel level);
const char* ToString(CloudQuality quality);
const char* ToString(AntiAliasingMode mode);

} // namespace Planets
