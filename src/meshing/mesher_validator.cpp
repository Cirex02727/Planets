#include "plpch.h"
#include "mesher_validator.h"

#include "meshing/transvoxel_mesher.h"

#include <chrono>

namespace Planets {

bool MesherValidator::RunFullReport(PlanetOctree& octree, const glm::dvec3& cameraPos) {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[TRANSVOXEL MESHER TEST] Estrazione Regular + Transition Cells...");

    std::array<glm::vec4, 6> dummyPlanes{};
    octree.Update(cameraPos, dummyPlanes, false);
    
    const auto& leaves = octree.GetActiveLeaves();

    DensityField density(octree.GetConfig());
    TransvoxelMesher mesher(density);

    ChunkMeshData mesh;
    uint64_t totalVertices = 0;
    uint64_t totalIndices  = 0;
    size_t   meshedChunks  = 0;
    size_t   transitionChunks = 0;

    auto t0 = std::chrono::high_resolution_clock::now();
    for (const auto& [key, leaf] : leaves) {
        mesher.BuildChunkMesh(leaf, mesh);
        if (!mesh.IsEmpty()) {
            meshedChunks++;
            if (leaf.transitionMask != TRANS_NONE) transitionChunks++;

            // Verifica integrità indici
            for (uint32_t idx : mesh.indices) {
                if (idx >= mesh.vertices.size()) {
                    PL_CORE_ERROR("[FAIL] Indice fuori range ({} >= {})!", idx, mesh.vertices.size());
                    return false;
                }
            }
            totalVertices += mesh.vertices.size();
            totalIndices  += mesh.indices.size();
        }
    }
    auto t1 = std::chrono::high_resolution_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    double vramMB = (totalVertices * sizeof(PackedVertex) + totalIndices * sizeof(uint32_t)) / (1024.0 * 1024.0);

    PL_CORE_INFO("Generati {} chunk mesh ({} con celle Transvoxel) in {:.2f} ms",
        meshedChunks, transitionChunks, ms);
    PL_CORE_INFO("Totale Vertici: {} | Totale Triangoli: {}", totalVertices, totalIndices / 3);
    PL_CORE_INFO("Impronta VRAM nel GiantBuffer: {:.2f} MB (Budget 1024 MB -> {:.1f}% usato)",
        vramMB, (vramMB / 1024.0) * 100.0);
    PL_CORE_INFO("[PASS] Tutti gli indici e i buffer mesh sono integri!");
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
