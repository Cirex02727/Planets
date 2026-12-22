#include "plpch.h"
#include "planet.h"

#include "world/voxel_serializer.h"

namespace Planets {

Planet::Planet(const PlanetConfig& config)
    : m_config(config),
      m_octree(config),
      m_editStore(config.baseVoxelSize),
      m_densityField(config, &m_editStore),
      m_mesher(m_densityField),
      m_giantBuffer(config.giantBufferBytes) {}

bool Planet::NodesOverlap(const NodeKey& a, const NodeKey& b) {
    if (a.lod == b.lod) {
        return a == b;
    }
    if (a.lod < b.lod) {
        int shift = b.lod - a.lod;
        return (a.x >> shift) == b.x && (a.y >> shift) == b.y && (a.z >> shift) == b.z;
    } else {
        int shift = a.lod - b.lod;
        return (b.x >> shift) == a.x && (b.y >> shift) == a.y && (b.z >> shift) == a.z;
    }
}

void Planet::Update(const Camera& camera, MeshJobSystem& jobSystem, bool enableCulling, bool forceRefresh) {
    const glm::dvec3& globalCameraPos = camera.GetPosition();
    const glm::vec3& camForward = camera.GetForward();

    double distFromSurface = std::max(1.0, glm::length(globalCameraPos - m_config.worldPosition) - m_config.planetRadius);
    double moveThreshold = std::clamp(distFromSurface * 0.02, m_config.baseVoxelSize * 1.5, 50000.0);

    bool movedEnough = glm::distance(globalCameraPos, m_lastUpdateCamPos) >= moveThreshold;
    bool rotatedEnough = enableCulling && (glm::dot(camForward, m_lastUpdateCamForward) < 0.99f);

    RetryFailedUploads(jobSystem);

    if (!forceRefresh && !m_editRefreshPending && !movedEnough && !rotatedEnough) {
        return;
    }
    m_editRefreshPending = false;

    m_lastUpdateCamPos = globalCameraPos;
    m_lastUpdateCamForward = camForward;

    auto frustumPlanes = camera.GetOriginFrustumPlanes();
    OctreeDiff diff = m_octree.Update(globalCameraPos, frustumPlanes, enableCulling);
    const auto& activeLeaves = m_octree.GetActiveLeaves();

    for (const auto& removedKey : diff.removed) {
        m_pendingLeaves.erase(removedKey);
        if (m_giantBuffer.HasChunk(removedKey)) {
            m_retiredChunks.insert(removedKey);
        }
    }

    for (const auto& leaf : diff.addedOrUpdated) {
        m_retiredChunks.erase(leaf.key);
        m_pendingLeaves.insert(leaf.key);
    }

    for (auto it = m_pendingLeaves.begin(); it != m_pendingLeaves.end(); ) {
        if (activeLeaves.find(*it) == activeLeaves.end()) {
            it = m_pendingLeaves.erase(it);
        } else {
            ++it;
        }
    }

    if (!diff.addedOrUpdated.empty() || !diff.removed.empty()) {
        std::vector<MeshJob> jobs;
        jobs.reserve(diff.addedOrUpdated.size());

        glm::dvec3 localCam = globalCameraPos - m_config.worldPosition;
        for (const auto& leaf : diff.addedOrUpdated) {
            MeshJob job;
            job.planetId     = m_config.id;
            job.priorityDist = glm::distance(leaf.localCenter, localCam);
            job.leaf         = leaf;
            job.mesher       = &m_mesher;
            job.propConfig   = m_propsEnabled ? &m_config : nullptr;
            jobs.push_back(std::move(job));
        }

        jobSystem.SyncPlanetJobs(m_config.id, activeLeaves, localCam, jobs);
    }

    CleanupRetiredChunks();
}

void Planet::ApplyCompletedJob(CompletedMeshJob& job) {
    const auto& activeLeaves = m_octree.GetActiveLeaves();
    auto it = activeLeaves.find(job.leaf.key);
    if (it == activeLeaves.end()) {
        m_pendingLeaves.erase(job.leaf.key);
        m_failedUploads.erase(job.leaf.key);
        m_retiredDirty = true;
        return;
    }

    if (!TransitionMasksMatch(it->second.transitionMask, job.leaf.transitionMask)) {
        return;
    }

    if (!m_giantBuffer.UploadChunk(job.leaf, job.meshData.vertices, job.meshData.indices)) {
        // VRAM piena: il leaf resta "pending" (cosi' i chunk ritirati che lo coprono non vengono rimossi: niente
        // buchi) e verra' rimesciato da RetryFailedUploads.
        m_failedUploads.insert(job.leaf.key);
        return;
    }
    m_failedUploads.erase(job.leaf.key);
    m_failedRounds = 0;

    // Ricarica lo SSBO camera-invariante dopo l'upload del chunk
    m_giantBuffer.UploadChunkDataSSBO();

    m_propScatter.SetChunkProps(job.leaf, std::move(job.props));
    m_pendingLeaves.erase(job.leaf.key);
    m_retiredDirty = true;   // la pulizia vera e propria avviene una volta per frame (Render) o a ogni Update
}

void Planet::QueueJobs(MeshJobSystem& jobSystem, const std::vector<OctreeLeaf>& leaves, double priority, const glm::dvec3& localCam) {
    if (leaves.empty()) return;
    std::vector<MeshJob> jobs;
    jobs.reserve(leaves.size());
    for (const auto& leaf : leaves) {
        MeshJob job;
        job.planetId     = m_config.id;
        job.priorityDist = (priority != 0.0) ? priority : glm::distance(leaf.localCenter, localCam);
        job.leaf         = leaf;
        job.mesher       = &m_mesher;
        job.propConfig   = m_propsEnabled ? &m_config : nullptr;
        jobs.push_back(std::move(job));
    }
    jobSystem.SyncPlanetJobs(m_config.id, m_octree.GetActiveLeaves(), localCam, jobs);
}

void Planet::RetryFailedUploads(MeshJobSystem& jobSystem) {
    if (m_failedUploads.empty()) return;
    if ((++m_retryTick % 20) != 0) return;   // ~3 tentativi al secondo a 60 FPS

    const auto& activeLeaves = m_octree.GetActiveLeaves();
    std::vector<OctreeLeaf> leaves;
    for (auto it = m_failedUploads.begin(); it != m_failedUploads.end(); ) {
        auto leafIt = activeLeaves.find(*it);
        if (leafIt == activeLeaves.end()) {
            it = m_failedUploads.erase(it);
        } else {
            leaves.push_back(leafIt->second);
            ++it;
        }
    }

    // Se la VRAM resta piena per molti tentativi, i chunk ritirati che aspettano questi leaf tengono occupata la
    // memoria di cui i leaf hanno bisogno (stallo): li sacrifichiamo, meglio un buco temporaneo di uno stallo.
    if (++m_failedRounds >= 6) {
        for (const auto& leaf : leaves) {
            for (auto rit = m_retiredChunks.begin(); rit != m_retiredChunks.end(); ) {
                if (NodesOverlap(*rit, leaf.key)) {
                    m_giantBuffer.RemoveChunk(*rit);
                    m_propScatter.OnChunkRemoved(*rit);
                    rit = m_retiredChunks.erase(rit);
                } else {
                    ++rit;
                }
            }
        }
        m_giantBuffer.EndFrame();
        m_failedRounds = 0;
        PL_CORE_WARN("[Planet {}] VRAM del GiantBuffer insufficiente: sacrificati i chunk ritirati. Aumenta il budget o riduci il LOD Bias.", m_config.id);
    }

    QueueJobs(jobSystem, leaves, -500.0, m_lastUpdateCamPos - m_config.worldPosition);
}

void Planet::SetPropsEnabled(bool enabled, MeshJobSystem& jobSystem) {
    if (m_propsEnabled == enabled) return;
    m_propsEnabled = enabled;
    if (!enabled) return;

    // Riattivati: rigenera i chunk che possono avere props (i meshes restano visibili nel frattempo)
    std::vector<OctreeLeaf> leaves;
    for (const auto& [key, leaf] : m_octree.GetActiveLeaves()) {
        if (key.lod <= kMaxPropLod && m_giantBuffer.HasChunk(key)) {
            leaves.push_back(leaf);
            m_pendingLeaves.insert(key);
        }
    }
    QueueJobs(jobSystem, leaves, 0.0, m_lastUpdateCamPos - m_config.worldPosition);
}

void Planet::CleanupRetiredChunks() {
    m_retiredDirty = false;
    if (m_retiredChunks.empty()) return;

    // Un chunk ritirato R e' ancora necessario se qualche leaf in attesa lo copre (R antenato o uguale) o e'
    // dentro di lui (R discendente). Invece di confrontare ogni coppia (O(R*P)), costruiamo UNA volta l'insieme
    // dei pending + tutti i loro antenati, e per ogni R controlliamo R stesso e la sua catena di antenati.
    const int maxLod = m_octree.GetMaxLod();
    std::unordered_set<NodeKey, NodeKeyHash> pendingAndAncestors;
    pendingAndAncestors.reserve(m_pendingLeaves.size() * 4 + 16);
    for (const NodeKey& p : m_pendingLeaves) {
        NodeKey k = p;
        while (pendingAndAncestors.insert(k).second && k.lod < maxLod) {
            k = NodeKey{ k.x >> 1, k.y >> 1, k.z >> 1, k.lod + 1 };
        }
    }

    for (auto it = m_retiredChunks.begin(); it != m_retiredChunks.end(); ) {
        const NodeKey& retiredKey = *it;

        // (a) R e' pending o antenato di un pending
        bool stillNeeded = pendingAndAncestors.find(retiredKey) != pendingAndAncestors.end();

        // (b) un antenato di R e' pending
        if (!stillNeeded) {
            NodeKey k = retiredKey;
            while (k.lod < maxLod) {
                k = NodeKey{ k.x >> 1, k.y >> 1, k.z >> 1, k.lod + 1 };
                if (m_pendingLeaves.find(k) != m_pendingLeaves.end()) { stillNeeded = true; break; }
            }
        }

        if (!stillNeeded) {
            m_giantBuffer.RemoveChunk(retiredKey);
            m_propScatter.OnChunkRemoved(retiredKey);
            it = m_retiredChunks.erase(it);
        } else {
            ++it;
        }
    }
    
    // Ricarica lo SSBO camera-invariante dopo la rimozione dei chunk ritirati
    if (!m_retiredChunks.empty()) {
        m_giantBuffer.UploadChunkDataSSBO();
    }
}

void Planet::Render(const glm::dvec3& globalCameraPos) {
    if (m_retiredDirty) CleanupRetiredChunks();
    m_giantBuffer.Render(m_config.worldPosition, globalCameraPos);
    m_giantBuffer.EndFrame();
}

void Planet::Render(const Camera& camera, bool frustumCull) {
    if (m_retiredDirty) CleanupRetiredChunks();
    struct EndFrameGuard {
        GiantBuffer& gb;
        ~EndFrameGuard() { gb.EndFrame(); }
    } guard{ m_giantBuffer };

    if (frustumCull) {
        const auto planes = camera.GetOriginFrustumPlanes();
        m_giantBuffer.Render(m_config.worldPosition, camera.GetPosition(), &planes);
    } else {
        m_giantBuffer.Render(m_config.worldPosition, camera.GetPosition(), nullptr);
    }
}

void Planet::RenderProps(const Camera& camera,
                         const glm::vec3& sunDir,
                         bool flashlightOn,
                         float flashlightIntensity,
                         const ShadowRenderer* shadowRenderer,
                         float propMaxDistance,
                         float propDensityScale,
                         bool simpleShading) {
    m_propScatter.Render(m_config, camera, sunDir, flashlightOn, flashlightIntensity, shadowRenderer, propMaxDistance,
                         propDensityScale, simpleShading);
}

void Planet::RenderShadowCascade(const Camera& camera,
                                 const glm::mat4& lightView,
                                 const glm::mat4& lightViewProj,
                                 const glm::vec3& cascadeMinLS,
                                 const glm::vec3& cascadeMaxLS,
                                 Shader* shadowPropShader) {
    m_giantBuffer.RenderShadowCascade(m_config.worldPosition, camera.GetPosition(), lightView, cascadeMinLS, cascadeMaxLS);
    if (shadowPropShader != nullptr) {
        m_propScatter.RenderShadow(m_config, camera, lightViewProj, *shadowPropShader);
    }
}

Planet::RaycastHit Planet::Raycast(const glm::dvec3& rayOriginGlobal, const glm::dvec3& rayDir, double maxDistance) const {
    RaycastHit result{};
    glm::dvec3 localOrigin = rayOriginGlobal - m_config.worldPosition;
    glm::dvec3 dir = glm::normalize(rayDir);

    // Intersezione numericamente stabile (evita cancellazione catastrofica b^2 - c a 100.000 km)
    double maxR = m_config.planetRadius + m_config.maxNoiseAmp + m_config.macroShapeAmp + 500.0;
    double b = glm::dot(localOrigin, dir);
    glm::dvec3 closestPt = localOrigin - dir * b;
    double distSqFromCenter = glm::dot(closestPt, closestPt);

    if (distSqFromCenter > maxR * maxR) return result;

    double halfChord = std::sqrt(std::max(0.0, maxR * maxR - distSqFromCenter));
    double tStart = std::max(0.0, -b - halfChord);
    double tEnd   = std::min(maxDistance, -b + halfChord);
    if (tStart >= tEnd) return result;

    // Se la camera stessa è già sottoterra, non agganciamo falsamente a 0 m
    if (m_densityField.Evaluate(localOrigin + dir * tStart, 0) >= 0.0) {
        return result;
    }

    double t = tStart;
    double prevT = t;

    for (int step = 0; step < 2048 && t <= tEnd; ++step) {
        glm::dvec3 p = localOrigin + dir * t;
        double d = m_densityField.Evaluate(p, 0);

        if (d >= 0.0) {
            double lo = prevT;
            double hi = t;
            for (int iter = 0; iter < 24; ++iter) {
                double mid = 0.5 * (lo + hi);
                if (m_densityField.Evaluate(localOrigin + dir * mid, 0) >= 0.0) {
                    hi = mid;
                } else {
                    lo = mid;
                }
            }
            double exactT = 0.5 * (lo + hi);
            glm::dvec3 hitLocal = localOrigin + dir * exactT;

            result.hit = true;
            result.distance = exactT;
            result.globalHitPos = m_config.worldPosition + hitLocal;
            result.hitNormal = m_densityField.ComputeGradientNormal(hitLocal, m_config.baseVoxelSize, 0);
            return result;
        }

        prevT = t;
        t += std::max(m_config.baseVoxelSize * 0.2, std::abs(d) * 0.5);
    }

    return result;
}

glm::dvec3 Planet::GetSurfacePoint(const glm::dvec3& radialDir, double altitudeOffset) const {
    glm::dvec3 dir = glm::normalize(radialDir);
    double startR = m_config.planetRadius + m_config.maxNoiseAmp + m_config.macroShapeAmp + 1000.0;
    glm::dvec3 skyPos = m_config.worldPosition + dir * startR;

    auto hit = Raycast(skyPos, -dir, startR * 2.0);
    if (hit.hit) {
        return hit.globalHitPos + dir * altitudeOffset;
    }
    return m_config.worldPosition + dir * (m_config.planetRadius + altitudeOffset);
}

void Planet::Terraform(const glm::dvec3& globalHitPos, double radiusMeters, float strengthDelta, MeshJobSystem& jobSystem) {
    glm::dvec3 localHitPos = globalHitPos - m_config.worldPosition;

    glm::dvec3 dirtyMin, dirtyMax;
    m_editStore.ApplySphereBrush(localHitPos, radiusMeters, strengthDelta, dirtyMin, dirtyMax);

    // Le modifiche devono restare visibili a QUALSIASI distanza: i nodi che le contengono vengono sempre
    // suddivisi fino a LOD 0 (le delta sono campionate solo a LOD <= 1). Se compaiono nodi nuovi, l'octree viene
    // rigenerato al prossimo Update anche se la camera e' ferma.
    if (m_octree.MarkEdited(dirtyMin, dirtyMax)) {
        m_editRefreshPending = true;
    }

    std::vector<MeshJob> urgentJobs;
    for (const auto& [key, leaf] : m_octree.GetActiveLeaves()) {
        double halfSize = leaf.worldSize * 0.5;
        glm::dvec3 leafMin = leaf.localCenter - glm::dvec3(halfSize);
        glm::dvec3 leafMax = leaf.localCenter + glm::dvec3(halfSize);

        bool overlaps = (leafMax.x >= dirtyMin.x && leafMin.x <= dirtyMax.x) &&
                        (leafMax.y >= dirtyMin.y && leafMin.y <= dirtyMax.y) &&
                        (leafMax.z >= dirtyMin.z && leafMin.z <= dirtyMax.z);

        // I leaf a LOD >= 2 non campionano le modifiche: verranno sostituiti da figli LOD 0 al prossimo Update
        if (overlaps && key.lod <= 1) {
            m_pendingLeaves.insert(key);

            MeshJob job;
            job.planetId     = m_config.id;
            job.priorityDist = -1000.0; // Priorità massima: viene estratto prima di tutti gli altri job
            job.leaf         = leaf;
            job.mesher       = &m_mesher;
            job.propConfig   = m_propsEnabled ? &m_config : nullptr;
            urgentJobs.push_back(std::move(job));
        }
    }

    if (!urgentJobs.empty()) {
        glm::dvec3 localCam = m_lastUpdateCamPos - m_config.worldPosition;
        jobSystem.SyncPlanetJobs(m_config.id, m_octree.GetActiveLeaves(), localCam, urgentJobs);
    }
}

bool Planet::SaveEdits(const std::filesystem::path& filepath) const {
    return VoxelSerializer::SaveEditsToFile(filepath, m_config.id, m_config.baseVoxelSize, m_editStore);
}

bool Planet::LoadEdits(const std::filesystem::path& filepath, MeshJobSystem& jobSystem) {
    if (!VoxelSerializer::LoadEditsFromFile(filepath, m_config.id, m_editStore)) {
        return false;
    }

    // Registra i bounding box di tutti i blocchi caricati nell'Octree affinche' vengano suddivisi a LOD 0
    const double blockWorldSize = static_cast<double>(CHUNK_SIZE) * m_config.baseVoxelSize;
    const auto blocks = m_editStore.ExportBlocks();
    for (const auto& [key, _] : blocks) {
        const glm::dvec3 bMin(
            static_cast<double>(key.bx) * blockWorldSize - m_config.baseVoxelSize * 2.0,
            static_cast<double>(key.by) * blockWorldSize - m_config.baseVoxelSize * 2.0,
            static_cast<double>(key.bz) * blockWorldSize - m_config.baseVoxelSize * 2.0);
        const glm::dvec3 bMax = bMin + glm::dvec3(blockWorldSize + m_config.baseVoxelSize * 4.0);
        m_octree.MarkEdited(bMin, bMax);
    }

    m_editRefreshPending = true;

    // Accoda il remeshing immediato dei chunk LOD <= 1 gia' attivi
    std::vector<OctreeLeaf> leavesToRefresh;
    for (const auto& [key, leaf] : m_octree.GetActiveLeaves()) {
        if (key.lod <= 1) {
            m_pendingLeaves.insert(key);
            leavesToRefresh.push_back(leaf);
        }
    }
    QueueJobs(jobSystem, leavesToRefresh, -500.0, m_lastUpdateCamPos - m_config.worldPosition);
    return true;
}

void Planet::ResetEdits(MeshJobSystem& jobSystem) {
    const auto oldBlocks = m_editStore.ExportBlocks();
    if (oldBlocks.empty()) return;

    m_editStore.Clear();
    m_editRefreshPending = true;

    // Rigenera i chunk LOD <= 1 che toccavano i vecchi blocchi editati
    const double blockWorldSize = static_cast<double>(CHUNK_SIZE) * m_config.baseVoxelSize;
    std::vector<OctreeLeaf> leavesToRefresh;

    for (const auto& [key, leaf] : m_octree.GetActiveLeaves()) {
        if (key.lod > 1) continue;
        const double halfSize = leaf.worldSize * 0.5;
        const glm::dvec3 leafMin = leaf.localCenter - glm::dvec3(halfSize);
        const glm::dvec3 leafMax = leaf.localCenter + glm::dvec3(halfSize);

        bool touched = false;
        for (const auto& [bKey, _] : oldBlocks) {
            const glm::dvec3 bMin(
                static_cast<double>(bKey.bx) * blockWorldSize - m_config.baseVoxelSize * 2.0,
                static_cast<double>(bKey.by) * blockWorldSize - m_config.baseVoxelSize * 2.0,
                static_cast<double>(bKey.bz) * blockWorldSize - m_config.baseVoxelSize * 2.0);
            const glm::dvec3 bMax = bMin + glm::dvec3(blockWorldSize + m_config.baseVoxelSize * 4.0);

            if (leafMax.x >= bMin.x && leafMin.x <= bMax.x &&
                leafMax.y >= bMin.y && leafMin.y <= bMax.y &&
                leafMax.z >= bMin.z && leafMin.z <= bMax.z) {
                touched = true;
                break;
            }
        }

        if (touched) {
            m_pendingLeaves.insert(key);
            leavesToRefresh.push_back(leaf);
        }
    }

    QueueJobs(jobSystem, leavesToRefresh, -500.0, m_lastUpdateCamPos - m_config.worldPosition);
    PL_CORE_INFO("[Planet {}] Terreno ripristinato (ResetEdits).", m_config.id);
}

} // namespace Planets
