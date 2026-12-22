#pragma once

#include "core/types.h"

#include "meshing/transvoxel_mesher.h"
#include "scene/prop_types.h"
#include "world/planet_config.h"

#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <unordered_map>
#include <atomic>
#include <cstdint>

namespace Planets {

struct MeshJob {
    uint32_t planetId = 0;
    double priorityDist = 0.0; // Più piccolo = più vicino alla camera -> priorità massima
    OctreeLeaf leaf;
    const TransvoxelMesher* mesher = nullptr;
    // Se non null i props del chunk vengono generati dal worker insieme alla mesh (mai sul main thread)
    const PlanetConfig* propConfig = nullptr;

    bool operator<(const MeshJob& other) const {
        // std::priority_queue estrae il maggiore, quindi invertiamo per estrarre la distanza minore
        return priorityDist > other.priorityDist;
    }
};

struct CompletedMeshJob {
    uint32_t planetId = 0;
    OctreeLeaf leaf;
    ChunkMeshData meshData;
    std::vector<PropInstanceWorld> props;
};

class MeshJobSystem {
public:
    explicit MeshJobSystem(uint32_t numThreads = 0);
    ~MeshJobSystem();

    MeshJobSystem(const MeshJobSystem&) = delete;
    MeshJobSystem& operator=(const MeshJobSystem&) = delete;

    // Sincronizza la coda per un pianeta:
    // 1. Scarta automaticamente i job non più presenti in 'activeLeaves' (o con mask obsoleta)
    // 2. Aggiorna la priorità (distanza) di quelli ancora validi
    // 3. Inserisce i nuovi job da 'newJobs' senza creare duplicati
    void SyncPlanetJobs(uint32_t planetId,
                        const std::unordered_map<NodeKey, OctreeLeaf, NodeKeyHash>& activeLeaves,
                        const glm::dvec3& localCamPos,
                        std::vector<MeshJob>& newJobs);

    void ClearPlanetJobs(uint32_t planetId);

    // Ferma e unisce i worker (idempotente). Va chiamato PRIMA di distruggere i Planet: i job puntano a mesher/config.
    void Shutdown();

    // Estrae fino a maxCount mesh pronte per l'upload nel GiantBuffer sul main thread
    size_t PopCompleted(std::vector<CompletedMeshJob>& outResults, size_t maxCount = 64);

    size_t GetPendingCount() const;
    size_t GetCompletedCount() const;

private:
    void WorkerLoop();

    std::vector<std::thread> m_workers;
    mutable std::mutex m_queueMutex;
    std::condition_variable m_cv;
    std::priority_queue<MeshJob> m_pendingJobs;

    mutable std::mutex m_completedMutex;
    std::vector<CompletedMeshJob> m_completedJobs;
    std::condition_variable m_completedCv;
    static constexpr size_t kMaxCompletedBacklog = 48;

    std::atomic<bool> m_stop{ false };
};

} // namespace Planets
