#include "plpch.h"
#include "density_validator.h"

#include <chrono>

namespace Planets {

bool DensityValidator::RunFullReport(PlanetOctree& octree, const glm::dvec3& cameraPos) {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[DENSITY FIELD TEST] Verifica Simplex 3D (double) & Early-Out...");

    const auto& cfg = octree.GetConfig();
    DensityField density(cfg);

    // 1. Test continuità precisione a 100.000 km (due punti distanti 1 millimetro devono variare in modo continuo)
    glm::dvec3 pA{ 0.0, 0.0, cfg.planetRadius };
    glm::dvec3 pB{ 0.001, 0.0, cfg.planetRadius };
    double dA = density.Evaluate(pA, 0);
    double dB = density.Evaluate(pB, 0);
    if (std::abs(dA - dB) > 1.0) {
        PL_CORE_ERROR("[FAIL] Discontinuità numerica a 100.000 km! dA={}, dB={}", dA, dB);
        return false;
    }
    PL_CORE_INFO("[PASS] Continuità sub-millimetrica a 100.000 km verificata (delta = {:.6f} m).", std::abs(dA - dB));

    // 2. Benchmark campionamento su tutti i nodi attivi dell'Octree
    std::array<glm::vec4, 6> dummyPlanes{};
    octree.Update(cameraPos, dummyPlanes, false);
    
    const auto& leaves = octree.GetActiveLeaves();

    size_t countAir = 0, countSolid = 0, countSurface = 0;
    std::array<float, GRID_VOLUME> gridBuffer{};

    auto t0 = std::chrono::high_resolution_clock::now();
    for (const auto& [key, leaf] : leaves) {
        ChunkClassify cls = density.SampleChunkGrid(leaf, gridBuffer);
        if (cls == ChunkClassify::EmptyAir)       countAir++;
        else if (cls == ChunkClassify::SolidRock) countSolid++;
        else                                      countSurface++;
    }
    auto t1 = std::chrono::high_resolution_clock::now();
    double totalMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    PL_CORE_INFO("Campionati {} chunk (griglia 19^3) in {:.2f} ms ({:.3f} ms/chunk su single-thread)",
        leaves.size(), totalMs, totalMs / std::max<size_t>(1, leaves.size()));
    PL_CORE_INFO("Classificazione Early-Out: Surface = {} | EmptyAir = {} | SolidRock = {}",
        countSurface, countAir, countSolid);

    if (countSurface == 0) {
        PL_CORE_WARN("[WARN] Nessun chunk Surface trovato! Controlla planetRadius vs cameraPos.");
    } else {
        PL_CORE_INFO("[PASS] Early-Out ha scartato {:.1f}% dei chunk non superficiali!",
            100.0 * static_cast<double>(countAir + countSolid) / static_cast<double>(leaves.size()));
    }
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
