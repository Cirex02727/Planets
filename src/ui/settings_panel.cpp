#include "plpch.h"
#include "ui/settings_panel.h"

#include <imgui.h>

namespace Planets {

void SettingsPanel::MarkCustomIfModified(GraphicsSettings& settings, bool modified) const {
    if (modified && settings.preset != QualityPreset::Custom) {
        settings.preset = QualityPreset::Custom;
    }
}

SettingsPanelResult SettingsPanel::Render(GraphicsSettings& settings,
                                          const std::string& glRenderer,
                                          bool isLowEndHardware,
                                          const std::string& configPath) {
    SettingsPanelResult result{};

    ImGui::Begin("Settings");

    // --- Selettore Preset Globale ---
    ImGui::TextUnformatted("Quality Preset:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0f);

    // Ordine nel menu (dal piu' leggero al piu' pesante) != valori dell'enum (Minimal e' stato aggiunto in fondo
    // per non invalidare i settings.ini gia' salvati)
    const char* presetItems[] = { "Minimal", "Low", "Medium", "High", "Ultra", "Custom" };
    const QualityPreset presetOrder[] = { QualityPreset::Minimal, QualityPreset::Low, QualityPreset::Medium,
                                          QualityPreset::High, QualityPreset::Ultra, QualityPreset::Custom };
    int currentPresetIdx = 5;
    for (int i = 0; i < 6; ++i) {
        if (presetOrder[i] == settings.preset) currentPresetIdx = i;
    }
    if (ImGui::Combo("##QualityPreset", &currentPresetIdx, presetItems, 6)) {
        const QualityPreset chosen = presetOrder[currentPresetIdx];
        if (chosen != QualityPreset::Custom) {
            const float prevLod = settings.lodDistanceBias;
            settings.ApplyPreset(chosen, isLowEndHardware);
            if (settings.lodDistanceBias != prevLod) {
                result.lodBiasChanged = true;
            }
        } else {
            settings.preset = QualityPreset::Custom;
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Auto")) {
        const float prevLod = settings.lodDistanceBias;
        settings.DetectAutoPreset(glRenderer, isLowEndHardware);
        if (settings.lodDistanceBias != prevLod) {
            result.lodBiasChanged = true;
        }
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Rileva automaticamente il preset ottimale per la GPU/CPU");
    }

    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        result.saved = settings.SaveToFile(configPath);
    }

    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        const float prevLod = settings.lodDistanceBias;
        const bool prevVsync = settings.vsync;
        if (settings.LoadFromFile(configPath)) {
            result.lodBiasChanged = (settings.lodDistanceBias != prevLod);
            result.vsyncChanged   = (settings.vsync != prevVsync);
        }
    }

    ImGui::Separator();

    // --- Tab Bar: Graphics | Post-Process | Sky | Performance ---
    if (ImGui::BeginTabBar("SettingsTabs")) {

        // 1. GRAPHICS
        if (ImGui::BeginTabItem("Graphics")) {
            const char* qualityLevelItems[] = { "Off", "Low", "High" };

            int shadowsIdx = static_cast<int>(settings.shadows);
            if (ImGui::Combo("Sun Shadows (CSM)", &shadowsIdx, qualityLevelItems, 3)) {
                settings.shadows = static_cast<QualityLevel>(shadowsIdx);
                MarkCustomIfModified(settings, true);
            }

            int ssaoIdx = static_cast<int>(settings.ssao);
            if (ImGui::Combo("Ambient Occlusion (GTAO/SSAO)", &ssaoIdx, qualityLevelItems, 3)) {
                settings.ssao = static_cast<QualityLevel>(ssaoIdx);
                MarkCustomIfModified(settings, true);
            }

            const char* cloudItems[] = { "Off", "Layer", "Volumetric" };
            int cloudIdx = static_cast<int>(settings.clouds);
            if (ImGui::Combo("Planetary Clouds", &cloudIdx, cloudItems, 3)) {
                settings.clouds = static_cast<CloudQuality>(cloudIdx);
                MarkCustomIfModified(settings, true);
            }

            const char* aaItems[] = { "Off", "FXAA", "TAA" };
            int aaIdx = static_cast<int>(settings.antiAliasing);
            if (ImGui::Combo("Anti-Aliasing", &aaIdx, aaItems, 3)) {
                settings.antiAliasing = static_cast<AntiAliasingMode>(aaIdx);
                MarkCustomIfModified(settings, true);
            }

            ImGui::Spacing();
            bool lookChanged = ImGui::SliderFloat("Flat Shading (look low-poly)", &settings.flatShading, 0.0f, 1.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("0 = terreno morbido, 1 = facce piatte stile Astroneer");
            }
            MarkCustomIfModified(settings, lookChanged);
            ImGui::EndTabItem();
        }

        // 2. POST-PROCESS
        if (ImGui::BeginTabItem("Post-Process")) {
            bool changed = false;

            changed |= ImGui::Checkbox("HDR Bloom", &settings.enableBloom);
            if (settings.enableBloom) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("Bloom Intensity", &settings.bloomIntensity, 0.0f, 1.5f, "%.2f");
                changed |= ImGui::SliderFloat("Bloom Radius", &settings.bloomRadius, 0.25f, 2.0f, "%.2f");
                ImGui::Unindent(16.0f);
            }

            ImGui::Separator();
            changed |= ImGui::Checkbox("Auto-Exposure", &settings.autoExposure);
            changed |= ImGui::SliderFloat("Exposure (ACES)", &settings.exposure, 0.5f, 2.5f, "%.2f");
            changed |= ImGui::SliderFloat("Saturation", &settings.saturation, 0.6f, 1.5f, "%.2f");

            ImGui::Separator();
            changed |= ImGui::Checkbox("Chromatic Aberration", &settings.enableChromaticAb);
            if (settings.enableChromaticAb) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("Aberration Strength", &settings.chromaticAberration, 0.0f, 2.0f, "%.2f");
                ImGui::Unindent(16.0f);
            }

            changed |= ImGui::Checkbox("Vignette", &settings.enableVignette);
            if (settings.enableVignette) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("Vignette Strength", &settings.vignetteStrength, 0.0f, 0.8f, "%.2f");
                ImGui::Unindent(16.0f);
            }

            ImGui::Separator();
            changed |= ImGui::Checkbox("God Rays (Light Shafts)", &settings.godRays);
            if (settings.godRays) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("God Rays Intensity", &settings.godRaysIntensity, 0.0f, 1.5f, "%.2f");
                ImGui::Unindent(16.0f);
            }

            changed |= ImGui::Checkbox("Lens Flare", &settings.lensFlare);
            if (settings.lensFlare) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("Lens Flare Intensity", &settings.lensFlareIntensity, 0.0f, 1.5f, "%.2f");
                ImGui::Unindent(16.0f);
            }

            MarkCustomIfModified(settings, changed);
            ImGui::EndTabItem();
        }

        // 3. SKY
        if (ImGui::BeginTabItem("Sky")) {
            bool changed = false;

            changed |= ImGui::Checkbox("Procedural Starfield", &settings.starfield);
            if (settings.starfield) {
                ImGui::Indent(16.0f);
                changed |= ImGui::SliderFloat("Star Density", &settings.starDensityMultiplier, 0.2f, 2.5f, "%.2fx");
                ImGui::Unindent(16.0f);
            }

            changed |= ImGui::Checkbox("Background Galaxies & Nebula", &settings.galaxies);

            ImGui::Spacing();
            ImGui::TextDisabled("Controlla il rendering del cielo profondo per galassia (G2).");
            ImGui::EndTabItem();

            MarkCustomIfModified(settings, changed);
        }

        // 4. PERFORMANCE
        if (ImGui::BeginTabItem("Performance")) {
            bool changed = false;

            const char* scaleMode = (settings.renderScale < 0.99f)
                ? "Downsampling"
                : ((settings.renderScale > 1.01f) ? "Supersampling" : "Native");
            if (ImGui::SliderFloat("Render Scale", &settings.renderScale, 0.25f, 2.00f, "%.2fx")) {
                settings.renderScale = std::round(settings.renderScale * 20.0f) / 20.0f; // Step 0.05x
                changed = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Risoluzione di rendering 3D: < 1.0x downsampling (piu' veloce), > 1.0x supersampling");
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", scaleMode);

            changed |= ImGui::SliderFloat("Prop Density", &settings.propDensityScale, 0.0f, 1.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Frazione di alberi/rocce mostrata (sono sempre gli stessi: nessun 'swimming')");
            }
            changed |= ImGui::Checkbox("Fast Auto-Exposure", &settings.fastExposure);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Auto-esposizione leggera senza la catena bloom (molto piu' veloce senza GPU)");
            }
            ImGui::SameLine();
            changed |= ImGui::Checkbox("Simple Terrain Shading", &settings.simpleTerrainShading);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Terreno senza micro-dettaglio procedurale e con atmosfera semplificata");
            }

            changed |= ImGui::Checkbox("Frustum + Horizon Culling", &settings.enableCulling);
            changed |= ImGui::Checkbox("GPU Compute Culling", &settings.enableComputeCulling);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Usa compute shader per frustum culling su GPU (più veloce, richiede OpenGL 4.3+)");
            }
            changed |= ImGui::Checkbox("GPU Occlusion Culling", &settings.enableOcclusionCulling);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Scarta chunk totalmente occlusi (depth pre-pass + query asincrone)");
            }
            changed |= ImGui::Checkbox("World-Anchored Props Scatter", &settings.showProps);

            if (ImGui::SliderFloat("LOD Distance Bias", &settings.lodDistanceBias, 2.0f, 5.0f, "%.2f")) {
                changed = true;
                result.lodBiasChanged = true;
            }

            changed |= ImGui::SliderInt("Max Mesh Uploads / Frame", &settings.maxUploadsPerFrame, 4, 96);
            changed |= ImGui::SliderFloat("Prop Draw Distance (m)", &settings.propDrawDistance, 40.0f, 400.0f, "%.0f");

            if (ImGui::Checkbox("VSync", &settings.vsync)) {
                result.vsyncChanged = true;
            }

            ImGui::Separator();
            if (IsSoftwareRenderer(glRenderer)) {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.3f, 1.0f),
                                   "ATTENZIONE: rendering software (nessuna GPU). Usa il preset Minimal.");
            }
            ImGui::TextDisabled("Hardware: %s | Profilo CPU: %s",
                                glRenderer.c_str(),
                                isLowEndHardware ? "Low-End (<= 2 thread)" : "Standard / Multi-Core");

            MarkCustomIfModified(settings, changed);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
    return result;
}

} // namespace Planets
