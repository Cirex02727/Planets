#include "plpch.h"
#include "mesh_job_system.h"

#include "scene/prop_generation.h"

#include <unordered_set>

namespace Planets {

MeshJobSystem::MeshJobSystem(uint32_t numThreads) {
    if (numThreads == 0) {
        uint32_t hw = std::thread::hardware_concurrency();
        // 2 core -> 1 worker; 4 core -> 3; >= 6 core -> hw-2 (lascia spazio a main thread + driver GL)
        numThreads = (hw >= 6) ? (hw - 2) : ((hw > 1) ? (hw - 1) : 1);
    }

    m_workers.reserve(numThreads);
    for (uint32_t i = 0; i < numThreads; ++i) {
        m_workers.emplace_back(&MeshJobSystem::WorkerLoop, this);
    }
    PL_CORE_INFO("[MeshJobSystem] Avviati {} worker thread per Transvoxel.", numThreads);
}

MeshJobSystem::~MeshJobSystem() {
    Shutdown();
}

void MeshJobSystem::Shutdown() {
    m_stop.store(true);
    m_cv.notify_all();
    m_completedCv.notify_all();
    for (auto& t : m_workers) {
        if (t.joinable()) t.join();
    }
    m_workers.clear();
}

void MeshJobSystem::SyncPlanetJobs(uint32_t planetId,
                                   const std::unordered_map<NodeKey, OctreeLeaf, NodeKeyHash>& activeLeaves,
                                   const glm::dvec3& localCamPos,
                                   std::vector<MeshJob>& newJobs) {
    {
        std::lock_guard<std::mutex> lock(m_queueMutex);

        std::vector<MeshJob> keptJobs;
        keptJobs.reserve(m_pendingJobs.size() + newJobs.size());

        std::unordered_set<NodeKey, NodeKeyHash> alreadyQueued;
        alreadyQueued.reserve(m_pendingJobs.size());

        // 1. Filtra i job esistenti nella priority_queue
        while (!m_pendingJobs.empty()) {
            MeshJob job = std::move(const_cast<MeshJob&>(m_pendingJobs.top()));
            m_pendingJobs.pop();

            if (job.planetId != planetId) {
                // Job di un altro pianeta: lo conserviamo intatto
                keptJobs.push_back(std::move(job));
                continue;
            }

            // Controlla se questo nodo è ancora attivo nell'Octree e con la stessa transitionMask
            auto it = activeLeaves.find(job.leaf.key);
            if (it != activeLeaves.end() && TransitionMasksMatch(it->second.transitionMask, job.leaf.transitionMask)) {
                // Aggiorna la distanza dalla camera così l'ordine di estrazione resta sempre ottimale!
                // I job urgenti (terraforming, priorita' < 0) mantengono la priorita' massima
                if (job.priorityDist >= 0.0) {
                    job.priorityDist = glm::distance(job.leaf.localCenter, localCamPos);
                }
                alreadyQueued.insert(job.leaf.key);
                keptJobs.push_back(std::move(job));
            }
            // Altrimenti il job è obsoleto (fuori frustum, dietro orizzonte, o LOD cambiato) -> scartato!
        }

        // 2. Aggiunge solo i nuovi job che non erano già in coda
        for (auto& nj : newJobs) {
            if (alreadyQueued.find(nj.leaf.key) == alreadyQueued.end()) {
                keptJobs.push_back(std::move(nj));
            }
        }

        // 3. Ricostruisce l'heap in O(N) con std::make_heap (velocissimo)
        m_pendingJobs = std::priority_queue<MeshJob>(std::less<MeshJob>(), std::move(keptJobs));
    }

    m_cv.notify_all();
}

void MeshJobSystem::ClearPlanetJobs(uint32_t planetId) {
    std::lock_guard<std::mutex> lock(m_queueMutex);
    std::vector<MeshJob> keptJobs;
    while (!m_pendingJobs.empty()) {
        MeshJob job = std::move(const_cast<MeshJob&>(m_pendingJobs.top()));
        m_pendingJobs.pop();
        if (job.planetId != planetId) {
            keptJobs.push_back(std::move(job));
        }
    }
    m_pendingJobs = std::priority_queue<MeshJob>(std::less<MeshJob>(), std::move(keptJobs));
}

size_t MeshJobSystem::PopCompleted(std::vector<CompletedMeshJob>& outResults, size_t maxCount) {
    std::lock_guard<std::mutex> lock(m_completedMutex);
    if (m_completedJobs.empty()) return 0;

    size_t count = std::min(maxCount, m_completedJobs.size());
    outResults.reserve(outResults.size() + count);

    for (size_t i = 0; i < count; ++i) {
        outResults.push_back(std::move(m_completedJobs[i]));
    }
    m_completedJobs.erase(m_completedJobs.begin(), m_completedJobs.begin() + count);
    m_completedCv.notify_all(); // sblocca i worker in backpressure
    return count;
}

size_t MeshJobSystem::GetPendingCount() const {
    std::lock_guard<std::mutex> lock(m_queueMutex);
    return m_pendingJobs.size();
}

size_t MeshJobSystem::GetCompletedCount() const {
    std::lock_guard<std::mutex> lock(m_completedMutex);
    return m_completedJobs.size();
}

void MeshJobSystem::WorkerLoop() {
    while (true) {
        // Backpressure: se il main thread non riesce a fare upload, non accumuliamo mesh in RAM
        // (con 4 GB totali questo evita di saturare la memoria).
        {
            std::unique_lock<std::mutex> lock(m_completedMutex);
            m_completedCv.wait(lock, [this]() {
                return m_stop.load() || m_completedJobs.size() < kMaxCompletedBacklog;
            });
        }

        MeshJob job;
        {
            std::unique_lock<std::mutex> lock(m_queueMutex);
            m_cv.wait(lock, [this]() {
                return m_stop.load() || !m_pendingJobs.empty();
            });

            // Allo stop i job rimasti in coda vengono scartati (prima venivano tutti eseguiti: chiusura lentissima,
            // e con i Planet gia' distrutti i job usavano mesher/config dangling -> crash in uscita)
            if (m_stop.load()) {
                return;
            }

            job = std::move(const_cast<MeshJob&>(m_pendingJobs.top()));
            m_pendingJobs.pop();
        }

        CompletedMeshJob completed;
        completed.planetId = job.planetId;
        completed.leaf     = job.leaf;
        job.mesher->BuildChunkMesh(job.leaf, completed.meshData);

        // Props sul worker: solo se la mesh contiene superficie (chunk vuoti/solidi non hanno nulla da popolare)
        if (job.propConfig != nullptr && !completed.meshData.IsEmpty() && job.leaf.key.lod <= kMaxPropLod) {
            GenerateChunkProps(job.leaf, job.mesher->GetDensityField(), *job.propConfig, completed.props);
        }

        {
            std::lock_guard<std::mutex> lock(m_completedMutex);
            m_completedJobs.push_back(std::move(completed));
        }
    }
}

} // namespace Planets
