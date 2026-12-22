#pragma once

#include "core/types.h"

#include "world/voxel_edit_store.h"
#include "world/planet_config.h"

#include <glm/glm.hpp>

#include <array>
#include <string>

namespace Planets {

constexpr int GRID_PAD_NEG = 1;
constexpr int GRID_PAD_POS = 2;
constexpr int GRID_DIM     = CHUNK_SIZE + GRID_PAD_NEG + GRID_PAD_POS; // 19
constexpr int GRID_VOLUME  = GRID_DIM * GRID_DIM * GRID_DIM;           // 6859

enum class ChunkClassify : uint8_t {
    EmptyAir,
    SolidRock,
    Surface
};

struct BlendedBiomeSample {
    std::string dominantBiomeName = "Sconosciuto";
    glm::vec3   terrainColor{ 0.5f };
    PropMask    allowedProps = PropMask::None;
    float       propDensity  = 0.0f;
    glm::vec3   propTint{ 1.0f };
    bool        isDeepStone  = false;
};

class DensityField {
public:
    explicit DensityField(const PlanetConfig& config, const VoxelEditStore* editStore = nullptr);

    double Evaluate(const glm::dvec3& localPos, int lod) const;
    ChunkClassify SampleChunkGrid(const OctreeLeaf& leaf, std::array<float, GRID_VOLUME>& outDensities) const;
    glm::vec3 ComputeGradientNormal(const glm::dvec3& localPos, double stepSize, int lod) const;

    BlendedBiomeSample SampleBlendedBiome(const glm::dvec3& localPos, const glm::vec3& normal) const;
    uint32_t EvaluateMaterialColor(const glm::dvec3& localPos, const glm::vec3& normal) const;

private:
    double Simplex3D(double x, double y, double z) const;
    double FBM3D(const glm::dvec3& p, int maxActiveOctaves) const;
    double EvaluateCraterField(const glm::dvec3& localPos) const;
    double ComputeBlendedReliefScale(const glm::dvec3& localPos) const;
    double EvaluateBaseSurfaceOffset(const glm::dvec3& localPos, int lod) const;
    int ActiveOctaves(int lod) const;

    PlanetConfig m_config;
    const VoxelEditStore* m_editStore = nullptr;
    std::array<uint8_t, 512> m_perm;
};

} // namespace Planets
