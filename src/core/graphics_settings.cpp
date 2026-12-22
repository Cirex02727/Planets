#include "plpch.h"
#include "core/graphics_settings.h"

#include "core/log.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Planets {

namespace {

std::string ToLower(std::string s) {
	std::transform(s.begin(), s.end(), s.begin(),
	[](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return s;
}

std::string Trim(const std::string& s) {
	size_t start = 0;
	while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
		++start;
	}
	size_t end = s.size();
	while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
		--end;
	}
	return s.substr(start, end - start);
}

} // namespace

bool IsSoftwareRenderer(const std::string& glRenderer) {
	const std::string gpu = ToLower(glRenderer);
	return gpu.find("llvmpipe") != std::string::npos ||
	       gpu.find("softpipe") != std::string::npos ||
	       gpu.find("swrast") != std::string::npos ||
	       gpu.find("swiftshader") != std::string::npos ||
	       gpu.find("microsoft basic") != std::string::npos ||
	       gpu.find("software") != std::string::npos;
}

const char* ToString(QualityPreset preset) {
	switch (preset) {
	case QualityPreset::Low:
		return "Low";
	case QualityPreset::Medium:
		return "Medium";
	case QualityPreset::High:
		return "High";
	case QualityPreset::Ultra:
		return "Ultra";
	case QualityPreset::Minimal:
		return "Minimal";
	case QualityPreset::Custom:
		return "Custom";
	}
	return "Custom";
}

const char* ToString(QualityLevel level) {
	switch (level) {
	case QualityLevel::Off:
		return "Off";
	case QualityLevel::Low:
		return "Low";
	case QualityLevel::High:
		return "High";
	}
	return "Off";
}

const char* ToString(CloudQuality quality) {
	switch (quality) {
	case CloudQuality::Off:
		return "Off";
	case CloudQuality::Layer:
		return "Layer";
	case CloudQuality::Volumetric:
		return "Volumetric";
	}
	return "Off";
}

const char* ToString(AntiAliasingMode mode) {
	switch (mode) {
	case AntiAliasingMode::Off:
		return "Off";
	case AntiAliasingMode::FXAA:
		return "FXAA";
	case AntiAliasingMode::TAA:
		return "TAA";
	}
	return "Off";
}

void GraphicsSettings::ApplyPreset(QualityPreset targetPreset, bool isLowEndHardware) {
	if (targetPreset == QualityPreset::Custom) {
		preset = QualityPreset::Custom;
		return;
	}

	preset = targetPreset;

	switch (targetPreset) {
	case QualityPreset::Low:
		shadows               = QualityLevel::Off;
		ssao                  = QualityLevel::Off;
		clouds                = CloudQuality::Off;
		antiAliasing          = AntiAliasingMode::Off;
		enableBloom           = false;
		bloomIntensity        = 0.25f;
		bloomRadius           = 0.85f;
		autoExposure          = true;
		exposure              = 0.95f;
		saturation            = 1.05f;
		enableChromaticAb     = false;
		chromaticAberration   = 0.0f;
		enableVignette        = false;
		vignetteStrength      = 0.0f;
		godRays               = false;
		godRaysIntensity      = 0.25f;
		lensFlare             = false;
		lensFlareIntensity    = 0.20f;
        starfield             = true;
        starDensityMultiplier = 0.65f;
        galaxies              = false;
        renderScale           = 0.65f;
        enableCulling         = true;
		showProps             = true;
		lodDistanceBias       = 2.8f;
		maxUploadsPerFrame    = 12;
		propDrawDistance      = 110.0f;
		flatShading           = 0.5f;
		fastExposure          = false;
		propDensityScale      = 1.0f;
		simpleTerrainShading  = false;
		break;

	case QualityPreset::Minimal:
		// PC senza GPU (rendering software su CPU): obiettivo ~10 FPS. Ogni scelta qui sotto toglie lavoro per-pixel.
		shadows               = QualityLevel::Off;
		ssao                  = QualityLevel::Off;
		clouds                = CloudQuality::Off;
		antiAliasing          = AntiAliasingMode::Off;
		enableBloom           = false;
		bloomIntensity        = 0.25f;
		bloomRadius           = 0.85f;
		autoExposure          = true;     // resta attiva (giorno/notte), ma in versione leggera: vedi fastExposure
		fastExposure          = true;
		exposure              = 0.95f;
		saturation            = 1.05f;
		enableChromaticAb     = false;
		chromaticAberration   = 0.0f;
		enableVignette        = false;
		vignetteStrength      = 0.0f;
		godRays               = false;
		godRaysIntensity      = 0.25f;
		lensFlare             = false;
		lensFlareIntensity    = 0.20f;
		starfield             = false;    // niente passata cielo a tutto schermo (il cielo diurno viene dall'atmosfera)
		starDensityMultiplier = 0.5f;
		galaxies              = false;
		renderScale           = 0.50f;   // 0.40 non e' piu' veloce: il costo residuo e' l'interfaccia ImGui, non i pixel 3D
		enableCulling         = true;
		showProps             = true;
		propDrawDistance      = 45.0f;
		propDensityScale      = 0.35f;
		simpleTerrainShading  = true;
		flatShading           = 0.5f;
		lodDistanceBias       = 2.4f;
		maxUploadsPerFrame    = 6;
		break;

	case QualityPreset::Medium:
		shadows               = QualityLevel::Low;
		ssao                  = QualityLevel::Low;
		clouds                = CloudQuality::Layer;
		antiAliasing          = AntiAliasingMode::FXAA;
		enableBloom           = true;
		bloomIntensity        = 0.30f;
		bloomRadius           = 0.95f;
		autoExposure          = true;
		exposure              = 0.95f;
		saturation            = 1.08f;
		enableChromaticAb     = false;
		chromaticAberration   = 0.0f;
		enableVignette        = true;
		vignetteStrength      = 0.18f;
		godRays               = false;
		godRaysIntensity      = 0.35f;
		lensFlare             = true;
		lensFlareIntensity    = 0.25f;
        starfield             = true;
        starDensityMultiplier = 0.85f;
        galaxies              = true;
        renderScale           = 0.85f;
        enableCulling         = true;
		showProps             = true;
		lodDistanceBias       = 3.3f;
		maxUploadsPerFrame    = isLowEndHardware ? 16 : 28;
		propDrawDistance      = 180.0f;
		flatShading           = 0.5f;
		fastExposure          = false;
		propDensityScale      = 1.0f;
		simpleTerrainShading  = false;
		break;

	case QualityPreset::High:
		shadows               = QualityLevel::High;
		ssao                  = QualityLevel::Low;
		clouds                = CloudQuality::Volumetric;
		antiAliasing          = AntiAliasingMode::FXAA;
		enableBloom           = true;
		bloomIntensity        = 0.35f;
		bloomRadius           = 1.0f;
		autoExposure          = true;
		exposure              = 0.95f;
		saturation            = 1.08f;
		enableChromaticAb     = true;
		chromaticAberration   = 0.45f;
		enableVignette        = true;
		vignetteStrength      = 0.22f;
		godRays               = true;
		godRaysIntensity      = 0.45f;
		lensFlare             = true;
		lensFlareIntensity    = 0.35f;
		starfield             = true;
        starDensityMultiplier = 1.0f;
        galaxies              = true;
        renderScale           = 1.0f;
        enableCulling         = true;
		showProps             = true;
		lodDistanceBias       = 3.8f;
		maxUploadsPerFrame    = isLowEndHardware ? 20 : 48;
		propDrawDistance      = 240.0f;
		flatShading           = 0.5f;
		fastExposure          = false;
		propDensityScale      = 1.0f;
		simpleTerrainShading  = false;
		break;

	case QualityPreset::Ultra:
		shadows               = QualityLevel::High;
		ssao                  = QualityLevel::High;
		clouds                = CloudQuality::Volumetric;
		antiAliasing          = AntiAliasingMode::TAA;
		enableBloom           = true;
		bloomIntensity        = 0.40f;
		bloomRadius           = 1.1f;
		autoExposure          = true;
		exposure              = 0.95f;
		saturation            = 1.10f;
		enableChromaticAb     = true;
		chromaticAberration   = 0.50f;
		enableVignette        = true;
		vignetteStrength      = 0.24f;
		godRays               = true;
		godRaysIntensity      = 0.55f;
		lensFlare             = true;
		lensFlareIntensity    = 0.40f;
		starfield             = true;
        starDensityMultiplier = 1.35f;
        galaxies              = true;
        renderScale           = 1.35f;
        enableCulling         = true;
		showProps             = true;
		lodDistanceBias       = 4.4f;
		maxUploadsPerFrame    = isLowEndHardware ? 24 : 64;
		propDrawDistance      = 320.0f;
		flatShading           = 0.5f;
		fastExposure          = false;
		propDensityScale      = 1.0f;
		simpleTerrainShading  = false;
		break;

	case QualityPreset::Custom:
		break;
	}
}

void GraphicsSettings::DetectAutoPreset(const std::string& glRenderer, bool isLowEndHardware) {
	const std::string gpu = ToLower(glRenderer);

	const bool isIntegratedOrSoftware =
	    gpu.find("intel") != std::string::npos ||
	    gpu.find("llvmpipe") != std::string::npos ||
	    gpu.find("swiftshader") != std::string::npos ||
	    gpu.find("microsoft basic") != std::string::npos ||
	    gpu.find("vega 3") != std::string::npos ||
	    gpu.find("vega 8") != std::string::npos;

	const bool isHighEndDiscrete =
	    gpu.find("rtx") != std::string::npos ||
	    gpu.find("rx 6") != std::string::npos ||
	    gpu.find("rx 7") != std::string::npos ||
	    gpu.find("rx 9") != std::string::npos ||
	    gpu.find("gtx 1080") != std::string::npos ||
	    gpu.find("gtx 1660") != std::string::npos ||
	    gpu.find("arc a7") != std::string::npos;

	QualityPreset detected = QualityPreset::High;
	if (IsSoftwareRenderer(glRenderer)) {
		detected = QualityPreset::Minimal;   // nessuna GPU: il preset piu' leggero
	} else if (isLowEndHardware || isIntegratedOrSoftware) {
		detected = QualityPreset::Low;
	} else if (isHighEndDiscrete) {
		detected = QualityPreset::Ultra;
	} else {
		detected = QualityPreset::Medium;
	}

	ApplyPreset(detected, isLowEndHardware);
	PL_CORE_INFO("[Settings] Auto-Preset rilevato: {} (GPU: '{}', lowEndCPU: {})",
	             ToString(detected), glRenderer, isLowEndHardware);
}

bool GraphicsSettings::SaveToFile(const std::string& filepath) const {
	std::ofstream out(filepath, std::ios::trunc);
	if (!out.is_open()) {
		PL_CORE_WARN("[Settings] Impossibile salvare '{}'", filepath);
		return false;
	}

	out << "# Planets Engine - Graphics Settings\n";
	out << "preset=" << static_cast<int>(preset) << "\n\n";

	out << "[Graphics]\n";
	out << "shadows=" << static_cast<int>(shadows) << "\n";
	out << "ssao=" << static_cast<int>(ssao) << "\n";
	out << "clouds=" << static_cast<int>(clouds) << "\n";
	out << "antiAliasing=" << static_cast<int>(antiAliasing) << "\n\n";

	out << "[PostProcess]\n";
	out << "enableBloom=" << (enableBloom ? 1 : 0) << "\n";
	out << "bloomIntensity=" << bloomIntensity << "\n";
	out << "bloomRadius=" << bloomRadius << "\n";
	out << "autoExposure=" << (autoExposure ? 1 : 0) << "\n";
	out << "exposure=" << exposure << "\n";
	out << "saturation=" << saturation << "\n";
	out << "enableChromaticAb=" << (enableChromaticAb ? 1 : 0) << "\n";
	out << "chromaticAberration=" << chromaticAberration << "\n";
	out << "enableVignette=" << (enableVignette ? 1 : 0) << "\n";
	out << "vignetteStrength=" << vignetteStrength << "\n";
	out << "godRays=" << (godRays ? 1 : 0) << "\n";
	out << "godRaysIntensity=" << godRaysIntensity << "\n";
	out << "lensFlare=" << (lensFlare ? 1 : 0) << "\n";
	out << "lensFlareIntensity=" << lensFlareIntensity << "\n\n";

	out << "[Sky]\n";
	out << "starfield=" << (starfield ? 1 : 0) << "\n";
	out << "starDensityMultiplier=" << starDensityMultiplier << "\n";
	out << "galaxies=" << (galaxies ? 1 : 0) << "\n\n";

	out << "[Performance]\n";
    out << "renderScale=" << renderScale << "\n";
	out << "fastExposure=" << (fastExposure ? 1 : 0) << "\n";
	out << "propDensityScale=" << propDensityScale << "\n";
	out << "simpleTerrainShading=" << (simpleTerrainShading ? 1 : 0) << "\n";
	out << "enableCulling=" << (enableCulling ? 1 : 0) << "\n";
	out << "enableComputeCulling=" << (enableComputeCulling ? 1 : 0) << "\n";
	out << "enableOcclusionCulling=" << (enableOcclusionCulling ? 1 : 0) << "\n";
	out << "showProps=" << (showProps ? 1 : 0) << "\n";
	out << "lodDistanceBias=" << lodDistanceBias << "\n";
	out << "maxUploadsPerFrame=" << maxUploadsPerFrame << "\n";
	out << "vsync=" << (vsync ? 1 : 0) << "\n";
	out << "propDrawDistance=" << propDrawDistance << "\n\n";

	out << "[Look]\n";
	out << "flatShading=" << flatShading << "\n";
	PL_CORE_INFO("[Settings] Configurazione salvata in '{}'", filepath);
	return true;
}
bool GraphicsSettings::LoadFromFile(const std::string& filepath) {
	std::ifstream in(filepath);
	if (!in.is_open()) {
		return false;
	}
	std::string line;
	while (std::getline(in, line)) {
		line = Trim(line);
		if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') {
			continue;
		}
		const size_t eq = line.find('=');
		if (eq == std::string::npos) continue;
		const std::string key = Trim(line.substr(0, eq));
		const std::string val = Trim(line.substr(eq + 1));
		try {
			if (key == "preset") {
				int v = std::clamp(std::stoi(val), 0, static_cast<int>(QualityPreset::Minimal));
				preset = static_cast<QualityPreset>(v);
			} else if (key == "shadows") {
				int v = std::clamp(std::stoi(val), 0, static_cast<int>(QualityLevel::High));
				shadows = static_cast<QualityLevel>(v);
			} else if (key == "ssao") {
				int v = std::clamp(std::stoi(val), 0, static_cast<int>(QualityLevel::High));
				ssao = static_cast<QualityLevel>(v);
			} else if (key == "clouds") {
				int v = std::clamp(std::stoi(val), 0, static_cast<int>(CloudQuality::Volumetric));
				clouds = static_cast<CloudQuality>(v);
			} else if (key == "antiAliasing") {
				int v = std::clamp(std::stoi(val), 0, static_cast<int>(AntiAliasingMode::TAA));
				antiAliasing = static_cast<AntiAliasingMode>(v);
			} else if (key == "enableBloom") {
				enableBloom = (std::stoi(val) != 0);
			} else if (key == "bloomIntensity") {
				bloomIntensity = std::clamp(std::stof(val), 0.0f, 1.5f);
			} else if (key == "bloomRadius") {
				bloomRadius = std::clamp(std::stof(val), 0.25f, 2.0f);
			} else if (key == "autoExposure") {
				autoExposure = (std::stoi(val) != 0);
			} else if (key == "exposure") {
				exposure = std::clamp(std::stof(val), 0.2f, 4.0f);
			} else if (key == "saturation") {
				saturation = std::clamp(std::stof(val), 0.0f, 2.0f);
			} else if (key == "enableChromaticAb") {
				enableChromaticAb = (std::stoi(val) != 0);
			} else if (key == "chromaticAberration") {
				chromaticAberration = std::clamp(std::stof(val), 0.0f, 2.0f);
			} else if (key == "enableVignette") {
				enableVignette = (std::stoi(val) != 0);
			} else if (key == "vignetteStrength") {
				vignetteStrength = std::clamp(std::stof(val), 0.0f, 1.0f);
			} else if (key == "godRays") {
				godRays = (std::stoi(val) != 0);
			} else if (key == "godRaysIntensity") {
				godRaysIntensity = std::clamp(std::stof(val), 0.0f, 2.0f);
			} else if (key == "lensFlare") {
				lensFlare = (std::stoi(val) != 0);
			} else if (key == "lensFlareIntensity") {
				lensFlareIntensity = std::clamp(std::stof(val), 0.0f, 2.0f);
			} else if (key == "starfield") {
				starfield = (std::stoi(val) != 0);
			} else if (key == "starDensityMultiplier") {
				starDensityMultiplier = std::clamp(std::stof(val), 0.1f, 3.0f);
			} else if (key == "galaxies") {
                galaxies = (std::stoi(val) != 0);
            } else if (key == "renderScale") {
                renderScale = std::clamp(std::stof(val), 0.25f, 2.00f);
            } else if (key == "fastExposure") {
                fastExposure = (std::stoi(val) != 0);
            } else if (key == "propDensityScale") {
                propDensityScale = std::clamp(std::stof(val), 0.0f, 1.0f);
            } else if (key == "simpleTerrainShading") {
                simpleTerrainShading = (std::stoi(val) != 0);
            } else if (key == "enableCulling") {
				enableCulling = (std::stoi(val) != 0);
			} else if (key == "enableComputeCulling") {
				enableComputeCulling = (std::stoi(val) != 0);
			} else if (key == "enableOcclusionCulling") {
				enableOcclusionCulling = (std::stoi(val) != 0);
			} else if (key == "showProps") {
				showProps = (std::stoi(val) != 0);
			} else if (key == "lodDistanceBias") {
				lodDistanceBias = std::clamp(std::stof(val), 2.0f, 5.0f);
			} else if (key == "maxUploadsPerFrame") {
				maxUploadsPerFrame = std::clamp(std::stoi(val), 4, 128);
			} else if (key == "vsync") {
				vsync = (std::stoi(val) != 0);
			} else if (key == "propDrawDistance") {
				propDrawDistance = std::clamp(std::stof(val), 40.0f, 400.0f);
			} else if (key == "flatShading") {
				flatShading = std::clamp(std::stof(val), 0.0f, 1.0f);
			}
		} catch (...) {
			PL_CORE_WARN("[Settings] Valore non valido per chiave '{}' in '{}'", key, filepath);
		}
	}
	PL_CORE_INFO("[Settings] Configurazione caricata da '{}' (Preset: {})", filepath, ToString(preset));
	return true;
}
} // namespace Planets
