#include "plpch.h"
#include "physics_validator.h"

#include "physics/planet_character_controller.h"

namespace Planets {

bool PhysicsValidator::RunFullReport() {
    PL_CORE_INFO("==========================================================");
    PL_CORE_INFO("[PHYSICS & RAYCAST CLI TEST] Verifica Gravita' Radiale e Zero-Bumping...");

    PlanetConfig cfg;
    cfg.id = 77;
    cfg.worldPosition    = { 0.0, 0.0, 0.0 };
    cfg.planetRadius     = 100'000'000.0; // 100.000 km
    cfg.minCaveRadius    = 99'990'000.0;
    cfg.maxNoiseAmp      = 3'500.0;
    cfg.baseVoxelSize    = 0.5;
    cfg.octaves          = 3;
    cfg.surfaceGravity   = 9.81;
    cfg.giantBufferBytes = 16ULL * 1024 * 1024;

    Planet planet(cfg);
    Camera cam(45.0f, 16.0f / 9.0f, 0.5f, 500000000.0f);

    // 1. Verifica GetSurfacePoint e Raycast stabile a 100.000 km
    glm::dvec3 spawnAbove = planet.GetSurfacePoint({ 0.0, 0.0, 1.0 }, 8.0);
    auto hitDown = planet.Raycast(spawnAbove, { 0.0, 0.0, -1.0 }, 50.0);
    if (!hitDown.hit || std::abs(hitDown.distance - 8.0) > 0.2) {
        PL_CORE_ERROR("[FAIL] Raycast a 100.000 km impreciso! Hit={}, dist={}", hitDown.hit, hitDown.distance);
        return false;
    }
    PL_CORE_INFO("[PASS] Raycast SDF a 100.000 km preciso (dist = {:.3f} m).", hitDown.distance);

    // 2. Test caduta libera e atterraggio
    cam.SetPosition(spawnAbove);
    PlanetCharacterController controller;
    controller.SetEnabled(true, cam, &planet);

    // Simula 3 secondi (180 frame a 60 FPS) di caduta fino all'atterraggio
    for (int i = 0; i < 180; ++i) {
        controller.StepPhysics(1.0f / 60.0f, { 0.0, 0.0, 0.0 }, false, false, planet);
    }

    if (!controller.IsGrounded()) {
        PL_CORE_ERROR("[FAIL] Il controller non risulta A TERRA dopo l'atterraggio!");
        return false;
    }
    PL_CORE_INFO("[PASS] Atterraggio completato: IsGrounded = TRUE.");

    // 3. Test Zero-Bumping: cammina per 120 frame (2 secondi) su terreno ondulato e conta eventuali rimbalzi
    int airborneFrames = 0;
    for (int i = 0; i < 120; ++i) {
        controller.StepPhysics(1.0f / 60.0f, { 1.0, 0.2, 0.0 }, false, true, planet);
        if (!controller.IsGrounded()) {
            airborneFrames++;
            if (airborneFrames == 1) {
                PL_CORE_INFO("  [diag] frame {}: vel={:.3f} above={:.3f} m normDot={:.3f} stand={:.2f}", i,
                             controller.GetVerticalSpeed(), controller.GetDebugAbove(),
                             controller.GetDebugNormalDot(), controller.GetStandFactor());
            }
        }
    }

    PL_CORE_INFO("Camminata 120 frame: frame in aria (bumping) = {} / 120", airborneFrames);
    if (airborneFrames > 0) {
        PL_CORE_ERROR("[FAIL] Rilevato bumping durante la camminata ({} frame staccato dal suolo)!", airborneFrames);
        return false;
    }
    PL_CORE_INFO("[PASS] Zero-Bumping verificato: 100% aderenza al terreno!");

    // 4. Test Salto
    controller.StepPhysics(1.0f / 60.0f, { 0.0, 0.0, 0.0 }, true, false, planet);
    if (controller.IsGrounded() || controller.GetVerticalSpeed() <= 0.0) {
        PL_CORE_ERROR("[FAIL] Il salto non ha staccato il giocatore da terra! grounded={} vel={:.3f} stand={:.2f}", controller.IsGrounded(), controller.GetVerticalSpeed(), controller.GetStandFactor());
        return false;
    }
    PL_CORE_INFO("[PASS] Salto radiale attivo (vel = {:.2f} m/s).", controller.GetVerticalSpeed());

    // 5. Test Grotta Scavata (Terraforming + Collisione)
    MeshJobSystem dummyJobs(1);
    glm::dvec3 caveCenter = hitDown.globalHitPos - glm::dvec3(0.0, 0.0, 4.0); // 4m sottoterra
    planet.Terraform(caveCenter, 3.5, -40.0f, dummyJobs);

    cam.SetPosition(caveCenter + glm::dvec3(0.0, 0.0, 0.5));
    PlanetCharacterController caveController;
    caveController.SetEnabled(true, cam, &planet);
    for (int i = 0; i < 60; ++i) {
        caveController.StepPhysics(1.0f / 60.0f, { 0.0, 0.0, 0.0 }, false, false, planet);
    }

    double distFromCaveCenter = glm::distance(caveController.GetFeetPosition(), caveCenter);
    // Pavimento della cavita': piedi SOTTO il centro. Un giocatore espulso in superficie starebbe a ~ +4 m.
    const glm::dvec3 caveUp = glm::normalize(caveCenter - cfg.worldPosition);
    const double feetAlongUp = glm::dot(caveController.GetFeetPosition() - caveCenter, caveUp);
    PL_CORE_INFO("  [diag grotta] grounded={} feetAlongUp={:.3f} m dist={:.3f} m",
                 caveController.IsGrounded(), feetAlongUp, distFromCaveCenter);
    if (!caveController.IsGrounded() || feetAlongUp > 0.0 || distFromCaveCenter > 5.0) {
        PL_CORE_ERROR("[FAIL] Il giocatore nella grotta scavata e' stato espulso fuori (dist = {:.2f} m)!", distFromCaveCenter);
        return false;
    }
    PL_CORE_INFO("[PASS] Camminata dentro grotta scavata verificata (Grounded = TRUE, dist = {:.2f} m)!", distFromCaveCenter);

    PL_CORE_INFO("==========================================================\n");
    return true;
}

} // namespace Planets
