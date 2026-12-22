#include "plpch.h"
#include "prop_generation.h"

#include <algorithm>
#include <cmath>

namespace Planets {

namespace {

inline uint64_t HashWorldCell(int64_t gx, int64_t gy, int64_t gz, uint64_t seed) {
    uint64_t h = static_cast<uint64_t>(gx) * 73856093ULL ^
                 static_cast<uint64_t>(gy) * 19349663ULL ^
                 static_cast<uint64_t>(gz) * 83492791ULL ^
                 (seed * 0x9E3779B97F4A7C15ULL);
    h ^= (h >> 33);
    h *= 0xff51afd7ed558ccdULL;
    h ^= (h >> 33);
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= (h >> 33);
    return h;
}

inline float HashToFloat01(uint64_t h) {
    return static_cast<float>((h >> 40) & 0xFFFFFF) / static_cast<float>(0x1000000);
}

} // namespace

void GenerateChunkProps(const OctreeLeaf& leaf,
                        const DensityField& density,
                        const PlanetConfig& config,
                        std::vector<PropInstanceWorld>& out) {
    out.clear();
    if (leaf.key.lod > kMaxPropLod) return;

    // Densita' massima tra i biomi: pre-filtro economico (un hash) prima di valutare l'SDF
    float maxDensity = 0.0f;
    for (const auto& b : config.biomes) maxDensity = std::max(maxDensity, b.propDensity);
    if (maxDensity <= 0.0f) return;

    // Reticolo mondo FISSO (indipendente dal LOD): celle da 2 voxel base (1 m con voxel da 0.5 m)
    const double cell    = config.baseVoxelSize * 2.0;
    const double invCell = 1.0 / cell;
    const double slab    = config.baseVoxelSize * 1.5;   // semi-spessore della fascia accettata attorno alla superficie
    const double snapTol = config.baseVoxelSize * 0.4;   // tolleranza dopo la proiezione sulla superficie

    const glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);
    const glm::dvec3 maxCorner = minCorner + glm::dvec3(leaf.worldSize);

    // +-1 cella di margine: il punto proiettato sulla superficie puo' finire in un chunk adiacente
    const int64_t ix0 = static_cast<int64_t>(std::floor(minCorner.x * invCell)) - 1;
    const int64_t iy0 = static_cast<int64_t>(std::floor(minCorner.y * invCell)) - 1;
    const int64_t iz0 = static_cast<int64_t>(std::floor(minCorner.z * invCell)) - 1;
    const int64_t ix1 = static_cast<int64_t>(std::floor(maxCorner.x * invCell)) + 1;
    const int64_t iy1 = static_cast<int64_t>(std::floor(maxCorner.y * invCell)) + 1;
    const int64_t iz1 = static_cast<int64_t>(std::floor(maxCorner.z * invCell)) + 1;

    for (int64_t iz = iz0; iz <= iz1; ++iz) {
        for (int64_t iy = iy0; iy <= iy1; ++iy) {
            for (int64_t ix = ix0; ix <= ix1; ++ix) {
                const uint64_t h = HashWorldCell(ix, iy, iz, config.seed);
                if (HashToFloat01(h) > maxDensity) continue;

                const double jx = static_cast<double>(HashToFloat01(h * 2654435761ULL));
                const double jy = static_cast<double>(HashToFloat01(h * 1597334677ULL));
                const double jz = static_cast<double>(HashToFloat01(h * 2246822519ULL));
                const glm::dvec3 candidate((static_cast<double>(ix) + jx) * cell,
                                           (static_cast<double>(iy) + jy) * cell,
                                           (static_cast<double>(iz) + jz) * cell);

                // LOD 0 per l'SDF: stessa superficie e stesse modifiche del giocatore a qualsiasi LOD del chunk
                const double d = density.Evaluate(candidate, 0);
                if (std::abs(d) > slab) continue;

                const glm::vec3 gradN = density.ComputeGradientNormal(candidate, config.baseVoxelSize, 0);
                const glm::dvec3 surfacePos = candidate + glm::dvec3(gradN) * d;
                if (surfacePos.x < minCorner.x || surfacePos.x >= maxCorner.x ||
                        surfacePos.y < minCorner.y || surfacePos.y >= maxCorner.y ||
                        surfacePos.z < minCorner.z || surfacePos.z >= maxCorner.z) {
                    continue;
                }
                if (std::abs(density.Evaluate(surfacePos, 0)) > snapTol) continue;

                const BlendedBiomeSample biome = density.SampleBlendedBiome(surfacePos, gradN);
                if (biome.allowedProps == PropMask::None || biome.propDensity <= 0.0f) continue;
                if (HashToFloat01(h) > biome.propDensity) continue;

                PropType candidates[4];
                int candidateCount = 0;
                if (HasProp(biome.allowedProps, PropMask::Tree))    candidates[candidateCount++] = PropType::Tree;
                if (HasProp(biome.allowedProps, PropMask::Leaves))  candidates[candidateCount++] = PropType::Leaves;
                if (HasProp(biome.allowedProps, PropMask::Rock))    candidates[candidateCount++] = PropType::Rock;
                if (HasProp(biome.allowedProps, PropMask::Crystal)) candidates[candidateCount++] = PropType::Crystal;
                if (candidateCount == 0) continue;

                const uint64_t typeHash = h ^ 0x9E3779B97F4A7C15ULL;
                const PropType chosenType = candidates[typeHash % static_cast<uint64_t>(candidateCount)];

                const glm::vec3 radialUp = glm::vec3(glm::normalize(surfacePos));
                const float shade = 0.80f + 0.32f * HashToFloat01(h >> 16);

                PropInstanceWorld inst;
                inst.type           = chosenType;
                inst.localPlanetPos = surfacePos;
                inst.yawRad         = HashToFloat01(h * 1315423911ULL) * glm::two_pi<float>();
                inst.lodRank        = HashToFloat01(h * 0xD6E8FEB86659FD93ULL);

                switch (chosenType) {
                case PropType::Tree:
                    inst.upNormal = glm::normalize(glm::mix(radialUp, gradN, 0.20f));
                    inst.scale    = 0.85f + HashToFloat01(h >> 8) * 0.95f;
                    inst.color    = biome.propTint * shade;
                    break;
                case PropType::Leaves:
                    inst.upNormal = glm::normalize(glm::mix(radialUp, gradN, 0.65f));
                    inst.scale    = 0.65f + HashToFloat01(h >> 8) * 0.75f;
                    inst.color    = biome.propTint * (shade * 1.12f);
                    break;
                case PropType::Crystal:
                    inst.upNormal = glm::normalize(glm::mix(radialUp, gradN, 0.55f));
                    inst.scale    = 0.55f + HashToFloat01(h >> 8) * 0.90f;
                    inst.color    = glm::vec3(0.15f, 0.95f, 1.0f);
                    break;
                case PropType::Rock:
                default:
                    inst.upNormal = glm::normalize(glm::mix(radialUp, gradN, 0.60f));
                    inst.scale    = 0.45f + HashToFloat01(h >> 8) * 1.25f;
                    inst.color    = biome.propTint * shade;
                    break;
                }
                out.push_back(inst);
            }
        }
    }
}

} // namespace Planets
