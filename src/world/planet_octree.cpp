#include "plpch.h"
#include "planet_octree.h"

namespace Planets {

PlanetOctree::PlanetOctree(const PlanetConfig& config)
    : m_config(config) {
    RecalculateMaxLod();
}

void PlanetOctree::RecalculateMaxLod() {
    double maxDiameter = m_config.MaxSurfaceRadius() * 2.2;
    double minChunkMeters = CHUNK_SIZE * m_config.baseVoxelSize;
    m_maxLod = std::max(0, static_cast<int>(std::ceil(std::log2(maxDiameter / minChunkMeters))));
}

double PlanetOctree::GetNodeSize(int lod) const {
    return (CHUNK_SIZE * m_config.baseVoxelSize) * std::ldexp(1.0, lod);
}

bool PlanetOctree::IntersectsShell(const glm::dvec3& localCenter, double size) const {
    double dist = glm::length(localCenter);
    double halfDiagonal = size * 0.8660254037844386; // sqrt(3) / 2

    if (dist - halfDiagonal > m_config.MaxSurfaceRadius()) return false;
    // Il limite interno deve includere anche le valli piu' profonde (Pianeta 2: R-amp < minCaveRadius):
    // prima i nodi in quelle valli venivano scartati e il terreno non veniva mai generato.
    const double innerBound = std::min(m_config.minCaveRadius - m_config.macroShapeAmp, m_config.MinSurfaceRadius());
    if (dist + halfDiagonal < innerBound) return false;
    return true;
}

bool PlanetOctree::IsOccludedByHorizon(const glm::dvec3& localCenter, double size, const glm::dvec3& localCamPos) const {
    double rOcc = std::max(1.0, m_config.MinSurfaceRadius());
    double camDist = glm::length(localCamPos);

    // Se la camera è dentro la fascia delle montagne/grotte, disattiviamo l'horizon culling per sicurezza
    if (camDist <= rOcc + (m_config.maxNoiseAmp + m_config.macroShapeAmp) * 2.0) return false;

    double halfDiag = size * 0.8660254037844386;
    double nodeDist = glm::length(localCenter);
    if (nodeDist <= rOcc) return false;

    glm::dvec3 camDir = localCamPos / camDist;
    glm::dvec3 nodeDir = localCenter / nodeDist;

    double cosAngle = glm::dot(camDir, nodeDir);

    double cosHorizonCam  = rOcc / camDist;
    double cosHorizonNode = rOcc / (nodeDist + halfDiag);

    double angleCam  = std::acos(std::clamp(cosHorizonCam, -1.0, 1.0));
    double angleNode = std::acos(std::clamp(cosHorizonNode, -1.0, 1.0));
    double angularRadius = std::atan2(halfDiag, nodeDist);

    double currentAngle = std::acos(std::clamp(cosAngle, -1.0, 1.0));
    return currentAngle > (angleCam + angleNode + angularRadius + 0.05);
}

bool PlanetOctree::IsOutsideFrustum(const glm::dvec3& localCenter, double size,
                                    const glm::dvec3& localCamPos,
                                    const std::array<glm::vec4, 6>& frustumPlanes) const {
    glm::vec3 relCenter = glm::vec3(localCenter - localCamPos);
    float radius = static_cast<float>(size * 0.8660254037844386);

    // Culling TOLLERANTE: il GiantBuffer fa gia' il frustum culling esatto a ogni frame, quindi qui evitiamo solo di
    // meshare cio' che e' chiaramente lontano dalla visuale. Senza tolleranza, girando la camera i chunk appena usciti
    // dal frustum venivano scartati e dovevano essere rigenerati al ritorno (buchi nel terreno).
    //  - nessun culling entro 3 lati di chunk dalla camera (anche dietro di te: servono per fisica, ombre, props)
    //  - oltre, il raggio effettivo cresce del 60% della distanza (~ +37 gradi di margine angolare per piano)
    constexpr float kKeepRadiusInSizes = 3.0f;    // nessun culling entro N lati di chunk dalla camera
    constexpr float kAngularSlack      = 0.60f;   // margine proporzionale alla distanza (piu' alto = piu' chunk caricati)
    const float dist = glm::length(relCenter);
    if (dist < radius * kKeepRadiusInSizes) return false;
    radius += dist * kAngularSlack;

    for (int i = 0; i < 6; ++i) {
        // Ignora il piano Far (indice 5) perché usiamo Reverse-Z infinito
        if (i == 5) continue;
        float dist = glm::dot(glm::vec3(frustumPlanes[i]), relCenter) + frustumPlanes[i].w;
        if (dist < -radius) {
            return true;
        }
    }
    return false;
}

bool PlanetOctree::MarkEdited(const glm::dvec3& localMin, const glm::dvec3& localMax) {
    bool addedAny = false;
    const double c0 = GetNodeSize(0);
    const double rootSize = GetNodeSize(m_maxLod);
    const double origin = -rootSize * 0.5;
    const int64_t maxIdx = (int64_t(1) << m_maxLod) - 1;

    // Margine di 2 voxel: la griglia del mesher ha padding e il trilinear sconfina nei chunk vicini
    const double margin = (c0 / CHUNK_SIZE) * 2.0;

    auto toIdx = [&](double v) -> int64_t {
        return std::clamp<int64_t>(static_cast<int64_t>(std::floor((v - origin) / c0)), 0, maxIdx);
    };

    const int64_t x0 = toIdx(localMin.x - margin), x1 = toIdx(localMax.x + margin);
    const int64_t y0 = toIdx(localMin.y - margin), y1 = toIdx(localMax.y + margin);
    const int64_t z0 = toIdx(localMin.z - margin), z1 = toIdx(localMax.z + margin);

    for (int64_t z = z0; z <= z1; ++z) {
        for (int64_t y = y0; y <= y1; ++y) {
            for (int64_t x = x0; x <= x1; ++x) {
                // Se il chunk LOD0 e' gia' registrato, lo sono anche tutti i suoi antenati
                if (!m_editedNodes.insert(NodeKey{ x, y, z, 0 }).second) continue;
                addedAny = true;
                for (int lod = 1; lod <= m_maxLod; ++lod) {
                    m_editedNodes.insert(NodeKey{ x >> lod, y >> lod, z >> lod, lod });
                }
            }
        }
    }
    return addedAny;
}

OctreeDiff PlanetOctree::Update(const glm::dvec3& globalCameraPos,
                                const std::array<glm::vec4, 6>& frustumPlanes,
                                bool enableCulling) {
    m_previousLeaves = std::move(m_activeLeaves);
    m_activeLeaves.clear();
    m_internalNodes.clear();

    glm::dvec3 localCamPos = globalCameraPos - m_config.worldPosition;

    double rootSize = GetNodeSize(m_maxLod);
    glm::dvec3 rootMin(-rootSize * 0.5);

    Traverse(NodeKey{ 0, 0, 0, m_maxLod }, rootMin, localCamPos);
    BalanceLeaves();
    ComputeTransitionMasks();   // su TUTTI i leaf, prima del culling
    if (enableCulling) {
        CullLeaves(localCamPos, frustumPlanes);
    }

    OctreeDiff diff;
    for (const auto& [key, leaf] : m_activeLeaves) {
        auto it = m_previousLeaves.find(key);
        if (it == m_previousLeaves.end() || !TransitionMasksMatch(it->second.transitionMask, leaf.transitionMask)) {
            diff.addedOrUpdated.push_back(leaf);
        }
    }
    for (const auto& [key, _] : m_previousLeaves) {
        if (m_activeLeaves.find(key) == m_activeLeaves.end()) {
            diff.removed.push_back(key);
        }
    }
    return diff;
}

void PlanetOctree::Traverse(const NodeKey& key, const glm::dvec3& minCorner,
                            const glm::dvec3& localCamPos) {
    double size = GetNodeSize(key.lod);
    glm::dvec3 center = minCorner + glm::dvec3(size * 0.5);

    if (!IntersectsShell(center, size))
        return;

    double distToCam = glm::distance(center, localCamPos);
    bool forced = key.lod > 0 && !m_editedNodes.empty() && m_editedNodes.find(key) != m_editedNodes.end();
    bool shouldSplit = (key.lod > 0) && (forced || distToCam < size * m_config.splitFactor);

    if (shouldSplit) {
        m_internalNodes.insert(key);
        int childLod = key.lod - 1;
        double childSize = size * 0.5;

        for (int z = 0; z < 2; ++z) {
            for (int y = 0; y < 2; ++y) {
                for (int x = 0; x < 2; ++x) {
                    NodeKey childKey{
                        key.x * 2 + x,
                        key.y * 2 + y,
                        key.z * 2 + z,
                        childLod
                    };
                    glm::dvec3 childMin = minCorner + glm::dvec3(x, y, z) * childSize;
                    Traverse(childKey, childMin, localCamPos);
                }
            }
        }
    } else {
        OctreeLeaf leaf;
        leaf.key = key;
        leaf.localCenter = center;
        leaf.worldSize = size;
        m_activeLeaves.emplace(key, leaf);
    }
}

void PlanetOctree::SplitLeaf(const NodeKey& key) {
    auto it = m_activeLeaves.find(key);
    if (it == m_activeLeaves.end() || key.lod <= 0) return;

    const double size = it->second.worldSize;
    const double childSize = size * 0.5;
    const glm::dvec3 minCorner = it->second.localCenter - glm::dvec3(size * 0.5);

    m_activeLeaves.erase(it);
    m_internalNodes.insert(key);

    for (int z = 0; z < 2; ++z) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 2; ++x) {
                glm::dvec3 childMin = minCorner + glm::dvec3(x, y, z) * childSize;
                glm::dvec3 childCenter = childMin + glm::dvec3(childSize * 0.5);
                if (!IntersectsShell(childCenter, childSize)) continue;

                OctreeLeaf leaf;
                leaf.key = NodeKey{ key.x * 2 + x, key.y * 2 + y, key.z * 2 + z, key.lod - 1 };
                leaf.localCenter = childCenter;
                leaf.worldSize = childSize;
                m_activeLeaves.emplace(leaf.key, leaf);
            }
        }
    }
}

// Garantisce l'invariante 2:1: due leaf adiacenti non differiscono mai di piu' di 1 LOD.
// Senza questo, dove la differenza e' >= 2 le celle di transizione (che gestiscono solo +1) lasciano buchi.
void PlanetOctree::BalanceLeaves() {
    static constexpr int offs[6][3] = {
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
    };

    std::unordered_set<NodeKey, NodeKeyHash> toSplit;

    for (int pass = 0; pass < 32; ++pass) {
        toSplit.clear();

        for (const auto& [key, leaf] : m_activeLeaves) {
            if (key.lod + 2 > m_maxLod) continue;

            for (int i = 0; i < 6; ++i) {
                const int64_t nx = key.x + offs[i][0];
                const int64_t ny = key.y + offs[i][1];
                const int64_t nz = key.z + offs[i][2];

                // Risale dagli antenati del vicino a partire da lod+2:
                //  - leaf trovato  -> troppo grosso, va suddiviso
                //  - nodo interno  -> il vicino e' piu' fine o uguale (a posto) oppure assente
                for (int l = key.lod + 2; l <= m_maxLod; ++l) {
                    const int s = l - key.lod;
                    NodeKey anc{ nx >> s, ny >> s, nz >> s, l };
                    if (m_activeLeaves.find(anc) != m_activeLeaves.end()) {
                        toSplit.insert(anc);
                        break;
                    }
                    if (m_internalNodes.find(anc) != m_internalNodes.end()) break;
                }
            }
        }

        if (toSplit.empty()) break;
        for (const auto& k : toSplit) SplitLeaf(k);
    }
}

void PlanetOctree::CullLeaves(const glm::dvec3& localCamPos,
                              const std::array<glm::vec4, 6>& frustumPlanes) {
    for (auto it = m_activeLeaves.begin(); it != m_activeLeaves.end(); ) {
        const OctreeLeaf& leaf = it->second;
        if (IsOccludedByHorizon(leaf.localCenter, leaf.worldSize, localCamPos) ||
            IsOutsideFrustum(leaf.localCenter, leaf.worldSize, localCamPos, frustumPlanes)) {
            it = m_activeLeaves.erase(it);
        } else {
            ++it;
        }
    }
}

void PlanetOctree::ComputeTransitionMasks() {
    static constexpr glm::ivec3 offsets[6] = {
        {-1, 0, 0}, {1, 0, 0},
        {0, -1, 0}, {0, 1, 0},
        {0, 0, -1}, {0, 0, 1}
    };
    static constexpr TransitionMask masks[6] = {
        TRANS_NEG_X, TRANS_POS_X,
        TRANS_NEG_Y, TRANS_POS_Y,
        TRANS_NEG_Z, TRANS_POS_Z
    };

    for (auto& [key, leaf] : m_activeLeaves) {
        uint8_t mask = TRANS_NONE;

        for (int i = 0; i < 6; ++i) {
            NodeKey neighbor{
                key.x + offsets[i].x,
                key.y + offsets[i].y,
                key.z + offsets[i].z,
                key.lod
            };

            if (m_activeLeaves.find(neighbor) == m_activeLeaves.end()) {
                NodeKey parentNeighbor{
                    neighbor.x >> 1,
                    neighbor.y >> 1,
                    neighbor.z >> 1,
                    key.lod + 1
                };
                if (m_activeLeaves.find(parentNeighbor) != m_activeLeaves.end()) {
                    mask |= masks[i];
                }
            }
        }
        leaf.transitionMask = static_cast<TransitionMask>(mask);
    }
}

} // namespace Planets
