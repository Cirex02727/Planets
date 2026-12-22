#pragma once

#include "core/types.h"
#include "scene/prop_types.h"

#include "world/density_field.h"
#include "world/planet_config.h"

#include "renderer/shadow_renderer.h"
#include "renderer/camera.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <unordered_map>
#include <vector>

namespace Planets {

struct PropInstanceGPU {
    glm::vec3 relPos;
    float     scale;
    glm::vec3 upNormal;
    float     yawRad;
    glm::vec4 colorAndEmissive;
};

class PropScatterSystem {
public:
    PropScatterSystem();
    ~PropScatterSystem();

    PropScatterSystem(const PropScatterSystem&) = delete;
    PropScatterSystem& operator=(const PropScatterSystem&) = delete;

    // Installa i props di un chunk (generati dai worker con GenerateChunkProps). Lista vuota = nessun prop.
    void SetChunkProps(const OctreeLeaf& leaf, std::vector<PropInstanceWorld>&& props);
    void OnChunkRemoved(const NodeKey& key);

    void Render(const PlanetConfig& planetConfig,
                const Camera& camera,
                const glm::vec3& sunDir,
                bool flashlightOn,
                float flashlightIntensity,
                const ShadowRenderer* shadowRenderer = nullptr,
                float maxDrawDistance = 240.0f,
                float densityScale = 1.0f,
                bool simpleShading = false);

    void RenderShadow(const PlanetConfig& planetConfig,
                      const Camera& camera,
                      const glm::mat4& lightViewProj,
                      Shader& shadowPropShader);

    size_t GetTotalInstanceCount() const;
    size_t GetLastDrawnInstanceCount() const { return m_lastDrawnInstances; }

private:
    struct MeshBuffers {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLsizei indexCount = 0;
    };

    void BuildProceduralMeshes();
    void DestroyMeshBuffers(MeshBuffers& mb);
    void BindInstanceAttributes(GLuint vao);

    std::unordered_map<NodeKey, std::vector<PropInstanceWorld>, NodeKeyHash> m_chunkProps;
    // Bounding sphere (centro locale al pianeta + raggio) di ogni chunk con props: culling a livello di chunk
    std::unordered_map<NodeKey, glm::dvec4, NodeKeyHash> m_chunkBounds;

    MeshBuffers m_rockMesh;
    MeshBuffers m_crystalMesh;
    MeshBuffers m_treeMesh;
    MeshBuffers m_leavesMesh;

    GLuint m_instanceVbo = 0;
    size_t m_lastDrawnInstances = 0;
    float  m_maxDrawDistance = 240.0f;
    float  m_densityScale = 1.0f;
    size_t m_instanceCapacity = 0;

    std::vector<PropInstanceGPU> m_rockBatch;
    std::vector<PropInstanceGPU> m_crystalBatch;
    std::vector<PropInstanceGPU> m_treeBatch;
    std::vector<PropInstanceGPU> m_leavesBatch;
    std::vector<PropInstanceGPU> m_uploadScratch;   // 4 batch concatenati: un solo upload per frame

    Shader m_shader;
};

} // namespace Planets
