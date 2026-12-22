#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace Planets {

enum class PropType : uint8_t {
    Rock    = 0,
    Crystal = 1,
    Tree    = 2,
    Leaves  = 3
};

// Ultimo LOD (incluso) per cui vengono generati i props. A LOD 0/1 le chunk sono vicine (< ~90 m), a LOD 2 arrivano
// fino a ~180-280 m: oltre non ha senso istanziare vegetazione.
constexpr int kMaxPropLod = 2;

struct PropInstanceWorld {
    PropType   type = PropType::Rock;
    glm::dvec3 localPlanetPos{ 0.0 };
    glm::vec3  upNormal{ 0.0f, 1.0f, 0.0f };
    float      yawRad = 0.0f;
    float      scale = 1.0f;
    glm::vec3  color{ 1.0f };
    // Rango stabile [0..1) derivato dall'hash della cella mondo: serve a diradare i props con la distanza senza
    // che cambi quali alberi restano (niente "swimming" della vegetazione quando ti muovi).
    float      lodRank = 0.0f;
};

} // namespace Planets
