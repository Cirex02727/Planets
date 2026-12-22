#pragma once

#include "world/planet_config.h"
#include "world/planet_octree.h"
#include "world/voxel_edit_store.h"
#include "world/density_field.h"

#include "meshing/transvoxel_mesher.h"
#include "meshing/mesh_job_system.h"

#include "renderer/giant_buffer.h"
#include "renderer/camera.h"

#include "scene/prop_scatter.h"

#include <glm/glm.hpp>

#include <unordered_set>
#include <filesystem>

namespace Planets {

class Planet {
public:
    struct RaycastHit {
        bool hit = false;
        glm::dvec3 globalHitPos{ 0.0 };
        glm::vec3  hitNormal{ 0.0f, 1.0f, 0.0f };
        double     distance = 0.0;
    };

    explicit Planet(const PlanetConfig& config);

    void Update(const Camera& camera, MeshJobSystem& jobSystem, bool enableCulling = true, bool forceRefresh = false);
    // Consuma il risultato di un job (upload nel GiantBuffer + props). Prende il job per riferimento non-const
    // perche' i props vengono spostati (non copiati) nel PropScatterSystem.
    void ApplyCompletedJob(CompletedMeshJob& job);

    // Esegue subito la pulizia dei chunk ritirati (da chiamare dopo un batch di ApplyCompletedJob; Render la fa comunque da solo)
    void FlushRetiredChunks() { if (m_retiredDirty) CleanupRetiredChunks(); }

    // Attiva/disattiva la generazione dei props sui worker. Riattivandola rigenera i chunk vicini (LOD <= kMaxPropLod).
    void SetPropsEnabled(bool enabled, MeshJobSystem& jobSystem);
    bool ArePropsEnabled() const { return m_propsEnabled; }
    void Render(const glm::dvec3& globalCameraPos);
    // Versione con frustum culling per-frame dei draw command (consigliata)
    void Render(const Camera& camera, bool frustumCull = true);
    void RenderProps(const Camera& camera,
                     const glm::vec3& sunDir,
                     bool flashlightOn,
                     float flashlightIntensity,
                     const ShadowRenderer* shadowRenderer = nullptr,
                     float propMaxDistance = 240.0f,
                     float propDensityScale = 1.0f,
                     bool simpleShading = false);
    void RenderShadowCascade(const Camera& camera,
                             const glm::mat4& lightView,
                             const glm::mat4& lightViewProj,
                             const glm::vec3& cascadeMinLS,
                             const glm::vec3& cascadeMaxLS,
                             Shader* shadowPropShader);

    RaycastHit Raycast(const glm::dvec3& rayOriginGlobal, const glm::dvec3& rayDir, double maxDistance = 500.0) const;
    glm::dvec3 GetSurfacePoint(const glm::dvec3& radialDir, double altitudeOffset = 30.0) const;
    void Terraform(const glm::dvec3& globalHitPos, double radiusMeters, float strengthDelta, MeshJobSystem& jobSystem);

    // Persistenza terreno (Phase 1): salva, carica o azzera gli scavi/costruzioni (.plsave)
    bool SaveEdits(const std::filesystem::path& filepath) const;
    bool LoadEdits(const std::filesystem::path& filepath, MeshJobSystem& jobSystem);
    void ResetEdits(MeshJobSystem& jobSystem);

    const PlanetConfig& GetConfig() const { return m_config; }
    PlanetConfig& GetMutableConfig() { return m_config; }
    PlanetOctree& GetOctree() { return m_octree; }
    const PlanetOctree& GetOctree() const { return m_octree; }
    const DensityField& GetDensityField() const { return m_densityField; }
    const GiantBuffer& GetGiantBuffer() const { return m_giantBuffer; }

    size_t GetPendingMeshCount() const { return m_pendingLeaves.size(); }
    size_t GetRetiredChunkCount() const { return m_retiredChunks.size(); }
    size_t GetEditedBlockCount() const { return m_editStore.GetEditedBlockCount(); }
    size_t GetPropInstanceCount() const { return m_propScatter.GetTotalInstanceCount(); }
    size_t GetFailedUploadCount() const { return m_failedUploads.size(); }

private:
    static bool NodesOverlap(const NodeKey& a, const NodeKey& b);
    void CleanupRetiredChunks();
    void RetryFailedUploads(MeshJobSystem& jobSystem);
    void QueueJobs(MeshJobSystem& jobSystem, const std::vector<OctreeLeaf>& leaves, double priority, const glm::dvec3& localCam);

    PlanetConfig      m_config;
    PlanetOctree      m_octree;
    VoxelEditStore    m_editStore;
    DensityField      m_densityField;
    TransvoxelMesher  m_mesher;
    GiantBuffer       m_giantBuffer;
    PropScatterSystem m_propScatter;

    std::unordered_set<NodeKey, NodeKeyHash> m_pendingLeaves;
    std::unordered_set<NodeKey, NodeKeyHash> m_retiredChunks;
    std::unordered_set<NodeKey, NodeKeyHash> m_failedUploads;   // upload falliti per VRAM piena: da ritentare
    bool     m_retiredDirty = false;      // ci sono chunk ritirati da riesaminare (CleanupRetiredChunks e' O(n) per batch)
    bool     m_editRefreshPending = false; // uno scavo ha registrato nuovi nodi editati: l'octree va rigenerato
    bool     m_propsEnabled = true;
    uint32_t m_failedRounds = 0;
    uint32_t m_retryTick = 0;

    glm::dvec3 m_lastUpdateCamPos{ std::numeric_limits<double>::max() };
    glm::vec3  m_lastUpdateCamForward{ 0.0f, 0.0f, 0.0f };
};

} // namespace Planets
