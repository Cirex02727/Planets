#include "plpch.h"
#include "base.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>

static void GLAPIENTRY glDebugCallback([[maybe_unused]] GLenum source,
                                       [[maybe_unused]] GLenum type,
                                       [[maybe_unused]] GLuint id,
                                       GLenum severity,
                                       [[maybe_unused]] GLsizei length,
                                       const GLchar* message,
                                       [[maybe_unused]] const void* userParam) {
	if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;

	switch (severity) {
	case GL_DEBUG_SEVERITY_HIGH:
		PL_CORE_CRITICAL("[OpenGL] {}", message);
		break;
	case GL_DEBUG_SEVERITY_MEDIUM:
		PL_CORE_ERROR("[OpenGL] {}", message);
		break;
	case GL_DEBUG_SEVERITY_LOW:
		PL_CORE_WARN("[OpenGL] {}", message);
		break;
	default:
		PL_CORE_INFO("[OpenGL] {}", message);
		break;
	}
}

namespace {

bool HasGLExtension(const char* name) {
	GLint count = 0;
	glGetIntegerv(GL_NUM_EXTENSIONS, &count);
	for (GLint i = 0; i < count; ++i) {
		const char* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
		if (ext != nullptr && std::strcmp(ext, name) == 0) return true;
	}
	return false;
}

// VRAM dedicata (o libera) in MB tramite le estensioni NVIDIA/AMD. 0 = non determinabile (Intel/Mesa/iGPU).
uint64_t QueryVramMB() {
	if (HasGLExtension("GL_NVX_gpu_memory_info")) {
		GLint kb = 0;
		glGetIntegerv(0x9047, &kb);   // GPU_MEM_INFO_DEDICATED_VIDMEM_NVX
		if (kb > 0) return static_cast<uint64_t>(kb) / 1024;
	}
	if (HasGLExtension("GL_ATI_meminfo")) {
		GLint v[4] = { 0, 0, 0, 0 };
		glGetIntegerv(0x87FB, v);     // VBO_FREE_MEMORY_ATI (KB liberi)
		if (v[0] > 0) return static_cast<uint64_t>(v[0]) / 1024;
	}
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	Planets::Log::Init();
	PL_CORE_INFO("Inizializzazione Planets Engine...");

	if (!glfwInit()) {
		PL_CORE_CRITICAL("Errore inizializzazione GLFW");
		return -1;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, OPENGL_VERSION_MAJOR);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, OPENGL_VERSION_MINOR);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	GLFWwindow* window = glfwCreateWindow(WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TITLE, nullptr, nullptr);
	if (!window) {
		PL_CORE_CRITICAL("Errore creazione finestra GLFW");
		glfwTerminate();
		return -1;
	}

	glfwMakeContextCurrent(window);
	glfwSwapInterval(1);

	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
		PL_CORE_CRITICAL("Errore inizializzazione GLAD");
		return -1;
	}

	glfwSetWindowCloseCallback(window, [](GLFWwindow* win) {
		glfwSetWindowShouldClose(win, GLFW_TRUE);
	});

	PL_CORE_INFO("OpenGL Version: {}", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
	PL_CORE_INFO("GPU: {}", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

	glEnable(GL_DEBUG_OUTPUT);
	glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
	glDebugMessageCallback(glDebugCallback, nullptr);

	glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
	glDepthFunc(GL_GREATER);
	glEnable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	glFrontFace(GL_CCW);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	ImGui::StyleColorsDark();
	ImGui_ImplGlfw_InitForOpenGL(window, true);
	ImGui_ImplOpenGL3_Init(IMGUI_GLSL_VERSION);

	{
		// Framebuffer 1: Scena 3D in HDR (GL_RGBA16F + Reverse-Z Depth 32F)
		Planets::FramebufferSpecification hdrSpec;
		hdrSpec.Width  = WINDOW_WIDTH;
		hdrSpec.Height = WINDOW_HEIGHT;
		hdrSpec.HDR    = true;
		Planets::Framebuffer hdrSceneFramebuffer(hdrSpec);

		// Framebuffer 2: Output Tone-Mapped LDR (GL_RGBA8 per Viewport ImGui)
		Planets::FramebufferSpecification ldrSpec;
		ldrSpec.Width  = WINDOW_WIDTH;
		ldrSpec.Height = WINDOW_HEIGHT;
		ldrSpec.HDR    = false;
		Planets::Framebuffer viewportFramebuffer(ldrSpec);

		glm::vec2 viewportSize = { static_cast<float>(WINDOW_WIDTH), static_cast<float>(WINDOW_HEIGHT) };
		bool viewportHovered = false;

		Planets::MeshJobSystem meshJobSystem;
		const bool lowEnd = std::thread::hardware_concurrency() <= 2;

		const std::string glRendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

		std::filesystem::path exeDir = std::filesystem::current_path();
		if (argc > 0 && argv[0] != nullptr) {
			std::error_code ec;
			auto p = std::filesystem::weakly_canonical(std::filesystem::path(argv[0]), ec);
			if (!ec && p.has_parent_path()) {
				exeDir = p.parent_path();
			}
		}
		const std::string settingsPath = (exeDir / "settings.ini").string();

		Planets::GraphicsSettings gfxSettings;
		if (!gfxSettings.LoadFromFile(settingsPath)) {
			gfxSettings.DetectAutoPreset(glRendererStr, lowEnd);
			gfxSettings.SaveToFile(settingsPath);
		}

		// Senza GPU reale (VM, driver mancante) il rendering e' tutto su CPU: i preset alti sono inutilizzabili
		const bool softwareRenderer = Planets::IsSoftwareRenderer(glRendererStr);
		if (softwareRenderer) {
			PL_CORE_WARN("[Render] GPU software rilevata ('{}'): il rendering avviene sulla CPU. Installa i driver della GPU o "
			             "esegui su hardware reale per prestazioni normali.", glRendererStr);
			if (gfxSettings.preset == Planets::QualityPreset::High || gfxSettings.preset == Planets::QualityPreset::Ultra) {
				PL_CORE_WARN("[Render] Preset '{}' troppo pesante per il rendering software: applico il preset automatico (Low).",
				             Planets::ToString(gfxSettings.preset));
				gfxSettings.DetectAutoPreset(glRendererStr, lowEnd);
			}
		}

		// Override da riga di comando (benchmark/diagnosi, NON salvati su settings.ini):
		//   --preset <Minimal|Low|Medium|High|Ultra>   --set chiave=valore (ripetibile, stesse chiavi di settings.ini)
		{
			std::string overrides;
			for (int i = 1; i < argc; ++i) {
				if (argv[i] == nullptr) continue;
				if (std::strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
					const std::string name = argv[++i];
					for (Planets::QualityPreset p : { Planets::QualityPreset::Minimal, Planets::QualityPreset::Low, Planets::QualityPreset::Medium,
					                        Planets::QualityPreset::High, Planets::QualityPreset::Ultra }) {
						if (name == Planets::ToString(p)) gfxSettings.ApplyPreset(p, lowEnd);
					}
				} else if (std::strcmp(argv[i], "--set") == 0 && i + 1 < argc) {
					overrides += std::string(argv[++i]) + "\n";
				}
			}
			if (!overrides.empty()) {
				const std::string tmp = (std::filesystem::temp_directory_path() / "planets_cli_override.ini").string();
				{ std::ofstream o(tmp, std::ios::trunc); o << overrides; }
				gfxSettings.LoadFromFile(tmp);
				std::filesystem::remove(tmp);
			}
		}
		glfwSwapInterval(gfxSettings.vsync ? 1 : 0);

		// Budget VRAM del GiantBuffer in base alla macchina (prima: sempre 320 + 128 MB, anche su PC deboli)
		const uint64_t vramMB = QueryVramMB();
		uint64_t earthBufferMB;
		if (softwareRenderer)  earthBufferMB = 96;
		else if (vramMB > 0)   earthBufferMB = std::clamp<uint64_t>(vramMB / 5, 128, 768);
		else                   earthBufferMB = lowEnd ? 160 : 384;
		const uint64_t moonBufferMB = std::max<uint64_t>(earthBufferMB / 4, 48);
		PL_CORE_INFO("[Render] VRAM rilevata: {} MB -> GiantBuffer pianeta 1: {} MB, pianeta 2: {} MB",
		             vramMB, earthBufferMB, moonBufferMB);

		Planets::SettingsPanel settingsPanel;
		constexpr double kTargetRange = 500.0;

		// Configurazione Galassie procedurali (G2)
		std::map<uint32_t, Planets::GalaxyConfig> galaxies;
		{
			Planets::GalaxyConfig gal1;
			gal1.id                 = 1;
			gal1.name               = "Andromeda Prime";
			gal1.seed               = 7771337ULL;
			gal1.starDensity        = 0.95f;
			gal1.starColorCool      = { 0.65f, 0.80f, 1.00f };
			gal1.starColorWarm      = { 1.00f, 0.82f, 0.58f };
			gal1.starBrightness     = 1.75f;
			gal1.bandColor          = { 0.28f, 0.42f, 0.78f };
			gal1.bandWidth          = 0.18f;
			gal1.bandNormal         = glm::normalize(glm::vec3(0.35f, 0.86f, -0.37f));
			gal1.bandIntensity      = 0.30f;
			gal1.visibleGalaxyCount = 5;
			gal1.galaxySizeScale    = 0.85f;
			gal1.galaxyCoreColor    = { 1.00f, 0.88f, 0.70f };
			gal1.galaxyArmColor     = { 0.45f, 0.68f, 1.00f };
			gal1.nebulaTint         = { 0.05f, 0.09f, 0.18f };
			gal1.nebulaIntensity    = 0.15f;
			galaxies[gal1.id] = gal1;

			Planets::GalaxyConfig gal2;
			gal2.id                 = 2;
			gal2.name               = "Carina Nebula";
			gal2.seed               = 9918273ULL;
			gal2.starDensity        = 1.05f;
			gal2.starColorCool      = { 0.75f, 0.90f, 1.00f };
			gal2.starColorWarm      = { 1.00f, 0.68f, 0.45f };
			gal2.starBrightness     = 1.85f;
			gal2.bandColor          = { 0.62f, 0.30f, 0.54f };
			gal2.bandWidth          = 0.22f;
			gal2.bandNormal         = glm::normalize(glm::vec3(-0.52f, 0.64f, 0.56f));
			gal2.bandIntensity      = 0.35f;
			gal2.visibleGalaxyCount = 7;
			gal2.galaxySizeScale    = 0.95f;
			gal2.galaxyCoreColor    = { 1.00f, 0.80f, 0.58f };
			gal2.galaxyArmColor     = { 0.85f, 0.48f, 0.92f };
			gal2.nebulaTint         = { 0.14f, 0.05f, 0.16f };
			gal2.nebulaIntensity    = 0.18f;
			galaxies[gal2.id] = gal2;
		}

		std::vector<std::unique_ptr<Planets::Planet>> planets;

		// Pianeta 1: Zero crateri, Pianura piatta (pochi alberi), Foresta fitta (molti alberi, collinare), Collina ondosa, Pietra profonda + Grotte
		{
			Planets::PlanetConfig earthCfg;
			earthCfg.id                    = 1;
			earthCfg.galaxyId              = 1;
			earthCfg.worldPosition         = { 0.0, 0.0, 0.0 };
			earthCfg.planetRadius          = 100'000'000.0;
			earthCfg.minCaveRadius         = 99'988'000.0;
			earthCfg.maxNoiseAmp           = 2'400.0;
			earthCfg.baseVoxelSize         = 0.5;
			earthCfg.baseFrequency         = 0.00011;
			earthCfg.octaves               = 3;
			earthCfg.splitFactor           = static_cast<double>(gfxSettings.lodDistanceBias);
			earthCfg.caveFrequency         = 0.018;
			earthCfg.caveThreshold         = 0.62;
			earthCfg.enableCraters         = false;
			earthCfg.surfaceGravity        = 9.81;
			earthCfg.hasAtmosphere         = true;
			earthCfg.atmosphereHeightRatio = 0.045f;
			earthCfg.biomeFrequency        = 0.000055;
			earthCfg.deepStoneColor        = { 0.34f, 0.33f, 0.36f };
			earthCfg.deepStoneDepthMeters  = 3.5;
			earthCfg.clouds.enabled        = true;
			earthCfg.clouds.color          = { 0.96f, 0.98f, 1.00f };
			earthCfg.clouds.density        = 0.85f;
			earthCfg.clouds.coverage       = 0.48f;
			earthCfg.clouds.altitudeRatio  = 0.014f;
			earthCfg.clouds.thicknessRatio = 0.008f;
			earthCfg.clouds.windSpeed      = 0.012f;
			earthCfg.clouds.seed           = 2026;
			earthCfg.clouds.quality        = Planets::CloudQuality::Volumetric;
			earthCfg.giantBufferBytes       = earthBufferMB * 1024ULL * 1024ULL;

			Planets::BiomeConfig plains;
			plains.name           = "Pianura";
			plains.primaryColor   = { 0.36f, 0.62f, 0.25f };
			plains.secondaryColor = { 0.44f, 0.42f, 0.35f };
			plains.minRelAlt      = -1.0f;
			plains.maxRelAlt      = 1.0f;
			plains.minMoisture    = -1.0f;
			plains.maxMoisture    = -0.25f;
			plains.reliefScale    = 0.12f;
			plains.allowedProps   = Planets::PropMask::Tree | Planets::PropMask::Leaves;
			plains.propDensity    = 0.014f;
			plains.propTint       = { 0.32f, 0.64f, 0.24f };

			Planets::BiomeConfig forest;
			forest.name           = "Foresta";
			forest.primaryColor   = { 0.18f, 0.48f, 0.20f };
			forest.secondaryColor = { 0.34f, 0.35f, 0.28f };
			forest.minRelAlt      = -1.0f;
			forest.maxRelAlt      = 1.0f;
			forest.minMoisture    = -0.25f;
			forest.maxMoisture    = 0.45f;
			forest.reliefScale    = 0.45f;
			forest.allowedProps   = Planets::PropMask::Tree | Planets::PropMask::Leaves;
			forest.propDensity    = 0.175f;
			forest.propTint       = { 0.16f, 0.52f, 0.20f };

			Planets::BiomeConfig hills;
			hills.name           = "Collina";
			hills.primaryColor   = { 0.28f, 0.54f, 0.24f };
			hills.secondaryColor = { 0.44f, 0.43f, 0.45f };
			hills.minRelAlt      = -1.0f;
			hills.maxRelAlt      = 1.0f;
			hills.minMoisture    = 0.45f;
			hills.maxMoisture    = 1.0f;
			hills.reliefScale    = 0.95f;
			hills.allowedProps   = Planets::PropMask::Tree | Planets::PropMask::Leaves;
			hills.propDensity    = 0.036f;
			hills.propTint       = { 0.24f, 0.58f, 0.24f };

			earthCfg.biomes = { plains, forest, hills };
			planets.push_back(std::make_unique<Planets::Planet>(earthCfg));
		}

		// Pianeta 2: Asteroide/Luna a patata
		{
			Planets::PlanetConfig moonCfg;
			moonCfg.id                   = 2;
			moonCfg.galaxyId             = 2;
			moonCfg.worldPosition        = { 220'000'000.0, 40'000'000.0, -150'000'000.0 };
			moonCfg.planetRadius         = 15'000'000.0;
			moonCfg.macroShapeAmp        = 3'200'000.0;
			moonCfg.maxNoiseAmp          = 12'000.0;
			moonCfg.minCaveRadius        = 14'985'000.0;
			moonCfg.baseVoxelSize        = 1.0;
			moonCfg.baseFrequency        = 0.00004;
			moonCfg.octaves              = 3;
			moonCfg.splitFactor          = static_cast<double>(gfxSettings.lodDistanceBias);
			moonCfg.caveFrequency        = 0.012;
			moonCfg.caveThreshold        = 0.84;
			moonCfg.enableCraters        = true;
			moonCfg.craterFrequency      = 0.00022;
			moonCfg.craterDepth          = 180.0;
			moonCfg.craterRimHeight      = 42.0;
			moonCfg.surfaceGravity       = 2.2;
			moonCfg.hasAtmosphere        = false;
			moonCfg.biomeFrequency       = 0.00003;
			moonCfg.deepStoneColor       = { 0.28f, 0.28f, 0.30f };
			moonCfg.deepStoneDepthMeters = 2.5;
			moonCfg.seed                 = 4242;
			moonCfg.giantBufferBytes       = moonBufferMB * 1024ULL * 1024ULL;

			Planets::BiomeConfig lunarDust;
			lunarDust.name           = "Regolite Lunare";
			lunarDust.primaryColor   = { 0.52f, 0.52f, 0.54f };
			lunarDust.secondaryColor = { 0.36f, 0.36f, 0.38f };
			lunarDust.minRelAlt      = -1.0f;
			lunarDust.maxRelAlt      = 1.0f;
			lunarDust.minMoisture    = -0.2f;
			lunarDust.maxMoisture    = 1.0f;
			lunarDust.allowedProps   = Planets::PropMask::Rock;
			lunarDust.propDensity    = 0.055f;
			lunarDust.propTint       = { 0.48f, 0.48f, 0.50f };

			Planets::BiomeConfig lunarMare;
			lunarMare.name           = "Basalto Lunare";
			lunarMare.primaryColor   = { 0.34f, 0.34f, 0.36f };
			lunarMare.secondaryColor = { 0.25f, 0.25f, 0.27f };
			lunarMare.minRelAlt      = -1.0f;
			lunarMare.maxRelAlt      = 0.4f;
			lunarMare.minMoisture    = -1.0f;
			lunarMare.maxMoisture    = 0.2f;
			lunarMare.allowedProps   = Planets::PropMask::Rock;
			lunarMare.propDensity    = 0.040f;
			lunarMare.propTint       = { 0.38f, 0.38f, 0.40f };

			moonCfg.biomes = { lunarDust, lunarMare };
			planets.push_back(std::make_unique<Planets::Planet>(moonCfg));
		}

		// Cartella salvataggi accanto all'eseguibile (Phase 1: Persistence)
		const std::filesystem::path savesDir = exeDir / "saves";
		const std::filesystem::path worldConfigPath = savesDir / "world.plworld";
		{
			std::vector<Planets::PlanetConfig> savedPlanetCfgs;
			for (const auto& p : planets) savedPlanetCfgs.push_back(p->GetConfig());
			if (Planets::VoxelSerializer::LoadWorldConfigs(worldConfigPath, galaxies, savedPlanetCfgs)) {
				for (size_t idx = 0; idx < planets.size() && idx < savedPlanetCfgs.size(); ++idx) {
					planets[idx]->GetMutableConfig() = savedPlanetCfgs[idx];
					planets[idx]->GetOctree().GetConfig() = savedPlanetCfgs[idx];
				}
			}
			for (auto& p : planets) {
				const std::filesystem::path pSave = savesDir / ("planet_" + std::to_string(p->GetConfig().id) + ".plsave");
				if (std::filesystem::exists(pSave)) {
					p->LoadEdits(pSave, meshJobSystem);
				}
			}
		}

		Planets::Shader planetShader("res/shaders/planet_indirect.glsl");
		Planets::SkyRenderer skyRenderer;
		Planets::AtmosphereRenderer atmosphereRenderer;
		Planets::CloudRenderer cloudRenderer;
		Planets::ShadowRenderer shadowRenderer;
		Planets::SSAORenderer ssaoRenderer;
		Planets::TAARenderer taaRenderer;
		Planets::PostProcessRenderer postProcessRenderer;
		Planets::PostProcessSettings postSettings;
		Planets::PlanetCharacterController playerController;
		Planets::OctreeDebugRenderer octreeDebug;

		// Suite di validazione: solo su richiesta (`Planets --validate`), NON a ogni avvio.
		// Esce con codice 0 se tutti i test passano, 1 altrimenti.
		for (int i = 1; i < argc; ++i) {
			if (argv[i] != nullptr && std::strcmp(argv[i], "--validate") == 0) {
				bool allOk = true;
				allOk &= Planets::GiantBufferValidator::RunAllocatorUnitTests();
				allOk &= Planets::PlanetSwapValidator::RunFullReport();
				allOk &= Planets::TerraformingValidator::RunFullReport();
				allOk &= Planets::PropValidator::RunFullReport();
				allOk &= Planets::PhysicsValidator::RunFullReport();
				allOk &= Planets::GraphicsValidator::RunFullReport();
				allOk &= Planets::PersistenceValidator::RunFullReport();
				PL_CORE_INFO("=== VALIDAZIONE COMPLETA: {} ===", allOk ? "TUTTO OK" : "FALLITA");
				return allOk ? 0 : 1;
			}
		}

		// Opzioni di sviluppo: `--land` parte sulla superficie del pianeta 1; `--frames N` chiude dopo N frame;
		// `--screenshot file.ppm` salva l'ultimo frame (utile per controllare il rendering senza GUI).
		bool startLanded = false;
		bool startHudHidden = false;
		int  maxFrames = 0;
		std::string screenshotPath;
		for (int i = 1; i < argc; ++i) {
			if (argv[i] == nullptr) continue;
			if (std::strcmp(argv[i], "--land") == 0) startLanded = true;
			else if (std::strcmp(argv[i], "--no-hud") == 0) startHudHidden = true;
			else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) maxFrames = std::max(0, std::atoi(argv[++i]));
			else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) screenshotPath = argv[++i];
		}

		Planets::Camera camera(45.0f, static_cast<float>(WINDOW_WIDTH) / static_cast<float>(WINDOW_HEIGHT), 0.5f, 500000000.0f);
		camera.SetPosition({ 0.0, 0.0, 260'000'000.0 });
		camera.SetMoveSpeed(25'000'000.0);
		if (startLanded) {
			camera.SetPosition(planets[0]->GetSurfacePoint({ 0.0, 0.0, 1.0 }, 25.0));
			camera.SetMoveSpeed(80.0);
		}
		uint64_t frameIndex = 0;
		uint32_t lastCameraW = 0;
		uint32_t lastCameraH = 0;
		// Diagnosi prestazioni (solo sviluppo): PLANETS_SKIP=terrain,props,sky,clouds,atmo disattiva quei pass
		const std::string skipList = (std::getenv("PLANETS_SKIP") != nullptr) ? std::getenv("PLANETS_SKIP") : "";
		auto skipPass = [&skipList](const char* name) { return skipList.find(name) != std::string::npos; };
		double benchStart = 0.0;
		uint64_t benchStartFrame = 0;

		struct WindowUserData {
			Planets::Camera* Camera;
			bool* ViewportHovered;
			Planets::PlanetCharacterController* Controller;
		} userData{ &camera, &viewportHovered, &playerController };

		glfwSetWindowUserPointer(window, &userData);
		glfwSetScrollCallback(window, [](GLFWwindow* win, [[maybe_unused]] double xOffset, double yOffset) {
			auto* data = static_cast<WindowUserData*>(glfwGetWindowUserPointer(win));
			if (data && *(data->ViewportHovered) && !(data->Controller->IsEnabled())) {
				data->Camera->OnMouseScroll(static_cast<float>(yOffset));
			}
		});

		glm::vec4 clearColor(0.001f, 0.002f, 0.005f, 1.0f);
		float lastFrameTime = static_cast<float>(glfwGetTime());
		bool wireframeMode  = false;
		bool freezeOctree   = false;
		bool gKeyWasPressed = false;
		bool fKeyWasPressed = false;
		bool hudVisible = !startHudHidden;   // F1: nasconde i pannelli ImGui (su PC senza GPU il disegno dell'UI costa ~20 ms/frame)
		bool f1KeyWasPressed = false;
		bool  flashlightOn        = true;
		float flashlightIntensity = 3.5f;
		float brushRadius   = 4.0f;
		float brushStrength = 30.0f;
		float sunAngleDeg = 45.0f;
		bool autoDayNight = false;

		uint32_t galaxyOverrideId = 0;
		uint32_t currentGalaxyId  = 1;
		uint32_t prevGalaxyId     = 1;
		float    galaxyBlend      = 1.0f;

		Planets::Planet::RaycastHit currentHit;
		Planets::Planet* hitPlanet     = nullptr;
		Planets::Planet* nearestPlanet = nullptr;
		double minSurfaceDist = std::numeric_limits<double>::max();
		std::vector<Planets::CompletedMeshJob> completedBatch;

		while (!glfwWindowShouldClose(window))
		{
			float currentTime = static_cast<float>(glfwGetTime());
			float deltaTime = std::min(currentTime - lastFrameTime, 0.05f);
			lastFrameTime = currentTime;

			glfwPollEvents();
			if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
				glfwSetWindowShouldClose(window, GLFW_TRUE);
			}

			bool gKeyDown = (glfwGetKey(window, GLFW_KEY_G) == GLFW_PRESS);
			if (gKeyDown && !gKeyWasPressed && nearestPlanet != nullptr) {
				playerController.SetEnabled(!playerController.IsEnabled(), camera, nearestPlanet);
			}
			gKeyWasPressed = gKeyDown;

			bool fKeyDown = (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS);
			if (fKeyDown && !fKeyWasPressed) {
				flashlightOn = !flashlightOn;
			}
			fKeyWasPressed = fKeyDown;

			bool f1KeyDown = (glfwGetKey(window, GLFW_KEY_F1) == GLFW_PRESS);
			if (f1KeyDown && !f1KeyWasPressed) {
				hudVisible = !hudVisible;
			}
			f1KeyWasPressed = f1KeyDown;

			// 1. Update Camera / Fisica, Octree & Terraforming
			{
				if (viewportSize.x > 0.0f && viewportSize.y > 0.0f) {
					const uint32_t outW = std::max(1u, static_cast<uint32_t>(viewportSize.x));
					const uint32_t outH = std::max(1u, static_cast<uint32_t>(viewportSize.y));

					const float clampedScale = std::clamp(gfxSettings.renderScale, 0.50f, 2.00f);
					const uint32_t internalW = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(outW) * clampedScale)));
					const uint32_t internalH = std::max(1u, static_cast<uint32_t>(std::round(static_cast<float>(outH) * clampedScale)));

					// Con downsampling (scale < 1) anche il post-process/LDR gira alla risoluzione interna e ImGui stira il
					// risultato (filtro lineare): il composite a risoluzione piena costava ~25 ms/frame senza GPU.
					// Con supersampling (scale > 1) l'LDR resta alla risoluzione di uscita per il filtraggio finale.
					const uint32_t ldrW = (clampedScale < 1.0f) ? internalW : outW;
					const uint32_t ldrH = (clampedScale < 1.0f) ? internalH : outH;
					const auto& ldrCurrentSpec = viewportFramebuffer.GetSpecification();
					if (ldrCurrentSpec.Width != ldrW || ldrCurrentSpec.Height != ldrH) {
						viewportFramebuffer.Resize(ldrW, ldrH);
					}
					if (outW != lastCameraW || outH != lastCameraH) {
						camera.SetViewportSize(static_cast<float>(outW), static_cast<float>(outH));
						lastCameraW = outW;
						lastCameraH = outH;
					}

					const auto& hdrCurrentSpec = hdrSceneFramebuffer.GetSpecification();
					if (hdrCurrentSpec.Width != internalW || hdrCurrentSpec.Height != internalH) {
						hdrSceneFramebuffer.Resize(internalW, internalH);
						taaRenderer.ResetHistory();
					}
				}

				nearestPlanet = planets[0].get();
				minSurfaceDist = std::numeric_limits<double>::max();
				for (const auto& p : planets) {
					glm::dvec3 localCam = camera.GetPosition() - p->GetConfig().worldPosition;
					double realSurfDist = -p->GetDensityField().Evaluate(localCam, 0);
					if (realSurfDist < minSurfaceDist) {
						minSurfaceDist = realSurfDist;
						nearestPlanet = p.get();
					}
				}

				if (playerController.IsEnabled() && nearestPlanet != nullptr) {
					playerController.OnUpdate(window, deltaTime, viewportHovered, camera, *nearestPlanet);
				} else {
					double safeSpeedCap = std::max(5.0, minSurfaceDist) * 1.5;
					if (camera.GetMoveSpeed() > safeSpeedCap) {
						camera.SetMoveSpeed(safeSpeedCap);
					}
					camera.OnUpdate(window, deltaTime, viewportHovered);
					for (const auto& cp : planets) {
						const auto& cc = cp->GetConfig();
						glm::dvec3 lc = camera.GetPosition() - cc.worldPosition;
						if (glm::length(lc) - (cc.planetRadius + cc.maxNoiseAmp + cc.macroShapeAmp) > 100.0) continue;
						bool moved = false;
						for (int it = 0; it < 8; ++it) {
							double d = cp->GetDensityField().Evaluate(lc, 0);
							if (d < -2.0) break;
							glm::vec3 n = cp->GetDensityField().ComputeGradientNormal(lc, 1.0, 0);
							lc += glm::dvec3(n) * (d + 2.5);
							moved = true;
						}
						if (moved) {
							camera.SetPosition(lc + cc.worldPosition);
						}
					}
				}

				currentHit = {};
				hitPlanet = nullptr;
				for (auto& planet : planets) {
					auto hit = planet->Raycast(camera.GetPosition(), glm::dvec3(camera.GetForward()), kTargetRange);
					if (hit.hit && (!currentHit.hit || hit.distance < currentHit.distance)) {
						currentHit = hit;
						hitPlanet = planet.get();
					}
				}

				if (viewportHovered && currentHit.hit && hitPlanet != nullptr) {
					bool leftClick = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
					bool altHeld   = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS;
					if (leftClick) {
						float delta = (altHeld ? +brushStrength : -brushStrength) * deltaTime;
						hitPlanet->Terraform(currentHit.globalHitPos, brushRadius, delta, meshJobSystem);
					}
				}

				for (auto& planet : planets) {
					planet->SetPropsEnabled(gfxSettings.showProps, meshJobSystem);
				}

				if (!freezeOctree) {
					for (auto& planet : planets) {
						planet->Update(camera, meshJobSystem, gfxSettings.enableCulling);
					}
				}

				completedBatch.clear();
				meshJobSystem.PopCompleted(completedBatch, static_cast<size_t>(gfxSettings.maxUploadsPerFrame));
				for (auto& completed : completedBatch) {
					for (auto& planet : planets) {
						if (planet->GetConfig().id == completed.planetId) {
							planet->ApplyCompletedJob(completed);
							break;
						}
					}
				}
				for (auto& planet : planets) {
					planet->FlushRetiredChunks();
				}
			}

			if (autoDayNight) {
				sunAngleDeg = std::fmod(sunAngleDeg + deltaTime * 8.0f, 360.0f);
			}
			float sunRad = glm::radians(sunAngleDeg);
			glm::vec3 sunDir = glm::normalize(glm::vec3(std::cos(sunRad), 0.25f, std::sin(sunRad)));

			// Prepara jitter sub-pixel TAA sulla camera (0,0 se Off o FXAA)
			{
				const auto& hdrSpecPre = hdrSceneFramebuffer.GetSpecification();
				taaRenderer.PrepareFrame(camera, hdrSpecPre.Width, hdrSpecPre.Height, gfxSettings);
			}

			// 2a. Pass Sun Shadows (CSM - G4, zero-cost se Off)
			shadowRenderer.BeginFrame(camera, sunDir, gfxSettings, 0.5f);
			if (shadowRenderer.IsActive()) {
				for (int c = 0; c < shadowRenderer.GetCascadeCount(); ++c) {
					shadowRenderer.BindCascade(c);
					const auto& cd = shadowRenderer.GetCascade(c);

					shadowRenderer.GetTerrainShader().Bind();
					shadowRenderer.GetTerrainShader().SetMat4("uLightViewProj", cd.lightViewProj);

					// Renderizza i prop solo nelle prime 2 cascade (entro 260 m)
					Planets::Shader* propSh = (gfxSettings.showProps && c < 2) ? &shadowRenderer.GetPropShader() : nullptr;

					for (auto& planet : planets) {
						planet->RenderShadowCascade(camera, cd.lightView, cd.lightViewProj, cd.minBounds, cd.maxBounds, propSh);
					}
					shadowRenderer.GetTerrainShader().Unbind();
				}
				shadowRenderer.EndFrame();
			}

			// 2b. Render 3D Scena nel Framebuffer HDR (GL_RGBA16F + Reverse-Z)
			{
				hdrSceneFramebuffer.Bind();
				glEnable(GL_DEPTH_TEST);
				glDepthFunc(GL_GREATER);
				glClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
				glClearDepth(0.0f);
				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
				glPolygonMode(GL_FRONT_AND_BACK, wireframeMode ? GL_LINE : GL_FILL);

				planetShader.Bind();
				planetShader.SetMat4("uViewProj", camera.GetOriginViewProjectionMatrix());
				planetShader.SetFloat3("uSunDir", sunDir);
				planetShader.SetFloat3("uCamForward", glm::normalize(camera.GetForward()));
				planetShader.SetInt("uFlashlightOn", flashlightOn ? 1 : 0);
				planetShader.SetFloat("uFlashlightIntensity", flashlightIntensity);
				planetShader.SetFloat("uFlatShading", gfxSettings.flatShading);
				planetShader.SetInt("uSimpleShading", gfxSettings.simpleTerrainShading ? 1 : 0);

				if (shadowRenderer.IsActive()) {
					glBindTextureUnit(1, shadowRenderer.GetShadowMapArrayID());
					planetShader.SetInt("uShadowMap", 1);
					planetShader.SetInt("uShadowQuality", shadowRenderer.GetQualityMode());
					planetShader.SetInt("uCascadeCount", shadowRenderer.GetCascadeCount());

					const auto& mats   = shadowRenderer.GetLightViewProjArray();
					const auto& splits = shadowRenderer.GetCascadeSplits();
					for (int c = 0; c < Planets::ShadowRenderer::kMaxCascades; ++c) {
						const std::string idxStr = std::to_string(c);
						planetShader.SetMat4("uLightViewProj[" + idxStr + "]", mats[c]);
						planetShader.SetFloat("uCascadeSplits[" + idxStr + "]", splits[c]);
					}
				} else {
					planetShader.SetInt("uShadowQuality", 0);
					planetShader.SetInt("uCascadeCount", 0);
				}

				const glm::dvec3 camPosD = camera.GetPosition();
				const glm::vec3 worldAnchor(
				    static_cast<float>(std::fmod(std::fmod(camPosD.x, 65536.0) + 65536.0, 65536.0)),
				    static_cast<float>(std::fmod(std::fmod(camPosD.y, 65536.0) + 65536.0, 65536.0)),
				    static_cast<float>(std::fmod(std::fmod(camPosD.z, 65536.0) + 65536.0, 65536.0)));
				planetShader.SetFloat3("uWorldAnchor", worldAnchor);
				
				// Uniform per SSBO camera-invariante (doubles per precisione 1e8 m)
				planetShader.SetDouble3("uCameraPos", camPosD);

				for (auto& planet : planets) {
					const auto& pcfg = planet->GetConfig();
					const float pRadius = static_cast<float>(pcfg.planetRadius);
					planetShader.SetFloat3("uPlanetRelCenter", glm::vec3(pcfg.worldPosition - camPosD));
					planetShader.SetFloat("uPlanetRadius", pRadius);
					planetShader.SetFloat("uAtmoRadius", pcfg.hasAtmosphere ? pRadius * (1.0f + pcfg.atmosphereHeightRatio) : 0.0f);
					planetShader.SetFloat3("uRayleighColor", pcfg.rayleighColor);
					planetShader.SetDouble3("uPlanetWorldPos", pcfg.worldPosition);
					if (!skipPass("terrain")) planet->Render(camera, gfxSettings.enableCulling);
				}
				planetShader.Unbind();

				if (gfxSettings.showProps && !skipPass("props")) {
					for (auto& planet : planets) {
						planet->RenderProps(camera, sunDir, flashlightOn, flashlightIntensity, &shadowRenderer, gfxSettings.propDrawDistance,
											  gfxSettings.propDensityScale, gfxSettings.simpleTerrainShading);
					}
				}

				glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
				if (currentHit.hit) {
					bool altHeld = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS;
					glm::vec3 gizmoColor = altHeld ? glm::vec3(0.25f, 1.4f, 0.25f) : glm::vec3(0.0f, 1.2f, 1.5f);
					glm::vec3 relHit = glm::vec3(currentHit.globalHitPos - camera.GetPosition());
					octreeDebug.SubmitBrushGizmo(relHit, brushRadius, gizmoColor);
					octreeDebug.Flush(camera.GetOriginViewProjectionMatrix());
				}

				uint32_t depthTex = hdrSceneFramebuffer.GetDepthAttachmentRendererID();

				// SSAO / GTAO Pass (G5): calcola e applica AO prima di Sky/Clouds/Atmosphere (zero-cost se Off)
				if (gfxSettings.ssao != Planets::QualityLevel::Off) {
					const auto& hdrSpecNow = hdrSceneFramebuffer.GetSpecification();
					hdrSceneFramebuffer.Unbind();
					ssaoRenderer.Execute(camera, depthTex, hdrSpecNow.Width, hdrSpecNow.Height, gfxSettings, 0.5f);
					hdrSceneFramebuffer.Bind();
					ssaoRenderer.ApplyToHDR(depthTex, hdrSpecNow.Width, hdrSpecNow.Height, 0.72f);
				}

				{
					uint32_t targetGalId = (galaxyOverrideId != 0)
					                       ? galaxyOverrideId
					                       : ((nearestPlanet != nullptr) ? nearestPlanet->GetConfig().galaxyId : 1u);
					if (galaxies.find(targetGalId) == galaxies.end()) {
						targetGalId = galaxies.begin()->first;
					}
					if (currentGalaxyId != targetGalId) {
						prevGalaxyId = currentGalaxyId;
						currentGalaxyId = targetGalId;
						galaxyBlend = 0.0f;
					}
					galaxyBlend = std::min(1.0f, galaxyBlend + deltaTime * 0.55f);
					const Planets::GalaxyConfig& toGal   = galaxies.at(currentGalaxyId);
					const Planets::GalaxyConfig& fromGal = (galaxies.find(prevGalaxyId) != galaxies.end())
					                                       ? galaxies.at(prevGalaxyId) : toGal;
					if (!skipPass("sky")) skyRenderer.Render(camera, fromGal, toGal, galaxyBlend, gfxSettings, depthTex);
				}

				// Cloud Pass (G3): renderizzato PRIMA dell'atmosfera per ricevere aerial perspective
				for (auto& planet : planets) {
					if (!skipPass("clouds")) cloudRenderer.RenderPlanetClouds(*planet, camera, sunDir, gfxSettings, depthTex, currentTime, 0.5f);
				}

				// Atmosphere Pass: attenua stelle, galassie e nuvole lontane tramite SRC1_COLOR
				for (auto& planet : planets) {
					if (!skipPass("atmo")) atmosphereRenderer.RenderPlanetAtmosphere(*planet, camera, sunDir, depthTex, 0.5f);
				}

				hdrSceneFramebuffer.Unbind();
			}

			// 2b. Pass di Post-Processing (TAA -> Bloom -> ACES Tone Mapping -> FXAA -> Dithering -> sRGB LDR)
			const auto& hdrSpecPost = hdrSceneFramebuffer.GetSpecification();
			const uint32_t resolvedHdrTex = taaRenderer.Resolve(
			    camera,
			    hdrSceneFramebuffer.GetColorAttachmentRendererID(),
			    hdrSceneFramebuffer.GetDepthAttachmentRendererID(),
			    hdrSpecPost.Width,
			    hdrSpecPost.Height,
			    gfxSettings);

			postSettings.enableBloom         = gfxSettings.enableBloom;
			postSettings.bloomIntensity      = gfxSettings.bloomIntensity;
			postSettings.bloomRadius         = gfxSettings.bloomRadius;
			postSettings.autoExposure        = gfxSettings.autoExposure;
			postSettings.fastExposure        = gfxSettings.fastExposure;
			postSettings.exposure            = gfxSettings.exposure;
			postSettings.saturation          = gfxSettings.saturation;
			postSettings.chromaticAberration = gfxSettings.enableChromaticAb ? gfxSettings.chromaticAberration : 0.0f;
			postSettings.vignetteStrength    = gfxSettings.enableVignette ? gfxSettings.vignetteStrength : 0.0f;
			postSettings.enableFXAA          = (gfxSettings.antiAliasing == Planets::AntiAliasingMode::FXAA);

			// Light Shafts & Lens Flare (G7): proiezione direzione solare su schermo + tinta tramonto
			postSettings.enableGodRays      = gfxSettings.godRays;
			postSettings.godRaysIntensity   = gfxSettings.godRaysIntensity;
			postSettings.enableLensFlare    = gfxSettings.lensFlare;
			postSettings.lensFlareIntensity = gfxSettings.lensFlareIntensity;
			{
				const float forwardDot = glm::dot(glm::normalize(camera.GetForward()), sunDir);
				if (forwardDot > 0.05f && (gfxSettings.godRays || gfxSettings.lensFlare)) {
					// Proietta un punto lontano lungo sunDir nella view non-jitterata
					const glm::vec4 sunClip = camera.GetUnjitteredOriginViewProjectionMatrix() * glm::vec4(sunDir * 10000.0f, 1.0f);
					if (sunClip.w > 1e-4f) {
						const glm::vec2 sunNdc = glm::vec2(sunClip.x, sunClip.y) / sunClip.w;
						postSettings.sunScreenUV = sunNdc * 0.5f + 0.5f;
						postSettings.sunVisibility = glm::smoothstep(0.05f, 0.35f, forwardDot);

						// Attenua e scalda i raggi quando il sole scende sotto l'orizzonte del pianeta vicino
						if (nearestPlanet != nullptr) {
							const auto& nCfg = nearestPlanet->GetConfig();
							const glm::vec3 upVec = glm::normalize(glm::vec3(camera.GetPosition() - nCfg.worldPosition));
							const float sunElev = glm::dot(upVec, sunDir);
							if (nCfg.hasAtmosphere) {
								const float horizonFade = glm::smoothstep(-0.18f, 0.15f, sunElev);
								const float sunsetMix = 1.0f - glm::smoothstep(-0.05f, 0.35f, sunElev);
								postSettings.sunVisibility *= horizonFade;
								postSettings.sunColorTint = glm::mix(glm::vec3(1.0f, 0.96f, 0.88f), nCfg.sunsetColor, 0.65f * sunsetMix);
							} else {
								postSettings.sunVisibility *= glm::smoothstep(-0.08f, 0.04f, sunElev);
								postSettings.sunColorTint = glm::vec3(1.0f, 0.97f, 0.92f);
							}
						}
					} else {
						postSettings.sunVisibility = 0.0f;
					}
				} else {
					postSettings.sunVisibility = 0.0f;
				}
			}

			postSettings.deltaTime = deltaTime;
			if (!skipPass("post")) postProcessRenderer.Execute(
			    hdrSceneFramebuffer,
			    viewportFramebuffer,
			    postSettings,
			    resolvedHdrTex,
			    hdrSceneFramebuffer.GetDepthAttachmentRendererID());

			// 3. Pannelli ImGui
			{
				ImGui_ImplOpenGL3_NewFrame();
				ImGui_ImplGlfw_NewFrame();
				ImGui::NewFrame();
				ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

				if (hudVisible) {
				ImGui::Begin("Planets Engine - Live Control");
				ImGui::TextDisabled("F1: nascondi/mostra i pannelli (piu' FPS senza GPU)");
				{
					// --- 1. Telemetria & Stato Giocatore ---
					ImGui::Text("FPS: %.1f (%.2f ms) | Jobs: %zu coda / %zu pronti",
					            io.Framerate,
					            (io.Framerate > 0.0f) ? (1000.0f / io.Framerate) : 0.0f,
					            meshJobSystem.GetPendingCount(),
					            meshJobSystem.GetCompletedCount());

					if (nearestPlanet != nullptr) {
						const auto& pCfg = nearestPlanet->GetConfig();
						ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f),
						                   "Pianeta Vicino: #%u | Raggio: %.0f km | g: %.2f m/s2",
						                   pCfg.id, pCfg.planetRadius / 1000.0, pCfg.surfaceGravity);
						if (minSurfaceDist >= 1000.0) {
							ImGui::Text("Altitudine: %.2f km", minSurfaceDist / 1000.0);
						} else {
							ImGui::Text("Altitudine: %.1f m", minSurfaceDist);
						}

						// Campiona il bioma solo vicino alla superficie (< 50 km) per risparmiare CPU in orbita
						if (minSurfaceDist < 50'000.0) {
							const glm::dvec3 localSamplePos = camera.GetPosition() - pCfg.worldPosition;
							const glm::vec3 localNormal = nearestPlanet->GetDensityField().ComputeGradientNormal(
							                                  localSamplePos, pCfg.baseVoxelSize, 0);
							const auto currentBiome = nearestPlanet->GetDensityField().SampleBlendedBiome(localSamplePos, localNormal);
							ImGui::SameLine();
							ImGui::TextColored(
							    ImVec4(std::min(1.0f, currentBiome.terrainColor.r * 1.25f),
							           std::min(1.0f, currentBiome.terrainColor.g * 1.25f),
							           std::min(1.0f, currentBiome.terrainColor.b * 1.25f), 1.0f),
							    "| Bioma: %s",
							    currentBiome.dominantBiomeName.c_str());
						}
					}
					ImGui::Separator();

					// Modalita' Camminata [G] / Volo
					const bool walkMode = playerController.IsEnabled();
					ImGui::PushStyleColor(ImGuiCol_Button, walkMode ? ImVec4(0.15f, 0.65f, 0.25f, 1.0f) : ImVec4(0.20f, 0.45f, 0.75f, 1.0f));
					if (ImGui::Button(walkMode ? "FISICA ATTIVA: Camminata [G]" : "ABILITA FISICA: Camminata [G]", ImVec2(-1.0f, 28.0f))) {
						playerController.SetEnabled(!walkMode, camera, nearestPlanet);
					}
					ImGui::PopStyleColor();

					if (walkMode) {
						ImGui::TextColored(
						    playerController.IsGrounded() ? ImVec4(0.3f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.8f, 0.2f, 1.0f),
						    "Stato: %s | Vel. Vert: %.1f m/s (Spazio: Salta, Shift: Corri)",
						    playerController.IsGrounded() ? "A TERRA" : "IN VOLO",
						    playerController.GetVerticalSpeed());
					} else {
						ImGui::Text("Velocita' Volo: %.1f m/s (Rotella mouse)", camera.GetMoveSpeed());
					}

					// Torcia [F] + Debug Rapidi
					ImGui::Checkbox("Torcia [F]", &flashlightOn);
					if (flashlightOn) {
						ImGui::SameLine();
						ImGui::SetNextItemWidth(100.0f);
						ImGui::SliderFloat("##TorchInt", &flashlightIntensity, 0.5f, 8.0f, "%.1f");
					}
					ImGui::SameLine();
					ImGui::Checkbox("Wireframe", &wireframeMode);
					ImGui::SameLine();
					ImGui::Checkbox("Freeze LOD", &freezeOctree);

					// --- 2. Ambiente, Cielo & Nuvole ---
					if (ImGui::CollapsingHeader("Cielo, Sole & Nuvole", ImGuiTreeNodeFlags_DefaultOpen)) {
						const char* galItems[] = { "Auto (Pianeta Vicino)", "#1 Andromeda Prime", "#2 Carina Nebula" };
						int galIdx = static_cast<int>(galaxyOverrideId);
						if (ImGui::Combo("Galassia", &galIdx, galItems, 3)) {
							galaxyOverrideId = static_cast<uint32_t>(galIdx);
						}
						ImGui::SliderFloat("Angolo Sole", &sunAngleDeg, 0.0f, 360.0f, "%.1f deg");
						ImGui::SameLine();
						ImGui::Checkbox("Auto##Sun", &autoDayNight);

						if (nearestPlanet != nullptr) {
							auto& cc = nearestPlanet->GetMutableConfig().clouds;
							ImGui::Checkbox("Nuvole Pianeta", &cc.enabled);
							if (cc.enabled) {
								ImGui::Indent(12.0f);
								const char* cQualItems[] = { "Off", "Layer", "Volumetric" };
								int qIdx = static_cast<int>(cc.quality);
								if (ImGui::Combo("Qualita'", &qIdx, cQualItems, 3)) {
									cc.quality = static_cast<Planets::CloudQuality>(qIdx);
								}
								ImGui::ColorEdit3("Colore", &cc.color.x);
								ImGui::SliderFloat("Copertura", &cc.coverage, 0.0f, 1.0f, "%.2f");
								ImGui::SliderFloat("Densita'", &cc.density, 0.05f, 2.0f, "%.2f");
								ImGui::SliderFloat("Altitudine", &cc.altitudeRatio, 0.002f, 0.04f, "%.4f");
								ImGui::SliderFloat("Spessore", &cc.thicknessRatio, 0.001f, 0.025f, "%.4f");
								ImGui::SliderFloat("Vento", &cc.windSpeed, 0.0f, 0.1f, "%.3f");
								ImGui::Unindent(12.0f);
							}
						}
					}

					// --- 3. Terraforming ---
					if (ImGui::CollapsingHeader("Terraforming (Click SX: Scava | ALT+SX: Aggiungi)", ImGuiTreeNodeFlags_DefaultOpen)) {
						ImGui::SliderFloat("Raggio (m)", &brushRadius, 1.0f, 25.0f, "%.1f");
						ImGui::SliderFloat("Potenza", &brushStrength, 5.0f, 100.0f, "%.0f");
						if (currentHit.hit && hitPlanet != nullptr) {
							ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f),
							                   "Target Pianeta #%u a %.1f m",
							                   hitPlanet->GetConfig().id, currentHit.distance);
						} else {
							ImGui::TextDisabled("Target fuori portata (> 500 m)");
						}

						if (nearestPlanet != nullptr) {
							const float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
							const std::filesystem::path pSavePath = savesDir / ("planet_" + std::to_string(nearestPlanet->GetConfig().id) + ".plsave");

							if (ImGui::Button("Save Terrain", ImVec2(btnW, 0.0f))) {
								nearestPlanet->SaveEdits(pSavePath);
							}
							ImGui::SameLine();
							if (ImGui::Button("Load Terrain", ImVec2(btnW, 0.0f))) {
								nearestPlanet->LoadEdits(pSavePath, meshJobSystem);
							}
							ImGui::SameLine();
							if (ImGui::Button("Reset Terrain", ImVec2(btnW, 0.0f))) {
								nearestPlanet->ResetEdits(meshJobSystem);
							}

							if (ImGui::Button("Save World Config (.plworld)", ImVec2(-1.0f, 0.0f))) {
								std::vector<Planets::PlanetConfig> cfgs;
								cfgs.reserve(planets.size());
								for (const auto& p : planets) cfgs.push_back(p->GetConfig());
								Planets::VoxelSerializer::SaveWorldConfigs(worldConfigPath, galaxies, cfgs);
							}
						}
					}

					// --- 4. Teletrasporto Rapido & Statistiche Pianeti ---
					if (ImGui::CollapsingHeader("Navigazione & Statistiche GPU", ImGuiTreeNodeFlags_DefaultOpen)) {
						const float halfW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
						if (ImGui::Button("Orbita Pianeta 1", ImVec2(halfW, 0.0f))) {
							playerController.SetEnabled(false, camera, nearestPlanet);
							camera.SetPosition({ 0.0, 0.0, 260'000'000.0 });
							camera.SetMoveSpeed(25'000'000.0);
							taaRenderer.ResetHistory();
						}
						ImGui::SameLine();
						if (ImGui::Button("Atterra Pianeta 1", ImVec2(halfW, 0.0f))) {
							playerController.SetEnabled(false, camera, nearestPlanet);
							camera.SetPosition(planets[0]->GetSurfacePoint({ 0.0, 0.0, 1.0 }, 25.0));
							camera.SetMoveSpeed(80.0);
							taaRenderer.ResetHistory();
						}
						if (ImGui::Button("Orbita Asteroide 2", ImVec2(halfW, 0.0f))) {
							playerController.SetEnabled(false, camera, nearestPlanet);
							const auto& cfg2 = planets[1]->GetConfig();
							camera.SetPosition(cfg2.worldPosition + glm::dvec3(0.0, 0.0, cfg2.planetRadius * 2.8));
							camera.SetMoveSpeed(5'000'000.0);
							taaRenderer.ResetHistory();
						}
						ImGui::SameLine();
						if (ImGui::Button("Atterra Asteroide 2", ImVec2(halfW, 0.0f))) {
							playerController.SetEnabled(false, camera, nearestPlanet);
							camera.SetPosition(planets[1]->GetSurfacePoint({ 0.0, 0.0, 1.0 }, 25.0));
							camera.SetMoveSpeed(80.0);
							taaRenderer.ResetHistory();
						}
						ImGui::Separator();

						for (const auto& planet : planets) {
							const auto& gb = planet->GetGiantBuffer();
							const bool isNearest = (planet.get() == nearestPlanet);
							if (isNearest) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 1.0f, 0.5f, 1.0f));
							ImGui::Text("P#%u%s: %zu chunk (P:%zu H:%zu Props:%zu Edit:%zu) | %.1f/%.0f MB",
							            planet->GetConfig().id,
							            isNearest ? "*" : "",
							            gb.GetActiveChunkCount(),
							            planet->GetPendingMeshCount(),
							            planet->GetRetiredChunkCount(),
							            planet->GetPropInstanceCount(),
							            planet->GetEditedBlockCount(),
							            gb.GetUsedBytes() / (1024.0 * 1024.0),
							            gb.GetTotalBytes() / (1024.0 * 1024.0));
							if (isNearest) ImGui::PopStyleColor();
						}
					}
				}
				ImGui::End();
				}   // hudVisible (Live Control)

				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0, 0 });
				ImGui::Begin("Viewport");
				{
					viewportHovered = ImGui::IsWindowHovered();
					ImVec2 viewportPanelSize = ImGui::GetContentRegionAvail();
					viewportSize = { viewportPanelSize.x, viewportPanelSize.y };
					uint64_t textureID = viewportFramebuffer.GetColorAttachmentRendererID();
					if (!skipPass("image")) ImGui::Image(reinterpret_cast<void*>(textureID), ImVec2{ viewportSize.x, viewportSize.y }, ImVec2{ 0, 1 }, ImVec2{ 1, 0 });
				}
				ImGui::End();
				ImGui::PopStyleVar();

				Planets::SettingsPanelResult settingsRes{};
				if (hudVisible) {
					settingsRes = settingsPanel.Render(gfxSettings, glRendererStr, lowEnd, settingsPath);
				}
				if (settingsRes.vsyncChanged) {
					glfwSwapInterval(gfxSettings.vsync ? 1 : 0);
				}
				if (settingsRes.lodBiasChanged) {
					for (auto& p : planets) {
						const double newBias = static_cast<double>(gfxSettings.lodDistanceBias);
						p->GetMutableConfig().splitFactor = newBias;
						p->GetOctree().GetConfig().splitFactor = newBias;
						p->Update(camera, meshJobSystem, gfxSettings.enableCulling, true);
					}
				}

				ImGui::Render();
				int displayW, displayH;
				glfwGetFramebufferSize(window, &displayW, &displayH);
				glViewport(0, 0, displayW, displayH);
				glClearColor(0.05f, 0.05f, 0.05f, 1.0f);
				glClear(GL_COLOR_BUFFER_BIT);
				if (!skipPass("ui")) ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
			}

			++frameIndex;
			if (maxFrames > 0) {
				// Misura gli FPS medi sulla seconda meta' della corsa (la prima include il caricamento iniziale)
				if (frameIndex == static_cast<uint64_t>(maxFrames / 2)) { benchStart = glfwGetTime(); benchStartFrame = frameIndex; }
				if (static_cast<int>(frameIndex) >= maxFrames && benchStartFrame > 0) {
					const double dt = glfwGetTime() - benchStart;
					PL_CORE_INFO("[Bench] {} frame in {:.2f} s -> {:.2f} FPS medi ({:.1f} ms/frame)",
					             frameIndex - benchStartFrame, dt, static_cast<double>(frameIndex - benchStartFrame) / dt,
					             1000.0 * dt / static_cast<double>(frameIndex - benchStartFrame));
				}
			}
			if (maxFrames > 0 && static_cast<int>(frameIndex) >= maxFrames) {
				if (!screenshotPath.empty()) {
					int sw = 0, sh = 0;
					glfwGetFramebufferSize(window, &sw, &sh);
					std::vector<unsigned char> px(static_cast<size_t>(sw) * sh * 3);
					glPixelStorei(GL_PACK_ALIGNMENT, 1);
					glReadBuffer(GL_BACK);
					glReadPixels(0, 0, sw, sh, GL_RGB, GL_UNSIGNED_BYTE, px.data());
					if (FILE* f = std::fopen(screenshotPath.c_str(), "wb")) {
						std::fprintf(f, "P6\n%d %d\n255\n", sw, sh);
						for (int y = sh - 1; y >= 0; --y) {
							std::fwrite(px.data() + static_cast<size_t>(y) * sw * 3, 1, static_cast<size_t>(sw) * 3, f);
						}
						std::fclose(f);
						PL_CORE_INFO("[Debug] Screenshot salvato in '{}'", screenshotPath);
					}
				}
				glfwSetWindowShouldClose(window, GLFW_TRUE);
			}
			glfwSwapBuffers(window);
		}

		meshJobSystem.Shutdown();   // i worker usano mesher e config dei pianeti: fermarli prima di distruggerli
		planets.clear();
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
	}

	glfwDestroyWindow(window);
	glfwTerminate();
	return 0;
}
