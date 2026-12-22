#pragma once

#include "core/types.h"

#include "world/planet_config.h"

#include <glm/glm.hpp>

#include <unordered_map>
#include <array>
#include <vector>
#include <shared_mutex>
#include <atomic>

namespace Planets {

// Chiave di un blocco editato nello spazio voxel base (LOD 0, blocchi 16x16x16)
struct EditBlockKey {
    int64_t bx = 0;
    int64_t by = 0;
    int64_t bz = 0;

    bool operator==(const EditBlockKey& other) const {
        return bx == other.bx && by == other.by && bz == other.bz;
    }
};

struct EditBlockKeyHash {
    std::size_t operator()(const EditBlockKey& k) const noexcept {
        std::size_t h1 = std::hash<int64_t>{}(k.bx);
        std::size_t h2 = std::hash<int64_t>{}(k.by);
        std::size_t h3 = std::hash<int64_t>{}(k.bz);
        return h1 ^ (h2 * 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2))
                  ^ (h3 * 0xbf58476d1ce4e5b9ULL);
    }
};

// 16x16x16 = 4096 float delta per blocco modificato (~16 KB per blocco toccato)
struct EditBlock {
    std::array<float, CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE> deltas{};
};

// Limite del delta accumulato per voxel (metri equivalenti di SDF). Il campo base viene saturato dove c'e' un edit
// (DensityField::Evaluate), quindi basta un valore sopra la saturazione per scavare/costruire senza limiti.
constexpr float kMaxEditDelta = 256.0f;

class VoxelEditStore {
public:
    explicit VoxelEditStore(double baseVoxelSize);

    // Applica un pennello sferico (delta > 0 aggiunge roccia, delta < 0 scava)
    // Restituisce i bounding box locali al pianeta dell'area modificata (per invalidare i chunk Octree)
    void ApplySphereBrush(const glm::dvec3& brushLocalPos,
                          double radiusMeters,
                          float strengthDelta,
                          glm::dvec3& outDirtyMin,
                          glm::dvec3& outDirtyMax);

    // Campiona il delta editato con interpolazione trilineare (thread-safe per i worker)
    float SampleDeltaTrilinear(const glm::dvec3& localPos) const;

    // Controllo rapido: questo bounding box contiene blocchi modificati?
    bool HasEditsInBounds(const glm::dvec3& minCorner, const glm::dvec3& maxCorner) const;

    size_t GetEditedBlockCount() const;
    void Clear();

    // Esporta/Importa in modo thread-safe tutti i blocchi editati per la serializzazione (.plsave)
    std::vector<std::pair<EditBlockKey, EditBlock>> ExportBlocks() const;
    void ImportBlocks(const std::vector<std::pair<EditBlockKey, EditBlock>>& blocks);

private:
    float GetVoxelDeltaUnsafe(int64_t vx, int64_t vy, int64_t vz) const;

    double m_voxelSize = 0.5;
    double m_invVoxelSize = 2.0;

    mutable std::shared_mutex m_mutex;
    std::atomic<bool> m_hasEdits{ false };   // true appena esiste almeno un blocco editato
    std::unordered_map<EditBlockKey, EditBlock, EditBlockKeyHash> m_blocks;
};

} // namespace Planets
