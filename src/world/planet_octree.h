#pragma once

#include "core/types.h"

#include "world/planet_config.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>

namespace Planets {

struct OctreeDiff {
    std::vector<OctreeLeaf> addedOrUpdated;
    std::vector<NodeKey> removed;
};

class PlanetOctree {
public:
    explicit PlanetOctree(const PlanetConfig& config);

    // frustumPlanes: 6 piani (vec4: normal.xyz, dist.w) nello spazio camera-relative
    OctreeDiff Update(const glm::dvec3& globalCameraPos,
                  const std::array<glm::vec4, 6>& frustumPlanes = {},
                  bool enableCulling = false);

    const std::unordered_map<NodeKey, OctreeLeaf, NodeKeyHash>& GetActiveLeaves() const {
        return m_activeLeaves;
    }

    PlanetConfig& GetConfig() { return m_config; }
    const PlanetConfig& GetConfig() const { return m_config; }
    int GetMaxLod() const { return m_maxLod; }

    void RecalculateMaxLod();

    // Segna una regione (spazio locale al pianeta) come modificata dal terraforming:
    // i nodi che la contengono vengono sempre suddivisi fino a LOD 0, cosi' le modifiche
    // restano visibili a qualsiasi distanza (le delta del VoxelEditStore sono campionate solo a LOD <= 1).
    // Ritorna true se almeno un nodo nuovo e' stato registrato (la struttura LOD va rigenerata).
    bool MarkEdited(const glm::dvec3& localMin, const glm::dvec3& localMax);

private:
    double GetNodeSize(int lod) const;
    bool IntersectsShell(const glm::dvec3& localCenter, double size) const;
    bool IsOccludedByHorizon(const glm::dvec3& localCenter, double size, const glm::dvec3& localCamPos) const;
    bool IsOutsideFrustum(const glm::dvec3& localCenter, double size,
                          const glm::dvec3& localCamPos,
                          const std::array<glm::vec4, 6>& frustumPlanes) const;

    // La struttura LOD e' calcolata SENZA culling: le transitionMask restano coerenti
    // anche ai bordi del frustum/orizzonte. Il culling si applica dopo (CullLeaves).
    void Traverse(const NodeKey& key, const glm::dvec3& minCorner, const glm::dvec3& localCamPos);
    void BalanceLeaves();
    void SplitLeaf(const NodeKey& key);
    void CullLeaves(const glm::dvec3& localCamPos, const std::array<glm::vec4, 6>& frustumPlanes);
    void ComputeTransitionMasks();

    PlanetConfig m_config;
    int m_maxLod = 0;

    std::unordered_map<NodeKey, OctreeLeaf, NodeKeyHash> m_activeLeaves;
    std::unordered_map<NodeKey, OctreeLeaf, NodeKeyHash> m_previousLeaves;

    std::unordered_set<NodeKey, NodeKeyHash> m_internalNodes; // nodi suddivisi nell'ultimo Update
    std::unordered_set<NodeKey, NodeKeyHash> m_editedNodes;   // nodi (ogni LOD) che contengono edit
};

} // namespace Planets
