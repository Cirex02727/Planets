#include "plpch.h"
#include "giant_buffer_validator.h"

#include "renderer/giant_buffer.h"

#include <chrono>

namespace Planets {

bool GiantBufferValidator::RunAllocatorUnitTests() {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[GIANT BUFFER TEST] Avvio Unit Test SubAllocator...");

    SubAllocator alloc(10000);
    std::vector<BufferAllocation> slots;

    // 1. Allochiamo 100 blocchi da 100 elementi (100% capacità)
    for (int i = 0; i < 100; ++i) {
        auto a = alloc.Allocate(100);
        if (!a.IsValid()) {
            PL_CORE_ERROR("[FAIL] Fallita allocazione #{} su buffer non pieno!", i);
            return false;
        }
        slots.push_back(a);
    }

    // 2. Deve fallire se pieno
    auto overflow = alloc.Allocate(1);
    if (overflow.IsValid()) {
        PL_CORE_ERROR("[FAIL] Allocazione riuscita oltre la capacità massima!");
        return false;
    }

    // 3. Liberiamo tutti gli indici pari (crea 50 buchi non adiacenti)
    for (size_t i = 0; i < slots.size(); i += 2) {
        alloc.Free(slots[i]);
    }
    if (alloc.GetFreeBlockCount() != 50) {
        PL_CORE_ERROR("[FAIL] Attesi 50 blocchi liberi, trovati {}", alloc.GetFreeBlockCount());
        return false;
    }

    // 4. Liberiamo tutti gli indici dispari -> il coalescing deve fondere tutto in 1 singolo blocco!
    for (size_t i = 1; i < slots.size(); i += 2) {
        alloc.Free(slots[i]);
    }
    if (alloc.GetFreeBlockCount() != 1 || alloc.GetUsedElements() != 0) {
        PL_CORE_ERROR("[FAIL] Coalescing fallito! Blocchi liberi: {}, Usati: {}",
            alloc.GetFreeBlockCount(), alloc.GetUsedElements());
        return false;
    }

    PL_CORE_INFO("[PASS] SubAllocator coalescing e limiti verificati al 100%!");
    PL_CORE_INFO("==========================================================\n");
    return true;
}

bool GiantBufferValidator::RunPlanetStressTest(PlanetOctree& octree, const glm::dvec3& cameraPos) {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[GIANT BUFFER GPU TEST] Stress test con Octree 100.000 km...");

    std::array<glm::vec4, 6> dummyPlanes{};
    octree.Update(cameraPos, dummyPlanes, false);
    
    const auto& leaves = octree.GetActiveLeaves();

    // Cubo di prova (24 vertici, 36 indici) per simulare una mesh chunk
    std::vector<PackedVertex> dummyVerts(24);
    std::vector<uint32_t> dummyIndices(36, 0);

    // Budget da 256 MB per questo pianeta
    GiantBuffer giantBuffer(256ULL * 1024 * 1024);

    auto t0 = std::chrono::high_resolution_clock::now();
    for (const auto& [key, leaf] : leaves) {
        if (!giantBuffer.UploadChunk(leaf, dummyVerts, dummyIndices)) {
            PL_CORE_ERROR("[FAIL] UploadChunk fallito durante stress test!");
            return false;
        }
    }
    auto t1 = std::chrono::high_resolution_clock::now();
    double uploadMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    PL_CORE_INFO("Caricati {} chunk nel GiantBuffer in {:.3f} ms", giantBuffer.GetActiveChunkCount(), uploadMs);
    PL_CORE_INFO("VRAM Usata: {:.2f} MB / {:.2f} MB",
        giantBuffer.GetUsedBytes() / (1024.0 * 1024.0),
        giantBuffer.GetTotalBytes() / (1024.0 * 1024.0));

    // Test rimozione completa
    for (const auto& [key, _] : leaves) {
        giantBuffer.RemoveChunk(key);
    }

    if (giantBuffer.GetUsedBytes() != 0 || giantBuffer.GetActiveChunkCount() != 0) {
        PL_CORE_ERROR("[FAIL] Memory leak rilevato dopo RemoveChunk!");
        return false;
    }

    PL_CORE_INFO("[PASS] Upload/Remove su memoria persistente OpenGL 4.5 completati senza leak!");
    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
