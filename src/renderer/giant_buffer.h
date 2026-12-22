#pragma once

#include "core/types.h"

#include "renderer/sub_allocator.h"
#include "renderer/cull_renderer.h"

#include <glad/glad.h>

#include <array>
#include <deque>
#include <unordered_map>
#include <vector>

namespace Planets {

struct ChunkMeshSlot {
    BufferAllocation vertexAlloc;
    BufferAllocation indexAlloc;
    glm::dvec3 localCenter{ 0.0 };
    double worldSize = 0.0;
    uint32_t lod = 0;
    uint32_t transitionMask = 0;
};

class GiantBuffer {
public:
    // totalBudgetBytes: es. 512 MB o 1 GB per pianeta
    explicit GiantBuffer(uint64_t totalBudgetBytes);
    ~GiantBuffer();

    GiantBuffer(const GiantBuffer&) = delete;
    GiantBuffer& operator=(const GiantBuffer&) = delete;

    // Carica o aggiorna la mesh di un chunk nel Giant Buffer
    bool UploadChunk(const OctreeLeaf& leaf,
                     const std::vector<PackedVertex>& vertices,
                     const std::vector<uint32_t>& indices);

    // Rimuove un chunk. La sua VRAM NON torna subito al SubAllocator: la GPU potrebbe ancora leggerla per i frame
    // in volo (la memoria e' mappata in modo persistente e coerente, scritta direttamente dalla CPU). Torna
    // disponibile solo quando il fence inserito da SealFreeBatch() risulta segnalato.
    void RemoveChunk(const NodeKey& key);

    // Da chiamare dopo aver emesso i draw del frame: chiude il lotto di liberazioni correnti con un fence GPU.
    void EndFrame() { SealFreeBatch(); ReclaimFreed(); }

    // Aggiorna gli offset relativi alla camera in double->float e disegna tutto in 1 draw call.
    // Se frustumPlanes != nullptr i chunk fuori dal frustum (spazio camera-relative, piano Far ignorato)
    // non generano alcun comando di draw.
    void Render(const glm::dvec3& planetWorldPos, const glm::dvec3& globalCameraPos,
                const std::array<glm::vec4, 6>* frustumPlanes = nullptr);

    // Disegna i chunk visibili dentro l'AABB della cascade in spazio luce (depth-only)
    void RenderShadowCascade(const glm::dvec3& planetWorldPos,
                             const glm::dvec3& globalCameraPos,
                             const glm::mat4& lightView,
                             const glm::vec3& cascadeMinLS,
                             const glm::vec3& cascadeMaxLS);

    bool HasChunk(const NodeKey& key) const { return m_chunkIndex.find(key) != m_chunkIndex.end(); }

    // Diagnostica VRAM
    size_t GetActiveChunkCount() const { return m_slots.size(); }
    size_t GetLastDrawnChunkCount() const { return m_lastDrawnChunks; }
    uint64_t GetUsedBytes() const;
    uint64_t GetTotalBytes() const { return m_totalBudgetBytes; }

    // Allocazioni liberate ma ancora in attesa del fence GPU (diagnostica)
    size_t GetDeferredFreeCount() const;

    // Carica i dati camera-invarianti nello SSBO (da chiamare dopo UploadChunk/RemoveChunk)
    void UploadChunkDataSSBO();

    // Esegue il frustum culling GPU (Phase 2). Ritorna true se il compute shader ha successo.
    bool ExecuteGPUCulling(const std::array<glm::vec4, 6>& frustumPlanes,
                           const glm::dvec3& planetWorldPos,
                           const glm::dvec3& cameraPos);

private:
    struct DeferredFree {
        BufferAllocation vertexAlloc;
        BufferAllocation indexAlloc;
    };
    struct FenceBatch {
        GLsync fence = nullptr;
        std::vector<DeferredFree> frees;
    };

    void SealFreeBatch();
    void ReclaimFreed();

    uint64_t m_totalBudgetBytes = 0;

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_ibo = 0;
    GLuint m_indirectBuffer = 0;
    GLuint m_chunkDataSSBO  = 0;

    PackedVertex* m_mappedVertices = nullptr;
    uint32_t*     m_mappedIndices  = nullptr;

    SubAllocator m_vertexAllocator;
    SubAllocator m_indexAllocator;

    // Storage denso (iterazione cache-friendly ogni frame) + indice per chiave; rimozione swap-and-pop
    std::vector<ChunkMeshSlot> m_slots;
    std::vector<NodeKey>       m_slotKeys;
    std::unordered_map<NodeKey, uint32_t, NodeKeyHash> m_chunkIndex;
    size_t m_lastDrawnChunks = 0;

    uint32_t m_maxDrawCommands = 65536;
    std::vector<DrawElementsIndirectCommand> m_drawCommands;
    std::vector<ChunkGPUData> m_gpuChunkData;   // camera-invariante: aggiornato solo a UploadChunk/RemoveChunk

    std::vector<DeferredFree> m_openFrees;   // liberate dall'ultimo fence
    std::deque<FenceBatch>    m_fenceQueue;  // in ordine di creazione

    CullRenderer m_cullRenderer;  // Phase 2: GPU compute culling
};

} // namespace Planets
