#include "plpch.h"
#include "voxel_edit_store.h"

#include <cmath>

namespace Planets {

namespace {
    inline int64_t FloorDiv16(int64_t v) {
        return (v >= 0) ? (v >> 4) : ((v - 15) >> 4);
    }

    inline int Mod16(int64_t v) {
        return static_cast<int>(v & 15);
    }

    inline int LocalVoxelIdx(int lx, int ly, int lz) {
        return (lz * CHUNK_SIZE + ly) * CHUNK_SIZE + lx;
    }
}

VoxelEditStore::VoxelEditStore(double baseVoxelSize)
    : m_voxelSize(baseVoxelSize),
      m_invVoxelSize(1.0 / baseVoxelSize) {}

void VoxelEditStore::ApplySphereBrush(const glm::dvec3& brushLocalPos,
                                      double radiusMeters,
                                      float strengthDelta,
                                      glm::dvec3& outDirtyMin,
                                      glm::dvec3& outDirtyMax) {
    // Margine di +2 voxel per garantire che anche il padding (-1..+17) dei chunk vicini venga aggiornato!
    double padMeters = radiusMeters + m_voxelSize * 2.5;
    outDirtyMin = brushLocalPos - glm::dvec3(padMeters);
    outDirtyMax = brushLocalPos + glm::dvec3(padMeters);

    int64_t minVx = static_cast<int64_t>(std::floor((brushLocalPos.x - radiusMeters) * m_invVoxelSize));
    int64_t minVy = static_cast<int64_t>(std::floor((brushLocalPos.y - radiusMeters) * m_invVoxelSize));
    int64_t minVz = static_cast<int64_t>(std::floor((brushLocalPos.z - radiusMeters) * m_invVoxelSize));

    int64_t maxVx = static_cast<int64_t>(std::ceil((brushLocalPos.x + radiusMeters) * m_invVoxelSize));
    int64_t maxVy = static_cast<int64_t>(std::ceil((brushLocalPos.y + radiusMeters) * m_invVoxelSize));
    int64_t maxVz = static_cast<int64_t>(std::ceil((brushLocalPos.z + radiusMeters) * m_invVoxelSize));

    double radiusSq = radiusMeters * radiusMeters;

    // Lock esclusivo in scrittura (dura pochi microsecondi)
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_hasEdits.store(true, std::memory_order_release);

    for (int64_t vz = minVz; vz <= maxVz; ++vz) {
        double wz = static_cast<double>(vz) * m_voxelSize;
        double dz = wz - brushLocalPos.z;
        double dzSq = dz * dz;
        if (dzSq > radiusSq) continue;

        int64_t bz = FloorDiv16(vz);
        int lz = Mod16(vz);

        for (int64_t vy = minVy; vy <= maxVy; ++vy) {
            double wy = static_cast<double>(vy) * m_voxelSize;
            double dy = wy - brushLocalPos.y;
            double dyzSq = dzSq + dy * dy;
            if (dyzSq > radiusSq) continue;

            int64_t by = FloorDiv16(vy);
            int ly = Mod16(vy);

            for (int64_t vx = minVx; vx <= maxVx; ++vx) {
                double wx = static_cast<double>(vx) * m_voxelSize;
                double dx = wx - brushLocalPos.x;
                double distSq = dyzSq + dx * dx;
                if (distSq > radiusSq) continue;

                // Falloff morbido dal centro del pennello verso il bordo (smoothstep)
                double t = 1.0 - std::sqrt(distSq) / radiusMeters;
                float falloff = static_cast<float>(t * t * (3.0 - 2.0 * t));

                int64_t bx = FloorDiv16(vx);
                int lx = Mod16(vx);

                EditBlock& block = m_blocks[EditBlockKey{ bx, by, bz }];
                int idx = LocalVoxelIdx(lx, ly, lz);
                block.deltas[idx] = glm::clamp(block.deltas[idx] + strengthDelta * falloff, -kMaxEditDelta, kMaxEditDelta);
            }
        }
    }
}

float VoxelEditStore::GetVoxelDeltaUnsafe(int64_t vx, int64_t vy, int64_t vz) const {
    EditBlockKey bKey{ FloorDiv16(vx), FloorDiv16(vy), FloorDiv16(vz) };
    auto it = m_blocks.find(bKey);
    if (it == m_blocks.end()) return 0.0f;

    return it->second.deltas[LocalVoxelIdx(Mod16(vx), Mod16(vy), Mod16(vz))];
}

float VoxelEditStore::SampleDeltaTrilinear(const glm::dvec3& localPos) const {
    // Percorso veloce senza lock: la maggior parte delle campionature (mesher, fisica, props) avviene dove non ci sono edit
    if (!m_hasEdits.load(std::memory_order_acquire)) return 0.0f;
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    if (m_blocks.empty()) return 0.0f;

    double gx = localPos.x * m_invVoxelSize;
    double gy = localPos.y * m_invVoxelSize;
    double gz = localPos.z * m_invVoxelSize;

    int64_t x0 = static_cast<int64_t>(std::floor(gx));
    int64_t y0 = static_cast<int64_t>(std::floor(gy));
    int64_t z0 = static_cast<int64_t>(std::floor(gz));

    // Controllo rapido: se nessuno dei due blocchi lungo ciascun asse esiste, usciamo subito!
    int64_t bx0 = FloorDiv16(x0), bx1 = FloorDiv16(x0 + 1);
    int64_t by0 = FloorDiv16(y0), by1 = FloorDiv16(y0 + 1);
    int64_t bz0 = FloorDiv16(z0), bz1 = FloorDiv16(z0 + 1);

    if (bx0 == bx1 && by0 == by1 && bz0 == bz1) {
        auto it = m_blocks.find(EditBlockKey{ bx0, by0, bz0 });
        if (it == m_blocks.end()) return 0.0f;
    }

    float fx = static_cast<float>(gx - static_cast<double>(x0));
    float fy = static_cast<float>(gy - static_cast<double>(y0));
    float fz = static_cast<float>(gz - static_cast<double>(z0));

    float c000 = GetVoxelDeltaUnsafe(x0,     y0,     z0);
    float c100 = GetVoxelDeltaUnsafe(x0 + 1, y0,     z0);
    float c010 = GetVoxelDeltaUnsafe(x0,     y0 + 1, z0);
    float c110 = GetVoxelDeltaUnsafe(x0 + 1, y0 + 1, z0);
    float c001 = GetVoxelDeltaUnsafe(x0,     y0,     z0 + 1);
    float c101 = GetVoxelDeltaUnsafe(x0 + 1, y0,     z0 + 1);
    float c011 = GetVoxelDeltaUnsafe(x0,     y0 + 1, z0 + 1);
    float c111 = GetVoxelDeltaUnsafe(x0 + 1, y0 + 1, z0 + 1);

    float c00 = c000 + (c100 - c000) * fx;
    float c10 = c010 + (c110 - c010) * fx;
    float c01 = c001 + (c101 - c001) * fx;
    float c11 = c011 + (c111 - c011) * fx;

    float c0 = c00 + (c10 - c00) * fy;
    float c1 = c01 + (c11 - c01) * fy;

    return c0 + (c1 - c0) * fz;
}

bool VoxelEditStore::HasEditsInBounds(const glm::dvec3& minCorner, const glm::dvec3& maxCorner) const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    if (m_blocks.empty()) return false;

    int64_t minBx = FloorDiv16(static_cast<int64_t>(std::floor(minCorner.x * m_invVoxelSize)));
    int64_t minBy = FloorDiv16(static_cast<int64_t>(std::floor(minCorner.y * m_invVoxelSize)));
    int64_t minBz = FloorDiv16(static_cast<int64_t>(std::floor(minCorner.z * m_invVoxelSize)));

    int64_t maxBx = FloorDiv16(static_cast<int64_t>(std::floor(maxCorner.x * m_invVoxelSize)));
    int64_t maxBy = FloorDiv16(static_cast<int64_t>(std::floor(maxCorner.y * m_invVoxelSize)));
    int64_t maxBz = FloorDiv16(static_cast<int64_t>(std::floor(maxCorner.z * m_invVoxelSize)));

    // Per box enormi (chunk grossolani) il triplo ciclo faceva miliardi di iterazioni TENENDO il
    // lock condiviso: il worker restava appeso e Terraform (lock esclusivo) bloccava il main thread.
    const long double volume = static_cast<long double>(maxBx - minBx + 1) *
                               static_cast<long double>(maxBy - minBy + 1) *
                               static_cast<long double>(maxBz - minBz + 1);
    if (volume > static_cast<long double>(m_blocks.size())) {
        for (const auto& kv : m_blocks) {
            const EditBlockKey& k = kv.first;
            if (k.bx >= minBx && k.bx <= maxBx && k.by >= minBy && k.by <= maxBy && k.bz >= minBz && k.bz <= maxBz) {
                return true;
            }
        }
        return false;
    }

    for (int64_t bz = minBz; bz <= maxBz; ++bz) {
        for (int64_t by = minBy; by <= maxBy; ++by) {
            for (int64_t bx = minBx; bx <= maxBx; ++bx) {
                if (m_blocks.find(EditBlockKey{ bx, by, bz }) != m_blocks.end()) {
                    return true;
                }
            }
        }
    }
    return false;
}

size_t VoxelEditStore::GetEditedBlockCount() const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_blocks.size();
}

void VoxelEditStore::Clear() {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_blocks.clear();
    m_hasEdits.store(false, std::memory_order_release);
}

std::vector<std::pair<EditBlockKey, EditBlock>> VoxelEditStore::ExportBlocks() const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    std::vector<std::pair<EditBlockKey, EditBlock>> out;
    out.reserve(m_blocks.size());
    for (const auto& kv : m_blocks) {
        out.push_back(kv);
    }
    return out;
}

void VoxelEditStore::ImportBlocks(const std::vector<std::pair<EditBlockKey, EditBlock>>& blocks) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_blocks.clear();
    m_blocks.reserve(blocks.size());
    for (const auto& [key, block] : blocks) {
        m_blocks[key] = block;
    }
    m_hasEdits.store(!m_blocks.empty(), std::memory_order_release);
}

} // namespace Planets
