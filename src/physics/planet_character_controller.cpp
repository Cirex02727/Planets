#include "plpch.h"
#include "planet_character_controller.h"

namespace Planets {

namespace {
glm::dvec3 EvalRawGradient(const DensityField& sdf, const glm::dvec3& p, double step) {
	double h = step * 0.5;
	double dx = sdf.Evaluate(p + glm::dvec3(h, 0, 0), 0) - sdf.Evaluate(p - glm::dvec3(h, 0, 0), 0);
	double dy = sdf.Evaluate(p + glm::dvec3(0, h, 0), 0) - sdf.Evaluate(p - glm::dvec3(0, h, 0), 0);
	double dz = sdf.Evaluate(p + glm::dvec3(0, 0, h), 0) - sdf.Evaluate(p - glm::dvec3(0, 0, h), 0);
	return glm::dvec3(-dx, -dy, -dz) / step;
}

struct Contact {
	bool hit = false;
	glm::dvec3 normal{ 0.0 };
};

double MetricPenetration(const DensityField& sdf, const glm::dvec3& center, double radius,
                         double gradStep, const glm::dvec3& fallbackN, glm::dvec3& outNormal) {
	outNormal = fallbackN;
	double d = sdf.Evaluate(center, 0);
	if (d < -(radius + 1.0) * 16.0) return -1e9;
	glm::dvec3 g = EvalRawGradient(sdf, center, gradStep);
	double gl = glm::length(g);
	if (gl > 1e-6) outNormal = g / gl;
	double metric = (gl > 0.1) ? (d / gl) : d;
	return radius + metric;
}

enum class PushMode {
	Full,
	Horizontal,
	Head
};

Contact ResolveSphere(const DensityField& sdf, glm::dvec3& localFeet, const glm::dvec3& up,
                      double height, double radius, double gradStep, PushMode mode) {
	Contact c;
	for (int iter = 0; iter < 6; ++iter) {
		glm::dvec3 n;
		double pen = MetricPenetration(sdf, localFeet + up * height, radius, gradStep, up, n);
		if (pen <= 0.001) break;

		glm::dvec3 push = n * pen;
		const double nUp = glm::dot(n, up);
		const bool horizontalOnly = (mode == PushMode::Horizontal) ||
		                            (mode == PushMode::Head && nUp > -0.5);
		if (horizontalOnly) {
			push -= up * glm::dot(push, up);
		}
		localFeet += push;
		c.hit = true;
		c.normal = n;
	}
	return c;
}
}

void PlanetCharacterController::SetEnabled(bool enabled, Camera& camera, const Planet* nearestPlanet) {
	if (m_enabled == enabled) return;
	m_enabled = enabled;
	m_firstMouse = true;
	m_verticalSpeed = 0.0;
	m_grounded = false;
	m_accumulator = 0.0;
	m_stand = 1.0;
	m_airTime = 1.0;

	if (m_enabled && nearestPlanet != nullptr) {
		const auto& cfg = nearestPlanet->GetConfig();
		glm::dvec3 radial = camera.GetPosition() - cfg.worldPosition;
		double len = glm::length(radial);
		m_upDir = (len > 1e-6) ? (radial / len) : glm::dvec3(0.0, 1.0, 0.0);
		m_groundNormal = m_upDir;

		double altFromMean = len - cfg.planetRadius;
		if (altFromMean < 50'000.0) {
			// Se la camera e' gia' in una cavita' sotterranea (sotto la superficie e in aria) restiamo li':
			// GetSurfacePoint lancia il raggio dal cielo e ci teletrasporterebbe sulla superficie in cima.
			const glm::dvec3 surfacePt = nearestPlanet->GetSurfacePoint(m_upDir, 0.05);
			const double surfaceR = glm::length(surfacePt - cfg.worldPosition);
			const glm::dvec3 candidateFeet = camera.GetPosition() - m_upDir * static_cast<double>(eyeHeight);
			const bool belowSurface = len < surfaceR - 1.0;
			const bool feetInAir = nearestPlanet->GetDensityField().Evaluate(candidateFeet - cfg.worldPosition, 0) < 0.0;
			if (belowSurface && feetInAir) {
				m_feetPos = candidateFeet;
			} else {
				m_feetPos = surfacePt;
				// Aggiorna la normale radiale esatta sul punto di atterraggio
				glm::dvec3 newRadial = m_feetPos - cfg.worldPosition;
				double newLen = glm::length(newRadial);
				if (newLen > 1e-6) m_upDir = newRadial / newLen;
			}
		} else {
			m_feetPos = camera.GetPosition() - m_upDir * static_cast<double>(eyeHeight);
		}

		m_smoothedUp = m_upDir;
		m_prevFeetPos = m_feetPos;
		m_prevUpDir = m_upDir;

		// Proietta lo sguardo della camera sull'orizzonte radiale del pianeta
		glm::dvec3 camFwd = glm::dvec3(camera.GetForward());
		double sinPitch = glm::clamp(glm::dot(camFwd, m_upDir), -0.95, 0.95);
		glm::dvec3 projFwd = camFwd - m_upDir * sinPitch;

		if (glm::length(projFwd) < 1e-4) {
			glm::dvec3 ref = (std::abs(m_upDir.y) < 0.9) ? glm::dvec3(0.0, 1.0, 0.0) : glm::dvec3(1.0, 0.0, 0.0);
			projFwd = glm::cross(ref, m_upDir);
			m_pitchDeg = -10.0f;
		} else {
			m_pitchDeg = static_cast<float>(glm::degrees(std::asin(sinPitch)));
		}
		m_forwardTangent = glm::normalize(projFwd);

		m_smoothedEyePos = m_feetPos + m_upDir * static_cast<double>(eyeHeight);
		camera.SetPosition(m_smoothedEyePos);

		glm::dvec3 rightTangent = glm::normalize(glm::cross(m_forwardTangent, m_upDir));
		glm::dmat4 pitchRot = glm::rotate(glm::dmat4(1.0), glm::radians(static_cast<double>(m_pitchDeg)), rightTangent);
		glm::vec3 lookDir = glm::normalize(glm::vec3(pitchRot * glm::dvec4(m_forwardTangent, 0.0)));
		camera.SetOrientation(lookDir, glm::vec3(m_upDir));
	}
}

void PlanetCharacterController::StepFixed(double dt,
        const glm::dvec3& wishMoveWorldDir,
        bool jumpPressed,
        bool sprintPressed,
        const Planet& activePlanet) {
	const auto& cfg = activePlanet.GetConfig();
	const auto& sdf = activePlanet.GetDensityField();

	constexpr double footRadius = 0.35;
	constexpr double midRadius  = 0.35;
	constexpr double headRadius = 0.30;
	constexpr double minStand   = 0.55;
	constexpr double crouchRate = 3.0;
	const double midHeight  = 0.95 * m_stand;
	const double headHeight = (static_cast<double>(eyeHeight) - 0.05) * m_stand;
	const double gradStep = cfg.baseVoxelSize * 2.0;

	const bool wasGrounded = m_grounded || m_airTime < 0.10;

	// 1. Verticale radiale pura dal nucleo del pianeta/asteroide
	glm::dvec3 newUp = glm::normalize(m_feetPos - cfg.worldPosition);
	m_forwardTangent -= newUp * glm::dot(m_forwardTangent, newUp);
	if (glm::length(m_forwardTangent) < 1e-6) {
		glm::dvec3 ref = (std::abs(newUp.y) < 0.9) ? glm::dvec3(0.0, 1.0, 0.0) : glm::dvec3(1.0, 0.0, 0.0);
		m_forwardTangent = glm::cross(ref, newUp);
	}
	m_forwardTangent = glm::normalize(m_forwardTangent);
	m_upDir = newUp;

	// 2. Salto puro lungo l'asse radiale dal nucleo del pianeta (m_upDir)
	if (m_grounded && jumpPressed && m_stand > 0.95) {
		m_verticalSpeed = static_cast<double>(jumpSpeed);
		m_grounded = false;
		m_airTime = 1.0;
	}

	// 3. Movimento orizzontale sul piano tangente alla sfera (proiettato sul pendio solo se a terra)
	if (glm::length(wishMoveWorldDir) > 1e-6) {
		glm::dvec3 tangentMove = wishMoveWorldDir - m_upDir * glm::dot(wishMoveWorldDir, m_upDir);
		if (glm::length(tangentMove) > 1e-6) {
			tangentMove = glm::normalize(tangentMove);

			if (m_grounded) {
				glm::dvec3 liveNormal;
				MetricPenetration(sdf, (m_feetPos - cfg.worldPosition) + m_upDir * footRadius,
				                  footRadius, gradStep, m_upDir, liveNormal);
				if (glm::dot(liveNormal, m_upDir) > 0.30) {
					m_groundNormal = liveNormal;
					glm::dvec3 slopeMove = tangentMove - m_groundNormal * glm::dot(tangentMove, m_groundNormal);
					if (glm::length(slopeMove) > 1e-6) {
						tangentMove = glm::normalize(slopeMove);
					}
				}
			}

			double speed = static_cast<double>(walkSpeed) * (sprintPressed ? static_cast<double>(sprintMult) : 1.0);
			m_feetPos += tangentMove * speed * dt;
		}
	}

	// 4. Gravità radiale pura verso il nucleo del pianeta (m_upDir)
	if (m_grounded) {
		m_verticalSpeed = 0.0;
	} else {
		m_verticalSpeed -= cfg.surfaceGravity * dt;
		m_feetPos += m_upDir * m_verticalSpeed * dt;
	}

	// 5. Collisione a 3 sfere allineata alla verticale radiale (m_upDir)
	glm::dvec3 localFeet = m_feetPos - cfg.worldPosition;
	bool hitGround = false;

	for (int pass = 0; pass < 2; ++pass) {
		Contact ch = ResolveSphere(sdf, localFeet, m_upDir, headHeight, headRadius, gradStep, PushMode::Head);
		if (ch.hit && glm::dot(ch.normal, m_upDir) < -0.5 && m_verticalSpeed > 0.0) {
			m_verticalSpeed = 0.0;
		}
		ResolveSphere(sdf, localFeet, m_upDir, midHeight, midRadius, gradStep, PushMode::Horizontal);
		Contact cf = ResolveSphere(sdf, localFeet, m_upDir, footRadius, footRadius, gradStep, PushMode::Full);
		if (cf.hit && glm::dot(cf.normal, m_upDir) > 0.30) {
			hitGround = true;
			m_groundNormal = cf.normal;
			if (m_verticalSpeed < 0.0) m_verticalSpeed = 0.0;
		}
	}

	// 5b. Accucciamento automatico (crateri stretti e grotte)
	{
		glm::dvec3 n;
		double headPen = MetricPenetration(sdf, localFeet + m_upDir * headHeight, headRadius, gradStep, m_upDir, n);
		if (headPen > 0.01) {
			m_stand = std::max(minStand, m_stand - crouchRate * dt);
		} else if (m_stand < 1.0) {
			double target = std::min(1.0, m_stand + crouchRate * dt);
			double hTarget = (static_cast<double>(eyeHeight) - 0.05) * target;
			double pen = MetricPenetration(sdf, localFeet + m_upDir * hTarget, headRadius, gradStep, m_upDir, n);
			if (pen <= 0.0) m_stand = target;
		}
	}

	// 6. Ground check / snap lungo la verticale radiale m_upDir
	if (m_verticalSpeed <= 0.05) {
		if (hitGround) {
			m_grounded = true;
		} else {
			const double maxDrop = wasGrounded ? 2.5 : 0.12;
			const glm::dvec3 feetBeforeSnap = localFeet;
			bool snapped = false;
			double totalDrop = 0.0;

			for (int it = 0; it < 4; ++it) {
				glm::dvec3 nD;
				double pen = MetricPenetration(sdf, localFeet + m_upDir * footRadius, footRadius, gradStep, m_upDir, nD);
				double above = -pen;
				double nd = glm::dot(nD, m_upDir);
				                if (it == 0 && m_airTime == 0.0) {
                    m_dbgAbove = above;
                    m_dbgNormDot = nd;
                }

                if (above <= 0.02) {
                    snapped = true;
                    m_groundNormal = nD;
                    break;
                }
                if (nd <= 0.30) break;
                double vdrop = above / nd;
                if (totalDrop + vdrop > maxDrop) break;
                localFeet -= m_upDir * vdrop;
                totalDrop += vdrop;
            }

            if (snapped) {
                m_grounded = true;
                m_verticalSpeed = 0.0;
            } else {
                localFeet = feetBeforeSnap;
                m_grounded = false;
                m_groundNormal = m_upDir;
            }
        }
    } else {
        m_grounded = false;
        m_groundNormal = m_upDir;
    }

    m_airTime = m_grounded ? 0.0 : (m_airTime + dt);
    m_feetPos = cfg.worldPosition + localFeet;
}

void PlanetCharacterController::StepPhysics(float deltaTime,
                                            const glm::dvec3& wishMoveWorldDir,
                                            bool jumpPressed,
                                            bool sprintPressed,
                                            const Planet& activePlanet) {
    int subSteps = std::max(1, static_cast<int>(std::ceil(static_cast<double>(deltaTime) / kFixedDt)));
    double dt = static_cast<double>(deltaTime) / static_cast<double>(subSteps);
    for (int s = 0; s < subSteps; ++s) {
        StepFixed(dt, wishMoveWorldDir, jumpPressed && s == 0, sprintPressed, activePlanet);
    }
}

void PlanetCharacterController::OnUpdate(GLFWwindow* window,
                                         float deltaTime,
                                         bool viewportHovered,
                                         Camera& camera,
                                         const Planet& activePlanet) {
    if (!m_enabled) return;

    // 1. Asse verticale della camera allineato al vettore radiale dal nucleo del pianeta (m_upDir)
    double upLerpAlpha = 1.0 - std::exp(-16.0 * static_cast<double>(deltaTime));
    m_smoothedUp = glm::normalize(glm::mix(m_smoothedUp, m_upDir, upLerpAlpha));

    m_forwardTangent -= m_smoothedUp * glm::dot(m_forwardTangent, m_smoothedUp);
    if (glm::length(m_forwardTangent) < 1e-6) {
        glm::dvec3 ref = (std::abs(m_smoothedUp.y) < 0.9) ? glm::dvec3(0.0, 1.0, 0.0) : glm::dvec3(1.0, 0.0, 0.0);
        m_forwardTangent = glm::cross(ref, m_smoothedUp);
    }
    m_forwardTangent = glm::normalize(m_forwardTangent);

    glm::dvec3 rightTangent = glm::normalize(glm::cross(m_forwardTangent, m_smoothedUp));

    // 2. Rotazione visuale (tasto destro trascinato nella viewport) attorno alla verticale radiale
    if (viewportHovered && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        double mx, my;
        glfwGetCursorPos(window, &mx, &my);
        if (m_firstMouse) {
            m_lastMouseX = mx;
            m_lastMouseY = my;
            m_firstMouse = false;
        }
        float dx = static_cast<float>(mx - m_lastMouseX) * 0.12f;
        float dy = static_cast<float>(m_lastMouseY - my) * 0.12f;
        m_lastMouseX = mx;
        m_lastMouseY = my;

        glm::dmat4 yawRot = glm::rotate(glm::dmat4(1.0), glm::radians(static_cast<double>(-dx)), m_smoothedUp);
        m_forwardTangent = glm::normalize(glm::dvec3(yawRot * glm::dvec4(m_forwardTangent, 0.0)));
        rightTangent = glm::normalize(glm::cross(m_forwardTangent, m_smoothedUp));

        m_pitchDeg = glm::clamp(m_pitchDeg + dy, -85.0f, 85.0f);
    } else {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        m_firstMouse = true;
    }

    // 3. Input WASD + Salto + Corsa
    glm::dvec3 wishDir(0.0);
    bool jumpPressed = false;
    bool sprintPressed = false;

    if (viewportHovered) {
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) wishDir += m_forwardTangent;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) wishDir -= m_forwardTangent;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) wishDir += rightTangent;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) wishDir -= rightTangent;
        jumpPressed = (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS);
        sprintPressed = (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS);
    }

    // 4. Fisica a passo fisso (120 Hz)
    m_accumulator += std::min(static_cast<double>(deltaTime), 0.1);
    int steps = 0;
    while (m_accumulator >= kFixedDt && steps < 16) {
        m_prevFeetPos = m_feetPos;
        m_prevUpDir = m_upDir;
        StepFixed(kFixedDt, wishDir, jumpPressed, sprintPressed, activePlanet);
        jumpPressed = false;
        m_accumulator -= kFixedDt;
        ++steps;
    }
    if (steps == 16) m_accumulator = 0.0;

    // 5. Interpolazione posizione occhi e allineamento camera alla verticale radiale del nucleo
    double alpha = m_accumulator / kFixedDt;
    glm::dvec3 renderFeet = glm::mix(m_prevFeetPos, m_feetPos, alpha);
    glm::dvec3 targetEye = renderFeet + m_smoothedUp * (static_cast<double>(eyeHeight) * m_stand);

    if (glm::distance(m_smoothedEyePos, targetEye) > 10.0) {
        m_smoothedEyePos = targetEye;
    } else {
        glm::dvec3 delta = targetEye - m_smoothedEyePos;
        double rise = glm::dot(delta, m_smoothedUp);
        glm::dvec3 horiz = delta - m_smoothedUp * rise;
        double smoothAlpha = 1.0 - std::exp(-22.0 * static_cast<double>(deltaTime));
        double applied = (rise > 0.08) ? (rise - 0.08) + 0.08 * smoothAlpha
                                       : rise * smoothAlpha;
        m_smoothedEyePos += horiz + m_smoothedUp * applied;
    }

    camera.SetPosition(m_smoothedEyePos);
    rightTangent = glm::normalize(glm::cross(m_forwardTangent, m_smoothedUp));
    glm::dmat4 pitchRot = glm::rotate(glm::dmat4(1.0), glm::radians(static_cast<double>(m_pitchDeg)), rightTangent);
    glm::vec3 lookDir = glm::normalize(glm::vec3(pitchRot * glm::dvec4(m_forwardTangent, 0.0)));
    camera.SetOrientation(lookDir, glm::vec3(m_smoothedUp));
}

} // namespace Planets
