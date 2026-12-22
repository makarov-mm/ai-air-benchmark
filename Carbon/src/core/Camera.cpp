#include "core/Camera.h"

namespace bw {

CameraSystem::CameraSystem() = default;

static Quat ComputeTargetChaseOrientation(const Quat& acRot) {
    // Follow pitch & yaw promptly, and follow ~45% of roll during ordinary banking,
    // while using continuous quaternion slerp toward full aircraft up during vertical loops & inverted flight
    // so there are ZERO Euler discontinuities or sudden horizon flips!
    Vec3 acFwd = acRot.Forward();
    Vec3 acUp = acRot.Up();

    // Upright reference orientation sharing aircraft's forward direction when near level flight
    float verticality = std::fabs(acFwd.y); // 0 in level flight, 1 in pure vertical climb/dive
    float invertedness = SmoothStep(0.15f, -0.35f, acUp.y); // Smoothly blends to full aircraft roll when going inverted!
    float fullRollBlend = Saturate(std::max(SmoothStep(0.68f, 0.96f, verticality), invertedness * 0.85f));

    Vec3 worldUpRef{0.0f, 1.0f, 0.0f};
    // Project world up perpendicular to acFwd
    Vec3 levelUp = worldUpRef - acFwd * worldUpRef.Dot(acFwd);
    float levelUpLen = levelUp.Length();
    if (levelUpLen < 1e-4f) {
        return acRot;
    }
    levelUp = levelUp / levelUpLen;

    // 45% roll blend in ordinary upright banking, seamlessly transitioning to continuous body frame in loops!
    float rollFollow = Lerp(0.45f, 1.0f, fullRollBlend);
    Quat levelQuat = Quat::LookRotation(acFwd, levelUp);
    return Quat::Slerp(levelQuat, acRot, rollFollow);
}

void CameraSystem::Reset(const AircraftState& player, const World& world) {
    m_lookBackward = false;
    m_smoothedOrientation = ComputeTargetChaseOrientation(player.orientation);
    m_currentChaseDist = 15.0f;
    m_posVelocity = {0.0f, 0.0f, 0.0f};
    m_fovYRad = 49.0f * kDegToRad;
    m_shakePhase = 0.0f;
    m_cutHistoryThisFrame = true;

    Vec3 acPos = player.position;
    m_position = acPos + m_smoothedOrientation.Rotate({0.0f, 4.0f, 15.0f});
    float minGround = world.GetSurfaceHeightWorld(m_position.x, m_position.z) + 1.5f;
    if (m_position.y < minGround) m_position.y = minGround;

    Vec3 lookTarget = acPos + m_smoothedOrientation.Rotate({0.0f, 0.45f, -12.0f});
    m_forward = (lookTarget - m_position).Normalized();
    m_right = m_forward.Cross(m_smoothedOrientation.Up()).Normalized();
    m_up = m_right.Cross(m_forward).Normalized();
    m_viewMatrix = Mat4::LookAtRH(m_position, lookTarget, m_up);
    m_initialized = true;
}

void CameraSystem::TogglePrimaryMode() {
    m_primaryMode = (m_primaryMode == CameraMode::Chase) ? CameraMode::Cowling : CameraMode::Chase;
    m_cutHistoryThisFrame = true;
}

void CameraSystem::Update(
    const AircraftState& player,
    const World& world,
    float aspect,
    float shakeImpulse,
    float interpAlpha,
    float dt) {
    if (!m_initialized) {
        Reset(player, world);
    }

    Vec3 acPos = player.InterpolatedPosition(interpAlpha);
    Quat acRot = player.InterpolatedOrientation(interpAlpha);

    // Modest FOV change with speed; adjust distance/FOV cleanly for portrait windows (< 1.0 aspect)
    // so both wingtips remain framed comfortably!
    float speedFactor = SmoothStep(20.0f, 165.0f, player.trueAirspeedMps);
    float baseFovDeg = (m_primaryMode == CameraMode::Cowling && !m_lookBackward)
        ? Lerp(54.0f, 60.0f, speedFactor)
        : Lerp(48.5f, 54.5f, speedFactor);

    float portraitPullback = 1.0f;
    if (aspect < 1.0f) {
        // In portrait (e.g. 1080x1920, aspect=0.5625), pull back chase camera and slightly widen vertical FOV
        // so horizontal FOV frames the 11.4m wingspan without clipping!
        float narrowRatio = Clamp(1.25f / std::max(aspect, 0.35f), 1.0f, 2.35f);
        portraitPullback = Lerp(1.0f, narrowRatio, 0.88f);
        baseFovDeg = std::min(74.0f, baseFovDeg * Lerp(1.0f, 1.24f, Saturate(1.0f - aspect)));
    }
    m_fovYRad = Lerp(m_fovYRad, baseFovDeg * kDegToRad, Saturate(8.0f * dt));

    // Restrained camera shake from rough ground roll, stall buffet, gunfire, damage & explosions
    float roughGroundShake = (player.weightOnWheels && !player.mainWheelsOnRunway)
        ? Saturate(player.groundSpeedMps / 45.0f) * 0.08f
        : (player.weightOnWheels ? Saturate(player.groundSpeedMps / 55.0f) * 0.015f : 0.0f);
    float buffetShake = (!player.weightOnWheels) ? player.stallAmount * 0.05f : 0.0f;
    float totalShake = Clamp(shakeImpulse + roughGroundShake + buffetShake, 0.0f, 0.45f);
    m_shakePhase += dt * 39.0f;
    Vec3 shakeOffsetLocal{
        std::sin(m_shakePhase * 1.13f) * totalShake * 0.14f,
        std::cos(m_shakePhase * 1.47f) * totalShake * 0.12f,
        0.0f
    };

    if (m_lookBackward) {
        // Hold V: Rear view looking directly aft behind the tail!
        m_smoothedOrientation = acRot;
        Vec3 eyeLocal = {0.0f, 1.45f, -0.35f};
        m_position = acPos + acRot.Rotate(eyeLocal + shakeOffsetLocal * 0.3f);
        Vec3 lookTarget = acPos + acRot.Rotate({0.0f, 0.85f, 30.0f});
        m_up = acRot.Up();
        m_forward = (lookTarget - m_position).Normalized();
        m_right = m_forward.Cross(m_up).Normalized();
        m_up = m_right.Cross(m_forward).Normalized();
        m_viewMatrix = Mat4::LookAtRH(m_position, lookTarget, m_up);
        return;
    }

    if (m_primaryMode == CameraMode::Cowling) {
        // Forward view just above upper engine cowling ahead of windscreen: shows navy upper cowling, yellow nose ring, subtle prop disk & unobstructed 300m gunsight!
        m_smoothedOrientation = acRot;
        Vec3 cowlEyeLocal{0.0f, 0.88f, -0.92f};
        m_position = acPos + acRot.Rotate(cowlEyeLocal + shakeOffsetLocal * 0.18f);
        Vec3 convWorld = acPos + acRot.Rotate({0.0f, 0.0f, -300.0f});
        m_up = acRot.Up();
        m_forward = (convWorld - m_position).Normalized();
        m_right = m_forward.Cross(m_up).Normalized();
        m_up = m_right.Cross(m_forward).Normalized();
        m_viewMatrix = Mat4::LookAtRH(m_position, convWorld, m_up);
        return;
    }

    // Primary Third-Person Chase Camera:
    // ~15 m behind and 4 m above CoM, looking toward a point 12 m ahead of the aircraft.
    // At 16:9: frames 11.4m wingspan at ~45% of screen width and fuselage center at ~62.5% of screen height!
    Quat targetCamQuat = ComputeTargetChaseOrientation(acRot);
    float orientRate = 1.0f - std::exp(-11.5f * dt);
    m_smoothedOrientation = Quat::Slerp(m_smoothedOrientation, targetCamQuat, orientRate);

    float nominalBack = 15.0f * portraitPullback;
    float nominalUp = 4.0f * Lerp(1.0f, portraitPullback, 0.38f);

    // Obstacle & terrain/water clearance check between aircraft and ideal camera position
    Vec3 anchorWorld = acPos + m_smoothedOrientation.Rotate({0.0f, 0.8f, 0.0f});
    Vec3 desiredOffsetWorld = m_smoothedOrientation.Rotate({0.0f, nominalUp, nominalBack});
    Vec3 idealCamWorld = acPos + desiredOffsetWorld;

    float safeFrac = 1.0f;
    SegmentHit scenHit{};
    if (world.RaycastScenery(anchorWorld, idealCamWorld, &scenHit, nullptr)) {
        safeFrac = std::min(safeFrac, std::max(0.28f, scenHit.t - 0.06f));
    }
    Vec3 surfHit{};
    if (world.RaycastTerrainAndWater(anchorWorld, idealCamWorld, &surfHit, nullptr, nullptr)) {
        float dTot = (idealCamWorld - anchorWorld).Length();
        if (dTot > 0.1f) {
            safeFrac = std::min(safeFrac, std::max(0.28f, (surfHit - anchorWorld).Length() / dTot - 0.08f));
        }
    }

    float targetDistScale = safeFrac;
    float currentScale = m_currentChaseDist / std::max(nominalBack, 1.0f);
    if (targetDistScale < currentScale) {
        currentScale = Lerp(currentScale, targetDistScale, Saturate(22.0f * dt));
    } else {
        // Restore normal distance smoothly
        currentScale = Lerp(currentScale, targetDistScale, Saturate(5.0f * dt));
    }
    m_currentChaseDist = currentScale * nominalBack;

    // Short velocity look-ahead while keeping aircraft strictly anchored in frame
    Vec3 velLookAhead = player.velocity * 0.014f;
    Vec3 targetPosWorld = acPos + m_smoothedOrientation.Rotate({0.0f, nominalUp * currentScale, m_currentChaseDist}) - velLookAhead;
    float minSurfaceY = world.GetSurfaceHeightWorld(targetPosWorld.x, targetPosWorld.z) + 1.35f;
    if (targetPosWorld.y < minSurfaceY) {
        targetPosWorld.y = minSurfaceY;
    }

    // Critically damped position smoothing directly relative to moving aircraft so aiming never lags behind!
    Vec3 relCamOffset = m_position - acPos;
    Vec3 targetRelOffset = targetPosWorld - acPos;
    CriticallyDampedSpringVec3(relCamOffset, m_posVelocity, targetRelOffset, 18.0f, dt);
    m_position = acPos + relCamOffset + m_smoothedOrientation.Rotate(shakeOffsetLocal);
    float hardFloor = world.GetSurfaceHeightWorld(m_position.x, m_position.z) + 1.15f;
    if (m_position.y < hardFloor) {
        m_position.y = hardFloor;
    }

    // Look 12 m ahead of the aircraft (calibrated so fuselage CoM projects at ~62.5% screen height!)
    Vec3 lookAheadPoint = acPos + acRot.Rotate({0.0f, 0.45f, -12.0f}) + velLookAhead * 0.6f;
    m_up = m_smoothedOrientation.Up();
    m_forward = (lookAheadPoint - m_position).Normalized();
    m_right = m_forward.Cross(m_up).Normalized();
    m_up = m_right.Cross(m_forward).Normalized();
    m_viewMatrix = Mat4::LookAtRH(m_position, lookAheadPoint, m_up);
}

Mat4 CameraSystem::GetProjMatrix(float aspect, float zNear, float zFar) const {
    return Mat4::PerspectiveVulkanReversedZ(m_fovYRad, aspect, zNear, zFar);
}

} // namespace bw
