#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>

namespace Planets {

constexpr int CHUNK_SIZE = 16;

// Le celle di transizione Transvoxel sono DISATTIVATE: la chiusura tra LOD diversi e' affidata al campo SDF
// coerente + alle gonne (TransvoxelMesher::AddSkirts). Finche' restano disattivate la transitionMask non cambia
// la mesh: i cambi di mask NON devono causare nuovi job di meshing (tutti i confronti passano da TransitionMasksMatch).
constexpr bool kTransitionCellsEnabled = false;

enum TransitionMask : uint8_t {
    TRANS_NONE  = 0,
    TRANS_NEG_X = 1 << 0,
    TRANS_POS_X = 1 << 1,
    TRANS_NEG_Y = 1 << 2,
    TRANS_POS_Y = 1 << 3,
    TRANS_NEG_Z = 1 << 4,
    TRANS_POS_Z = 1 << 5,
};

// Un leaf gia' meshato resta valido se la mask e' cambiata ma le transition cells sono disattivate
inline bool TransitionMasksMatch(uint8_t a, uint8_t b) {
    return !kTransitionCellsEnabled || a == b;
}

struct NodeKey {
    int64_t x = 0;
    int64_t y = 0;
    int64_t z = 0;
    int lod   = 0;

    bool operator==(const NodeKey& other) const {
        return x == other.x && y == other.y && z == other.z && lod == other.lod;
    }
};

struct NodeKeyHash {
    std::size_t operator()(const NodeKey& k) const noexcept {
        std::size_t h1 = std::hash<int64_t>{}(k.x);
        std::size_t h2 = std::hash<int64_t>{}(k.y);
        std::size_t h3 = std::hash<int64_t>{}(k.z);
        std::size_t h4 = std::hash<int>{}(k.lod);
        return h1 ^ (h2 * 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2))
                  ^ (h3 * 0xbf58476d1ce4e5b9ULL)
                  ^ (h4 * 0x94d049bb133111ebULL);
    }
};

struct OctreeLeaf {
    NodeKey key;
    glm::dvec3 localCenter{ 0.0 };
    double worldSize = 0.0;
    TransitionMask transitionMask = TRANS_NONE;
};

// ============================================================================
// FORMATI GPU (16 Byte Vertex + Indirect Command + Per-Chunk SSBO Data)
// ============================================================================

// 16 byte totali: 64 milioni di vertici occupano esattamente 1 GB!
struct PackedVertex {
    uint16_t pos[3];    // Coordinate locali normalizzate [0..65535] dentro il chunk (6 byte)
    int16_t  normal[3]; // Normale signed normalized [-32767..32767] (6 byte)
    uint32_t color;     // RGBA8 packed (4 byte)
};
static_assert(sizeof(PackedVertex) == 16, "PackedVertex deve essere esattamente 16 byte!");

// Struttura standard richiesta da glMultiDrawElementsIndirect (20 byte)
struct DrawElementsIndirectCommand {
    uint32_t count;         // Numero di indici da disegnare
    uint32_t instanceCount; // Sempre 1
    uint32_t firstIndex;    // Offset in elementi (uint32_t) nell'IBO gigante
    int32_t  baseVertex;    // Offset in elementi (PackedVertex) nel VBO gigante
    uint32_t baseInstance;  // Indice nello SSBO ChunkGPUData
};
static_assert(sizeof(DrawElementsIndirectCommand) == 20, "DrawElementsIndirectCommand deve essere 20 byte!");

// Dati per-chunk camera-invarianti passati allo shader tramite SSBO (allineamento std430 a 64 byte).
// Camera-invariante = non cambia tra i frame (solo a UploadChunk/RemoveChunk): zero upload per frame.
// Il vertex shader ricalcola la posizione camera-relative in double da uPlanetWorldPos/uCameraPos.
struct alignas(16) ChunkGPUData {
    glm::dvec3 localCenter;   // posizione locale al pianeta (dvec3 obbligatorio: 1e8 m, invariante 1)
    float      worldSize;     // lato chunk in metri
    uint32_t   lod;
    uint32_t   transitionMask;
    uint32_t   vboOffset;     // offset nel VBO gigante (in elementi PackedVertex)
    uint32_t   iboOffset;     // offset nell'IBO gigante (in elementi uint32)
    uint32_t   indexCount;    // numero di indici da disegnare
    uint32_t   _pad0;
};
static_assert(sizeof(ChunkGPUData) == 64, "ChunkGPUData deve essere allineato a 64 byte!");

} // namespace Planets

