#include "plpch.h"
#include "prop_scatter.h"

#include <cmath>

namespace Planets {

namespace {
struct PropVertex {
	glm::vec3 pos;
	glm::vec3 normal;
};

// Diradamento stabile dei props con la distanza: tutti i props entro kFullDist, poi la frazione visibile scende
// fino a kFarFraction a kFarDist e a zero a maxDist. Il rango e' fisso per ogni prop (hash della cella mondo),
// quindi gli stessi alberi restano sempre visibili/nascosti alla stessa distanza.
constexpr float kPropFullDist   = 35.0f;
constexpr float kPropFarDist    = 160.0f;
constexpr float kPropFarFraction = 0.12f;

inline bool PropVisibleAtDistance(float lodRank, double distSq, float maxDist, float densityScale) {
	const float dist = static_cast<float>(std::sqrt(distSq));
	if (dist >= maxDist) return false;
	if (dist <= kPropFullDist) return lodRank < densityScale;
	float fraction;
	if (dist <= kPropFarDist) {
		const float t = (dist - kPropFullDist) / (kPropFarDist - kPropFullDist);
		fraction = 1.0f + (kPropFarFraction - 1.0f) * t;
	} else {
		const float t = (dist - kPropFarDist) / std::max(maxDist - kPropFarDist, 1.0f);
		fraction = kPropFarFraction * (1.0f - t);
	}
	return lodRank < fraction * densityScale;
}
}

PropScatterSystem::PropScatterSystem()
	: m_shader("res/shaders/prop_instanced.glsl") {
	BuildProceduralMeshes();

	glCreateBuffers(1, &m_instanceVbo);
	m_instanceCapacity = 4096;
	glNamedBufferData(m_instanceVbo, m_instanceCapacity * sizeof(PropInstanceGPU), nullptr, GL_STREAM_DRAW);

	BindInstanceAttributes(m_rockMesh.vao);
	BindInstanceAttributes(m_crystalMesh.vao);
	BindInstanceAttributes(m_treeMesh.vao);
	BindInstanceAttributes(m_leavesMesh.vao);
}

PropScatterSystem::~PropScatterSystem() {
	glDeleteBuffers(1, &m_instanceVbo);
	DestroyMeshBuffers(m_rockMesh);
	DestroyMeshBuffers(m_crystalMesh);
	DestroyMeshBuffers(m_treeMesh);
	DestroyMeshBuffers(m_leavesMesh);
}

void PropScatterSystem::DestroyMeshBuffers(MeshBuffers& mb) {
	glDeleteBuffers(1, &mb.ibo);
	glDeleteBuffers(1, &mb.vbo);
	glDeleteVertexArrays(1, &mb.vao);
}

void PropScatterSystem::BindInstanceAttributes(GLuint vao) {
	glVertexArrayVertexBuffer(vao, 1, m_instanceVbo, 0, sizeof(PropInstanceGPU));
	glVertexArrayBindingDivisor(vao, 1, 1);

	glEnableVertexArrayAttrib(vao, 2);
	glVertexArrayAttribFormat(vao, 2, 4, GL_FLOAT, GL_FALSE, offsetof(PropInstanceGPU, relPos));
	glVertexArrayAttribBinding(vao, 2, 1);

	glEnableVertexArrayAttrib(vao, 3);
	glVertexArrayAttribFormat(vao, 3, 4, GL_FLOAT, GL_FALSE, offsetof(PropInstanceGPU, upNormal));
	glVertexArrayAttribBinding(vao, 3, 1);

	glEnableVertexArrayAttrib(vao, 4);
	glVertexArrayAttribFormat(vao, 4, 4, GL_FLOAT, GL_FALSE, offsetof(PropInstanceGPU, colorAndEmissive));
	glVertexArrayAttribBinding(vao, 4, 1);
}

void PropScatterSystem::BuildProceduralMeshes() {
	auto uploadMesh = [](MeshBuffers& dst, const std::vector<PropVertex>& verts, const std::vector<uint32_t>& indices) {
		dst.indexCount = static_cast<GLsizei>(indices.size());
		glCreateVertexArrays(1, &dst.vao);
		glCreateBuffers(1, &dst.vbo);
		glCreateBuffers(1, &dst.ibo);

		glNamedBufferData(dst.vbo, verts.size() * sizeof(PropVertex), verts.data(), GL_STATIC_DRAW);
		glNamedBufferData(dst.ibo, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);

		glVertexArrayVertexBuffer(dst.vao, 0, dst.vbo, 0, sizeof(PropVertex));
		glVertexArrayElementBuffer(dst.vao, dst.ibo);

		glEnableVertexArrayAttrib(dst.vao, 0);
		glVertexArrayAttribFormat(dst.vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(PropVertex, pos));
		glVertexArrayAttribBinding(dst.vao, 0, 0);

		glEnableVertexArrayAttrib(dst.vao, 1);
		glVertexArrayAttribFormat(dst.vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(PropVertex, normal));
		glVertexArrayAttribBinding(dst.vao, 1, 0);
	};

	// 1. MESH ROCCIA LOW-POLY SFACCETTATA
	{
		const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
		std::vector<glm::vec3> baseVerts = {
			{-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
			{ 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
			{ t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
		};
		for (size_t i = 0; i < baseVerts.size(); ++i) {
			glm::vec3 v = glm::normalize(baseVerts[i]);
			float jitter = 0.78f + 0.32f * std::sin(static_cast<float>(i) * 2.7f);
			v *= jitter;
			v.y *= 0.65f;
			v.y += 0.22f;
			baseVerts[i] = v;
		}

		const uint32_t rawIdx[60] = {
			0,11,5,  0,5,1,   0,1,7,   0,7,10,  0,10,11,
			1,5,9,   5,11,4,  11,10,2, 10,7,6,  7,1,8,
			3,9,4,   3,4,2,   3,2,6,   3,6,8,   3,8,9,
			4,9,5,   2,4,11,  6,2,10,  8,6,7,   9,8,1
		};

		std::vector<PropVertex> verts;
		std::vector<uint32_t> indices;
		for (size_t i = 0; i < 60; i += 3) {
			glm::vec3 p0 = baseVerts[rawIdx[i]];
			glm::vec3 p1 = baseVerts[rawIdx[i + 1]];
			glm::vec3 p2 = baseVerts[rawIdx[i + 2]];
			glm::vec3 n = glm::normalize(glm::cross(p1 - p0, p2 - p0));

			uint32_t base = static_cast<uint32_t>(verts.size());
			verts.push_back({ p0, n });
			verts.push_back({ p1, n });
			verts.push_back({ p2, n });
			indices.insert(indices.end(), { base, base + 1, base + 2 });
		}
		uploadMesh(m_rockMesh, verts, indices);
	}

	// 2. MESH CRISTALLO ESAGONALE APPUNTITO
	{
		std::vector<PropVertex> verts;
		std::vector<uint32_t> indices;

		constexpr int sides = 6;
		const float rBase = 0.28f;
		const float rMid  = 0.34f;
		const float hMid  = 1.15f;
		const float hTip  = 1.75f;

		glm::vec3 tipPos(0.0f, hTip, 0.0f);
		for (int s = 0; s < sides; ++s) {
			float a0 = (static_cast<float>(s) / static_cast<float>(sides)) * glm::two_pi<float>();
			float a1 = (static_cast<float>(s + 1) / static_cast<float>(sides)) * glm::two_pi<float>();

			glm::vec3 b0(std::cos(a0) * rBase, -0.15f, std::sin(a0) * rBase);
			glm::vec3 b1(std::cos(a1) * rBase, -0.15f, std::sin(a1) * rBase);
			glm::vec3 m0(std::cos(a0) * rMid,  hMid,   std::sin(a0) * rMid);
			glm::vec3 m1(std::cos(a1) * rMid,  hMid,   std::sin(a1) * rMid);

			glm::vec3 nSide = glm::normalize(glm::cross(b1 - b0, m0 - b0));
			uint32_t idx = static_cast<uint32_t>(verts.size());
			verts.push_back({ b0, nSide });
			verts.push_back({ b1, nSide });
			verts.push_back({ m1, nSide });
			verts.push_back({ m0, nSide });
			indices.insert(indices.end(), { idx, idx + 1, idx + 2, idx, idx + 2, idx + 3 });

			glm::vec3 nTip = glm::normalize(glm::cross(m1 - m0, tipPos - m0));
			uint32_t tIdx = static_cast<uint32_t>(verts.size());
			verts.push_back({ m0, nTip });
			verts.push_back({ m1, nTip });
			verts.push_back({ tipPos, nTip });
			indices.insert(indices.end(), { tIdx, tIdx + 1, tIdx + 2 });
		}
		uploadMesh(m_crystalMesh, verts, indices);
	}

	// 3. MESH ALBERO STILIZZATO LOW-POLY (Tronco + Chioma a 3 livelli)
	{
		std::vector<PropVertex> verts;
		std::vector<uint32_t> indices;

		auto addConeTier = [&](float yBot, float yTop, float rBot, float rTop, int sides) {
			for (int s = 0; s < sides; ++s) {
				float a0 = (static_cast<float>(s) / static_cast<float>(sides)) * glm::two_pi<float>();
				float a1 = (static_cast<float>(s + 1) / static_cast<float>(sides)) * glm::two_pi<float>();

				glm::vec3 b0(std::cos(a0) * rBot, yBot, std::sin(a0) * rBot);
				glm::vec3 b1(std::cos(a1) * rBot, yBot, std::sin(a1) * rBot);
				glm::vec3 t1(std::cos(a1) * rTop, yTop, std::sin(a1) * rTop);
				glm::vec3 t0(std::cos(a0) * rTop, yTop, std::sin(a0) * rTop);

				glm::vec3 n = glm::normalize(glm::cross(b1 - b0, t0 - b0));
				uint32_t base = static_cast<uint32_t>(verts.size());
				verts.push_back({ b0, n });
				verts.push_back({ b1, n });
				verts.push_back({ t1, n });
				verts.push_back({ t0, n });
				indices.insert(indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
			}
		};

		addConeTier(-0.30f, 1.35f, 0.22f, 0.14f, 6);
		addConeTier(1.15f, 2.35f, 1.15f, 0.45f, 7);
		addConeTier(2.05f, 3.15f, 0.90f, 0.30f, 7);
		addConeTier(2.85f, 3.85f, 0.60f, 0.02f, 7);

		uploadMesh(m_treeMesh, verts, indices);
	}

	// 4. MESH FOGLIE / CESPUGLIO BASSA VEGETAZIONE
	{
		std::vector<PropVertex> verts;
		std::vector<uint32_t> indices;

		constexpr int blades = 5;
		for (int b = 0; b < blades; ++b) {
			float angle = (static_cast<float>(b) / static_cast<float>(blades)) * glm::two_pi<float>();
			float ca = std::cos(angle);
			float sa = std::sin(angle);

			glm::vec3 dir(ca, 0.0f, sa);
			glm::vec3 side(-sa, 0.0f, ca);

			glm::vec3 pBase0 = -side * 0.14f + glm::vec3(0.0f, -0.05f, 0.0f);
			glm::vec3 pBase1 =  side * 0.14f + glm::vec3(0.0f, -0.05f, 0.0f);
			glm::vec3 pMid0  = dir * 0.38f - side * 0.22f + glm::vec3(0.0f, 0.42f, 0.0f);
			glm::vec3 pMid1  = dir * 0.38f + side * 0.22f + glm::vec3(0.0f, 0.42f, 0.0f);
			glm::vec3 pTip   = dir * 0.72f + glm::vec3(0.0f, 0.68f, 0.0f);

			glm::vec3 n = glm::normalize(glm::cross(pBase1 - pBase0, pMid0 - pBase0));
			uint32_t idx = static_cast<uint32_t>(verts.size());
			verts.push_back({ pBase0, n });
			verts.push_back({ pBase1, n });
			verts.push_back({ pMid1, n });
			verts.push_back({ pMid0, n });
			verts.push_back({ pTip, n });

			indices.insert(indices.end(), {
				idx, idx + 1, idx + 2,
				idx, idx + 2, idx + 3,
				idx + 3, idx + 2, idx + 4
			});
		}
		uploadMesh(m_leavesMesh, verts, indices);
	}
}

void PropScatterSystem::SetChunkProps(const OctreeLeaf& leaf, std::vector<PropInstanceWorld>&& props) {
	if (props.empty()) {
		m_chunkProps.erase(leaf.key);
		m_chunkBounds.erase(leaf.key);
		return;
	}
	m_chunkProps[leaf.key] = std::move(props);
	m_chunkBounds[leaf.key] = glm::dvec4(leaf.localCenter, leaf.worldSize * 0.8660254037844386);
}

void PropScatterSystem::OnChunkRemoved(const NodeKey& key) {
	m_chunkProps.erase(key);
	m_chunkBounds.erase(key);
}
size_t PropScatterSystem::GetTotalInstanceCount() const {
	size_t total = 0;
	for (const auto& [_, vec] : m_chunkProps) {
		total += vec.size();
	}
	return total;
}
void PropScatterSystem::Render(const PlanetConfig& planetConfig,
                               const Camera& camera,
                               const glm::vec3& sunDir,
                               bool flashlightOn,
                               float flashlightIntensity,
                               const ShadowRenderer* shadowRenderer,
                               float maxDrawDistance,
                               float densityScale,
                               bool simpleShading) {
	m_lastDrawnInstances = 0;
	m_densityScale = std::clamp(densityScale, 0.0f, 1.0f);
	m_maxDrawDistance = std::max(maxDrawDistance, 40.0f);
	if (m_chunkProps.empty()) return;
	m_rockBatch.clear();
	m_crystalBatch.clear();
	m_treeBatch.clear();
	m_leavesBatch.clear();
	const glm::dvec3 planetWorldPos = planetConfig.worldPosition;
	const glm::dvec3& camPos = camera.GetPosition();
	const glm::dvec3 planetRelToCam = planetWorldPos - camPos;
	const double kMaxDist = static_cast<double>(std::max(maxDrawDistance, 40.0f));
	const double kMaxDistSq = kMaxDist * kMaxDist;
	for (const auto& [key, list] : m_chunkProps) {
		// Culling a livello di chunk: scarta in blocco tutti i props di chunk lontani
		auto bIt = m_chunkBounds.find(key);
		if (bIt != m_chunkBounds.end()) {
			const glm::dvec3 relCenter = planetRelToCam + glm::dvec3(bIt->second);
			const double reach = kMaxDist + bIt->second.w;
			if (glm::dot(relCenter, relCenter) > reach * reach) continue;
		}
		for (const auto& inst : list) {
			const glm::dvec3 relD = planetRelToCam + inst.localPlanetPos;
			const double distSq = glm::dot(relD, relD);
			if (distSq > kMaxDistSq) continue;
			if (!PropVisibleAtDistance(inst.lodRank, distSq, static_cast<float>(kMaxDist), m_densityScale)) continue;
			PropInstanceGPU gpu{};
			gpu.relPos   = glm::vec3(relD);
			gpu.scale    = inst.scale;
			gpu.upNormal = inst.upNormal;
			gpu.yawRad   = inst.yawRad;
			gpu.colorAndEmissive = glm::vec4(inst.color, (inst.type == PropType::Crystal) ? 0.65f : 0.0f);
			switch (inst.type) {
			case PropType::Crystal:
				m_crystalBatch.push_back(gpu);
				break;
			case PropType::Tree:
				m_treeBatch.push_back(gpu);
				break;
			case PropType::Leaves:
				m_leavesBatch.push_back(gpu);
				break;
			case PropType::Rock:
			default:
				m_rockBatch.push_back(gpu);
				break;
			}
		}
	}
	size_t totalInstances = m_rockBatch.size() + m_crystalBatch.size() + m_treeBatch.size() + m_leavesBatch.size();
	m_lastDrawnInstances = totalInstances;
	if (totalInstances == 0) return;

	// UN solo upload per frame (prima: 4 glNamedBufferSubData sullo stesso buffer, con stall di sincronizzazione)
	if (totalInstances > m_instanceCapacity) {
		m_instanceCapacity = totalInstances * 2;
	}
	m_uploadScratch.clear();
	m_uploadScratch.reserve(totalInstances);
	const uint32_t rockBase    = 0;
	const uint32_t crystalBase = rockBase + static_cast<uint32_t>(m_rockBatch.size());
	const uint32_t treeBase    = crystalBase + static_cast<uint32_t>(m_crystalBatch.size());
	const uint32_t leavesBase  = treeBase + static_cast<uint32_t>(m_treeBatch.size());
	m_uploadScratch.insert(m_uploadScratch.end(), m_rockBatch.begin(), m_rockBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_crystalBatch.begin(), m_crystalBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_treeBatch.begin(), m_treeBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_leavesBatch.begin(), m_leavesBatch.end());

	// Orphaning: il driver assegna nuova memoria invece di aspettare la GPU
	glNamedBufferData(m_instanceVbo, m_instanceCapacity * sizeof(PropInstanceGPU), nullptr, GL_STREAM_DRAW);
	glNamedBufferSubData(m_instanceVbo, 0, m_uploadScratch.size() * sizeof(PropInstanceGPU), m_uploadScratch.data());

	const float planetRadius = static_cast<float>(planetConfig.planetRadius);
	const float atmoRadius = planetConfig.hasAtmosphere
		? planetRadius * (1.0f + planetConfig.atmosphereHeightRatio) : 0.0f;

	m_shader.Bind();
	m_shader.SetMat4("uViewProj", camera.GetOriginViewProjectionMatrix());
	m_shader.SetFloat3("uSunDir", glm::normalize(sunDir));
	m_shader.SetInt("uSimpleShading", simpleShading ? 1 : 0);
	m_shader.SetFloat3("uCamForward", glm::normalize(camera.GetForward()));
	m_shader.SetInt("uFlashlightOn", flashlightOn ? 1 : 0);
	m_shader.SetFloat("uFlashlightIntensity", flashlightIntensity);
	m_shader.SetFloat3("uPlanetRelCenter", glm::vec3(planetRelToCam));
	m_shader.SetFloat("uPlanetRadius", planetRadius);
	m_shader.SetFloat("uAtmoRadius", atmoRadius);
	m_shader.SetFloat3("uRayleighColor", planetConfig.rayleighColor);

	if (shadowRenderer != nullptr && shadowRenderer->IsActive()) {
		glBindTextureUnit(1, shadowRenderer->GetShadowMapArrayID());
		m_shader.SetInt("uShadowMap", 1);
		m_shader.SetInt("uShadowQuality", shadowRenderer->GetQualityMode());
		m_shader.SetInt("uCascadeCount", shadowRenderer->GetCascadeCount());

		const auto& mats   = shadowRenderer->GetLightViewProjArray();
		const auto& splits = shadowRenderer->GetCascadeSplits();
		for (int c = 0; c < ShadowRenderer::kMaxCascades; ++c) {
			const std::string idxStr = std::to_string(c);
			m_shader.SetMat4("uLightViewProj[" + idxStr + "]", mats[c]);
			m_shader.SetFloat("uCascadeSplits[" + idxStr + "]", splits[c]);
		}
	} else {
		m_shader.SetInt("uShadowQuality", 0);
		m_shader.SetInt("uCascadeCount", 0);
	}

	auto drawBatch = [&](const MeshBuffers& mb, size_t count, uint32_t baseInstance) {
		if (count == 0) return;
		glBindVertexArray(mb.vao);
		glDrawElementsInstancedBaseInstance(GL_TRIANGLES, mb.indexCount, GL_UNSIGNED_INT, nullptr,
		                                    static_cast<GLsizei>(count), baseInstance);
	};
	drawBatch(m_rockMesh,    m_rockBatch.size(),    rockBase);
	drawBatch(m_crystalMesh, m_crystalBatch.size(), crystalBase);
	drawBatch(m_treeMesh,    m_treeBatch.size(),    treeBase);
	drawBatch(m_leavesMesh,  m_leavesBatch.size(),  leavesBase);
	glBindVertexArray(0);
	m_shader.Unbind();
}

void PropScatterSystem::RenderShadow(const PlanetConfig& planetConfig,
                                     const Camera& camera,
                                     const glm::mat4& lightViewProj,
                                     Shader& shadowPropShader) {
	if (m_chunkProps.empty()) return;

	m_rockBatch.clear();
	m_crystalBatch.clear();
	m_treeBatch.clear();
	m_leavesBatch.clear();

	const glm::dvec3& camPos = camera.GetPosition();
	const glm::dvec3 planetRelToCam = planetConfig.worldPosition - camPos;
	// Stessa funzione di diradamento del main pass, cosi' le ombre corrispondono esattamente agli alberi disegnati
	const double kMaxShadowDist = static_cast<double>(std::min(m_maxDrawDistance, 260.0f));
	const double kMaxShadowDistSq = kMaxShadowDist * kMaxShadowDist;

	for (const auto& [key, list] : m_chunkProps) {
		auto bIt = m_chunkBounds.find(key);
		if (bIt != m_chunkBounds.end()) {
			const glm::dvec3 relCenter = planetRelToCam + glm::dvec3(bIt->second);
			const double reach = kMaxShadowDist + bIt->second.w;
			if (glm::dot(relCenter, relCenter) > reach * reach) continue;
		}
		for (const auto& inst : list) {
			const glm::dvec3 relD = planetRelToCam + inst.localPlanetPos;
			const double distSq = glm::dot(relD, relD);
			if (distSq > kMaxShadowDistSq) continue;
			if (!PropVisibleAtDistance(inst.lodRank, distSq, static_cast<float>(kMaxShadowDist), m_densityScale)) continue;

			PropInstanceGPU gpu{};
			gpu.relPos   = glm::vec3(relD);
			gpu.scale    = inst.scale;
			gpu.upNormal = inst.upNormal;
			gpu.yawRad   = inst.yawRad;
			gpu.colorAndEmissive = glm::vec4(0.0f);

			switch (inst.type) {
			case PropType::Crystal: m_crystalBatch.push_back(gpu); break;
			case PropType::Tree:    m_treeBatch.push_back(gpu); break;
			case PropType::Leaves:  m_leavesBatch.push_back(gpu); break;
			case PropType::Rock:
			default:                m_rockBatch.push_back(gpu); break;
			}
		}
	}

	const size_t totalInstances = m_rockBatch.size() + m_crystalBatch.size() + m_treeBatch.size() + m_leavesBatch.size();
	if (totalInstances == 0) return;

	if (totalInstances > m_instanceCapacity) {
		m_instanceCapacity = totalInstances * 2;
	}
	m_uploadScratch.clear();
	m_uploadScratch.reserve(totalInstances);
	const uint32_t rockBase    = 0;
	const uint32_t crystalBase = rockBase + static_cast<uint32_t>(m_rockBatch.size());
	const uint32_t treeBase    = crystalBase + static_cast<uint32_t>(m_crystalBatch.size());
	const uint32_t leavesBase  = treeBase + static_cast<uint32_t>(m_treeBatch.size());

	m_uploadScratch.insert(m_uploadScratch.end(), m_rockBatch.begin(), m_rockBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_crystalBatch.begin(), m_crystalBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_treeBatch.begin(), m_treeBatch.end());
	m_uploadScratch.insert(m_uploadScratch.end(), m_leavesBatch.begin(), m_leavesBatch.end());

	glNamedBufferData(m_instanceVbo, m_instanceCapacity * sizeof(PropInstanceGPU), nullptr, GL_STREAM_DRAW);
	glNamedBufferSubData(m_instanceVbo, 0, m_uploadScratch.size() * sizeof(PropInstanceGPU), m_uploadScratch.data());

	shadowPropShader.Bind();
	shadowPropShader.SetMat4("uLightViewProj", lightViewProj);

	auto drawBatch = [&](const MeshBuffers& mb, size_t count, uint32_t baseInstance) {
		if (count == 0) return;
		glBindVertexArray(mb.vao);
		glDrawElementsInstancedBaseInstance(GL_TRIANGLES, mb.indexCount, GL_UNSIGNED_INT, nullptr,
		                                    static_cast<GLsizei>(count), baseInstance);
	};
	drawBatch(m_rockMesh,    m_rockBatch.size(),    rockBase);
	drawBatch(m_crystalMesh, m_crystalBatch.size(), crystalBase);
	drawBatch(m_treeMesh,    m_treeBatch.size(),    treeBase);
	drawBatch(m_leavesMesh,  m_leavesBatch.size(),  leavesBase);

	glBindVertexArray(0);
	shadowPropShader.Unbind();
}

} // namespace Planets
