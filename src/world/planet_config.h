#pragma once

#include "core/graphics_settings.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>
#include <string>

namespace Planets {

enum class PropMask : uint32_t {
    None    = 0,
    Rock    = 1 << 0,
    Crystal = 1 << 1,
    Tree    = 1 << 2,
    Leaves  = 1 << 3
};

inline PropMask operator|(PropMask a, PropMask b) {
    return static_cast<PropMask>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

inline bool HasProp(PropMask mask, PropMask flag) {
    return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0;
}

struct BiomeConfig {
    std::string name = "Default";
    glm::vec3 primaryColor{ 0.35f, 0.65f, 0.30f };   // Colore principale superficie
    glm::vec3 secondaryColor{ 0.45f, 0.44f, 0.46f }; // Colore pendii/variazione
    float     minRelAlt = -1.0f;                     // Fascia altitudine relativa [-1..1]
    float     maxRelAlt =  1.0f;
    float     minMoisture = -1.0f;                   // Fascia rumore regionale [-1..1]
    float     maxMoisture =  1.0f;
    float     reliefScale = 1.0f;                    // Moltiplicatore altezza rilievi (0.1 = piatto, 1.0 = collina)
    float     maxSlope = 0.45f;                      // Pendenza massima per prop
    PropMask  allowedProps = PropMask::None;
    float     propDensity = 0.04f;                   // Probabilità spawn per cella
    glm::vec3 propTint{ 1.0f, 1.0f, 1.0f };          // Tinta base dei prop del bioma
};

struct CloudConfig {
    bool         enabled        = false;
    glm::vec3    color{ 0.96f, 0.97f, 1.00f };
    float        density        = 0.85f;   // Opacita' / spessore ottico [0.1 .. 2.0]
    float        coverage       = 0.48f;   // Copertura nuvolosa [0.0 .. 1.0]
    float        altitudeRatio  = 0.014f;  // Quota base rispetto a planetRadius (es. 0.014 = 1.4% del raggio)
    float        thicknessRatio = 0.008f;  // Spessore strato rispetto a planetRadius (usato in Volumetric)
    float        windSpeed      = 0.012f;  // Velocita' rotazione nuvole (rad/s)
    uint64_t     seed           = 2026;
    CloudQuality quality        = CloudQuality::Volumetric; // Override locale o sincronizzato con GraphicsSettings
};

struct PlanetConfig {
    uint32_t   id = 1;
    uint32_t   galaxyId = 1;
    glm::dvec3 worldPosition{ 0.0, 0.0, 0.0 };

    // Dimensioni (in metri, double precision)
    double planetRadius  = 100'000'000.0;
    double minCaveRadius = 99'992'000.0;
    double maxNoiseAmp   = 3'500.0;
    double macroShapeAmp = 0.0;

    // Parametri Voxel e Octree
    double baseVoxelSize = 0.5;
    double splitFactor   = 3.8;

    // Parametri Rumore Terreno & Grotte
    uint64_t seed          = 1337;
    double   baseFrequency = 0.00012;
    int      octaves       = 3;
    double   lacunarity    = 2.05;
    double   persistence   = 0.48;

    double caveFrequency = 0.015;
    double caveThreshold = 0.68;

    // Parametri Crateri (solo per lune/asteroidi con enableCraters = true)
    bool   enableCraters    = false;
    double craterFrequency  = 0.00018;
    double craterDepth      = 240.0;
    double craterRimHeight  = 55.0;

    // Biomi & Terreno Profondo
    double biomeFrequency = 0.000035;
    glm::vec3 deepStoneColor{ 0.34f, 0.33f, 0.36f };
    double deepStoneDepthMeters = 4.0;
    std::vector<BiomeConfig> biomes;

    // Fisica / Gravità
    double surfaceGravity = 9.81;

    // Atmosfera & Nuvole
    bool        hasAtmosphere = false;
    float       atmosphereHeightRatio = 0.045f;
    glm::vec3   rayleighColor{ 0.25f, 0.55f, 1.0f };
    glm::vec3   sunsetColor{ 1.0f, 0.42f, 0.15f };
    CloudConfig clouds;

    // Budget GPU per questo pianeta
    size_t giantBufferBytes = 512ULL * 1024 * 1024;

    double MaxSurfaceRadius() const {
        double craterExtra = enableCraters ? (craterDepth + craterRimHeight) : 0.0;
        return planetRadius + maxNoiseAmp + macroShapeAmp + craterExtra;
    }

    double MinSurfaceRadius() const {
        double craterExtra = enableCraters ? (craterDepth + craterRimHeight) : 0.0;
        return planetRadius - maxNoiseAmp - macroShapeAmp - craterExtra;
    }
};

} // namespace Planets
