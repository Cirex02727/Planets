#pragma once

#include "world/planet_octree.h"
#include "world/density_field.h"

namespace Planets {

class DensityValidator {
public:
    static bool RunFullReport(PlanetOctree& octree, const glm::dvec3& cameraPos);
};

} // namespace Planets
