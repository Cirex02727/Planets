#pragma once

#include "scene/planet.h"

#include "renderer/camera.h"

#include <GLFW/glfw3.h>

#include <glm/glm.hpp>

namespace Planets {

class PlanetCharacterController {
public:
    PlanetCharacterController() = default;

    void SetEnabled(bool enabled, Camera& camera, const Planet* nearestPlanet);
    bool IsEnabled() const { return m_enabled; }

    // Input + fisica a timestep FISSO (120 Hz, accumulatore) + camera interpolata tra due stati fisici
    void OnUpdate(GLFWwindow* window,
                  float deltaTime,
                  bool viewportHovered,
                  Camera& camera,
                  const Planet& activePlanet);

    // Passo fisico deterministico senza input tastiera (usato dai test CLI): sub-step a max 1/120 s
    void StepPhysics(float deltaTime,
                     const glm::dvec3& wishMoveWorldDir,
                     bool jumpPressed,
                     bool sprintPressed,
                     const Planet& activePlanet);

    bool IsGrounded() const { return m_grounded; }
    double GetVerticalSpeed() const { return m_verticalSpeed; }
    const glm::dvec3& GetFeetPosition() const { return m_feetPos; }
    const glm::dvec3& GetUpDirection() const { return m_upDir; }
    double GetStandFactor() const { return m_stand; }
    double GetDebugAbove() const { return m_dbgAbove; }
    double GetDebugNormalDot() const { return m_dbgNormDot; }

    float walkSpeed  = 8.0f;   // m/s
    float sprintMult = 2.2f;
    float jumpSpeed  = 7.5f;   // m/s
    float eyeHeight  = 1.8f;   // Altezza occhi dal suolo (m)

    static constexpr double kFixedDt = 1.0 / 120.0;

private:
    void StepFixed(double dt,
                   const glm::dvec3& wishMoveWorldDir,
                   bool jumpPressed,
                   bool sprintPressed,
                   const Planet& activePlanet);

    bool m_enabled  = false;
    bool m_grounded = false;

    glm::dvec3 m_feetPos{ 0.0 };
    glm::dvec3 m_prevFeetPos{ 0.0 };
    glm::dvec3 m_prevUpDir{ 0.0, 1.0, 0.0 };
    glm::dvec3 m_smoothedEyePos{ 0.0 };
    glm::dvec3 m_upDir{ 0.0, 1.0, 0.0 };
    glm::dvec3 m_groundNormal{ 0.0, 1.0, 0.0 };
    glm::dvec3 m_smoothedUp{ 0.0, 1.0, 0.0 };
    glm::dvec3 m_forwardTangent{ 0.0, 0.0, -1.0 };

    double m_verticalSpeed = 0.0;
    double m_accumulator = 0.0;
    double m_stand = 1.0;
    double m_airTime = 1.0;
    double m_dbgAbove = 0.0;
    double m_dbgNormDot = 1.0;
    float  m_pitchDeg = 0.0f;
    bool   m_firstMouse = true;
    double m_lastMouseX = 0.0;
    double m_lastMouseY = 0.0;
};

} // namespace Planets
