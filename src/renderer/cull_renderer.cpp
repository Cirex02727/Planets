#include "plpch.h"
#include "cull_renderer.h"

namespace Planets {

CullRenderer::CullRenderer()
    : m_computeShader("res/shaders/cull_chunks.comp") {
    m_computeAvailable = (m_computeShader.GetRendererID() != 0);
    if (!m_computeAvailable) {
        PL_CORE_WARN("[CullRenderer] Compute shader non disponibile: fallback CPU richiesto");
    }
}

CullRenderer::~CullRenderer() {
    if (m_indirectBuffer != 0) glDeleteBuffers(1, &m_indirectBuffer);
    if (m_counterBuffer != 0) glDeleteBuffers(1, &m_counterBuffer);
}

void CullRenderer::Init(uint32_t maxDrawCommands) {
    m_maxDrawCommands = maxDrawCommands;

    // Buffer per i comandi indiretti compattati
    glCreateBuffers(1, &m_indirectBuffer);
    glNamedBufferData(m_indirectBuffer, 
        m_maxDrawCommands * sizeof(DrawElementsIndirectCommand), 
        nullptr, GL_DYNAMIC_DRAW);

    // Buffer per il counter atomico (inizializzato a 0)
    glCreateBuffers(1, &m_counterBuffer);
    uint32_t zero = 0;
    glNamedBufferData(m_counterBuffer, sizeof(uint32_t), &zero, GL_DYNAMIC_DRAW);
}

int CullRenderer::ExecuteCulling(const std::array<glm::vec4, 6>& frustumPlanes,
                                 const glm::dvec3& planetWorldPos,
                                 const glm::dvec3& cameraPos,
                                 uint32_t chunkCount) {
    if (!m_computeAvailable || chunkCount == 0) return -1;

    // Reset del counter atomico
    uint32_t zero = 0;
    glNamedBufferSubData(m_counterBuffer, 0, sizeof(uint32_t), &zero);

    // Bind dei buffer SSBO
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_indirectBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_counterBuffer);

    // Bind del compute shader e set delle uniform
    m_computeShader.Bind();
    
    // Frustum planes (binding 0, std140)
    glUniform4fv(glGetUniformLocation(m_computeShader.GetRendererID(), "frustum.planes"), 
                 6, &frustumPlanes[0].x);
    
    // World data (binding 1, std140)
    GLint planetLoc = glGetUniformLocation(m_computeShader.GetRendererID(), "world.planetWorldPos");
    if (planetLoc != -1) {
        glUniform3d(planetLoc, planetWorldPos.x, planetWorldPos.y, planetWorldPos.z);
    }
    GLint cameraLoc = glGetUniformLocation(m_computeShader.GetRendererID(), "world.cameraPos");
    if (cameraLoc != -1) {
        glUniform3d(cameraLoc, cameraPos.x, cameraPos.y, cameraPos.z);
    }

    // Dispatch del compute shader (1 thread per chunk, gruppi da 256)
    uint32_t numGroups = (chunkCount + 255) / 256;
    glDispatchCompute(numGroups, 1, 1);

    // Barrier per garantire che i comandi siano scritti prima del draw
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT);

    // Readback del counter per sapere quanti chunk sono visibili
    uint32_t drawCount = 0;
    glGetNamedBufferSubData(m_counterBuffer, 0, sizeof(uint32_t), &drawCount);

    return static_cast<int>(drawCount);
}

} // namespace Planets
