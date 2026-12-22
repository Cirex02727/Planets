#include "plpch.h"
#include "sub_allocator.h"

namespace Planets {

SubAllocator::SubAllocator(uint32_t totalCapacityElements)
    : m_totalCapacity(totalCapacityElements) {
    Reset();
}

void SubAllocator::Reset() {
    m_usedElements = 0;
    m_freeBlocks.clear();
    if (m_totalCapacity > 0) {
        m_freeBlocks.push_back({ 0, m_totalCapacity });
    }
}

BufferAllocation SubAllocator::Allocate(uint32_t elementCount) {
    if (elementCount == 0) return { 0, 0 };

    // Best-fit search per minimizzare la frammentazione
    size_t bestIdx = m_freeBlocks.size();
    uint32_t bestSize = UINT32_MAX;

    for (size_t i = 0; i < m_freeBlocks.size(); ++i) {
        if (m_freeBlocks[i].count >= elementCount && m_freeBlocks[i].count < bestSize) {
            bestSize = m_freeBlocks[i].count;
            bestIdx = i;
            if (bestSize == elementCount) break; // Match perfetto
        }
    }

    if (bestIdx == m_freeBlocks.size()) {
        return { 0, 0 }; // Out of memory nel Giant Buffer
    }

    BufferAllocation result{ m_freeBlocks[bestIdx].offset, elementCount };

    if (m_freeBlocks[bestIdx].count == elementCount) {
        m_freeBlocks.erase(m_freeBlocks.begin() + bestIdx);
    } else {
        m_freeBlocks[bestIdx].offset += elementCount;
        m_freeBlocks[bestIdx].count  -= elementCount;
    }

    m_usedElements += elementCount;
    return result;
}

void SubAllocator::Free(BufferAllocation& alloc) {
    if (!alloc.IsValid()) return;

    m_usedElements -= alloc.count;
    FreeBlock newBlock{ alloc.offset, alloc.count };
    alloc = { 0, 0 };

    // Inserimento ordinato per offset
    auto it = std::lower_bound(m_freeBlocks.begin(), m_freeBlocks.end(), newBlock,
        [](const FreeBlock& a, const FreeBlock& b) { return a.offset < b.offset; });

    it = m_freeBlocks.insert(it, newBlock);

    // Coalescing con il blocco successivo se adiacente
    if (std::next(it) != m_freeBlocks.end()) {
        auto nextIt = std::next(it);
        if (it->offset + it->count == nextIt->offset) {
            it->count += nextIt->count;
            m_freeBlocks.erase(nextIt);
        }
    }

    // Coalescing con il blocco precedente se adiacente
    if (it != m_freeBlocks.begin()) {
        auto prevIt = std::prev(it);
        if (prevIt->offset + prevIt->count == it->offset) {
            prevIt->count += it->count;
            m_freeBlocks.erase(it);
        }
    }
}

} // namespace Planets
