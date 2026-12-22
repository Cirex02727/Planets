#pragma once

#include "world/planet_octree.h"

namespace Planets {

class GiantBufferValidator {
public:
    static bool RunAllocatorUnitTests();
    static bool RunPlanetStressTest(PlanetOctree& octree, const glm::dvec3& cameraPos);
};

} // namespace Planets
