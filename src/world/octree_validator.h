#pragma once

#include "world/planet_octree.h"

#include <glm/glm.hpp>

#include <string>

namespace Planets {

class OctreeValidator {
public:
    // Esegue una batteria completa di test logici e stampa il report su console (spdlog)
    static bool RunFullReport(PlanetOctree& octree, const glm::dvec3& testCameraPos, const std::string& scenarioName);
};

} // namespace Planets
