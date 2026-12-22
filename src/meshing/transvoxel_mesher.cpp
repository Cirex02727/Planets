#include "plpch.h"
#include "transvoxel_mesher.h"

#include <algorithm>
#include <unordered_map>

namespace Planets {

namespace TransvoxelTables {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-braces"
#include "Transvoxel.cpp"
#pragma GCC diagnostic pop
}

namespace {
    inline int GridIdx(int x, int y, int z) {
        return (z + GRID_PAD_NEG) * GRID_DIM * GRID_DIM +
               (y + GRID_PAD_NEG) * GRID_DIM +
               (x + GRID_PAD_NEG);
    }

    // Le celle di transizione attuali campionano a 0.5 voxel sulla faccia e non hanno lo "shrink" delle
    // regular cell adiacenti (Lengyel): producono pareti piatte sulla faccia del chunk, cioe' i "quadrati"
    // visibili. Finche' non vengono riscritte, la chiusura tra LOD e' affidata a campo coerente + gonne.
    constexpr bool kEnableTransitionCells = kTransitionCellsEnabled;

    // Gradiente (normale uscente) in un punto della griglia: differenze centrali sui nodi, interpolate
    // trilinearmente nella cella. Continuo dentro il chunk e IDENTICO sui due lati di una faccia tra chunk
    // dello stesso LOD (stessi campioni grazie al padding) -> nessuna cucitura di luce o di colore.
    inline glm::vec3 NodeGradient(const std::array<float, GRID_VOLUME>& g, int x, int y, int z) {
        return glm::vec3(g[GridIdx(x + 1, y, z)] - g[GridIdx(x - 1, y, z)],
                         g[GridIdx(x, y + 1, z)] - g[GridIdx(x, y - 1, z)],
                         g[GridIdx(x, y, z + 1)] - g[GridIdx(x, y, z - 1)]);
    }

    glm::vec3 TrilinearGridNormal(const std::array<float, GRID_VOLUME>& g, const glm::dvec3& p) {
        const int x0 = glm::clamp(static_cast<int>(std::floor(p.x)), 0, CHUNK_SIZE - 1);
        const int y0 = glm::clamp(static_cast<int>(std::floor(p.y)), 0, CHUNK_SIZE - 1);
        const int z0 = glm::clamp(static_cast<int>(std::floor(p.z)), 0, CHUNK_SIZE - 1);
        const float fx = glm::clamp(static_cast<float>(p.x - x0), 0.0f, 1.0f);
        const float fy = glm::clamp(static_cast<float>(p.y - y0), 0.0f, 1.0f);
        const float fz = glm::clamp(static_cast<float>(p.z - z0), 0.0f, 1.0f);

        const glm::vec3 c000 = NodeGradient(g, x0,     y0,     z0);
        const glm::vec3 c100 = NodeGradient(g, x0 + 1, y0,     z0);
        const glm::vec3 c010 = NodeGradient(g, x0,     y0 + 1, z0);
        const glm::vec3 c110 = NodeGradient(g, x0 + 1, y0 + 1, z0);
        const glm::vec3 c001 = NodeGradient(g, x0,     y0,     z0 + 1);
        const glm::vec3 c101 = NodeGradient(g, x0 + 1, y0,     z0 + 1);
        const glm::vec3 c011 = NodeGradient(g, x0,     y0 + 1, z0 + 1);
        const glm::vec3 c111 = NodeGradient(g, x0 + 1, y0 + 1, z0 + 1);

        const glm::vec3 c00 = glm::mix(c000, c100, fx);
        const glm::vec3 c10 = glm::mix(c010, c110, fx);
        const glm::vec3 c01 = glm::mix(c001, c101, fx);
        const glm::vec3 c11 = glm::mix(c011, c111, fx);
        return -glm::mix(glm::mix(c00, c10, fy), glm::mix(c01, c11, fy), fz);
    }

    constexpr int kCornerOffsets[8][3] = {
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
        {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
    };

    constexpr int kTransitionSampleUV[9][2] = {
        {0, 0}, {1, 0}, {2, 0},
        {0, 1}, {1, 1}, {2, 1},
        {0, 2}, {1, 2}, {2, 2}
    };
}

TransvoxelMesher::TransvoxelMesher(const DensityField& densityField)
    : m_density(densityField) {}

PackedVertex TransvoxelMesher::MakePackedVertex(const OctreeLeaf& leaf,
                                                const glm::dvec3& normPos,
                                                const glm::vec3& normal) const {
    glm::dvec3 clamped = glm::clamp(normPos, glm::dvec3(0.0), glm::dvec3(1.0));

    glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);
    glm::dvec3 worldLocalPos = minCorner + clamped * leaf.worldSize;

    PackedVertex v{};
    v.pos[0] = static_cast<uint16_t>(clamped.x * 65535.0 + 0.5);
    v.pos[1] = static_cast<uint16_t>(clamped.y * 65535.0 + 0.5);
    v.pos[2] = static_cast<uint16_t>(clamped.z * 65535.0 + 0.5);

    glm::vec3 n = glm::normalize(normal);
    v.normal[0] = static_cast<int16_t>(glm::clamp(n.x, -1.0f, 1.0f) * 32767.0f);
    v.normal[1] = static_cast<int16_t>(glm::clamp(n.y, -1.0f, 1.0f) * 32767.0f);
    v.normal[2] = static_cast<int16_t>(glm::clamp(n.z, -1.0f, 1.0f) * 32767.0f);

    v.color = m_density.EvaluateMaterialColor(worldLocalPos, n);
    return v;
}

void TransvoxelMesher::BuildChunkMesh(const OctreeLeaf& leaf, ChunkMeshData& outMesh) const {
    outMesh.Clear();

    std::array<float, GRID_VOLUME> grid{};
    ChunkClassify cls = m_density.SampleChunkGrid(leaf, grid);
    if (cls != ChunkClassify::Surface) {
        return;
    }

    outMesh.vertices.reserve(2048);
    outMesh.indices.reserve(4096);

    ExtractRegularCells(leaf, grid, outMesh);

    if (kEnableTransitionCells && leaf.transitionMask != TRANS_NONE) {
        ExtractTransitionFaces(leaf, grid, outMesh);
    }

    // Normali: solo gradiente SDF interpolato (vedi TrilinearGridNormal). Il vecchio mix con la normale
    // piatta del triangolo dipendeva dai triangoli del singolo chunk e lasciava i bordi quadrati visibili.

    AddSkirts(leaf, outMesh);
}

void TransvoxelMesher::AddSkirts(const OctreeLeaf& leaf, ChunkMeshData& mesh) const {
    const size_t triCount = mesh.indices.size() / 3;
    if (triCount == 0) return;
    if (leaf.worldSize > 1.0e6) return; // chunk lontani/enormi: le gonne creerebbero pareti giganti

    // 1. Spigoli usati da un solo triangolo = bordo aperto della mesh
    std::vector<uint64_t> edges;
    edges.reserve(triCount * 3);
    auto edgeKey = [](uint32_t a, uint32_t b) -> uint64_t {
        return (a < b) ? ((static_cast<uint64_t>(a) << 32) | b) : ((static_cast<uint64_t>(b) << 32) | a);
    };
    for (size_t i = 0; i < triCount; ++i) {
        uint32_t a = mesh.indices[i * 3 + 0];
        uint32_t b = mesh.indices[i * 3 + 1];
        uint32_t c = mesh.indices[i * 3 + 2];
        if (a == b || b == c || a == c) continue;
        edges.push_back(edgeKey(a, b));
        edges.push_back(edgeKey(b, c));
        edges.push_back(edgeKey(c, a));
    }
    std::sort(edges.begin(), edges.end());

    constexpr uint16_t kLo = 64;
    constexpr uint16_t kHi = 65535 - 64;
    auto onSharedFace = [&](const PackedVertex& p, const PackedVertex& q) {
        for (int ax = 0; ax < 3; ++ax) {
            if ((p.pos[ax] <= kLo && q.pos[ax] <= kLo) || (p.pos[ax] >= kHi && q.pos[ax] >= kHi)) return true;
        }
        return false;
    };

    // Profondita' = 3 voxel del LOD corrente (in coordinate normalizzate e' costante: 3/16)
    constexpr double kSkirtDepth = 1.5 / static_cast<double>(CHUNK_SIZE);
    const glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);

    std::unordered_map<uint32_t, uint32_t> skirtOf;
    auto skirtVertex = [&](uint32_t src) -> uint32_t {
        auto it = skirtOf.find(src);
        if (it != skirtOf.end()) return it->second;

        PackedVertex v = mesh.vertices[src]; // copia: push_back puo' invalidare i riferimenti
        glm::dvec3 np(v.pos[0] / 65535.0, v.pos[1] / 65535.0, v.pos[2] / 65535.0);
        glm::dvec3 wl = minCorner + np * leaf.worldSize;
        double len = glm::length(wl);
        glm::dvec3 radial = (len > 1e-9) ? wl / len : glm::dvec3(0.0, 1.0, 0.0);
        glm::dvec3 n(v.normal[0] / 32767.0, v.normal[1] / 32767.0, v.normal[2] / 32767.0);

        // Verso l'interno del terreno: -(radiale + normale)
        glm::dvec3 dir = -(radial + n);
        double dl = glm::length(dir);
        dir = (dl > 1e-6) ? dir / dl : -radial;

        glm::dvec3 q = glm::clamp(np + dir * kSkirtDepth, glm::dvec3(0.0), glm::dvec3(1.0));
        v.pos[0] = static_cast<uint16_t>(q.x * 65535.0 + 0.5);
        v.pos[1] = static_cast<uint16_t>(q.y * 65535.0 + 0.5);
        v.pos[2] = static_cast<uint16_t>(q.z * 65535.0 + 0.5);

        uint32_t idx = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(v);
        skirtOf.emplace(src, idx);
        return idx;
    };

    // 2. Per ogni spigolo aperto che giace su una faccia del chunk: quad a doppia faccia
    for (size_t i = 0; i < edges.size(); ) {
        size_t j = i + 1;
        while (j < edges.size() && edges[j] == edges[i]) ++j;

        if (j - i == 1) {
            uint32_t a = static_cast<uint32_t>(edges[i] >> 32);
            uint32_t b = static_cast<uint32_t>(edges[i] & 0xFFFFFFFFu);
            if (onSharedFace(mesh.vertices[a], mesh.vertices[b])) {
                uint32_t sa = skirtVertex(a);
                uint32_t sb = skirtVertex(b);
                const uint32_t tris[12] = { a, b, sb,  a, sb, sa,   a, sb, b,  a, sa, sb };
                mesh.indices.insert(mesh.indices.end(), tris, tris + 12);
            }
        }
        i = j;
    }
}

void TransvoxelMesher::ExtractRegularCells(const OctreeLeaf& leaf,
                                           const std::array<float, GRID_VOLUME>& grid,
                                           ChunkMeshData& outMesh) const {
    using namespace TransvoxelTables;

    const double invSize = 1.0 / static_cast<double>(CHUNK_SIZE);
    const double voxelStep = leaf.worldSize * invSize;
    const glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);

    static thread_local uint32_t vertexCache[2][CHUNK_SIZE + 1][CHUNK_SIZE + 1][4];
    std::memset(vertexCache, 0xFF, sizeof(vertexCache));

    for (int z = 0; z < CHUNK_SIZE; ++z) {
        int curZ = z & 1;
        int prevZ = (z - 1) & 1;

        for (int y = 0; y < CHUNK_SIZE; ++y) {
            for (int x = 0; x < CHUNK_SIZE; ++x) {
                float d[8];
                uint8_t caseCode = 0;

                for (int c = 0; c < 8; ++c) {
                    int cx = x + kCornerOffsets[c][0];
                    int cy = y + kCornerOffsets[c][1];
                    int cz = z + kCornerOffsets[c][2];
                    d[c] = grid[GridIdx(cx, cy, cz)];
                    if (d[c] < 0.0f) {
                        caseCode |= (1 << c);
                    }
                }

                if (caseCode == 0 || caseCode == 255) continue;

                uint8_t cellClass = regularCellClass[caseCode];
                const RegularCellData& cellData = regularCellData[cellClass];
                const uint16_t* vertData = regularVertexData[caseCode];

                uint32_t localVertIndices[12];
                long vertCount = cellData.GetVertexCount();

                for (long v = 0; v < vertCount; ++v) {
                    uint16_t edgeCode = vertData[v];
                    uint8_t v0 = (edgeCode >> 4) & 0x0F;
                    uint8_t v1 = edgeCode & 0x0F;

                    uint8_t dirMask = (edgeCode >> 8) & 0x0F;
                    uint8_t cacheSlot = (edgeCode >> 12) & 0x0F;

                    int cacheX = x - ((dirMask & 1) ? 1 : 0);
                    int cacheY = y - ((dirMask & 2) ? 1 : 0);
                    bool usePrevZ = (dirMask & 4) != 0;

                    if (cacheX >= 0 && cacheY >= 0 && (!usePrevZ || z > 0) && cacheSlot < 4) {
                        uint32_t cached = vertexCache[usePrevZ ? prevZ : curZ][cacheY][cacheX][cacheSlot];
                        if (cached != UINT32_MAX) {
                            localVertIndices[v] = cached;
                            continue;
                        }
                    }

                    float t = d[v0] / (d[v0] - d[v1]);
                    t = glm::clamp(t, 0.0f, 1.0f);

                    glm::dvec3 p0(x + kCornerOffsets[v0][0], y + kCornerOffsets[v0][1], z + kCornerOffsets[v0][2]);
                    glm::dvec3 p1(x + kCornerOffsets[v1][0], y + kCornerOffsets[v1][1], z + kCornerOffsets[v1][2]);
                    glm::dvec3 gridPos = glm::mix(p0, p1, static_cast<double>(t));
                    glm::dvec3 normPos = gridPos * invSize;

                    glm::dvec3 worldLocal = minCorner + gridPos * voxelStep;

                    glm::vec3 gradN = TrilinearGridNormal(grid, gridPos);
                    if (glm::dot(gradN, gradN) < 1e-10f) {
                        gradN = glm::vec3(glm::normalize(worldLocal));
                    }

                    uint32_t newVertIdx = static_cast<uint32_t>(outMesh.vertices.size());
                    outMesh.vertices.push_back(MakePackedVertex(leaf, normPos, gradN));
                    localVertIndices[v] = newVertIdx;

                    if (dirMask == 8 && cacheSlot < 4) {
                        vertexCache[curZ][y][x][cacheSlot] = newVertIdx;
                    }
                }

                long triCount = cellData.GetTriangleCount();
                for (long t = 0; t < triCount; ++t) {
                    uint32_t i0 = localVertIndices[cellData.vertexIndex[t * 3 + 0]];
                    uint32_t i1 = localVertIndices[cellData.vertexIndex[t * 3 + 2]];
                    uint32_t i2 = localVertIndices[cellData.vertexIndex[t * 3 + 1]];

                    outMesh.indices.push_back(i0);
                    outMesh.indices.push_back(i1);
                    outMesh.indices.push_back(i2);
                }
            }
        }
    }
}

void TransvoxelMesher::ExtractTransitionFaces(const OctreeLeaf& leaf,
        const std::array<float, GRID_VOLUME>& /*grid*/,
        ChunkMeshData& outMesh) const {
	using namespace TransvoxelTables;

	struct FaceBasis {
		TransitionMask bit;
		glm::dvec3 origin;
		glm::dvec3 axisU;
		glm::dvec3 axisV;
		glm::dvec3 axisN;
	};

	const double S = static_cast<double>(CHUNK_SIZE);
	const FaceBasis faces[6] = {
		{ TRANS_NEG_X, {0, 0, 0}, {0, 0, 1}, {0, 1, 0}, {-1, 0, 0} },
		{ TRANS_POS_X, {S, 0, 0}, {0, 0, 1}, {0, 1, 0}, { 1, 0, 0} },
		{ TRANS_NEG_Y, {0, 0, 0}, {1, 0, 0}, {0, 0, 1}, { 0,-1, 0} },
		{ TRANS_POS_Y, {0, S, 0}, {1, 0, 0}, {0, 0, 1}, { 0, 1, 0} },
		{ TRANS_NEG_Z, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, { 0, 0,-1} },
		{ TRANS_POS_Z, {0, 0, S}, {1, 0, 0}, {0, 1, 0}, { 0, 0, 1} }
	};
	const double invSize = 1.0 / S;
	const double voxelStep = leaf.worldSize * invSize;
	const glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);
	for (const auto& f : faces) {
		if ((leaf.transitionMask & f.bit) == 0) continue;
		for (int v = 0; v < CHUNK_SIZE; ++v) {
			for (int u = 0; u < CHUNK_SIZE; ++u) {
				float d[9];
				glm::dvec3 sampleGridPos[9];
				uint16_t caseCode = 0;
				for (int s = 0; s < 9; ++s) {
					double su = static_cast<double>(u) + kTransitionSampleUV[s][0] * 0.5;
                    double sv = static_cast<double>(v) + kTransitionSampleUV[s][1] * 0.5;
					sampleGridPos[s] = f.origin + f.axisU * su + f.axisV * sv;
					glm::dvec3 worldLocal = minCorner + sampleGridPos[s] * voxelStep;
					d[s] = static_cast<float>(m_density.Evaluate(worldLocal, leaf.key.lod));
					if (d[s] < 0.0f) {
						caseCode |= (1 << s);
					}
				}
				if (caseCode == 0 || caseCode == 511) continue;
				uint8_t rawClass = transitionCellClass[caseCode];
				uint8_t cellClass = rawClass & 0x7F;
				const TransitionCellData& cellData = transitionCellData[cellClass];
				const uint16_t* vertData = transitionVertexData[caseCode];
				uint32_t localVertIndices[12];
				long vertCount = cellData.GetVertexCount();
				for (long i = 0; i < vertCount; ++i) {
					uint16_t edgeCode = vertData[i];
					uint8_t pIdx0 = (edgeCode >> 4) & 0x0F;
					uint8_t pIdx1 = edgeCode & 0x0F;
					auto getSamplePos = [&](uint8_t idx) -> glm::dvec3 {
						if (idx < 9) return sampleGridPos[idx];
						constexpr uint8_t coarseMap[4] = { 0, 2, 6, 8 };
						return sampleGridPos[coarseMap[idx - 9]];
					};
					auto getSampleDensity = [&](uint8_t idx) -> float {
						if (idx < 9) return d[idx];
						constexpr uint8_t coarseMap[4] = { 0, 2, 6, 8 };
						return d[coarseMap[idx - 9]];
					};
					float d0 = getSampleDensity(pIdx0);
					float d1 = getSampleDensity(pIdx1);
					float t = (std::abs(d0 - d1) > 1e-6f) ? glm::clamp(d0 / (d0 - d1), 0.0f, 1.0f) : 0.5f;
					glm::dvec3 gPos = glm::mix(getSamplePos(pIdx0), getSamplePos(pIdx1), static_cast<double>(t));
					glm::dvec3 worldLocal = minCorner + gPos * voxelStep;
					glm::vec3 gradN = m_density.ComputeGradientNormal(worldLocal, voxelStep, leaf.key.lod);
					uint32_t newIdx = static_cast<uint32_t>(outMesh.vertices.size());
					outMesh.vertices.push_back(MakePackedVertex(leaf, gPos * invSize, gradN));
					localVertIndices[i] = newIdx;
				}
				long triCount = cellData.GetTriangleCount();
				for (long t = 0; t < triCount; ++t) {
					uint32_t i0 = localVertIndices[cellData.vertexIndex[t * 3 + 0]];
					uint32_t i1 = localVertIndices[cellData.vertexIndex[t * 3 + 1]];
					uint32_t i2 = localVertIndices[cellData.vertexIndex[t * 3 + 2]];
					// Auto-verifica geometrica del winding CCW rispetto alla normale SDF uscente
					glm::vec3 p0(outMesh.vertices[i0].pos[0], outMesh.vertices[i0].pos[1], outMesh.vertices[i0].pos[2]);
					glm::vec3 p1(outMesh.vertices[i1].pos[0], outMesh.vertices[i1].pos[1], outMesh.vertices[i1].pos[2]);
					glm::vec3 p2(outMesh.vertices[i2].pos[0], outMesh.vertices[i2].pos[1], outMesh.vertices[i2].pos[2]);
					glm::vec3 avgN(
					    outMesh.vertices[i0].normal[0] + outMesh.vertices[i1].normal[0] + outMesh.vertices[i2].normal[0],
					    outMesh.vertices[i0].normal[1] + outMesh.vertices[i1].normal[1] + outMesh.vertices[i2].normal[1],
					    outMesh.vertices[i0].normal[2] + outMesh.vertices[i1].normal[2] + outMesh.vertices[i2].normal[2]
					);
					if (glm::dot(glm::cross(p1 - p0, p2 - p0), avgN) < 0.0f) {
						std::swap(i1, i2);
					}
					outMesh.indices.push_back(i0);
					outMesh.indices.push_back(i1);
					outMesh.indices.push_back(i2);
				}
			}
		}
	}
}

} // namespace Planets
