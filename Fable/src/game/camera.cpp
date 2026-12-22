// BREAKWATER - game cameras.
#include "game/camera.h"

namespace bw {

namespace {

// Orientation the chase camera steers toward: it follows heading and pitch fully and about 45% of the bank.
// Near vertical flight "up" has no meaning relative to the horizon, so the camera follows the airframe there.
Quat referenceOrientation(Quat rot) {
    Vec3 fwd = rotate(rot, Vec3{0.0f, 0.0f, -1.0f});
    Vec3 acUp = rotate(rot, Vec3{0.0f, 1.0f, 0.0f});
    float k = lerpf(0.45f, 1.0f, smoothstep(0.75f, 0.97f, absf(fwd.y)));
    Vec3 up = normalizeOr(lerp(Vec3{0.0f, 1.0f, 0.0f}, acUp, k), acUp);
    return quatLookRotation(fwd, up);
}

Quat sameHemisphere(Quat reference, Quat q) { return dot(reference, q) < 0.0f ? Quat{-q.x, -q.y, -q.z, -q.w} : q; }

} // namespace

void GameCamera::reset(const Sim& sim) {
    const Aircraft& a = sim.player();
    m_rot = referenceOrientation(a.rot);
    m_lag = {};
    m_lagVel = {};
    m_prevVel = a.vel;
    m_shake = 0.0f;
    m_groundPush = 0.0f;
    m_groundPushVel = 0.0f;
    m_valid = true;
    m_cut = true;
    m_rear = false;
}

void GameCamera::update(const Sim& sim, float alpha, float frameDt, float aspect, bool rearView) {
    const Aircraft& a = sim.player();
    const World& world = sim.world();
    if (!m_valid) reset(sim);
    if (rearView != m_rear) m_cut = true;
    m_rear = rearView;
    m_time += frameDt;
    Vec3 pos = lerp(a.prevPos, a.pos, alpha);
    Quat rot = nlerp(a.prevRot, a.rot, alpha);
    float speed = length(a.vel);

    // Reference orientation, smoothed with an exponential approach (continuous across the quaternion double cover).
    Quat ref = sameHemisphere(m_rot, referenceOrientation(rot));
    m_rot = nlerp(m_rot, ref, 1.0f - std::exp(-frameDt / 0.19f));

    // A little positional lag against the acceleration, critically damped.
    Vec3 accel = (a.vel - m_prevVel) / maxf(frameDt, 1.0f / 240.0f);
    m_prevVel = a.vel;
    Vec3 lagTarget = accel * -0.012f;
    float lagLen = length(lagTarget);
    if (lagLen > 1.1f) lagTarget = lagTarget * (1.1f / lagLen);
    if (!a.active()) lagTarget = {};
    smoothDamp(m_lag, m_lagVel, lagTarget, 0.45f, frameDt);

    m_shake *= std::exp(-frameDt * 5.5f);
    float shakeAmp = m_shake * m_shake;
    Vec3 jitter{std::sin(m_time * 71.0f) + 0.6f * std::sin(m_time * 113.0f + 1.3f), std::sin(m_time * 83.0f + 0.7f) + 0.6f * std::sin(m_time * 127.0f),
                std::sin(m_time * 59.0f + 2.1f)};

    float tanBase = 0.0f;
    if (rearView) {
        // Looking back over the tail from just above the canopy.
        Vec3 eye = a.spec->pilotEye + Vec3{0.0f, 0.44f, -0.05f};
        view.pos = pos + rotate(rot, eye);
        Vec3 dir = normalize(rotate(rot, Vec3{0.0f, 0.10f, 1.0f}));
        view.rot = quatLookRotation(dir, rotate(rot, Vec3{0.0f, 1.0f, 0.0f}));
        view.nearZ = 0.15f;
        tanBase = maxf(std::tan(34.0f * kDegToRad), 0.5f / aspect);
    } else if (mode == CameraMode::Cowling) {
        // Rigidly attached to the airframe just ahead of the windshield.
        view.pos = pos + rotate(rot, a.spec->cowlCamera) + rotate(rot, jitter * (0.006f * shakeAmp));
        view.rot = rot;
        view.nearZ = 0.12f;
        tanBase = maxf(std::tan(30.0f * kDegToRad), 0.5f / aspect);
    } else {
        // Chase view: 15 m behind and 4 m above, looking at a point 12 m ahead of the aircraft.
        Vec3 camPos = pos + rotate(m_rot, Vec3{0.0f, 4.0f, 15.0f}) + m_lag;
        Vec3 fwd = rotate(m_rot, Vec3{0.0f, 0.0f, -1.0f});
        Vec3 velDir = speed > 15.0f ? a.vel / speed : fwd;
        Vec3 ahead = normalizeOr(lerp(fwd, velDir, 0.3f), fwd);
        Vec3 target = pos + ahead * 12.0f + m_lag * 0.3f;
        // Keep the camera above the ground and the sea.
        float floorY = world.surfaceHeight(camPos.x, camPos.z) + 1.5f;
        float push = maxf(floorY - camPos.y, 0.0f);
        if (push > m_groundPush) { m_groundPush = push; m_groundPushVel = 0.0f; }
        else smoothDamp(m_groundPush, m_groundPushVel, push, 0.5f, frameDt);
        camPos.y += m_groundPush;
        // Keep buildings and terrain out of the line between the camera and the aircraft.
        Vec3 anchor = pos + Vec3{0.0f, 1.3f, 0.0f};
        float t = 1.0f;
        Vec3 n;
        if (world.segmentHitsCollider(anchor, camPos, t, n)) camPos = lerp(anchor, camPos, clampf(t - 0.06f, 0.2f, 1.0f));
        bool water = false;
        if (world.segmentHitsSurface(anchor, camPos, t, water) && t < 0.98f) {
            camPos = lerp(anchor, camPos, clampf(t - 0.05f, 0.2f, 1.0f));
            camPos.y = maxf(camPos.y, world.surfaceHeight(camPos.x, camPos.z) + 1.0f);
        }
        camPos += rotate(m_rot, jitter * (0.07f * shakeAmp));
        Vec3 up = rotate(m_rot, Vec3{0.0f, 1.0f, 0.0f});
        up = normalize(up + rotate(m_rot, Vec3{jitter.y, 0.0f, 0.0f}) * (0.004f * shakeAmp));
        view.pos = camPos;
        view.rot = quatLookRotation(normalizeOr(target - camPos, fwd), up);
        view.nearZ = 0.5f;
        // 50 degrees vertical in landscape puts the wingspan at roughly 45% of the frame width; in portrait
        // the field of view widens so that the whole wingspan stays inside the frame.
        tanBase = maxf(std::tan(25.0f * kDegToRad), 0.46f / aspect);
    }
    float targetFov = 2.0f * std::atan(tanBase) + (mode == CameraMode::Chase && !rearView ? 5.0f * kDegToRad * smoothstep(70.0f, 170.0f, speed) : 0.0f);
    if (m_cut) m_fov = targetFov;
    else m_fov += (targetFov - m_fov) * (1.0f - std::exp(-frameDt * 3.0f));
    view.fovY = m_fov;
}

} // namespace bw
