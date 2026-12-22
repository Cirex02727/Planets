#include "plpch.h"
#include "world/voxel_serializer.h"

#include "core/log.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

namespace Planets {

namespace {

constexpr uint32_t kSaveMagic   = 0x56534C50u; // "PLSV" in little-endian
constexpr uint32_t kSaveVersion = 1u;
constexpr size_t   kBlockVoxels = static_cast<size_t>(CHUNK_SIZE) * CHUNK_SIZE * CHUNK_SIZE;

struct SaveFileHeader {
    uint32_t magic         = kSaveMagic;
    uint32_t version       = kSaveVersion;
    uint32_t planetId      = 0;
    uint32_t blockCount    = 0;
    double   baseVoxelSize = 0.5;
    uint64_t payloadHash   = 0;
};

struct RleRun {
    uint16_t count = 0;
    float    value = 0.0f;
};

uint64_t HashBlockData(const std::vector<std::pair<EditBlockKey, EditBlock>>& blocks) {
    uint64_t h = 14695981039346656037ULL;
    auto mixBytes = [&](const void* ptr, size_t len) {
        const auto* bytes = static_cast<const uint8_t*>(ptr);
        for (size_t i = 0; i < len; ++i) {
            h ^= static_cast<uint64_t>(bytes[i]);
            h *= 1099511628211ULL;
        }
    };
    for (const auto& [key, block] : blocks) {
        mixBytes(&key.bx, sizeof(key.bx));
        mixBytes(&key.by, sizeof(key.by));
        mixBytes(&key.bz, sizeof(key.bz));
        for (float rawVal : block.deltas) {
            const float normVal = (rawVal == 0.0f) ? 0.0f : std::clamp(rawVal, -kMaxEditDelta, kMaxEditDelta);
            mixBytes(&normVal, sizeof(normVal));
        }
    }
    return h;
}

void EncodeBlockRLE(const EditBlock& block, std::vector<RleRun>& outRuns) {
    outRuns.clear();
    outRuns.reserve(128);

    size_t i = 0;
    while (i < kBlockVoxels) {
        const float rawVal = block.deltas[i];
        const float val = (rawVal == 0.0f) ? 0.0f : std::clamp(rawVal, -kMaxEditDelta, kMaxEditDelta);
        uint16_t runLen = 1;
        while ((i + runLen) < kBlockVoxels && runLen < 65535u) {
            const float nextRaw = block.deltas[i + runLen];
            const float nextVal = (nextRaw == 0.0f) ? 0.0f : std::clamp(nextRaw, -kMaxEditDelta, kMaxEditDelta);
            if (std::memcmp(&val, &nextVal, sizeof(float)) != 0) break;
            ++runLen;
        }
        outRuns.push_back(RleRun{ runLen, val });
        i += runLen;
    }
}

bool DecodeBlockRLE(const std::vector<RleRun>& runs, EditBlock& outBlock) {
    size_t cursor = 0;
    for (const RleRun& run : runs) {
        if (run.count == 0 || cursor + run.count > kBlockVoxels) {
            return false;
        }
        const float clampedVal = (run.value == 0.0f) ? 0.0f : std::clamp(run.value, -kMaxEditDelta, kMaxEditDelta);
        std::fill_n(outBlock.deltas.begin() + static_cast<std::ptrdiff_t>(cursor), run.count, clampedVal);
        cursor += run.count;
    }
    return cursor == kBlockVoxels;
}

std::string TrimStr(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) {
        ++a;
    }
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
        --b;
    }
    return s.substr(a, b - a);
}

glm::vec3 ParseVec3(const std::string& str, const glm::vec3& fallback) {
    std::istringstream ss(str);
    glm::vec3 v = fallback;
    char comma = 0;
    if (ss >> v.x) {
        if (ss.peek() == ',') ss >> comma;
        if (ss >> v.y) {
            if (ss.peek() == ',') ss >> comma;
            if (ss >> v.z) return v;
        }
    }
    return fallback;
}

glm::dvec3 ParseDVec3(const std::string& str, const glm::dvec3& fallback) {
    std::istringstream ss(str);
    glm::dvec3 v = fallback;
    char comma = 0;
    if (ss >> v.x) {
        if (ss.peek() == ',') ss >> comma;
        if (ss >> v.y) {
            if (ss.peek() == ',') ss >> comma;
            if (ss >> v.z) return v;
        }
    }
    return fallback;
}

} // namespace

bool VoxelSerializer::SaveEditsToFile(const std::filesystem::path& filepath,
                                      uint32_t planetId,
                                      double baseVoxelSize,
                                      const VoxelEditStore& editStore) {
    std::error_code ec;
    if (filepath.has_parent_path()) {
        std::filesystem::create_directories(filepath.parent_path(), ec);
    }

    auto blocks = editStore.ExportBlocks();
    // Ordina per chiave per rendere il file binario deterministico e verificabile
    std::sort(blocks.begin(), blocks.end(), [](const auto& a, const auto& b) {
        if (a.first.bz != b.first.bz) return a.first.bz < b.first.bz;
        if (a.first.by != b.first.by) return a.first.by < b.first.by;
        return a.first.bx < b.first.bx;
    });

    SaveFileHeader header{};
    header.magic         = kSaveMagic;
    header.version       = kSaveVersion;
    header.planetId      = planetId;
    header.blockCount    = static_cast<uint32_t>(blocks.size());
    header.baseVoxelSize = baseVoxelSize;
    header.payloadHash   = HashBlockData(blocks);

    std::ofstream out(filepath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        PL_CORE_ERROR("[VoxelSerializer] Impossibile aprire '{}' in scrittura.", filepath.string());
        return false;
    }

    out.write(reinterpret_cast<const char*>(&header), sizeof(header));

    std::vector<RleRun> runs;
    for (const auto& [key, block] : blocks) {
        EncodeBlockRLE(block, runs);
        const uint32_t runCount = static_cast<uint32_t>(runs.size());

        out.write(reinterpret_cast<const char*>(&key.bx), sizeof(key.bx));
        out.write(reinterpret_cast<const char*>(&key.by), sizeof(key.by));
        out.write(reinterpret_cast<const char*>(&key.bz), sizeof(key.bz));
        out.write(reinterpret_cast<const char*>(&runCount), sizeof(runCount));
        if (runCount > 0) {
            out.write(reinterpret_cast<const char*>(runs.data()),
                      static_cast<std::streamsize>(runCount * sizeof(RleRun)));
        }
    }

    if (!out.good()) {
        PL_CORE_ERROR("[VoxelSerializer] Errore I/O durante il salvataggio di '{}'.", filepath.string());
        return false;
    }

    PL_CORE_INFO("[VoxelSerializer] Salvati {} blocchi editati del Pianeta #{} in '{}'.",
                 blocks.size(),
                 planetId,
                 filepath.string());
    return true;
}

bool VoxelSerializer::LoadEditsFromFile(const std::filesystem::path& filepath,
                                        uint32_t expectedPlanetId,
                                        VoxelEditStore& outEditStore,
                                        bool logErrors) {
    std::ifstream in(filepath, std::ios::binary);
    if (!in.is_open()) {
        if (logErrors) PL_CORE_WARN("[VoxelSerializer] File save non trovato: '{}'.", filepath.string());
        return false;
    }

    SaveFileHeader header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in.good() || header.magic != kSaveMagic || header.version != kSaveVersion) {
        if (logErrors) PL_CORE_ERROR("[VoxelSerializer] Header non valido o versione non supportata in '{}'.", filepath.string());
        return false;
    }

    if (expectedPlanetId != 0 && header.planetId != expectedPlanetId) {
        if (logErrors) {
            PL_CORE_ERROR("[VoxelSerializer] Planet ID mismatch in '{}' (atteso {}, trovato {}).",
                          filepath.string(), expectedPlanetId, header.planetId);
        }
        return false;
    }

    std::vector<std::pair<EditBlockKey, EditBlock>> loadedBlocks;
    loadedBlocks.reserve(header.blockCount);

    std::vector<RleRun> runs;
    for (uint32_t b = 0; b < header.blockCount; ++b) {
        EditBlockKey key{};
        uint32_t runCount = 0;

        in.read(reinterpret_cast<char*>(&key.bx), sizeof(key.bx));
        in.read(reinterpret_cast<char*>(&key.by), sizeof(key.by));
        in.read(reinterpret_cast<char*>(&key.bz), sizeof(key.bz));
        in.read(reinterpret_cast<char*>(&runCount), sizeof(runCount));

        if (!in.good() || runCount == 0 || runCount > kBlockVoxels) {
            PL_CORE_ERROR("[VoxelSerializer] Blocco corrotto #{} in '{}'.", b, filepath.string());
            return false;
        }

        runs.resize(runCount);
        in.read(reinterpret_cast<char*>(runs.data()),
                static_cast<std::streamsize>(runCount * sizeof(RleRun)));
        if (!in.good()) {
            PL_CORE_ERROR("[VoxelSerializer] Lettura troncata sul blocco #{} in '{}'.",
                          b,
                          filepath.string());
            return false;
        }

        EditBlock block{};
        if (!DecodeBlockRLE(runs, block)) {
            PL_CORE_ERROR("[VoxelSerializer] Errore decodifica RLE sul blocco #{} in '{}'.",
                          b,
                          filepath.string());
            return false;
        }

        loadedBlocks.emplace_back(key, std::move(block));
    }

    const uint64_t actualHash = HashBlockData(loadedBlocks);
    if (actualHash != header.payloadHash) {
        PL_CORE_ERROR("[VoxelSerializer] Checksum corrotto in '{}'!", filepath.string());
        return false;
    }

    outEditStore.ImportBlocks(loadedBlocks);
    PL_CORE_INFO("[VoxelSerializer] Caricati {} blocchi editati per Pianeta #{} da '{}'.",
                 loadedBlocks.size(),
                 header.planetId,
                 filepath.string());
    return true;
}

bool VoxelSerializer::SaveWorldConfigs(const std::filesystem::path& filepath,
                                       const std::map<uint32_t, GalaxyConfig>& galaxies,
                                       const std::vector<PlanetConfig>& planetConfigs) {
    std::error_code ec;
    if (filepath.has_parent_path()) {
        std::filesystem::create_directories(filepath.parent_path(), ec);
    }

    std::ofstream out(filepath, std::ios::trunc);
    if (!out.is_open()) {
        PL_CORE_ERROR("[VoxelSerializer] Impossibile salvare world config in '{}'.", filepath.string());
        return false;
    }

    out << "# Planets Engine - World Configuration\n";
    for (const auto& [id, g] : galaxies) {
        out << "\n[Galaxy]\n";
        out << "id=" << g.id << "\n";
        out << "name=" << g.name << "\n";
        out << "seed=" << g.seed << "\n";
        out << "starDensity=" << g.starDensity << "\n";
        out << "starColorCool=" << g.starColorCool.x << "," << g.starColorCool.y << "," << g.starColorCool.z << "\n";
        out << "starColorWarm=" << g.starColorWarm.x << "," << g.starColorWarm.y << "," << g.starColorWarm.z << "\n";
        out << "starBrightness=" << g.starBrightness << "\n";
        out << "bandColor=" << g.bandColor.x << "," << g.bandColor.y << "," << g.bandColor.z << "\n";
        out << "bandWidth=" << g.bandWidth << "\n";
        out << "bandNormal=" << g.bandNormal.x << "," << g.bandNormal.y << "," << g.bandNormal.z << "\n";
        out << "bandIntensity=" << g.bandIntensity << "\n";
        out << "visibleGalaxyCount=" << g.visibleGalaxyCount << "\n";
        out << "galaxySizeScale=" << g.galaxySizeScale << "\n";
        out << "galaxyCoreColor=" << g.galaxyCoreColor.x << "," << g.galaxyCoreColor.y << "," << g.galaxyCoreColor.z << "\n";
        out << "galaxyArmColor=" << g.galaxyArmColor.x << "," << g.galaxyArmColor.y << "," << g.galaxyArmColor.z << "\n";
        out << "nebulaTint=" << g.nebulaTint.x << "," << g.nebulaTint.y << "," << g.nebulaTint.z << "\n";
        out << "nebulaIntensity=" << g.nebulaIntensity << "\n";
    }

    for (const auto& p : planetConfigs) {
        out << "\n[Planet]\n";
        out << "id=" << p.id << "\n";
        out << "galaxyId=" << p.galaxyId << "\n";
        out << "worldPosition=" << p.worldPosition.x << "," << p.worldPosition.y << "," << p.worldPosition.z << "\n";
        out << "planetRadius=" << p.planetRadius << "\n";
        out << "minCaveRadius=" << p.minCaveRadius << "\n";
        out << "maxNoiseAmp=" << p.maxNoiseAmp << "\n";
        out << "macroShapeAmp=" << p.macroShapeAmp << "\n";
        out << "baseVoxelSize=" << p.baseVoxelSize << "\n";
        out << "splitFactor=" << p.splitFactor << "\n";
        out << "seed=" << p.seed << "\n";
        out << "surfaceGravity=" << p.surfaceGravity << "\n";
        out << "hasAtmosphere=" << (p.hasAtmosphere ? 1 : 0) << "\n";
        out << "atmosphereHeightRatio=" << p.atmosphereHeightRatio << "\n";
        out << "rayleighColor=" << p.rayleighColor.x << "," << p.rayleighColor.y << "," << p.rayleighColor.z << "\n";
        out << "sunsetColor=" << p.sunsetColor.x << "," << p.sunsetColor.y << "," << p.sunsetColor.z << "\n";
        out << "clouds.enabled=" << (p.clouds.enabled ? 1 : 0) << "\n";
        out << "clouds.color=" << p.clouds.color.x << "," << p.clouds.color.y << "," << p.clouds.color.z << "\n";
        out << "clouds.density=" << p.clouds.density << "\n";
        out << "clouds.coverage=" << p.clouds.coverage << "\n";
        out << "clouds.altitudeRatio=" << p.clouds.altitudeRatio << "\n";
        out << "clouds.thicknessRatio=" << p.clouds.thicknessRatio << "\n";
        out << "clouds.windSpeed=" << p.clouds.windSpeed << "\n";
        out << "clouds.seed=" << p.clouds.seed << "\n";
        out << "clouds.quality=" << static_cast<int>(p.clouds.quality) << "\n";
    }

    return out.good();
}

bool VoxelSerializer::LoadWorldConfigs(const std::filesystem::path& filepath,
                                       std::map<uint32_t, GalaxyConfig>& outGalaxies,
                                       std::vector<PlanetConfig>& outPlanetConfigs) {
    std::ifstream in(filepath);
    if (!in.is_open()) {
        return false;
    }

    enum class Section { None, Galaxy, Planet };
    Section current = Section::None;
    GalaxyConfig curGal{};
    PlanetConfig curPlanet{};
    bool hasGal = false;
    bool hasPlanet = false;

    auto flushSection = [&]() {
        if (current == Section::Galaxy && hasGal) {
            outGalaxies[curGal.id] = curGal;
            hasGal = false;
        } else if (current == Section::Planet && hasPlanet) {
            bool replaced = false;
            for (auto& existing : outPlanetConfigs) {
                if (existing.id == curPlanet.id) {
                    // Preserva i biomi preesistenti se non sovrascritti
                    auto keptBiomes = std::move(existing.biomes);
                    existing = curPlanet;
                    if (existing.biomes.empty()) {
                        existing.biomes = std::move(keptBiomes);
                    }
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                outPlanetConfigs.push_back(curPlanet);
            }
            hasPlanet = false;
        }
    };

    std::string line;
    while (std::getline(in, line)) {
        line = TrimStr(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }
        if (line == "[Galaxy]") {
            flushSection();
            current = Section::Galaxy;
            curGal = GalaxyConfig{};
            hasGal = true;
            continue;
        }
        if (line == "[Planet]") {
            flushSection();
            current = Section::Planet;
            curPlanet = PlanetConfig{};
            hasPlanet = true;
            continue;
        }

        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = TrimStr(line.substr(0, eq));
        const std::string val = TrimStr(line.substr(eq + 1));

        try {
            if (current == Section::Galaxy) {
                if (key == "id") curGal.id = static_cast<uint32_t>(std::stoul(val));
                else if (key == "name") curGal.name = val;
                else if (key == "seed") curGal.seed = std::stoull(val);
                else if (key == "starDensity") curGal.starDensity = std::stof(val);
                else if (key == "starColorCool") curGal.starColorCool = ParseVec3(val, curGal.starColorCool);
                else if (key == "starColorWarm") curGal.starColorWarm = ParseVec3(val, curGal.starColorWarm);
                else if (key == "starBrightness") curGal.starBrightness = std::stof(val);
                else if (key == "bandColor") curGal.bandColor = ParseVec3(val, curGal.bandColor);
                else if (key == "bandWidth") curGal.bandWidth = std::stof(val);
                else if (key == "bandNormal") curGal.bandNormal = glm::normalize(ParseVec3(val, curGal.bandNormal));
                else if (key == "bandIntensity") curGal.bandIntensity = std::stof(val);
                else if (key == "visibleGalaxyCount") curGal.visibleGalaxyCount = std::stoi(val);
                else if (key == "galaxySizeScale") curGal.galaxySizeScale = std::stof(val);
                else if (key == "galaxyCoreColor") curGal.galaxyCoreColor = ParseVec3(val, curGal.galaxyCoreColor);
                else if (key == "galaxyArmColor") curGal.galaxyArmColor = ParseVec3(val, curGal.galaxyArmColor);
                else if (key == "nebulaTint") curGal.nebulaTint = ParseVec3(val, curGal.nebulaTint);
                else if (key == "nebulaIntensity") curGal.nebulaIntensity = std::stof(val);
            } else if (current == Section::Planet) {
                if (key == "id") curPlanet.id = static_cast<uint32_t>(std::stoul(val));
                else if (key == "galaxyId") curPlanet.galaxyId = static_cast<uint32_t>(std::stoul(val));
                else if (key == "worldPosition") curPlanet.worldPosition = ParseDVec3(val, curPlanet.worldPosition);
                else if (key == "planetRadius") curPlanet.planetRadius = std::stod(val);
                else if (key == "minCaveRadius") curPlanet.minCaveRadius = std::stod(val);
                else if (key == "maxNoiseAmp") curPlanet.maxNoiseAmp = std::stod(val);
                else if (key == "macroShapeAmp") curPlanet.macroShapeAmp = std::stod(val);
                else if (key == "baseVoxelSize") curPlanet.baseVoxelSize = std::stod(val);
                else if (key == "splitFactor") curPlanet.splitFactor = std::stod(val);
                else if (key == "seed") curPlanet.seed = std::stoull(val);
                else if (key == "surfaceGravity") curPlanet.surfaceGravity = std::stod(val);
                else if (key == "hasAtmosphere") curPlanet.hasAtmosphere = (std::stoi(val) != 0);
                else if (key == "atmosphereHeightRatio") curPlanet.atmosphereHeightRatio = std::stof(val);
                else if (key == "rayleighColor") curPlanet.rayleighColor = ParseVec3(val, curPlanet.rayleighColor);
                else if (key == "sunsetColor") curPlanet.sunsetColor = ParseVec3(val, curPlanet.sunsetColor);
                else if (key == "clouds.enabled") curPlanet.clouds.enabled = (std::stoi(val) != 0);
                else if (key == "clouds.color") curPlanet.clouds.color = ParseVec3(val, curPlanet.clouds.color);
                else if (key == "clouds.density") curPlanet.clouds.density = std::stof(val);
                else if (key == "clouds.coverage") curPlanet.clouds.coverage = std::stof(val);
                else if (key == "clouds.altitudeRatio") curPlanet.clouds.altitudeRatio = std::stof(val);
                else if (key == "clouds.thicknessRatio") curPlanet.clouds.thicknessRatio = std::stof(val);
                else if (key == "clouds.windSpeed") curPlanet.clouds.windSpeed = std::stof(val);
                else if (key == "clouds.seed") curPlanet.clouds.seed = std::stoull(val);
                else if (key == "clouds.quality") {
                    const int q = std::clamp(std::stoi(val),
                                             0,
                                             static_cast<int>(CloudQuality::Volumetric));
                    curPlanet.clouds.quality = static_cast<CloudQuality>(q);
                }
            }
        } catch (...) {
            PL_CORE_WARN("[VoxelSerializer] Valore non valido per '{}' in '{}'", key, filepath.string());
        }
    }

    flushSection();
    return true;
}

} // namespace Planets
