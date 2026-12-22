#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Planets {

struct GalaxyConfig {
    uint32_t    id = 1;
    std::string name = "Andromeda Prime";
    uint64_t    seed = 7771337ULL;

    // Stelle procedurali
    float     starDensity    = 1.0f;                      // Moltiplicatore densita' base della galassia
    glm::vec3 starColorCool{ 0.65f, 0.80f, 1.00f };       // Stelle calde blu-azzurre
    glm::vec3 starColorWarm{ 1.00f, 0.82f, 0.58f };       // Stelle fredde arancio-oro
    float     starBrightness = 1.6f;

    // Fascia Galattica (Via Lattea)
    glm::vec3 bandColor{ 0.32f, 0.44f, 0.78f };
    float     bandWidth     = 0.28f;                      // Larghezza angolare della fascia
    glm::vec3 bandNormal{ 0.35f, 0.86f, -0.37f };         // Orientamento piano galattico
    float     bandIntensity = 0.55f;

    // Galassie distanti visibili
    int       visibleGalaxyCount = 6;                     // Numero di galassie spirali/ellittiche sullo sfondo (0..16)
    float     galaxySizeScale    = 1.0f;
    glm::vec3 galaxyCoreColor{ 1.00f, 0.88f, 0.70f };
    glm::vec3 galaxyArmColor{ 0.45f, 0.68f, 1.00f };

    // Tinta nebulosa diffusa di fondo
    glm::vec3 nebulaTint{ 0.06f, 0.09f, 0.18f };
    float     nebulaIntensity = 0.35f;
};

} // namespace Planets
