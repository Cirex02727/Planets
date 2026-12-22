#include "plpch.h"
#include "camera.h"

namespace Planets {

Camera::Camera(float fov, float aspectRatio, float nearClip, float farClip)
    : m_FOV(fov),
      m_AspectRatio(aspectRatio),
      m_NearClip(nearClip),
      m_FarClip(farClip) {
    RecalculateProjection();
    RecalculateView();
}

void Camera::SetPosition(const glm::dvec3& position) {
    m_Position = position;
    RecalculateView();
}

void Camera::SetOrientation(const glm::vec3& forward, const glm::vec3& up) {
    m_Forward = glm::normalize(forward);
    m_Right   = glm::normalize(glm::cross(m_Forward, glm::normalize(up)));
    m_Up      = glm::normalize(glm::cross(m_Right, m_Forward));
    RecalculateView();
}

void Camera::SetViewportSize(float width, float height) {
    if (height <= 0.0f) return;
    m_AspectRatio = width / height;
    RecalculateProjection();
}

void Camera::OnMouseScroll(float yOffset) {
    if (yOffset > 0.0f) {
        m_MoveSpeed *= 1.35;
    } else if (yOffset < 0.0f) {
        m_MoveSpeed /= 1.35;
    }
    m_MoveSpeed = glm::clamp(m_MoveSpeed, 1.0, 200'000'000.0);
}

void Camera::OnUpdate(GLFWwindow* window, float deltaTime, bool viewportHovered) {
    if (!viewportHovered) {
        if (!m_FirstMouse) {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            m_FirstMouse = true;
        }
        return;
    }

    // 1. Rotazione FlyCam con tasto destro trascinato
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

        double mouseX = 0.0, mouseY = 0.0;
        glfwGetCursorPos(window, &mouseX, &mouseY);

        if (m_FirstMouse) {
            m_LastMouseX = mouseX;
            m_LastMouseY = mouseY;
            m_FirstMouse = false;
        }

        float xOffset = static_cast<float>(mouseX - m_LastMouseX) * m_MouseSensitivity;
        float yOffset = static_cast<float>(m_LastMouseY - mouseY) * m_MouseSensitivity;

        m_LastMouseX = mouseX;
        m_LastMouseY = mouseY;

        m_Yaw   += xOffset;
        m_Pitch  = glm::clamp(m_Pitch + yOffset, -89.0f, 89.0f);

        glm::vec3 front;
        front.x = std::cos(glm::radians(m_Yaw)) * std::cos(glm::radians(m_Pitch));
        front.y = std::sin(glm::radians(m_Pitch));
        front.z = std::sin(glm::radians(m_Yaw)) * std::cos(glm::radians(m_Pitch));

        m_Forward = glm::normalize(front);
        m_Right   = glm::normalize(glm::cross(m_Forward, glm::vec3(0.0f, 1.0f, 0.0f)));
        m_Up      = glm::normalize(glm::cross(m_Right, m_Forward));
    } else {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        m_FirstMouse = true;
    }

    // 2. Movimento 6-DOF (WASD + Q/E + Shift Boost) in double precision
    double speed = m_MoveSpeed;
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) {
        speed *= 3.0;
    }

    glm::dvec3 moveDir(0.0);
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) moveDir += glm::dvec3(m_Forward);
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) moveDir -= glm::dvec3(m_Forward);
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) moveDir += glm::dvec3(m_Right);
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) moveDir -= glm::dvec3(m_Right);
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) moveDir += glm::dvec3(m_Up);
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) moveDir -= glm::dvec3(m_Up);

    if (glm::length(moveDir) > 1e-6) {
        m_Position += glm::normalize(moveDir) * speed * static_cast<double>(deltaTime);
    }

    RecalculateView();
}

void Camera::SetSubPixelJitter(const glm::vec2& ndcJitter) {
    m_SubPixelJitter = ndcJitter;
    RecalculateProjection();
    RecalculateView();
}

void Camera::RecalculateProjection() {
    // Matrice di proiezione Reverse-Z Infinita (Near = 1.0, Far = 0.0)
    float f = 1.0f / std::tan(glm::radians(m_FOV) * 0.5f);
    float zNear = std::max(0.1f, m_NearClip);

    m_ProjectionMatrix = glm::mat4(0.0f);
    m_ProjectionMatrix[0][0] = f / m_AspectRatio;
    m_ProjectionMatrix[1][1] = f;
    m_ProjectionMatrix[2][3] = -1.0f;
    m_ProjectionMatrix[3][2] = zNear;

    // Copia con jitter sub-pixel per TAA (la matrice base resta intatta per il frustum culling)
    m_JitteredProjectionMatrix = m_ProjectionMatrix;
    m_JitteredProjectionMatrix[2][0] += m_SubPixelJitter.x;
    m_JitteredProjectionMatrix[2][1] += m_SubPixelJitter.y;
}

void Camera::RecalculateView() {
    // View matrix centrata sull'origine (Camera-Relative Rendering)
    m_OriginViewMatrix = glm::lookAt(glm::vec3(0.0f), m_Forward, m_Up);
    m_UnjitteredOriginViewProjectionMatrix = m_ProjectionMatrix * m_OriginViewMatrix;
    m_OriginViewProjectionMatrix = m_JitteredProjectionMatrix * m_OriginViewMatrix;
}

std::array<glm::vec4, 6> Camera::GetOriginFrustumPlanes() const {
    // Usa SEMPRE la matrice non-jitterata affinche' il culling non oscilli tra un frame e l'altro
    glm::mat4 m = glm::transpose(m_UnjitteredOriginViewProjectionMatrix);
    std::array<glm::vec4, 6> planes;

    planes[0] = m[3] + m[0]; // Left
    planes[1] = m[3] - m[0]; // Right
    planes[2] = m[3] + m[1]; // Bottom
    planes[3] = m[3] - m[1]; // Top
    planes[4] = m[3] - m[2]; // Near (Reverse-Z: w - z >= 0)
    planes[5] = m[2];        // Far (infinito in Reverse-Z)

    for (auto& p : planes) {
        float len = glm::length(glm::vec3(p));
        if (len > 1e-6f) {
            p /= len;
        }
    }
    return planes;
}

} // namespace Planets
