#pragma once

#include "world/planet_octree.h"

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <vector>

namespace Planets {

class OctreeDebugRenderer {
public:
    OctreeDebugRenderer();
    ~OctreeDebugRenderer();

    void SubmitPlanet(const PlanetOctree& octree, const glm::dvec3& globalCamPos, bool showTransitionCrosses = true);
    void SubmitBrushGizmo(const glm::vec3& relCenter, float radius, const glm::vec3& color);
    void Flush(const glm::mat4& originViewProj);

    size_t GetLineCount() const { return m_lastLineCount; }

private:
    struct DebugVertex {
        glm::vec3 pos;
        glm::vec3 color;
    };

    void AddBoxEdges(const glm::vec3& center, float halfSize, const glm::vec3& boxColor, TransitionMask mask, bool showCrosses);

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_shader = 0;
    std::vector<DebugVertex> m_lines;
    size_t m_lastLineCount = 0;
};

} // namespace Planets
