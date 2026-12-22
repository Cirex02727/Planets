#include "plpch.h"
#include "octree_validator.h"

#include <map>
#include <chrono>

namespace Planets {

bool OctreeValidator::RunFullReport(PlanetOctree& octree, const glm::dvec3& testCameraPos, const std::string& scenarioName) {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[OCTREE CLI TEST] Scenario: {}", scenarioName);
    PL_CORE_INFO("Camera Pos: ({:.2f}, {:.2f}, {:.2f}) | Altitudine: {:.2f} m",
        testCameraPos.x, testCameraPos.y, testCameraPos.z,
        glm::length(testCameraPos - octree.GetConfig().worldPosition) - octree.GetConfig().planetRadius);

    // 1. Misura tempo di esecuzione Update()
    auto t0 = std::chrono::high_resolution_clock::now();
    OctreeDiff diff1 = octree.Update(testCameraPos);
    auto t1 = std::chrono::high_resolution_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    const auto& leaves = octree.GetActiveLeaves();
    PL_CORE_INFO("Tempo Update: {:.3f} ms | Foglie attive: {} | Diff iniziale: +{} / -{}",
        ms, leaves.size(), diff1.addedOrUpdated.size(), diff1.removed.size());

    // 2. Test di stabilità (secondo Update identico deve produrre diff = 0)
    OctreeDiff diff2 = octree.Update(testCameraPos);
    bool diffStable = diff2.addedOrUpdated.empty() && diff2.removed.empty();
    if (!diffStable) {
        PL_CORE_ERROR("[FAIL] Diffing instabile! A camera ferma ha generato +{} / -{}",
            diff2.addedOrUpdated.size(), diff2.removed.size());
    } else {
        PL_CORE_INFO("[PASS] Diffing stabile (0 chunk rigenerati a camera ferma).");
    }

    // 3. Istogramma per livello LOD
    std::map<int, size_t> lodHistogram;
    size_t transitionFacesCount = 0;
    for (const auto& [key, leaf] : leaves) {
        lodHistogram[key.lod]++;
        for (int b = 0; b < 6; ++b) {
            if (leaf.transitionMask & (1 << b)) transitionFacesCount++;
        }
    }

    PL_CORE_INFO("Distribuzione LOD (MaxLOD = {}):", octree.GetMaxLod());
    for (const auto& [lod, count] : lodHistogram) {
        double sizeMeters = (CHUNK_SIZE * octree.GetConfig().baseVoxelSize) * std::ldexp(1.0, lod);
        PL_CORE_INFO("  - LOD {:2d} (lato {:10.2f} m): {:6d} nodi", lod, sizeMeters, count);
    }
    PL_CORE_INFO("Facce con TransitionMask attiva: {}", transitionFacesCount);

    // 4. Verifica rigorosa vincolo 2:1 e correttezza TransitionMask
    static constexpr glm::ivec3 offsets[6] = {
        {-1, 0, 0}, {1, 0, 0},
        {0, -1, 0}, {0, 1, 0},
        {0, 0, -1}, {0, 0, 1}
    };
    static constexpr TransitionMask masks[6] = {
        TRANS_NEG_X, TRANS_POS_X,
        TRANS_NEG_Y, TRANS_POS_Y,
        TRANS_NEG_Z, TRANS_POS_Z
    };

    size_t invalidJumps = 0;
    size_t maskMismatches = 0;

    for (const auto& [key, leaf] : leaves) {
        // Ignoriamo i nodi sul bordo esterno/interno del guscio dove non c'è un vicino attivo
        for (int i = 0; i < 6; ++i) {
            NodeKey sameLod{ key.x + offsets[i].x, key.y + offsets[i].y, key.z + offsets[i].z, key.lod };
            NodeKey coarser1{ sameLod.x >> 1, sameLod.y >> 1, sameLod.z >> 1, key.lod + 1 };

            bool hasSame = (leaves.find(sameLod) != leaves.end());
            bool hasCoarser1 = (leaves.find(coarser1) != leaves.end());
            bool maskSet = (leaf.transitionMask & masks[i]) != 0;

            // Controllo coerenza maschera Transvoxel
            if (hasCoarser1 && !maskSet) {
                maskMismatches++;
                PL_CORE_ERROR("[FAIL] Mask mancante su nodo ({},{},{}) LOD {} faccia {}",
                    key.x, key.y, key.z, key.lod, i);
            }
            if (!hasCoarser1 && maskSet) {
                maskMismatches++;
                PL_CORE_ERROR("[FAIL] Mask errata su nodo ({},{},{}) LOD {} faccia {}",
                    key.x, key.y, key.z, key.lod, i);
            }

            // Controllo salti illegali >= 2 LOD (es. LOD+2 o LOD+3)
            if (!hasSame && !hasCoarser1) {
                for (int jump = 2; jump <= 4; ++jump) {
                    NodeKey illegalCoarser{
                        sameLod.x >> jump,
                        sameLod.y >> jump,
                        sameLod.z >> jump,
                        key.lod + jump
                    };
                    if (leaves.find(illegalCoarser) != leaves.end()) {
                        invalidJumps++;
                        PL_CORE_ERROR("[FAIL] Salto illegale 1:{} tra LOD {} e LOD {}!",
                            (1 << jump), key.lod, key.lod + jump);
                    }
                }
            }
        }
    }

    bool allPassed = diffStable && (invalidJumps == 0) && (maskMismatches == 0);
    if (allPassed) {
        PL_CORE_INFO("[SUCCESS] Tutti i controlli invarianti 2:1 e Transvoxel superati!");
    } else {
        PL_CORE_CRITICAL("[FAILED] Rilevati {} salti illegali e {} errori di maschera.", invalidJumps, maskMismatches);
    }
    PL_CORE_INFO("==========================================================\n");
    return allPassed;
}

} // namespace Planets
