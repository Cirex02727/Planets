#pragma once

namespace Planets {

// Verifica l'invariante "world-anchored" dei props: stessa posizione a qualsiasi LOD / dopo la rigenerazione.
class PropValidator {
public:
    static bool RunFullReport();
};

} // namespace Planets
