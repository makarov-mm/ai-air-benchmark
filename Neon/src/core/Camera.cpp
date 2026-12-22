#include "Camera.h"
#include <cmath>
#include <algorithm>

namespace bw {

CameraController::CameraController() = default;

void CameraController::TogglePrimaryMode() {
    m_primaryMode = (m_primaryMode == CameraMode::Chase) ? CameraMode::Cowling : CameraMode::Chase;
    m_historyCut = true;
}

void CameraController::SetMode(CameraMode mode) {
    if (m_primaryMode != mode) {
        m_primaryMode = mode;
        m_historyCut = true;
    }
}

void CameraController::Reset(const Aircraft& player, float aspect) {
    m_primaryMode = CameraMode::Chase;
    m_rearHeld = false;
    m_prevRearHeld = false;
    m_distScale = 1.0f;
    m_trauma = 0.0f;
    m_posVel = {0.0f, 0.0f, 0.0f};
    m_historyCut = true;
    m_initialized = true;
    m_aftermathAngle = 0.0f;

    // Portrait framing pulls camera back so full wingspan stays clearly visible inside narrow viewport
    float portraitBackoff = (aspect < 1.0f) ? Clamp(1.22f / std::max(0.45f, aspect), 1.0f, 1.72f) : 1.0f;
    Vec3 fwd = player.rot.Forward();
    Vec3 up  = player.rot.Up();

    // Exact spec framing: ~15.4 m behind, ~4.15 m above, looking 12 m ahead -> ~43% width, ~62% height at 16:9!
    m_pos = player.pos - fwd * (15.4f * portraitBackoff) + up * (4.15f * (0.78f + 0.22f * portraitBackoff));
    m_target = player.pos + fwd * 12.0f;
    m_up = {0.0f, 1.0f, 0.0f};
    m_rot = Quat::LookRotation(m_target - m_pos, m_up);
    m_fovYRad = ((aspect < 1.0f) ? 56.0f : 50.0f) * kDegToRad;
}

void CameraController::Update(float dt, float simTimeSec, const World& world, const Aircraft& player,
                              float renderAlpha, float aspect, bool aftermathMode, const Vec3& aftermathFocus) {
    if (!m_initialized) {
        Reset(player, aspect);
    }

    if (m_rearHeld != m_prevRearHeld) {
        m_historyCut = true;
        m_prevRearHeld = m_rearHeld;
    }

    float safeDt = Clamp(dt, 0.0f, 0.05f);
    Vec3 acPos = player.RenderPos(renderAlpha);
    Quat acRot = player.RenderRot(renderAlpha);
    Vec3 acFwd = acRot.Forward();
    Vec3 acUp  = acRot.Up();
    Vec3 acRight = acRot.Right();

    // Decay trauma smoothly; add subtle runway roll rumble & stall buffet
    m_trauma = std::max(0.0f, m_trauma - safeDt * 1.85f);
    float rumble = 0.0f;
    if (player.WeightOnWheels() && player.groundSpeed > 6.0f) {
        float rough = player.onRunway ? 0.035f : 0.14f;
        rumble = rough * Saturate(player.groundSpeed / 45.0f);
    }
    if (player.stalling) {
        rumble = std::max(rumble, player.stallBuffet * 0.12f);
    }

    // Modest FOV increase with speed (50 -> 57 deg in landscape, 56 -> 62 deg in portrait)
    float baseFovDeg = (aspect < 1.0f) ? 56.0f : 50.0f;
    float speedT = Saturate((player.trueAirspeed - 45.0f) / 120.0f);
    float targetFovDeg = baseFovDeg + 6.5f * speedT;
    if (m_primaryMode == CameraMode::Cowling && !m_rearHeld) {
        targetFovDeg = ((aspect < 1.0f) ? 60.0f : 52.0f) + 4.0f * speedT;
    }
    m_fovYRad += (targetFovDeg * kDegToRad - m_fovYRad) * DampFactor(7.0f, safeDt);

    if (aftermathMode) {
        // Gentle orbiting aftermath view around crash/breakup site (up to 4 s)
        m_aftermathAngle += safeDt * 0.35f;
        float r = 42.0f;
        Vec3 desiredPos = aftermathFocus + Vec3{std::sin(m_aftermathAngle) * r, 16.0f, std::cos(m_aftermathAngle) * r};
        float minH = world.GetSurfaceHeight(desiredPos.x, desiredPos.z) + 4.0f;
        desiredPos.y = std::max(desiredPos.y, minH);
        m_pos = Lerp(m_pos, desiredPos, DampFactor(4.0f, safeDt));
        m_target = Lerp(m_target, aftermathFocus + Vec3{0.0f, 3.0f, 0.0f}, DampFactor(6.0f, safeDt));
        m_up = {0.0f, 1.0f, 0.0f};
        m_rot = Quat::LookRotation(m_target - m_pos, m_up);
        return;
    }

    if (m_rearHeld) {
        // Hold V: look directly backward over the tail; snap back cleanly on release
        float portraitBackoff = (aspect < 1.0f) ? 1.35f : 1.0f;
        m_pos = acPos + acFwd * (8.5f * portraitBackoff) + acUp * 2.8f;
        m_target = acPos - acFwd * 60.0f;
        // Blend aircraft up & world up continuously
        Vec3 blendUp = NormalizeOr(Lerp({0.0f, 1.0f, 0.0f}, acUp, 0.45f), acUp);
        m_up = blendUp;
        m_rot = Quat::LookRotation(m_target - m_pos, m_up);
    } else if (m_primaryMode == CameraMode::Cowling) {
        // Forward view directly above the upper engine cowling (ahead of windscreen!) showing nose ring, subtle prop disk & unobstructed gunsight
        m_pos = acPos + acRot.Rotate({0.0f, 0.86f, -1.68f});
        m_target = acPos + acRot.Rotate({0.0f, 0.72f, -300.0f});
        m_up = acUp;
        m_rot = acRot;
    } else {
        // Primary Chase Camera: continuous quaternion smoothing with ~45% roll follow & no Euler flips!
        float portraitBackoff = (aspect < 1.0f) ? Clamp(1.22f / std::max(0.45f, aspect), 1.0f, 1.72f) : 1.0f;

        // Compute continuous "45% roll follow" camera up vector without Euler discontinuities:
        // Project world-up onto the plane perpendicular to aircraft forward; blend smoothly by roll weight,
        // and fade world-up influence smoothly near vertical nose pitch (loops!) so there is NEVER a horizon flip!
        Vec3 worldUp{0.0f, 1.0f, 0.0f};
        Vec3 projWorldUp = worldUp - acFwd * Dot(worldUp, acFwd);
        float projLen = projWorldUp.Length();
        Vec3 targetUp = acUp;
        if (projLen > 0.08f) {
            Vec3 horizonUp = projWorldUp / projLen;
            // Maintain continuity when inverted through the top of a loop by using sign against current camera up!
            float uprightness = Saturate((projLen - 0.12f) / 0.40f);
            float invCheck = Dot(horizonUp, acUp);
            // When upright (ordinary banking), blend 55% horizonUp + 45% acUp (= 45% roll follow!).
            // When inverted or passing vertical in a loop, smoothly follow aircraft up continuously!
            float rollHorizonWeight = 0.55f * uprightness * SmoothStep(-0.15f, 0.45f, invCheck);
            targetUp = NormalizeOr(Lerp(acUp, horizonUp, rollHorizonWeight), acUp);
        }

        // Short velocity look-ahead (clamped so aiming stays rock-steady)
        Vec3 lookAhead = player.vel * 0.06f;
        if (lookAhead.LengthSq() > 36.0f) lookAhead = Normalize(lookAhead) * 6.0f;

        Vec3 desiredTarget = acPos + acFwd * 12.0f + lookAhead * 0.35f;
        float backDist = 15.4f * portraitBackoff;
        float upDist   = 4.15f * (0.80f + 0.20f * portraitBackoff);

        // Ideal chase orientation & position
        Vec3 idealPos = acPos - acFwd * backDist + targetUp * upDist - lookAhead * 0.15f;

        // Resolve obstacles / terrain / water between aircraft and camera, smoothly restoring distance
        float desiredScale = 1.0f;
        float hitT = 1.0f;
        Vec3 hitP{}, hitN{};
        if (world.RaycastTerrain(acPos + acUp * 1.2f, idealPos, hitT, hitP, hitN)) {
            desiredScale = std::min(desiredScale, Clamp(hitT * 0.88f, 0.35f, 1.0f));
        }
        if (world.RaycastScenery(acPos + acUp * 1.2f, idealPos, hitT, hitP, hitN)) {
            desiredScale = std::min(desiredScale, Clamp(hitT * 0.88f, 0.35f, 1.0f));
        }
        float restoreRate = (desiredScale < m_distScale) ? 24.0f : 3.5f;
        m_distScale += (desiredScale - m_distScale) * DampFactor(restoreRate, safeDt);

        Vec3 resolvedPos = Lerp(acPos + acUp * 1.4f, idealPos, m_distScale);
        // Never dip below terrain or water
        float minCamY = world.GetSurfaceHeight(resolvedPos.x, resolvedPos.z) + 1.85f;
        if (resolvedPos.y < minCamY) {
            resolvedPos.y = minCamY;
        }

        if (m_historyCut || safeDt <= 1e-6f) {
            m_pos = resolvedPos;
            m_posVel = {0.0f, 0.0f, 0.0f};
            m_target = desiredTarget;
            m_up = targetUp;
            m_rot = Quat::LookRotation(m_target - m_pos, m_up);
        } else {
            // Critically damped spring for camera position (omega_n = 15 rad/s -> crisp, zero aiming lag!)
            constexpr float wn = 15.0f;
            Vec3 x = m_pos - resolvedPos;
            Vec3 v = m_posVel;
            float e = std::exp(-wn * safeDt);
            Vec3 newX = (x + (v + x * wn) * safeDt) * e;
            Vec3 newV = (v - (v + x * wn) * (wn * safeDt)) * e;
            m_pos = resolvedPos + newX;
            m_posVel = newV;

            // Clamp smoothed position above terrain/water as well
            float smoothMinY = world.GetSurfaceHeight(m_pos.x, m_pos.z) + 1.6f;
            if (m_pos.y < smoothMinY) m_pos.y = smoothMinY;

            // Prompt target & quaternion orientation follow
            m_target = Lerp(m_target, desiredTarget, DampFactor(18.0f, safeDt));
            Quat desiredRot = Quat::LookRotation(m_target - m_pos, targetUp);
            m_rot = Slerp(m_rot, desiredRot, DampFactor(14.0f, safeDt));
            m_up = m_rot.Up();
        }
    }

    // Apply brief, restrained trauma + ground/stall shake
    float shakeAmp = (m_trauma * m_trauma * 0.28f) + rumble;
    if (shakeAmp > 0.001f) {
        float sx = std::sin(simTimeSec * 47.3f) * shakeAmp;
        float sy = std::cos(simTimeSec * 53.7f) * shakeAmp * 0.85f;
        float rollShake = std::sin(simTimeSec * 41.1f) * shakeAmp * 0.025f;
        m_pos += acRight * sx + m_up * sy;
        m_target += acRight * (sx * 1.4f) + m_up * (sy * 1.4f);
        m_up = Normalize(m_up + acRight * rollShake);
    }
}

} // namespace bw
