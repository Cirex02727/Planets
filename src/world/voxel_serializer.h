#pragma once

#include "world/galaxy_config.h"
#include "world/planet_config.h"
#include "world/voxel_edit_store.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Planets {

class VoxelSerializer {
public:
    // Serializza i blocchi editati di un pianeta in formato binario compresso RLE (.plsave)
    static bool SaveEditsToFile(const std::filesystem::path& filepath,
                                uint32_t planetId,
                                double baseVoxelSize,
                                const VoxelEditStore& editStore);

    // Carica i blocchi editati da file .plsave dentro editStore (sostituendo quelli attuali).
    // Se expectedPlanetId != 0, verifica la corrispondenza dell'ID pianeta.
    static bool LoadEditsFromFile(const std::filesystem::path& filepath,
                                  uint32_t expectedPlanetId,
                                  VoxelEditStore& outEditStore,
                                  bool logErrors = true);

    // Serializza/Deserializza le configurazioni di galassie e pianeti (GalaxyConfig, PlanetConfig, CloudConfig)
    static bool SaveWorldConfigs(const std::filesystem::path& filepath,
                                 const std::map<uint32_t, GalaxyConfig>& galaxies,
                                 const std::vector<PlanetConfig>& planetConfigs);

    static bool LoadWorldConfigs(const std::filesystem::path& filepath,
                                 std::map<uint32_t, GalaxyConfig>& outGalaxies,
                                 std::vector<PlanetConfig>& outPlanetConfigs);
};

} // namespace Planets
