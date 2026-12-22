#pragma once

#include <cstdint>
#include <vector>

namespace Planets {

struct BufferAllocation {
    uint32_t offset = 0; // Offset in elementi (es. numero di vertici o indici)
    uint32_t count  = 0; // Numero di elementi allocati
    bool IsValid() const { return count > 0; }
};

class SubAllocator {
public:
    explicit SubAllocator(uint32_t totalCapacityElements);

    // Alloca 'elementCount' elementi contigui. Ritorna valid=false se VRAM piena.
    BufferAllocation Allocate(uint32_t elementCount);

    // Libera un'allocazione e fonde automaticamente i blocchi liberi adiacenti.
    void Free(BufferAllocation& alloc);

    void Reset();

    uint32_t GetTotalCapacity() const { return m_totalCapacity; }
    uint32_t GetUsedElements() const { return m_usedElements; }
    uint32_t GetFreeElements() const { return m_totalCapacity - m_usedElements; }
    size_t GetFreeBlockCount() const { return m_freeBlocks.size(); }

private:
    struct FreeBlock {
        uint32_t offset;
        uint32_t count;
    };

    uint32_t m_totalCapacity = 0;
    uint32_t m_usedElements  = 0;
    std::vector<FreeBlock> m_freeBlocks; // Mantenuto ordinato per offset crescente
};

} // namespace Planets
