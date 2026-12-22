#pragma once

#include "core/types.h"
#include "renderer/shader.h"

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <array>
#include <vector>

namespace Planets {

class CullRenderer {
public:
    CullRenderer();
    ~CullRenderer();

    CullRenderer(const CullRenderer&) = delete;
    CullRenderer& operator=(const CullRenderer&) = delete;

    // Inizializza i buffer GPU (indirect compattato + counter atomico)
    void Init(uint32_t maxDrawCommands);

    // Esegue il frustum culling GPU e restituisce il numero di chunk visibili
    // Ritorna -1 se il compute shader non è disponibile (fallback CPU richiesto)
    int ExecuteCulling(const std::array<glm::vec4, 6>& frustumPlanes,
                       const glm::dvec3& planetWorldPos,
                       const glm::dvec3& cameraPos,
                       uint32_t chunkCount);

    // Ottiene il buffer di comandi indiretti compattato (per glMultiDrawElementsIndirect)
    GLuint GetIndirectBuffer() const { return m_indirectBuffer; }

    // Controlla se il compute shader è disponibile
    bool IsAvailable() const { return m_computeAvailable; }

private:
    Shader m_computeShader;
    GLuint m_indirectBuffer = 0;
    GLuint m_counterBuffer = 0;
    bool m_computeAvailable = false;
    uint32_t m_maxDrawCommands = 0;
};

} // namespace Planets
