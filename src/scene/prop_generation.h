#pragma once

#include "core/types.h"
#include "scene/prop_types.h"
#include "world/density_field.h"
#include "world/planet_config.h"

#include <vector>

namespace Planets {

// Genera i props di un chunk. THREAD-SAFE (usa solo letture const): viene chiamata dai worker del MeshJobSystem,
// cosi' il main thread non paga mai il campionamento dell'SDF.
//
// INVARIANTE "world-anchored": la posizione di ogni prop dipende SOLO da (cella mondo 1 m, seed pianeta) e dal
// terreno. Non dipende dal LOD del chunk: cambiando LOD (o rigenerando il chunk dopo uno scavo) alberi e rocce
// restano esattamente dove sono. Un prop appartiene al chunk che contiene la sua posizione sulla superficie
// (intervallo semiaperto [min, max)), quindi non ci sono duplicati tra chunk adiacenti dello stesso LOD.
void GenerateChunkProps(const OctreeLeaf& leaf,
                        const DensityField& density,
                        const PlanetConfig& config,
                        std::vector<PropInstanceWorld>& out);

} // namespace Planets
