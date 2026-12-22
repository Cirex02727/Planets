#pragma once

#include "core/types.h"

#include "world/density_field.h"

#include <vector>
#include <array>

namespace Planets {

struct ChunkMeshData {
    std::vector<PackedVertex> vertices;
    std::vector<uint32_t> indices;

    void Clear() {
        vertices.clear();
        indices.clear();
    }
    bool IsEmpty() const { return indices.empty(); }
};

class TransvoxelMesher {
public:
    explicit TransvoxelMesher(const DensityField& densityField);

    // Estrae la mesh completa (Regular Cells + Transition Cells per le facce in transitionMask)
    void BuildChunkMesh(const OctreeLeaf& leaf, ChunkMeshData& outMesh) const;

    const DensityField& GetDensityField() const { return m_density; }

private:
    void ExtractRegularCells(const OctreeLeaf& leaf,
                             const std::array<float, GRID_VOLUME>& grid,
                             ChunkMeshData& outMesh) const;

    void ExtractTransitionFaces(const OctreeLeaf& leaf,
                                const std::array<float, GRID_VOLUME>& grid,
                                ChunkMeshData& outMesh) const;

    // Gonne verticali lungo i bordi del chunk: chiudono qualsiasi fessura residua tra LOD diversi
    void AddSkirts(const OctreeLeaf& leaf, ChunkMeshData& outMesh) const;

    PackedVertex MakePackedVertex(const OctreeLeaf& leaf,
                                  const glm::dvec3& localChunkPosNormalized,
                                  const glm::vec3& normal) const;

    const DensityField& m_density;
};

} // namespace Planets
