#include "plpch.h"
#include "octree_debug_renderer.h"

namespace Planets {

static const char* kDebugVertSrc = R"(
#version 450 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uViewProj;
out vec3 vColor;
void main() {
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

static const char* kDebugFragSrc = R"(
#version 450 core
in vec3 vColor;
out vec4 FragColor;
void main() {
    FragColor = vec4(vColor, 1.0);
}
)";

OctreeDebugRenderer::OctreeDebugRenderer() {
    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_vbo);

    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, sizeof(DebugVertex));

    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(DebugVertex, pos));
    glVertexArrayAttribBinding(m_vao, 0, 0);

    glEnableVertexArrayAttrib(m_vao, 1);
    glVertexArrayAttribFormat(m_vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(DebugVertex, color));
    glVertexArrayAttribBinding(m_vao, 1, 0);

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &kDebugVertSrc, nullptr);
    glCompileShader(vs);

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &kDebugFragSrc, nullptr);
    glCompileShader(fs);

    m_shader = glCreateProgram();
    glAttachShader(m_shader, vs);
    glAttachShader(m_shader, fs);
    glLinkProgram(m_shader);
    glDeleteShader(vs);
    glDeleteShader(fs);
}

OctreeDebugRenderer::~OctreeDebugRenderer() {
    glDeleteProgram(m_shader);
    glDeleteBuffers(1, &m_vbo);
    glDeleteVertexArrays(1, &m_vao);
}

void OctreeDebugRenderer::SubmitPlanet(const PlanetOctree& octree, const glm::dvec3& globalCamPos, bool showTransitionCrosses) {
    static constexpr std::array<glm::vec3, 6> lodColors = {{
        { 0.2f, 0.95f, 0.4f },
        { 0.2f, 0.8f,  0.95f },
        { 0.3f, 0.5f,  1.0f },
        { 0.8f, 0.4f,  1.0f },
        { 1.0f, 0.75f, 0.2f },
        { 0.7f, 0.7f,  0.7f }
    }};

    const auto& config = octree.GetConfig();

    for (const auto& [key, leaf] : octree.GetActiveLeaves()) {
        glm::dvec3 globalLeafCenter = config.worldPosition + leaf.localCenter;
        glm::vec3 relCenter = glm::vec3(globalLeafCenter - globalCamPos);
        float halfSize = static_cast<float>(leaf.worldSize * 0.5);

        glm::vec3 baseColor = lodColors[key.lod % lodColors.size()];
        AddBoxEdges(relCenter, halfSize, baseColor, leaf.transitionMask, showTransitionCrosses);
    }
}

void OctreeDebugRenderer::SubmitBrushGizmo(const glm::vec3& relCenter, float radius, const glm::vec3& color) {
    constexpr int segments = 40;
    const glm::vec3 outlineColor(0.02f, 0.02f, 0.02f);

    auto addCircleSet = [&](float r, const glm::vec3& c) {
        for (int i = 0; i < segments; ++i) {
            float a0 = (static_cast<float>(i) / segments) * glm::two_pi<float>();
            float a1 = (static_cast<float>(i + 1) / segments) * glm::two_pi<float>();

            m_lines.push_back({ relCenter + glm::vec3(std::cos(a0), std::sin(a0), 0.0f) * r, c });
            m_lines.push_back({ relCenter + glm::vec3(std::cos(a1), std::sin(a1), 0.0f) * r, c });

            m_lines.push_back({ relCenter + glm::vec3(std::cos(a0), 0.0f, std::sin(a0)) * r, c });
            m_lines.push_back({ relCenter + glm::vec3(std::cos(a1), 0.0f, std::sin(a1)) * r, c });

            m_lines.push_back({ relCenter + glm::vec3(0.0f, std::cos(a0), std::sin(a0)) * r, c });
            m_lines.push_back({ relCenter + glm::vec3(0.0f, std::cos(a1), std::sin(a1)) * r, c });
        }
    };

    // Cerchi principali ad alto contrasto + guscio contorno scuro
    addCircleSet(radius, color);
    addCircleSet(radius * 1.03f, outlineColor);

    // Croce centrale 3D per individuare subito il punto esatto di impatto
    float crossLen = radius * 0.35f;
    m_lines.push_back({ relCenter - glm::vec3(crossLen, 0.0f, 0.0f), color });
    m_lines.push_back({ relCenter + glm::vec3(crossLen, 0.0f, 0.0f), color });
    m_lines.push_back({ relCenter - glm::vec3(0.0f, crossLen, 0.0f), color });
    m_lines.push_back({ relCenter + glm::vec3(0.0f, crossLen, 0.0f), color });
    m_lines.push_back({ relCenter - glm::vec3(0.0f, 0.0f, crossLen), color });
    m_lines.push_back({ relCenter + glm::vec3(0.0f, 0.0f, crossLen), color });
}

void OctreeDebugRenderer::AddBoxEdges(const glm::vec3& c, float h, const glm::vec3& col, TransitionMask mask, bool showCrosses) {
    glm::vec3 v[8] = {
        { c.x - h, c.y - h, c.z - h }, { c.x + h, c.y - h, c.z - h },
        { c.x + h, c.y + h, c.z - h }, { c.x - h, c.y + h, c.z - h },
        { c.x - h, c.y - h, c.z + h }, { c.x + h, c.y - h, c.z + h },
        { c.x + h, c.y + h, c.z + h }, { c.x - h, c.y + h, c.z + h }
    };

    constexpr int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };

    for (const auto& e : edges) {
        m_lines.push_back({ v[e[0]], col });
        m_lines.push_back({ v[e[1]], col });
    }

    if (!showCrosses || mask == TRANS_NONE) return;

    const glm::vec3 red(1.0f, 0.15f, 0.15f);
    auto drawFaceCross = [&](int a, int b, int cIdx, int d) {
        m_lines.push_back({ v[a], red }); m_lines.push_back({ v[cIdx], red });
        m_lines.push_back({ v[b], red }); m_lines.push_back({ v[d], red });
    };

    if (mask & TRANS_NEG_X) drawFaceCross(0, 3, 7, 4);
    if (mask & TRANS_POS_X) drawFaceCross(1, 2, 6, 5);
    if (mask & TRANS_NEG_Y) drawFaceCross(0, 1, 5, 4);
    if (mask & TRANS_POS_Y) drawFaceCross(3, 2, 6, 7);
    if (mask & TRANS_NEG_Z) drawFaceCross(0, 1, 2, 3);
    if (mask & TRANS_POS_Z) drawFaceCross(4, 5, 6, 7);
}

void OctreeDebugRenderer::Flush(const glm::mat4& originViewProj) {
    m_lastLineCount = m_lines.size() / 2;
    if (m_lines.empty()) return;

    glNamedBufferData(m_vbo, m_lines.size() * sizeof(DebugVertex), m_lines.data(), GL_STREAM_DRAW);

    glUseProgram(m_shader);
    glUniformMatrix4fv(glGetUniformLocation(m_shader, "uViewProj"), 1, GL_FALSE, glm::value_ptr(originViewProj));

    glBindVertexArray(m_vao);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(m_lines.size()));
    glBindVertexArray(0);

    m_lines.clear();
}

} // namespace Planets
