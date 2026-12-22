#include "plpch.h"
#include "terraforming_validator.h"

#include "world/density_field.h"

#include "meshing/transvoxel_mesher.h"

namespace Planets {

bool TerraformingValidator::RunFullReport() {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[TERRAFORMING CLI TEST] Verifica VoxelEditStore + SDF...");

    PlanetConfig cfg;
    cfg.planetRadius  = 1000.0; // Pianeta di test 1 km
    cfg.minCaveRadius = 800.0;
    cfg.maxNoiseAmp   = 0.0;    // Sfera pura per verificare esattamente la quota R = 1000.0 m
    cfg.baseVoxelSize = 0.5;

    VoxelEditStore editStore(cfg.baseVoxelSize);
    DensityField density(cfg, &editStore);
    TransvoxelMesher mesher(density);

    // 1. Punto appena sotto la superficie (r = 998.0 m -> deve essere solido: density = +2.0)
    glm::dvec3 digPos{ 0.0, 0.0, 998.0 };
    double dBefore = density.Evaluate(digPos, 0);
    if (dBefore <= 0.0) {
        PL_CORE_ERROR("[FAIL] Attesa roccia solida prima dello scavo, trovato {}", dBefore);
        return false;
    }

    // 2. Scaviamo una sfera di raggio 5m con forza -10.0 -> deve diventare aria (density < 0)
    glm::dvec3 dirtyMin, dirtyMax;
    editStore.ApplySphereBrush(digPos, 5.0, -10.0f, dirtyMin, dirtyMax);

    double dAfterDig = density.Evaluate(digPos, 0);
    PL_CORE_INFO("Scavo a (0,0,998): Densita' prima = {:.2f} -> dopo = {:.2f} | Blocchi editati = {}",
        dBefore, dAfterDig, editStore.GetEditedBlockCount());

    if (dAfterDig >= 0.0) {
        PL_CORE_ERROR("[FAIL] Lo scavo non ha svuotato la roccia! Densita' = {}", dAfterDig);
        return false;
    }

    // 3. Costruiamo un pilastro nel vuoto sopra la superficie (r = 1004.0 m -> prima aria -4.0)
    glm::dvec3 buildPos{ 0.0, 0.0, 1004.0 };
    editStore.ApplySphereBrush(buildPos, 4.0, +15.0f, dirtyMin, dirtyMax);

    double dAfterBuild = density.Evaluate(buildPos, 0);
    PL_CORE_INFO("Costruzione a (0,0,1004): Densita' dopo = {:.2f} | Blocchi editati = {}",
        dAfterBuild, editStore.GetEditedBlockCount());

    if (dAfterBuild <= 0.0) {
        PL_CORE_ERROR("[FAIL] La costruzione non ha generato roccia solida! Densita' = {}", dAfterBuild);
        return false;
    }

    // 3b. Scavo/costruzione ILLIMITATI: 300 m sotto la superficie e 400 m sopra (il campo base li renderebbe
    //     irraggiungibili con un delta limitato, per questo viene saturato dove c'e' un edit)
    glm::dvec3 deepPos{ 0.0, 0.0, 700.0 };
    const double deepBefore = density.Evaluate(deepPos, 0);
    editStore.ApplySphereBrush(deepPos, 4.0, -200.0f, dirtyMin, dirtyMax);
    const double deepAfter = density.Evaluate(deepPos, 0);
    glm::dvec3 skyPos{ 0.0, 0.0, 1400.0 };
    const double skyBefore = density.Evaluate(skyPos, 0);
    editStore.ApplySphereBrush(skyPos, 4.0, +200.0f, dirtyMin, dirtyMax);
    const double skyAfter = density.Evaluate(skyPos, 0);
    PL_CORE_INFO("Scavo profondo (300 m): {:.1f} -> {:.1f} | Costruzione in quota (400 m): {:.1f} -> {:.1f}",
        deepBefore, deepAfter, skyBefore, skyAfter);
    if (deepBefore <= 0.0 || deepAfter >= 0.0) {
        PL_CORE_ERROR("[FAIL] Scavo a 300 m di profondita' impossibile (limite artificiale sugli edit)!");
        return false;
    }
    if (skyBefore >= 0.0 || skyAfter <= 0.0) {
        PL_CORE_ERROR("[FAIL] Costruzione a 400 m di quota impossibile (limite artificiale sugli edit)!");
        return false;
    }
    PL_CORE_INFO("[PASS] Scavo e costruzione senza limiti di profondita'/quota.");

    // 4. Verifica estrazione mesh Transvoxel sul chunk modificato
    OctreeLeaf testLeaf;
    testLeaf.key = { 0, 0, 125, 0 }; // Quota ~1000m (125 * 8m)
    testLeaf.worldSize = CHUNK_SIZE * cfg.baseVoxelSize; // 8.0 m
    testLeaf.localCenter = { 4.0, 4.0, 1004.0 };

    ChunkMeshData mesh;
    mesher.BuildChunkMesh(testLeaf, mesh);
    if (mesh.IsEmpty()) {
        PL_CORE_ERROR("[FAIL] TransvoxelMesher non ha estratto geometria dal pilastro costruito!");
        return false;
    }

    PL_CORE_INFO("[PASS] Scavo, costruzione e meshing Transvoxel editato verificati ({} triangoli)!",
        mesh.indices.size() / 3);
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
