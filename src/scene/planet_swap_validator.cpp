#include "plpch.h"
#include "planet_swap_validator.h"

#include "scene/planet.h"

namespace Planets {

bool PlanetSwapValidator::RunFullReport() {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[ZERO-HOLE SWAP TEST] Verifica transizione LOD senza buchi...");

    PlanetConfig cfg;
    cfg.id = 99;
    cfg.planetRadius     = 10'000'000.0; // 10.000 km
    cfg.minCaveRadius    = 9'980'000.0;
    cfg.maxNoiseAmp      = 10'000.0;
    cfg.baseVoxelSize    = 1.0;
    cfg.giantBufferBytes = 256ULL * 1024 * 1024;

    MeshJobSystem jobSystem(2);
    Planet planet(cfg);

    Camera cam(45.0f, 16.0f / 9.0f, 0.5f, 100000000.0f);

    // Step 1: Posizioniamo in orbita e completiamo il caricamento iniziale
    cam.SetPosition({ 0.0, 0.0, cfg.planetRadius * 2.5 });
    planet.Update(cam, jobSystem, false, true);

    std::vector<CompletedMeshJob> batch;
    while (planet.GetPendingMeshCount() > 0) {
        batch.clear();
        jobSystem.PopCompleted(batch, 64);
        for (auto& c : batch) planet.ApplyCompletedJob(c);
        planet.FlushRetiredChunks();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    size_t orbitChunks = planet.GetGiantBuffer().GetActiveChunkCount();
    PL_CORE_INFO("Step 1 (Orbita): {} chunk attivi in VRAM | Retired: {}",
        orbitChunks, planet.GetRetiredChunkCount());

    // Step 2: Teletrasporto brusco vicino alla superficie (causa split massiccio)
    cam.SetPosition({ 0.0, 0.0, cfg.planetRadius + 2000.0 });
    planet.Update(cam, jobSystem, false, true);

    // Prima che i worker finiscano, i vecchi chunk devono essere in m_retiredChunks (ancora renderizzati -> 0 buchi!)
    size_t retiredDuringSplit = planet.GetRetiredChunkCount();
    PL_CORE_INFO("Step 2 (Durante Split): Pending = {} | Retired tenuti visibili = {}",
        planet.GetPendingMeshCount(), retiredDuringSplit);

    if (orbitChunks > 0 && retiredDuringSplit == 0) {
        PL_CORE_ERROR("[FAIL] I vecchi chunk sono stati eliminati prima dei sostituti (buco temporaneo)!");
        return false;
    }

    // Step 3: Dreniamo tutti i job dei worker fino a completamento
    while (planet.GetPendingMeshCount() > 0) {
        batch.clear();
        jobSystem.PopCompleted(batch, 64);
        for (auto& c : batch) planet.ApplyCompletedJob(c);
        planet.FlushRetiredChunks();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    PL_CORE_INFO("Step 3 (Dopo Swap): Attivi = {} | Pending = {} | Retired residui = {}",
        planet.GetGiantBuffer().GetActiveChunkCount(),
        planet.GetPendingMeshCount(),
        planet.GetRetiredChunkCount());

    if (planet.GetRetiredChunkCount() != 0) {
        PL_CORE_ERROR("[FAIL] {} chunk ritirati non sono stati liberati dopo il completamento!",
            planet.GetRetiredChunkCount());
        return false;
    }

    PL_CORE_INFO("[PASS] Zero-Hole LOD Swap verificato: nessun buco e 0 chunk orfani!");

    // Step 4: uno scavo fatto DA LONTANO (camera ferma a 2 km) deve restare visibile: il nodo editato viene
    // suddiviso fino a LOD 0 anche se la camera non si muove (prima le modifiche sparivano oltre ~50 m).
    {
        const glm::dvec3 digPoint = planet.GetSurfacePoint({ 0.0, 0.0, 1.0 }, 0.0);
        auto hasLod0Near = [&]() {
            for (const auto& [key, leaf] : planet.GetOctree().GetActiveLeaves()) {
                if (key.lod == 0 && glm::distance(leaf.localCenter, digPoint - cfg.worldPosition) < 24.0) return true;
            }
            return false;
        };
        if (hasLod0Near()) {
            PL_CORE_ERROR("[FAIL] Precondizione del test: non dovrebbe esserci LOD 0 a 2 km di distanza!");
            return false;
        }
        planet.Terraform(digPoint, 4.0, -40.0f, jobSystem);
        planet.Update(cam, jobSystem, false, false);   // camera ferma: deve rigenerare comunque (m_editRefreshPending)
        if (!hasLod0Near()) {
            PL_CORE_ERROR("[FAIL] Lo scavo da lontano non ha forzato la suddivisione a LOD 0: la modifica sparirebbe!");
            return false;
        }
        int guard = 0;
        while (planet.GetPendingMeshCount() > 0 && guard++ < 60000) {
            batch.clear();
            jobSystem.PopCompleted(batch, 64);
            for (auto& c : batch) planet.ApplyCompletedJob(c);
            planet.FlushRetiredChunks();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (planet.GetPendingMeshCount() > 0 || planet.GetRetiredChunkCount() != 0) {
            PL_CORE_ERROR("[FAIL] Dopo lo scavo restano job pendenti ({}) o chunk ritirati ({})!",
                planet.GetPendingMeshCount(), planet.GetRetiredChunkCount());
            return false;
        }
        PL_CORE_INFO("[PASS] Scavo da 2 km: nodo suddiviso a LOD 0 e mesh aggiornata (edit visibile a distanza).");
    }
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
