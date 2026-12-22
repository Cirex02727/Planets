#include "plpch.h"
#include "density_field.h"

#include <random>
#include <numeric>
#include <cmath>
#include <algorithm>

namespace Planets {

namespace {
inline int64_t FastFloor64(double x) {
	int64_t xi = static_cast<int64_t>(x);
	return (x < static_cast<double>(xi)) ? (xi - 1) : xi;
}

inline double HashCell3D(int64_t ix, int64_t iy, int64_t iz, uint64_t seed) {
	uint64_t h = static_cast<uint64_t>(ix) * 73856093ULL ^
	             static_cast<uint64_t>(iy) * 19349663ULL ^
	             static_cast<uint64_t>(iz) * 83492791ULL ^
	             (seed * 0x9E3779B97F4A7C15ULL);
	h ^= (h >> 33);
	h *= 0xff51afd7ed558ccdULL;
	h ^= (h >> 33);
	return static_cast<double>((h >> 40) & 0xFFFFFF) / static_cast<double>(0x1000000);
}
}

namespace { constexpr double kEditBaseClamp = 96.0; }

DensityField::DensityField(const PlanetConfig& config, const VoxelEditStore* editStore)
	: m_config(config),
	  m_editStore(editStore) {
	std::array<uint8_t, 256> p;
	std::iota(p.begin(), p.end(), 0);
	std::mt19937 rng(static_cast<uint32_t>(m_config.seed));
	std::shuffle(p.begin(), p.end(), rng);

	for (int i = 0; i < 256; ++i) {
		m_perm[i] = m_perm[i + 256] = p[i];
	}
}

double DensityField::Simplex3D(double xin, double yin, double zin) const {
	static constexpr double F3 = 1.0 / 3.0;
	static constexpr double G3 = 1.0 / 6.0;

	static constexpr int grad3[12][3] = {
		{1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},
		{1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},
		{0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1}
	};

	double s = (xin + yin + zin) * F3;
	int64_t i = FastFloor64(xin + s);
	int64_t j = FastFloor64(yin + s);
	int64_t k = FastFloor64(zin + s);

	double t = static_cast<double>(i + j + k) * G3;
	double x0 = xin - (static_cast<double>(i) - t);
	double y0 = yin - (static_cast<double>(j) - t);
	double z0 = zin - (static_cast<double>(k) - t);

	int i1, j1, k1, i2, j2, k2;
	if (x0 >= y0) {
		if (y0 >= z0)      {
			i1=1;
			j1=0;
			k1=0;
			i2=1;
			j2=1;
			k2=0;
		}
		else if (x0 >= z0) {
			i1=1;
			j1=0;
			k1=0;
			i2=1;
			j2=0;
			k2=1;
		}
		else               {
			i1=0;
			j1=0;
			k1=1;
			i2=1;
			j2=0;
			k2=1;
		}
	} else {
		if (y0 < z0)       {
			i1=0;
			j1=0;
			k1=1;
			i2=0;
			j2=1;
			k2=1;
		}
		else if (x0 < z0)  {
			i1=0;
			j1=1;
			k1=0;
			i2=0;
			j2=1;
			k2=1;
		}
		else               {
			i1=0;
			j1=1;
			k1=0;
			i2=1;
			j2=1;
			k2=0;
		}
	}

	double x1 = x0 - i1 + G3,        y1 = y0 - j1 + G3,        z1 = z0 - k1 + G3;
	double x2 = x0 - i2 + 2.0 * G3,  y2 = y0 - j2 + 2.0 * G3,  z2 = z0 - k2 + 2.0 * G3;
	double x3 = x0 - 1.0 + 3.0 * G3, y3 = y0 - 1.0 + 3.0 * G3, z3 = z0 - 1.0 + 3.0 * G3;

	int ii = static_cast<int>(i & 255);
	int jj = static_cast<int>(j & 255);
	int kk = static_cast<int>(k & 255);

	auto contrib = [&](double x, double y, double z, int gi) -> double {
		double t0 = 0.6 - x * x - y * y - z * z;
		if (t0 <= 0.0) return 0.0;
		t0 *= t0;
		return t0 * t0 * (grad3[gi][0] * x + grad3[gi][1] * y + grad3[gi][2] * z);
	};

	int p_k  = m_perm[kk];
	int p_k1 = m_perm[kk + k1];
	int p_k2 = m_perm[kk + k2];
	int p_k3 = m_perm[kk + 1];

	int gi0 = m_perm[ii      + m_perm[jj      + p_k ]] % 12;
	int gi1 = m_perm[ii + i1 + m_perm[jj + j1 + p_k1]] % 12;
	int gi2 = m_perm[ii + i2 + m_perm[jj + j2 + p_k2]] % 12;
	int gi3 = m_perm[ii + 1  + m_perm[jj + 1  + p_k3]] % 12;

	return 32.0 * (contrib(x0, y0, z0, gi0) +
	               contrib(x1, y1, z1, gi1) +
	               contrib(x2, y2, z2, gi2) +
	               contrib(x3, y3, z3, gi3));
}

double DensityField::FBM3D(const glm::dvec3& p, int maxActiveOctaves) const {
	double sum  = 0.0;
	double amp  = 1.0;
	double freq = m_config.baseFrequency;
	double norm = 0.0;

	int octaves = std::clamp(maxActiveOctaves, 1, m_config.octaves);
	for (int i = 0; i < m_config.octaves; ++i) {
		if (i < octaves) {
			sum += amp * Simplex3D(p.x * freq, p.y * freq, p.z * freq);
		}
		norm += amp;
		amp  *= m_config.persistence;
		freq *= m_config.lacunarity;
	}
	return (norm > 0.0) ? (sum / norm) : 0.0;
}

int DensityField::ActiveOctaves(int lod) const {
	const double voxel = m_config.baseVoxelSize * std::ldexp(1.0, lod);
	int n = 1;
	double freq = m_config.baseFrequency;
	for (int i = 1; i < m_config.octaves; ++i) {
		freq *= m_config.lacunarity;
		if (1.0 / freq >= voxel * 4.0) n = i + 1;
		else break;
	}
	return n;
}

double DensityField::EvaluateCraterField(const glm::dvec3& localPos) const {
	if (!m_config.enableCraters || m_config.craterFrequency <= 0.0) return 0.0;

	glm::dvec3 sp = localPos * m_config.craterFrequency;
	int64_t cx = FastFloor64(sp.x);
	int64_t cy = FastFloor64(sp.y);
	int64_t cz = FastFloor64(sp.z);

	double totalOffset = 0.0;
	for (int dz = -1; dz <= 1; ++dz) {
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dx = -1; dx <= 1; ++dx) {
				int64_t nx = cx + dx;
				int64_t ny = cy + dy;
				int64_t nz = cz + dz;

				double spawnRoll = HashCell3D(nx, ny, nz, m_config.seed ^ 0x517CC1B727220A95ULL);
				if (spawnRoll > 0.35) continue;

				double jx = HashCell3D(nx, ny, nz, m_config.seed + 11);
				double jy = HashCell3D(nx, ny, nz, m_config.seed + 23);
				double jz = HashCell3D(nx, ny, nz, m_config.seed + 37);

				glm::dvec3 center(static_cast<double>(nx) + jx,
				                  static_cast<double>(ny) + jy,
				                  static_cast<double>(nz) + jz);

				double radius = 0.25 + 0.45 * HashCell3D(nx, ny, nz, m_config.seed + 53);
				double d = glm::distance(sp, center) / radius;

				if (d < 1.35) {
					if (d < 1.0) {
						double bowl = (d * d - 1.0) * m_config.craterDepth;
						double rim  = std::exp(-std::pow((d - 0.92) / 0.14, 2.0)) * m_config.craterRimHeight;
						totalOffset += bowl + rim;
					} else {
						double rim = std::exp(-std::pow((d - 0.92) / 0.14, 2.0)) * m_config.craterRimHeight;
						totalOffset += rim;
					}
				}
			}
		}
	}
	return totalOffset;
}

double DensityField::ComputeBlendedReliefScale(const glm::dvec3& localPos) const {
	if (m_config.biomes.empty()) return 1.0;

	double bf = m_config.biomeFrequency;
	float moisture = static_cast<float>(Simplex3D(localPos.x * bf, localPos.y * bf, localPos.z * bf));

	float totalWeight = 0.0f;
	float blendedRelief = 0.0f;

	for (const auto& b : m_config.biomes) {
		float moistMid  = 0.5f * (b.minMoisture + b.maxMoisture);
		float moistHalf = std::max(0.15f, 0.5f * (b.maxMoisture - b.minMoisture));
		float dMoist    = std::abs(moisture - moistMid) / moistHalf;

		float w = std::max(0.001f, std::exp(-dMoist * dMoist * 1.6f));
		blendedRelief += b.reliefScale * w;
		totalWeight   += w;
	}

	return (totalWeight > 0.0f) ? static_cast<double>(blendedRelief / totalWeight) : 1.0;
}

double DensityField::EvaluateBaseSurfaceOffset(const glm::dvec3& localPos, int lod) const {
	double reliefScale = ComputeBlendedReliefScale(localPos);
	double offset = FBM3D(localPos, ActiveOctaves(lod)) * m_config.maxNoiseAmp * reliefScale;
	if (m_config.enableCraters && lod <= 10) {
		offset += EvaluateCraterField(localPos);
	}
	return offset;
}

double DensityField::Evaluate(const glm::dvec3& localPos, int lod) const {
	const double dist = std::sqrt(localPos.x * localPos.x + localPos.y * localPos.y + localPos.z * localPos.z);

	double macroOffset = 0.0;
	if (m_config.macroShapeAmp > 0.0 && dist > 1e-6) {
		glm::dvec3 unitDir = localPos / dist;
		macroOffset = Simplex3D(unitDir.x * 1.6, unitDir.y * 1.6, unitDir.z * 1.6) * m_config.macroShapeAmp;
	}

	const double R        = m_config.planetRadius + macroOffset;
	const double extraAmp = m_config.maxNoiseAmp + (m_config.enableCraters ? (m_config.craterDepth + m_config.craterRimHeight) : 0.0);
	const double upper    = R + extraAmp;
	const double lower    = R - extraAmp;
	const double fade     = std::max(extraAmp, 1.0);

	const double editDelta = (m_editStore != nullptr && lod <= 1)
	                         ? static_cast<double>(m_editStore->SampleDeltaTrilinear(localPos))
	                         : 0.0;

	double w = 1.0;
	if (dist > upper) {
		double t = (dist - upper) / fade;
		w = (t >= 1.0) ? 0.0 : 1.0 - t * t * (3.0 - 2.0 * t);
	} else if (dist < lower) {
		double t = (lower - dist) / fade;
		w = (t >= 1.0) ? 0.0 : 1.0 - t * t * (3.0 - 2.0 * t);
	}

	double surfaceOffset = (w > 0.0) ? (EvaluateBaseSurfaceOffset(localPos, lod) * w) : 0.0;
	double density = (R + surfaceOffset) - dist;

	// Grotte 3D esclusivamente sotterranee: almeno 8m sotto la superficie locale se non ci sono crateri
	double localSurfaceR = R + surfaceOffset;
	double caveStartRadius = m_config.enableCraters ? (localSurfaceR + 2.0) : (localSurfaceR - 8.0);
	if (lod <= 6 && density > 0.0 && dist > (m_config.minCaveRadius + macroOffset) && dist < caveStartRadius) {
		double cf = m_config.caveFrequency;
		double caveVal = std::abs(Simplex3D(localPos.x * cf, localPos.y * cf, localPos.z * cf));
		if (caveVal > m_config.caveThreshold) {
			density -= (caveVal - m_config.caveThreshold) * 40.0;
		}
	}

	if (editDelta != 0.0) {
		// Scavo/costruzione ILLIMITATI: il campo base cresce linearmente con la profondita' (fino a migliaia di km),
		// mentre il delta degli edit e' limitato. Saturando il campo base vicino alla superficie, un delta di
		// qualche decina di metri basta a svuotare/riempire a qualsiasi profondita' o quota. La saturazione
		// avviene solo dove c'e' un edit e lontano dalla superficie (|d| > kEditBaseClamp), quindi la superficie
		// visibile e le normali non cambiano.
		density = std::clamp(density, -kEditBaseClamp, kEditBaseClamp);
	}

	return density + editDelta;
}

ChunkClassify DensityField::SampleChunkGrid(const OctreeLeaf& leaf, std::array<float, GRID_VOLUME>& outDensities) const {
	double voxelStep = leaf.worldSize / static_cast<double>(CHUNK_SIZE);
	glm::dvec3 minCorner = leaf.localCenter - glm::dvec3(leaf.worldSize * 0.5);
	double padMeters = 2.0 * voxelStep;
	bool hasEdits = (m_editStore != nullptr) && leaf.key.lod <= 1 && m_editStore->HasEditsInBounds(
	                    minCorner - glm::dvec3(padMeters),
	                    minCorner + glm::dvec3(leaf.worldSize + padMeters)
	                );
	if (!hasEdits) {
		double paddedHalfDiag = (leaf.worldSize * 0.5 + padMeters) * 1.7320508075688772;
		double centerDist = glm::length(leaf.localCenter);
		double totalAmp = m_config.maxNoiseAmp + m_config.macroShapeAmp +
		                  (m_config.enableCraters ? (m_config.craterDepth + m_config.craterRimHeight) : 0.0);
		double maxSurf = m_config.planetRadius + totalAmp;
		double minSurf = (leaf.key.lod <= 6)
		                 ? std::min(m_config.planetRadius - totalAmp, m_config.minCaveRadius - m_config.macroShapeAmp)
		                 : (m_config.planetRadius - totalAmp);
		if (centerDist - paddedHalfDiag > maxSurf) {
			return ChunkClassify::EmptyAir;
		}
		if (centerDist + paddedHalfDiag < minSurf) {
			return ChunkClassify::SolidRock;
		}
	}
	bool hasPositive = false;
	bool hasNegative = false;
	int idx = 0;
	for (int z = -GRID_PAD_NEG; z < CHUNK_SIZE + GRID_PAD_POS; ++z) {
		double wz = minCorner.z + static_cast<double>(z) * voxelStep;
		for (int y = -GRID_PAD_NEG; y < CHUNK_SIZE + GRID_PAD_POS; ++y) {
			double wy = minCorner.y + static_cast<double>(y) * voxelStep;
			for (int x = -GRID_PAD_NEG; x < CHUNK_SIZE + GRID_PAD_POS; ++x) {
				double wx = minCorner.x + static_cast<double>(x) * voxelStep;
				float d = static_cast<float>(Evaluate({ wx, wy, wz }, leaf.key.lod));
				outDensities[idx++] = d;
				if (d >= 0.0f) hasPositive = true;
				else           hasNegative = true;
			}
		}
	}
	if (hasPositive && hasNegative) return ChunkClassify::Surface;
	return hasPositive ? ChunkClassify::SolidRock : ChunkClassify::EmptyAir;
}
glm::vec3 DensityField::ComputeGradientNormal(const glm::dvec3& localPos, double stepSize, int lod) const {
	double h = stepSize * 0.5;
	double dx = Evaluate(localPos + glm::dvec3(h, 0, 0), lod) - Evaluate(localPos - glm::dvec3(h, 0, 0), lod);
	double dy = Evaluate(localPos + glm::dvec3(0, h, 0), lod) - Evaluate(localPos - glm::dvec3(0, h, 0), lod);
	double dz = Evaluate(localPos + glm::dvec3(0, 0, h), lod) - Evaluate(localPos - glm::dvec3(0, 0, h), lod);
	glm::dvec3 n(-dx, -dy, -dz);
	double len = glm::length(n);
	return (len > 1e-12) ? glm::vec3(n / len) : glm::vec3(0.0f, 1.0f, 0.0f);
}
BlendedBiomeSample DensityField::SampleBlendedBiome(const glm::dvec3& localPos, const glm::vec3& normal) const {
	BlendedBiomeSample result{};
	double dist = glm::length(localPos);
	double macroOffset = 0.0;
	if (m_config.macroShapeAmp > 0.0 && dist > 1e-6) {
		glm::dvec3 unitDir = localPos / dist;
		macroOffset = Simplex3D(unitDir.x * 1.6, unitDir.y * 1.6, unitDir.z * 1.6) * m_config.macroShapeAmp;
	}
	double naturalSurfaceR = m_config.planetRadius + macroOffset + EvaluateBaseSurfaceOffset(localPos, 0);
	double depthBelowSurface = naturalSurfaceR - dist;
	glm::vec3 upDir = (dist > 1e-6) ? glm::vec3(localPos / dist) : glm::vec3(0.0f, 1.0f, 0.0f);
	float slope = 1.0f - glm::clamp(glm::dot(normal, upDir), 0.0f, 1.0f);
	if (m_config.biomes.empty()) {
		result.dominantBiomeName = "Pietra Profonda";
		result.terrainColor      = m_config.deepStoneColor;
		result.allowedProps      = PropMask::Rock;
		result.propDensity       = 0.04f;
		return result;
	}
	float relAlt = static_cast<float>((dist - (m_config.planetRadius + macroOffset)) / std::max(1.0, m_config.maxNoiseAmp));
	double bf = m_config.biomeFrequency;
	float moisture = static_cast<float>(Simplex3D(localPos.x * bf, localPos.y * bf, localPos.z * bf));
	float totalWeight = 0.0f;
	glm::vec3 blendedCol(0.0f);
	glm::vec3 blendedTint(0.0f);
	float blendedDensity = 0.0f;
	float bestWeight = -1.0f;
	const BiomeConfig* dominantBiome = &m_config.biomes[0];
	for (const auto& b : m_config.biomes) {
		float altMid  = 0.5f * (b.minRelAlt + b.maxRelAlt);
		float altHalf = std::max(0.15f, 0.5f * (b.maxRelAlt - b.minRelAlt));
		float dAlt    = std::abs(relAlt - altMid) / altHalf;
		float moistMid  = 0.5f * (b.minMoisture + b.maxMoisture);
		float moistHalf = std::max(0.15f, 0.5f * (b.maxMoisture - b.minMoisture));
		float dMoist    = std::abs(moisture - moistMid) / moistHalf;
		float wAlt   = std::exp(-dAlt * dAlt * 1.4f);
		float wMoist = std::exp(-dMoist * dMoist * 1.6f);
		float w      = std::max(0.001f, wAlt * wMoist);
		float slopeBlend = glm::smoothstep(0.22f, 0.48f, slope);
		glm::vec3 bCol = glm::mix(b.primaryColor, b.secondaryColor, slopeBlend);
		blendedCol     += bCol * w;
		blendedTint    += b.propTint * w;
		blendedDensity += b.propDensity * w;
		totalWeight    += w;
		if (w > bestWeight) {
			bestWeight = w;
			dominantBiome = &b;
		}
	}
	if (totalWeight > 0.0f) {
		blendedCol     /= totalWeight;
		blendedTint    /= totalWeight;
		blendedDensity /= totalWeight;
	}
	float deepFactor = 0.0f;
	if (m_config.deepStoneDepthMeters > 0.0 && depthBelowSurface > 0.5) {
		deepFactor = static_cast<float>(glm::clamp(
		                             (depthBelowSurface - 0.5) / m_config.deepStoneDepthMeters,
		                             0.0,
		                             1.0
		                         ));
	}
	result.terrainColor      = glm::mix(blendedCol, m_config.deepStoneColor, deepFactor);
	result.isDeepStone       = (deepFactor > 0.45f);
	result.dominantBiomeName = result.isDeepStone ? "Pietra Profonda" : dominantBiome->name;
	result.allowedProps      = (result.isDeepStone || slope > dominantBiome->maxSlope)
	                           ? PropMask::None
	                           : dominantBiome->allowedProps;
	result.propDensity       = blendedDensity;
	result.propTint          = blendedTint;
	return result;
}
uint32_t DensityField::EvaluateMaterialColor(const glm::dvec3& localPos, const glm::vec3& normal) const {
	BlendedBiomeSample sample = SampleBlendedBiome(localPos, normal);
	uint32_t r = static_cast<uint32_t>(glm::clamp(sample.terrainColor.r, 0.0f, 1.0f) * 255.0f);
	uint32_t g = static_cast<uint32_t>(glm::clamp(sample.terrainColor.g, 0.0f, 1.0f) * 255.0f);
	uint32_t b = static_cast<uint32_t>(glm::clamp(sample.terrainColor.b, 0.0f, 1.0f) * 255.0f);
	return (0xFFu << 24) | (b << 16) | (g << 8) | r;
}

} // namespace Planets
