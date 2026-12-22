#pragma once

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <array>

namespace Planets {

class Camera {
public:
    Camera(float fov = 45.0f, float aspectRatio = 16.0f / 9.0f, float nearClip = 0.5f, float farClip = 500000000.0f);

    void OnUpdate(GLFWwindow* window, float deltaTime, bool viewportHovered);
    void OnMouseScroll(float yOffset);
    void SetViewportSize(float width, float height);

    void SetPosition(const glm::dvec3& position);
    void SetOrientation(const glm::vec3& forward, const glm::vec3& up);
    const glm::dvec3& GetPosition() const { return m_Position; }

    void SetMoveSpeed(double speed) { m_MoveSpeed = speed; }
    double GetMoveSpeed() const { return m_MoveSpeed; }

    const glm::vec3& GetForward() const { return m_Forward; }
    const glm::vec3& GetRight() const { return m_Right; }
    const glm::vec3& GetUp() const { return m_Up; }

    // Matrici Camera-Relative (origine in 0,0,0 -> zero jitter a 100.000 km)
    const glm::mat4& GetProjectionMatrix() const { return m_JitteredProjectionMatrix; }
    const glm::mat4& GetUnjitteredProjectionMatrix() const { return m_ProjectionMatrix; }
    const glm::mat4& GetOriginViewMatrix() const { return m_OriginViewMatrix; }
    const glm::mat4& GetOriginViewProjectionMatrix() const { return m_OriginViewProjectionMatrix; }
    const glm::mat4& GetUnjitteredOriginViewProjectionMatrix() const { return m_UnjitteredOriginViewProjectionMatrix; }

    // Sub-pixel jitter in NDC [-1/W..1/W, -1/H..1/H] per TAA (0,0 = disabilitato)
    void SetSubPixelJitter(const glm::vec2& ndcJitter);
    const glm::vec2& GetSubPixelJitter() const { return m_SubPixelJitter; }

    // Estrae i 6 piani del frustum nello spazio Camera-Relative per il culling
    std::array<glm::vec4, 6> GetOriginFrustumPlanes() const;

private:
    void RecalculateProjection();
    void RecalculateView();

    float m_FOV;
    float m_AspectRatio;
    float m_NearClip;
    float m_FarClip;

    // Posizione globale in double precision (supporta milioni di km con precisione sub-millimetrica)
    glm::dvec3 m_Position{ 0.0, 0.0, 3.0 };

    glm::vec3 m_Forward{ 0.0f, 0.0f, -1.0f };
    glm::vec3 m_Right{ 1.0f, 0.0f, 0.0f };
    glm::vec3 m_Up{ 0.0f, 1.0f, 0.0f };

    float m_Yaw   = -90.0f;
    float m_Pitch = 0.0f;

    double m_MoveSpeed = 10.0; // m/s
    float  m_MouseSensitivity = 0.12f;

    bool   m_FirstMouse = true;
    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;

    glm::mat4 m_ProjectionMatrix{ 1.0f };
    glm::mat4 m_OriginViewMatrix{ 1.0f };
    glm::mat4 m_OriginViewProjectionMatrix{ 1.0f };

    glm::vec2 m_SubPixelJitter{ 0.0f, 0.0f };
    glm::mat4 m_JitteredProjectionMatrix{ 1.0f };
    glm::mat4 m_UnjitteredOriginViewProjectionMatrix{ 1.0f };
};

} // namespace Planets
