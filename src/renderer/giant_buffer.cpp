#include "plpch.h"
#include "giant_buffer.h"

namespace Planets {

GiantBuffer::GiantBuffer(uint64_t totalBudgetBytes)
    : m_totalBudgetBytes(totalBudgetBytes),
      m_vertexAllocator(static_cast<uint32_t>((totalBudgetBytes * 40 / 100) / sizeof(PackedVertex))),
      m_indexAllocator(static_cast<uint32_t>((totalBudgetBytes * 60 / 100) / sizeof(uint32_t))) {

    const GLsizeiptr vboBytes = static_cast<GLsizeiptr>(m_vertexAllocator.GetTotalCapacity()) * sizeof(PackedVertex);
    const GLsizeiptr iboBytes = static_cast<GLsizeiptr>(m_indexAllocator.GetTotalCapacity()) * sizeof(uint32_t);

    const GLbitfield mapFlags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

    // 1. VAO + Giant VBO persistente (OpenGL 4.5 DSA)
    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_vbo);
    glNamedBufferStorage(m_vbo, vboBytes, nullptr, mapFlags);
    m_mappedVertices = static_cast<PackedVertex*>(glMapNamedBufferRange(m_vbo, 0, vboBytes, mapFlags));

    // 2. Giant IBO persistente
    glCreateBuffers(1, &m_ibo);
    glNamedBufferStorage(m_ibo, iboBytes, nullptr, mapFlags);
    m_mappedIndices = static_cast<uint32_t*>(glMapNamedBufferRange(m_ibo, 0, iboBytes, mapFlags));

    // Configurazione attributi su VAO (16 byte stride)
    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, sizeof(PackedVertex));
    glVertexArrayElementBuffer(m_vao, m_ibo);

    // Location 0: pos (uint16 x 3 -> normalized [0..1])
    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_UNSIGNED_SHORT, GL_TRUE, offsetof(PackedVertex, pos));
    glVertexArrayAttribBinding(m_vao, 0, 0);

    // Location 1: normal (int16 x 3 -> signed normalized [-1..1])
    glEnableVertexArrayAttrib(m_vao, 1);
    glVertexArrayAttribFormat(m_vao, 1, 3, GL_SHORT, GL_TRUE, offsetof(PackedVertex, normal));
    glVertexArrayAttribBinding(m_vao, 1, 0);

    // Location 2: color (RGBA8 -> vec4 normalized [0..1])
    glEnableVertexArrayAttrib(m_vao, 2);
    glVertexArrayAttribFormat(m_vao, 2, 4, GL_UNSIGNED_BYTE, GL_TRUE, offsetof(PackedVertex, color));
    glVertexArrayAttribBinding(m_vao, 2, 0);

    // 3. Buffer per glMultiDrawElementsIndirect + SSBO per trasformazioni chunk
    glCreateBuffers(1, &m_indirectBuffer);
    glNamedBufferData(m_indirectBuffer, m_maxDrawCommands * sizeof(DrawElementsIndirectCommand), nullptr, GL_DYNAMIC_DRAW);

    glCreateBuffers(1, &m_chunkDataSSBO);
    glNamedBufferData(m_chunkDataSSBO, m_maxDrawCommands * sizeof(ChunkGPUData), nullptr, GL_DYNAMIC_DRAW);

    m_drawCommands.reserve(m_maxDrawCommands);
    m_gpuChunkData.reserve(m_maxDrawCommands);

    // 4. Phase 2: Inizializza il CullRenderer per GPU compute culling
    m_cullRenderer.Init(m_maxDrawCommands);

    PL_CORE_INFO("[GiantBuffer] Allocati {:.2f} MB VRAM ({} vertici max, {} indici max)",
        static_cast<double>(vboBytes + iboBytes) / (1024.0 * 1024.0),
        m_vertexAllocator.GetTotalCapacity(),
        m_indexAllocator.GetTotalCapacity());
}

GiantBuffer::~GiantBuffer() {
    for (auto& batch : m_fenceQueue) {
        if (batch.fence) glDeleteSync(batch.fence);
    }
    if (m_vbo) {
        glUnmapNamedBuffer(m_vbo);
        glDeleteBuffers(1, &m_vbo);
    }
    if (m_ibo) {
        glUnmapNamedBuffer(m_ibo);
        glDeleteBuffers(1, &m_ibo);
    }
    if (m_indirectBuffer) glDeleteBuffers(1, &m_indirectBuffer);
    if (m_chunkDataSSBO)  glDeleteBuffers(1, &m_chunkDataSSBO);
    if (m_vao)            glDeleteVertexArrays(1, &m_vao);
}

bool GiantBuffer::UploadChunk(const OctreeLeaf& leaf,
                              const std::vector<PackedVertex>& vertices,
                              const std::vector<uint32_t>& indices) {
    ReclaimFreed();

    if (vertices.empty() || indices.empty()) {
        RemoveChunk(leaf.key);   // Chunk vuoto (aria/roccia piena): nessuna allocazione necessaria
        return true;
    }

    // Prima ALLOCHIAMO il nuovo spazio, poi rimuoviamo il vecchio: se la VRAM e' piena il chunk precedente
    // resta visibile (prima veniva rimosso comunque e restava un buco permanente).
    BufferAllocation vAlloc;
    BufferAllocation iAlloc;
    for (int attempt = 0; attempt < 2; ++attempt) {
        vAlloc = m_vertexAllocator.Allocate(static_cast<uint32_t>(vertices.size()));
        iAlloc = vAlloc.IsValid() ? m_indexAllocator.Allocate(static_cast<uint32_t>(indices.size())) : BufferAllocation{};
        if (vAlloc.IsValid() && iAlloc.IsValid()) break;

        if (vAlloc.IsValid()) m_vertexAllocator.Free(vAlloc);   // mai usata dalla GPU: liberabile subito
        vAlloc = {};
        iAlloc = {};
        if (attempt == 0) {
            SealFreeBatch();    // chiude il lotto aperto e riprova dopo aver recuperato quello che la GPU ha finito
            ReclaimFreed();
        }
    }
    if (!vAlloc.IsValid() || !iAlloc.IsValid()) {
        PL_CORE_WARN("[GiantBuffer] VRAM esaurita ({} vertici / {} indici richiesti, in attesa di fence: {}). Chunk rimandato.",
                     vertices.size(), indices.size(), GetDeferredFreeCount());
        return false;
    }

    // Copia diretta nella memoria persistente mappata (zero driver overhead!)
    std::memcpy(m_mappedVertices + vAlloc.offset, vertices.data(), vertices.size() * sizeof(PackedVertex));
    std::memcpy(m_mappedIndices  + iAlloc.offset, indices.data(),  indices.size()  * sizeof(uint32_t));

    // Il vecchio slot (se esiste, es. chunk rigenerato dopo uno scavo) viene liberato in modo differito
    RemoveChunk(leaf.key);

    ChunkMeshSlot slot;
    slot.vertexAlloc    = vAlloc;
    slot.indexAlloc     = iAlloc;
    slot.localCenter    = leaf.localCenter;
    slot.worldSize      = leaf.worldSize;
    slot.lod            = static_cast<uint32_t>(leaf.key.lod);
    slot.transitionMask = static_cast<uint32_t>(leaf.transitionMask);

    m_chunkIndex.emplace(leaf.key, static_cast<uint32_t>(m_slots.size()));
    m_slots.push_back(slot);
    m_slotKeys.push_back(leaf.key);
    
    // Marca lo SSBO come sporco: verrà ricaricato al prossimo Render
    return true;
}

void GiantBuffer::RemoveChunk(const NodeKey& key) {
    auto it = m_chunkIndex.find(key);
    if (it == m_chunkIndex.end()) return;

    const uint32_t idx = it->second;
    m_openFrees.push_back({ m_slots[idx].vertexAlloc, m_slots[idx].indexAlloc });

    // Swap-and-pop: l'ultimo slot prende il posto di quello rimosso
    const uint32_t last = static_cast<uint32_t>(m_slots.size() - 1);
    if (idx != last) {
        m_slots[idx]    = m_slots[last];
        m_slotKeys[idx] = m_slotKeys[last];
        m_chunkIndex[m_slotKeys[idx]] = idx;
    }
    m_slots.pop_back();
    m_slotKeys.pop_back();
    m_chunkIndex.erase(it);
    
    // Lo SSBO è sporco: verrà ricaricato al prossimo Render
}

void GiantBuffer::SealFreeBatch() {
    if (m_openFrees.empty()) return;
    FenceBatch batch;
    batch.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    batch.frees = std::move(m_openFrees);
    m_openFrees.clear();
    m_fenceQueue.push_back(std::move(batch));
}

void GiantBuffer::ReclaimFreed() {
    while (!m_fenceQueue.empty()) {
        FenceBatch& batch = m_fenceQueue.front();
        const GLenum status = glClientWaitSync(batch.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) break;   // la GPU non ha ancora finito

        for (auto& f : batch.frees) {
            m_vertexAllocator.Free(f.vertexAlloc);
            m_indexAllocator.Free(f.indexAlloc);
        }
        glDeleteSync(batch.fence);
        m_fenceQueue.pop_front();
    }
}

size_t GiantBuffer::GetDeferredFreeCount() const {
    size_t n = m_openFrees.size();
    for (const auto& b : m_fenceQueue) n += b.frees.size();
    return n;
}

void GiantBuffer::UploadChunkDataSSBO() {
    // Ricostruisce lo SSBO camera-invariante dai chunk attivi (da chiamare solo a UploadChunk/RemoveChunk)
    m_gpuChunkData.clear();
    m_gpuChunkData.reserve(m_slots.size());
    
    for (const ChunkMeshSlot& slot : m_slots) {
        ChunkGPUData gpuData{};
        gpuData.localCenter    = slot.localCenter;
        gpuData.worldSize      = static_cast<float>(slot.worldSize);
        gpuData.lod            = slot.lod;
        gpuData.transitionMask = slot.transitionMask;
        gpuData.vboOffset      = slot.vertexAlloc.offset;
        gpuData.iboOffset      = slot.indexAlloc.offset;
        gpuData.indexCount     = slot.indexAlloc.count;
        gpuData._pad0          = 0;
        m_gpuChunkData.push_back(gpuData);
    }
    
    if (!m_gpuChunkData.empty()) {
        glNamedBufferSubData(m_chunkDataSSBO, 0,
            m_gpuChunkData.size() * sizeof(ChunkGPUData), m_gpuChunkData.data());
    }
}

bool GiantBuffer::ExecuteGPUCulling(const std::array<glm::vec4, 6>& frustumPlanes,
                                    const glm::dvec3& planetWorldPos,
                                    const glm::dvec3& cameraPos) {
    if (m_slots.empty()) return false;

    // Bind dello SSBO camera-invariante (binding 0)
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_chunkDataSSBO);

    // Esegue il culling GPU
    int drawCount = m_cullRenderer.ExecuteCulling(frustumPlanes, planetWorldPos, cameraPos, 
                                                   static_cast<uint32_t>(m_slots.size()));
    
    if (drawCount < 0) {
        // Compute shader non disponibile: fallback CPU richiesto
        return false;
    }

    m_lastDrawnChunks = static_cast<size_t>(drawCount);
    return true;
}

void GiantBuffer::Render(const glm::dvec3& planetWorldPos, const glm::dvec3& globalCameraPos,
                         const std::array<glm::vec4, 6>* frustumPlanes) {
    m_lastDrawnChunks = 0;
    if (m_slots.empty()) return;

    // Lo SSBO è camera-invariante: è già stato caricato da UploadChunkDataSSBO (a UploadChunk/RemoveChunk)
    // Ora costruiamo solo i draw command (camera-relative, per il frustum culling CPU)
    m_drawCommands.clear();

    const glm::dvec3 planetRelToCam = planetWorldPos - globalCameraPos;   // una sola sottrazione double per frame
    constexpr float kRadiusFactor = 0.8660254f * 1.05f;                   // sqrt(3)/2 con 5% di margine

    uint32_t instanceIdx = 0;
    for (uint32_t slotIdx = 0; slotIdx < m_slots.size(); ++slotIdx) {
        if (instanceIdx >= m_maxDrawCommands) break;

        const ChunkMeshSlot& slot = m_slots[slotIdx];

        // Posizione camera-relative in double -> float (zero jitter a 100.000 km)
        const glm::dvec3 relCenterD = planetRelToCam + slot.localCenter;

        if (frustumPlanes) {
            const glm::vec3 relCenter = glm::vec3(relCenterD);
            const float radius = static_cast<float>(slot.worldSize) * kRadiusFactor;
            bool outside = false;
            for (int i = 0; i < 5; ++i) {   // piano Far (5) all'infinito: ignorato
                const glm::vec4& p = (*frustumPlanes)[i];
                if (glm::dot(glm::vec3(p), relCenter) + p.w < -radius) { outside = true; break; }
            }
            if (outside) continue;
        }

        DrawElementsIndirectCommand cmd{};
        cmd.count         = slot.indexAlloc.count;
        cmd.instanceCount = 1;
        cmd.firstIndex    = slot.indexAlloc.offset;
        cmd.baseVertex    = static_cast<int32_t>(slot.vertexAlloc.offset);
        cmd.baseInstance  = slotIdx;   // indice nello SSBO camera-invariante (non più compatto)

        m_drawCommands.push_back(cmd);
        instanceIdx++;
    }

    m_lastDrawnChunks = m_drawCommands.size();
    if (m_drawCommands.empty()) return;

    // Carica solo i draw command (l'SSBO camera-invariante è già stato caricato da UploadChunkDataSSBO)
    glNamedBufferSubData(m_indirectBuffer, 0,
        m_drawCommands.size() * sizeof(DrawElementsIndirectCommand), m_drawCommands.data());

    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_indirectBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_chunkDataSSBO);

    // UNA SOLA DRAW CALL PER L'INTERO PIANETA
    glMultiDrawElementsIndirect(
        GL_TRIANGLES,
        GL_UNSIGNED_INT,
        nullptr,
        static_cast<GLsizei>(m_drawCommands.size()),
        sizeof(DrawElementsIndirectCommand)
    );

    glBindVertexArray(0);
}

void GiantBuffer::RenderShadowCascade(const glm::dvec3& planetWorldPos,
                                      const glm::dvec3& globalCameraPos,
                                      const glm::mat4& lightView,
                                      const glm::vec3& cascadeMinLS,
                                      const glm::vec3& cascadeMaxLS) {
    if (m_slots.empty()) return;

    // Lo SSBO è camera-invariante: è già stato caricato da UploadChunkDataSSBO
    m_drawCommands.clear();

    const glm::dvec3 planetRelToCam = planetWorldPos - globalCameraPos;
    constexpr float kRadiusFactor = 0.8660254f * 1.05f;

    uint32_t instanceIdx = 0;
    for (uint32_t slotIdx = 0; slotIdx < m_slots.size(); ++slotIdx) {
        if (instanceIdx >= m_maxDrawCommands) break;

        const ChunkMeshSlot& slot = m_slots[slotIdx];

        // Culling rapido: solo chunk entro 1.5 km dalla camera possono proiettare ombre nelle cascade
        const glm::dvec3 relCenterD = planetRelToCam + slot.localCenter;
        const double maxReach = 1500.0 + slot.worldSize;
        if (glm::dot(relCenterD, relCenterD) > maxReach * maxReach) continue;

        const glm::vec3 relCenter = glm::vec3(relCenterD);
        const float radius = static_cast<float>(slot.worldSize) * kRadiusFactor;

        // Test sfera contro AABB ortografico della cascade in spazio luce
        const glm::vec3 centerLS = glm::vec3(lightView * glm::vec4(relCenter, 1.0f));
        if (centerLS.x + radius < cascadeMinLS.x || centerLS.x - radius > cascadeMaxLS.x ||
            centerLS.y + radius < cascadeMinLS.y || centerLS.y - radius > cascadeMaxLS.y ||
            centerLS.z + radius < cascadeMinLS.z || centerLS.z - radius > cascadeMaxLS.z) {
            continue;
        }

        DrawElementsIndirectCommand cmd{};
        cmd.count         = slot.indexAlloc.count;
        cmd.instanceCount = 1;
        cmd.firstIndex    = slot.indexAlloc.offset;
        cmd.baseVertex    = static_cast<int32_t>(slot.vertexAlloc.offset);
        cmd.baseInstance  = slotIdx;   // indice nello SSBO camera-invariante (non più compatto)

        m_drawCommands.push_back(cmd);
        instanceIdx++;
    }

    if (m_drawCommands.empty()) return;

    // Carica solo i draw command (l'SSBO camera-invariante è già stato caricato)
    glNamedBufferSubData(m_indirectBuffer, 0,
        m_drawCommands.size() * sizeof(DrawElementsIndirectCommand), m_drawCommands.data());

    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_indirectBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_chunkDataSSBO);

    glMultiDrawElementsIndirect(
        GL_TRIANGLES,
        GL_UNSIGNED_INT,
        nullptr,
        static_cast<GLsizei>(m_drawCommands.size()),
        sizeof(DrawElementsIndirectCommand)
    );

    glBindVertexArray(0);
}

uint64_t GiantBuffer::GetUsedBytes() const {
    return static_cast<uint64_t>(m_vertexAllocator.GetUsedElements()) * sizeof(PackedVertex) +
           static_cast<uint64_t>(m_indexAllocator.GetUsedElements())  * sizeof(uint32_t);
}

} // namespace Planets
