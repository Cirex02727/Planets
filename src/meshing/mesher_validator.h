#pragma once

#include "world/planet_octree.h"

namespace Planets {

class MesherValidator {
public:
    static bool RunFullReport(PlanetOctree& octree, const glm::dvec3& cameraPos);
};

} // namespace Planets
