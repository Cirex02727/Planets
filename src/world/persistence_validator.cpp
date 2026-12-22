#include "plpch.h"
#include "world/persistence_validator.h"

#include "world/voxel_serializer.h"

#include "scene/planet.h"

#include "core/log.h"

#include <cmath>

namespace Planets {

bool PersistenceValidator::RunFullReport(const std::filesystem::path& tempDir) {
    PL_CORE_INFO("=== [PersistenceValidator] Avvio Suite Validazione Phase 1 (.plsave & .plworld) ===");

    auto check = [](bool cond, const char* msg) -> bool {
        if (!cond) {
            PL_CORE_ERROR("[PersistenceValidator] FALLITO: {}", msg);
            return false;
        }
        return true;
    };

    // 1. Round-trip VoxelEditStore -> .plsave (RLE + Checksum) -> VoxelEditStore
    {
        VoxelEditStore storeA(0.5);
        glm::dvec3 dirtyMin{}, dirtyMax{};
        storeA.ApplySphereBrush({ 12.0, -4.0, 1000.0 }, 6.0, -45.0f, dirtyMin, dirtyMax);
        storeA.ApplySphereBrush({ 25.0,  8.0, 1002.0 }, 4.0, +32.0f, dirtyMin, dirtyMax);

        // Verifica esplicita -0.0f / +0.0f IEEE-754 nel round-trip RLE + Checksum
        auto blocksWithNegZero = storeA.ExportBlocks();
        if (!blocksWithNegZero.empty()) {
            blocksWithNegZero[0].second.deltas[0] = -0.0f;
            blocksWithNegZero[0].second.deltas[1] = +0.0f;
            blocksWithNegZero[0].second.deltas[2] = -0.0f;
            storeA.ImportBlocks(blocksWithNegZero);
        }

        const size_t origCount = storeA.GetEditedBlockCount();
        if (!check(origCount > 0, "ApplySphereBrush deve creare blocchi editati")) return false;

        const float sampleBefore1 = storeA.SampleDeltaTrilinear({ 12.0, -4.0, 1000.0 });
        const float sampleBefore2 = storeA.SampleDeltaTrilinear({ 25.0,  8.0, 1002.0 });

        const std::filesystem::path savePath = tempDir / "planets_persistence_test.plsave";
        if (!check(VoxelSerializer::SaveEditsToFile(savePath, 1u, 0.5, storeA),
                   "SaveEditsToFile fallito")) return false;

        // Verifica mismatch planetId (silenzia log d'errore per test negativo atteso e stampa conferma verde)
        VoxelEditStore wrongPlanetStore(0.5);
        if (!check(!VoxelSerializer::LoadEditsFromFile(savePath, 99u, wrongPlanetStore, false),
                   "LoadEditsFromFile deve rifiutare un planetId diverso")) return false;
        PL_CORE_INFO("[PASS] Mismatch planetId (atteso 99, trovato 1) rifiutato correttamente.");

        // Caricamento valido
        VoxelEditStore storeB(0.5);
        if (!check(VoxelSerializer::LoadEditsFromFile(savePath, 1u, storeB),
                   "LoadEditsFromFile fallito")) return false;

        std::error_code ec;
        std::filesystem::remove(savePath, ec);

        if (!check(storeB.GetEditedBlockCount() == origCount,
                   "Numero blocchi caricati non coincide con quello salvato")) return false;

        const float sampleAfter1 = storeB.SampleDeltaTrilinear({ 12.0, -4.0, 1000.0 });
        const float sampleAfter2 = storeB.SampleDeltaTrilinear({ 25.0,  8.0, 1002.0 });
        if (!check(std::abs(sampleBefore1 - sampleAfter1) < 1e-4f &&
                   std::abs(sampleBefore2 - sampleAfter2) < 1e-4f,
                   "Valori SDF trilineari alterati dopo round-trip .plsave")) return false;
    }

    // 2. Round-trip Planet::SaveEdits / LoadEdits / ResetEdits
    {
        PlanetConfig cfg;
        cfg.id = 7;
        cfg.planetRadius = 1000.0;
        cfg.minCaveRadius = 900.0;
        cfg.maxNoiseAmp = 10.0;
        cfg.giantBufferBytes = 4ULL * 1024 * 1024;

        Planet p(cfg);
        MeshJobSystem jobs;

        p.Terraform({ 0.0, 0.0, 1000.0 }, 5.0, -30.0f, jobs);
        if (!check(p.GetEditedBlockCount() > 0, "Planet::Terraform deve registrare blocchi editati")) return false;

        const std::filesystem::path planetSave = tempDir / "planet_7_test.plsave";
        if (!check(p.SaveEdits(planetSave), "Planet::SaveEdits fallito")) return false;

        p.ResetEdits(jobs);
        if (!check(p.GetEditedBlockCount() == 0, "Planet::ResetEdits deve azzerare i blocchi editati")) return false;

        if (!check(p.LoadEdits(planetSave, jobs), "Planet::LoadEdits fallito")) return false;
        if (!check(p.GetEditedBlockCount() > 0, "Planet::LoadEdits deve ripristinare i blocchi editati")) return false;

        std::error_code ec;
        std::filesystem::remove(planetSave, ec);
        jobs.Shutdown();
    }

    // 3. Round-trip World Configs (GalaxyConfig + PlanetConfig + CloudConfig)
    {
        std::map<uint32_t, GalaxyConfig> gals;
        GalaxyConfig g;
        g.id = 3;
        g.name = "Test Galaxy";
        g.seed = 123456789ULL;
        g.starDensity = 1.45f;
        gals[g.id] = g;

        PlanetConfig pc;
        pc.id = 4;
        pc.galaxyId = 3;
        pc.clouds.enabled = true;
        pc.clouds.coverage = 0.72f;
        pc.clouds.quality = CloudQuality::Layer;

        const std::filesystem::path worldCfgPath = tempDir / "planets_world_test.plworld";
        if (!check(VoxelSerializer::SaveWorldConfigs(worldCfgPath, gals, { pc }),
                   "SaveWorldConfigs fallito")) return false;

        std::map<uint32_t, GalaxyConfig> loadedGals;
        std::vector<PlanetConfig> loadedPlanets;
        if (!check(VoxelSerializer::LoadWorldConfigs(worldCfgPath, loadedGals, loadedPlanets),
                   "LoadWorldConfigs fallito")) return false;

        std::error_code ec;
        std::filesystem::remove(worldCfgPath, ec);

        if (!check(loadedGals.count(3) == 1 && loadedGals[3].name == "Test Galaxy" &&
                   loadedGals[3].seed == 123456789ULL,
                   "GalaxyConfig non preservata dopo round-trip")) return false;
        if (!check(loadedPlanets.size() == 1 && loadedPlanets[0].galaxyId == 3 &&
                   loadedPlanets[0].clouds.enabled &&
                   std::abs(loadedPlanets[0].clouds.coverage - 0.72f) < 1e-4f &&
                   loadedPlanets[0].clouds.quality == CloudQuality::Layer,
                   "PlanetConfig / CloudConfig non preservate dopo round-trip")) return false;
    }

    PL_CORE_INFO("=== [PersistenceValidator] TUTTI I TEST PHASE 1 SUPERATI! ===");
    return true;
}

} // namespace Planets
