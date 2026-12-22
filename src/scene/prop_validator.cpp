#include "plpch.h"
#include "prop_validator.h"

#include "scene/prop_generation.h"
#include "world/voxel_edit_store.h"

#include <algorithm>

namespace Planets {

namespace {

bool SamePositionSet(std::vector<PropInstanceWorld> a, std::vector<PropInstanceWorld> b) {
    if (a.size() != b.size()) return false;
    auto less = [](const PropInstanceWorld& l, const PropInstanceWorld& r) {
        if (l.localPlanetPos.x != r.localPlanetPos.x) return l.localPlanetPos.x < r.localPlanetPos.x;
        if (l.localPlanetPos.y != r.localPlanetPos.y) return l.localPlanetPos.y < r.localPlanetPos.y;
        return l.localPlanetPos.z < r.localPlanetPos.z;
    };
    std::sort(a.begin(), a.end(), less);
    std::sort(b.begin(), b.end(), less);
    for (size_t i = 0; i < a.size(); ++i) {
        if (glm::distance(a[i].localPlanetPos, b[i].localPlanetPos) > 1e-9 || a[i].type != b[i].type) return false;
    }
    return true;
}

} // namespace

bool PropValidator::RunFullReport() {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[PROP CLI TEST] Verifica props world-anchored (indipendenti dal LOD)...");

    PlanetConfig cfg;
    cfg.planetRadius  = 1000.0;
    cfg.minCaveRadius = 800.0;
    cfg.maxNoiseAmp   = 0.0;   // sfera pura: superficie a R = 1000 m esatta
    cfg.baseVoxelSize = 0.5;
    cfg.seed          = 777;

    BiomeConfig forest;
    forest.name         = "Test";
    forest.allowedProps = PropMask::Tree | PropMask::Rock;
    forest.propDensity  = 0.20f;
    cfg.biomes = { forest };

    VoxelEditStore editStore(cfg.baseVoxelSize);
    DensityField density(cfg, &editStore);

    // Un chunk LOD 1 (16 m) e i suoi 8 figli LOD 0 (8 m) devono produrre ESATTAMENTE gli stessi props
    OctreeLeaf parent;
    parent.key        = { 0, 0, 62, 1 };
    parent.worldSize  = 16.0;
    parent.localCenter = { 0.0, 0.0, 1000.0 };

    std::vector<PropInstanceWorld> parentProps;
    GenerateChunkProps(parent, density, cfg, parentProps);

    std::vector<PropInstanceWorld> childProps;
    for (int dz = -1; dz <= 1; dz += 2) {
        for (int dy = -1; dy <= 1; dy += 2) {
            for (int dx = -1; dx <= 1; dx += 2) {
                OctreeLeaf child;
                child.key         = { 0, 0, 0, 0 };
                child.worldSize   = 8.0;
                child.localCenter = parent.localCenter + glm::dvec3(dx * 4.0, dy * 4.0, dz * 4.0);
                std::vector<PropInstanceWorld> tmp;
                GenerateChunkProps(child, density, cfg, tmp);
                childProps.insert(childProps.end(), tmp.begin(), tmp.end());
            }
        }
    }

    PL_CORE_INFO("  Props chunk LOD1: {} | somma dei 8 figli LOD0: {}", parentProps.size(), childProps.size());
    if (parentProps.empty()) {
        PL_CORE_ERROR("[FAIL] Nessun prop generato sul chunk di test (densita' 20%): generatore rotto!");
        return false;
    }
    if (!SamePositionSet(parentProps, childProps)) {
        PL_CORE_ERROR("[FAIL] I props cambiano posizione/numero al variare del LOD (swimming della vegetazione)!");
        return false;
    }
    PL_CORE_INFO("[PASS] Props identici a LOD 0 e LOD 1 ({} istanze).", parentProps.size());

    // Rigenerazione ripetuta = stesso risultato (determinismo)
    std::vector<PropInstanceWorld> again;
    GenerateChunkProps(parent, density, cfg, again);
    if (!SamePositionSet(parentProps, again)) {
        PL_CORE_ERROR("[FAIL] La generazione dei props non e' deterministica!");
        return false;
    }
    PL_CORE_INFO("[PASS] Generazione deterministica.");

    // Tutti i props devono stare sulla superficie (R = 1000 m) e dentro i limiti del chunk
    for (const auto& p : parentProps) {
        const double r = glm::length(p.localPlanetPos);
        if (std::abs(r - 1000.0) > 0.25) {
            PL_CORE_ERROR("[FAIL] Prop fuori superficie: r = {:.3f} m", r);
            return false;
        }
    }
    PL_CORE_INFO("[PASS] Tutti i props aderiscono alla superficie.");
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
