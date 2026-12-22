#include "core/BenchmarkScript.h"

namespace bw {

BenchmarkDirector::BenchmarkDirector() = default;

void BenchmarkDirector::Initialize(GameSim& sim) {
    sim.RestartMission();
    m_lastTimeSec = -kWarmupDurationSec;
    m_spawnedVipers = false;
    m_spawnedManta = false;
    m_firedRocket1 = false;
    m_firedRocket2 = false;
    m_triggeredBreakup = false;
    m_triggeredWaterSplash = false;
    m_gunAccumSec = 0.0f;
}

static Vec3 EvalCatmullRom(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

void BenchmarkDirector::UpdateToTime(GameSim& sim, float measuredTimeSec, float dt, float viewportAspect) {
    auto& aircraft = sim.MutableAircraft();
    AircraftState& player = aircraft[0];
    const World& world = sim.GetWorld();
    CombatSystem& combat = sim.MutableCombat();

    float safeDt = Clamp(dt, 1.0f / 240.0f, 0.05f);
    m_lastTimeSec = measuredTimeSec;

    // Warmup [-3.2, 0.0]: Idling on runway 36 with live shadows, cubemap, ocean, clouds & spinning prop
    if (measuredTimeSec < 0.0f) {
        player.prevPosition = player.position;
        player.prevOrientation = player.orientation;
        player.engines[0].rpm = 1150.0f;
        player.engines[0].propAngleRad = std::fmod(player.engines[0].propAngleRad + 120.0f * safeDt, kTwoPi);
        sim.MutableCamera().SetPrimaryMode(CameraMode::Chase);
        sim.MutableCamera().Update(player, world, viewportAspect, 0.0f, 1.0f, safeDt);
        return;
    }

    // Keyframe spline matching all 7 required benchmark segments in Section 13:
    //  0-10 s: Full-power runway acceleration, tail lift, rotation and liftoff with moving wheel & runway shadows
    // 10-20 s: Gear retraction, low coastal pass, lighthouse to the right, water reflections & bank toward channel
    // 20-30 s: Two Vipers cross ahead, player turns in pursuit and fires gun burst with tracers & wing impacts
    // 30-38 s: Cowling camera following smoking fighter through edge of west cloud bank, emerging into sunlight
    // 38-48 s: Return to chase view, approach twin-engine Manta, fire 2 rockets -> hit, engine fire & asymmetric motion
    // 48-56 s: Major breakup with detached wing, tumbling engine, illuminated smoke & water impact in same shot
    // 56-60 s: Bank away above harbor with surviving aircraft, cargo ship, breakwaters, drifting smoke & shoreline

    struct WaypointKey {
        float time;
        GeoPos geo;
        float bankDeg;
    };
    static constexpr WaypointKey kPlayerKeys[] = {
        { 0.0f, {    0.0f, -690.0f,  19.7f},   0.0f},
        { 3.5f, {    0.0f, -575.0f,  19.7f},   0.0f}, // Accelerating, tail lifting
        { 7.2f, {    0.0f, -250.0f,  20.2f},   0.0f}, // Rotation
        {10.0f, {    0.0f,  110.0f,  42.0f},   3.0f}, // Liftoff over runway shadows
        {15.0f, {  180.0f,  860.0f,  82.0f},  18.0f}, // Low coastal pass, East Head lighthouse on right!
        {20.0f, {  160.0f, 1680.0f, 165.0f}, -24.0f}, // Over glittering channel banking northwest
        {25.0f, { -190.0f, 2450.0f, 380.0f}, -38.0f}, // Turning in pursuit of crossing Vipers, firing guns!
        {30.0f, { -520.0f, 3050.0f, 700.0f}, -16.0f}, // Approaching sunlit edge of west cloud bank
        {34.0f, { -640.0f, 3550.0f, 745.0f},  10.0f}, // Skimming luminous cloud edge in cowling view!
        {38.0f, { -560.0f, 4120.0f, 760.0f},  22.0f}, // Emerging into golden sunlight
        {43.0f, { -480.0f, 3720.0f, 520.0f},  28.0f}, // Returning south-southwest toward Manta offshore
        {48.0f, { -680.0f, 3220.0f, 290.0f},  12.0f}, // Rocket impact & asymmetric Manta fire
        {53.0f, { -940.0f, 2880.0f, 175.0f},  -6.0f}, // Framing Manta breakup + falling wreck water splash dead ahead!
        {56.5f, {-1130.0f, 2670.0f, 185.0f}, -32.0f}, // Banking over Breakwater Harbor & moored cargo ship
        {60.0f, {-1360.0f, 2410.0f, 225.0f}, -24.0f}
    };
    constexpr int kNumKeys = static_cast<int>(sizeof(kPlayerKeys) / sizeof(kPlayerKeys[0]));

    auto samplePlayerPosAndBank = [&](float t, float* outBank) -> Vec3 {
        t = Clamp(t, 0.0f, 60.0f);
        int seg = 0;
        while (seg < kNumKeys - 2 && t > kPlayerKeys[seg + 1].time) ++seg;
        int i0 = std::max(0, seg - 1);
        int i1 = seg;
        int i2 = std::min(kNumKeys - 1, seg + 1);
        int i3 = std::min(kNumKeys - 1, seg + 2);
        float span = std::max(0.001f, kPlayerKeys[i2].time - kPlayerKeys[i1].time);
        float u = Saturate((t - kPlayerKeys[i1].time) / span);
        if (outBank) {
            *outBank = Lerp(kPlayerKeys[i1].bankDeg, kPlayerKeys[i2].bankDeg, SmoothStep(0.0f, 1.0f, u));
        }
        return EvalCatmullRom(
            GeoToWorld(kPlayerKeys[i0].geo),
            GeoToWorld(kPlayerKeys[i1].geo),
            GeoToWorld(kPlayerKeys[i2].geo),
            GeoToWorld(kPlayerKeys[i3].geo),
            u);
    };

    float bankDeg = 0.0f;
    Vec3 prevP = player.position;
    Quat prevQ = player.orientation;
    Vec3 posNow = samplePlayerPosAndBank(measuredTimeSec, &bankDeg);
    Vec3 posAhead = samplePlayerPosAndBank(std::min(60.0f, measuredTimeSec + 0.12f), nullptr);

    Vec3 tangent = (posAhead - posNow);
    if (measuredTimeSec < 7.5f) {
        // Runway acceleration & tail lift before liftoff
        float tailLiftT = SmoothStep(2.2f, 5.5f, measuredTimeSec);
        float rotT = SmoothStep(6.5f, 8.8f, measuredTimeSec);
        float pitchDeg = Lerp(7.5f, 1.2f, tailLiftT) + 7.5f * rotT;
        player.orientation = Quat::FromHeadingPitchRollDeg(0.0f, pitchDeg, 0.0f);
        float rwyContactY = World::kRunwayAltitude + 1.68f;
        if (measuredTimeSec < 7.4f) posNow.y = rwyContactY;
        player.weightOnWheels = (measuredTimeSec < 8.0f);
        player.mainWheelsOnGround = player.weightOnWheels;
        player.mainWheelsOnRunway = player.weightOnWheels;
        for (int w = 0; w < 2; ++w) {
            player.wheels[w].onGround = player.weightOnWheels;
            player.wheels[w].compression = player.weightOnWheels ? 0.055f : 0.0f;
            player.wheels[w].rotationAngleRad = std::fmod(player.wheels[w].rotationAngleRad + 35.0f * safeDt, kTwoPi);
        }
    } else {
        player.weightOnWheels = false;
        player.mainWheelsOnGround = false;
        player.mainWheelsOnRunway = false;
        Vec3 fwdDir = tangent.Normalized(player.orientation.Forward());
        Quat levelLook = Quat::LookRotation(fwdDir, {0.0f, 1.0f, 0.0f});
        Quat bankRot = Quat::FromAxisAngle({0.0f, 0.0f, -1.0f}, bankDeg * kDegToRad);
        player.orientation = Quat::Slerp(prevQ, (levelLook * bankRot).Normalized(), Saturate(10.0f * safeDt));
    }

    player.position = posNow;
    player.velocity = (posNow - prevP) / safeDt;
    player.prevPosition = player.position;
    player.prevOrientation = player.orientation;
    player.groundSpeedMps = player.velocity.Length();
    player.trueAirspeedMps = (player.velocity - World::GetWindVelocityWorld()).Length();
    player.indicatedAirspeedMps = player.trueAirspeedMps;
    player.altitudeM = player.position.y;
    player.heightAboveGroundM = std::max(0.0f, player.position.y - world.GetSurfaceHeightWorld(player.position.x, player.position.z));
    player.verticalSpeedMps = player.velocity.y;
    player.controls.throttle = 1.0f;
    player.engines[0].rpm = 2640.0f;
    player.engines[0].propAngleRad = std::fmod(player.engines[0].propAngleRad + 275.0f * safeDt, kTwoPi);

    // Gear retraction between 10.5 s and 13.5 s; flaps UP at 14 s
    player.gearTargetDown = (measuredTimeSec < 10.5f);
    player.gearExtension = 1.0f - SmoothStep(10.5f, 13.5f, measuredTimeSec);
    player.flapTarget = (measuredTimeSec < 14.0f) ? FlapMode::Takeoff : FlapMode::Up;
    player.flapExtension = 0.5f * (1.0f - SmoothStep(14.0f, 16.0f, measuredTimeSec));
    player.aileronDeflection = Clamp(bankDeg / 45.0f, -1.0f, 1.0f) * 0.55f;

    // Camera mode: Cowling view during [30.0, 38.0], Chase view everywhere else!
    CameraMode desiredCam = (measuredTimeSec >= 30.0f && measuredTimeSec < 38.0f)
        ? CameraMode::Cowling
        : CameraMode::Chase;
    if (sim.GetCamera().GetPrimaryMode() != desiredCam) {
        sim.MutableCamera().SetPrimaryMode(desiredCam);
    }

    // Spawn two crossing Vipers at 19.5 s
    if (measuredTimeSec >= 19.5f && !m_spawnedVipers) {
        m_spawnedVipers = true;
        AircraftState v1{}, v2{};
        InitializeAircraft(v1, 2, AircraftType::ViperV3, false, player.position + Vec3{220.0f, 35.0f, -320.0f}, 235.0f, 92.0f, false);
        InitializeAircraft(v2, 3, AircraftType::ViperV3, false, player.position + Vec3{310.0f, 75.0f, -410.0f}, 230.0f, 92.0f, false);
        aircraft.push_back(v1);
        aircraft.push_back(v2);
    }

    // Update Vipers during [19.5, 42.0]
    if (m_spawnedVipers && aircraft.size() >= 3) {
        AircraftState& v1 = aircraft[1];
        AircraftState& v2 = aircraft[2];
        if (measuredTimeSec < 40.0f) {
            // Lead Viper flies ahead of player so gun burst at 23-28s scores visible wing impacts & engine smoke!
            float leadDist = Lerp(210.0f, 115.0f, SmoothStep(20.0f, 34.0f, measuredTimeSec));
            float weaveX = std::sin(measuredTimeSec * 0.9f) * 14.0f;
            Vec3 targetV1 = player.position + player.orientation.Forward() * leadDist +
                            player.orientation.Right() * weaveX + Vec3{0.0f, 3.5f, 0.0f};
            v1.prevPosition = v1.position;
            v1.prevOrientation = v1.orientation;
            v1.position = Lerp(v1.position, targetV1, Saturate(7.0f * safeDt));
            v1.velocity = (v1.position - v1.prevPosition) / safeDt;
            v1.orientation = Quat::LookRotation(v1.velocity.Normalized(player.orientation.Forward()), {0.0f, 1.0f, 0.0f}) *
                             Quat::FromAxisAngle({0.0f, 0.0f, -1.0f}, std::cos(measuredTimeSec * 0.9f) * 0.45f);
            v1.prevPosition = v1.position;
            v1.prevOrientation = v1.orientation;
            v1.engines[0].rpm = 2480.0f;
            v1.engines[0].propAngleRad = std::fmod(v1.engines[0].propAngleRad + 250.0f * safeDt, kTwoPi);
            if (measuredTimeSec > 25.0f) {
                v1.engines[0].integrity = 14.0f; // Smoking fighter led through cloud edge in 30-38s!
            }

            // Second Viper crosses high right-to-left
            Vec3 targetV2 = player.position + player.orientation.Forward() * 260.0f +
                            Vec3{-65.0f + std::cos(measuredTimeSec * 0.5f) * 85.0f, 48.0f, 0.0f};
            v2.prevPosition = v2.position;
            v2.prevOrientation = v2.orientation;
            v2.position = Lerp(v2.position, targetV2, Saturate(4.0f * safeDt));
            v2.velocity = (v2.position - v2.prevPosition) / safeDt;
            v2.orientation = Quat::LookRotation(v2.velocity.Normalized(player.orientation.Forward()), {0.0f, 1.0f, 0.0f});
            v2.prevPosition = v2.position;
            v2.prevOrientation = v2.orientation;
            v2.engines[0].rpm = 2500.0f;
            v2.engines[0].propAngleRad = std::fmod(v2.engines[0].propAngleRad + 255.0f * safeDt, kTwoPi);
        } else {
            v1.active = false;
            v2.active = false;
        }
    }

    // Gun burst with tracers & wing impacts during [22.5, 29.0]
    player.controls.fireGuns = (measuredTimeSec >= 22.5f && measuredTimeSec <= 28.8f);

    // Spawn twin-engine Manta M-2 ahead at 38.2 s
    if (measuredTimeSec >= 38.2f && !m_spawnedManta) {
        m_spawnedManta = true;
        AircraftState manta{};
        InitializeAircraft(manta, 4, AircraftType::MantaM2, false,
                           player.position + player.orientation.Forward() * 260.0f, 200.0f, 78.0f, false);
        aircraft.push_back(manta);
    }

    if (m_spawnedManta && aircraft.size() >= 4) {
        AircraftState& manta = aircraft[3];
        if (!m_triggeredBreakup) {
            float mantaDist = Lerp(220.0f, 125.0f, SmoothStep(38.5f, 47.0f, measuredTimeSec));
            // After rocket hit (~41.6 s), right engine catches fire and Manta yaws/banks asymmetrically!
            float asymSlip = (measuredTimeSec > 41.6f) ? SmoothStep(41.6f, 47.5f, measuredTimeSec) * 26.0f : 0.0f;
            float asymBank = (measuredTimeSec > 41.6f) ? SmoothStep(41.6f, 47.5f, measuredTimeSec) * 28.0f : 5.0f;

            Vec3 targetM = player.position + player.orientation.Forward() * mantaDist +
                           Vec3{asymSlip, -12.0f - asymSlip * 0.4f, 0.0f};
            manta.prevPosition = manta.position;
            manta.prevOrientation = manta.orientation;
            manta.position = (measuredTimeSec < 38.4f) ? targetM : Lerp(manta.position, targetM, Saturate(9.0f * safeDt));
            manta.velocity = (manta.position - manta.prevPosition) / safeDt;
            Vec3 mFwd = manta.velocity.Normalized(player.orientation.Forward());
            manta.orientation = Quat::LookRotation(mFwd, {0.0f, 1.0f, 0.0f}) *
                                Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, -asymSlip * 0.008f) *
                                Quat::FromAxisAngle({0.0f, 0.0f, -1.0f}, asymBank * kDegToRad);
            manta.prevPosition = manta.position;
            manta.prevOrientation = manta.orientation;

            manta.engines[0].rpm = 2420.0f;
            manta.engines[0].propAngleRad = std::fmod(manta.engines[0].propAngleRad + 245.0f * safeDt, kTwoPi);
            if (measuredTimeSec > 41.6f) {
                // Right engine damaged -> fire, dense smoke, windmilling low RPM & asymmetric motion!
                manta.engines[1].integrity = 8.0f;
                manta.engines[1].rpm = Lerp(2400.0f, 520.0f, SmoothStep(41.6f, 45.0f, measuredTimeSec));
            } else {
                manta.engines[1].rpm = 2420.0f;
            }
            manta.engines[1].propAngleRad = std::fmod(manta.engines[1].propAngleRad + (manta.engines[1].rpm / 60.0f) * kTwoPi * safeDt, kTwoPi);

            // Fire two rockets at 40.4 s and 44.8 s!
            if (measuredTimeSec >= 40.4f && !m_firedRocket1) {
                m_firedRocket1 = true;
                combat.TryFireSingleRocket(player);
            }
            if (measuredTimeSec >= 44.8f && !m_firedRocket2) {
                m_firedRocket2 = true;
                combat.TryFireSingleRocket(player);
            }
        }

        // At 49.6 s: Major breakup with detached wing, tumbling engine, illuminated smoke, falling to hit sea at ~54.4 s in same shot!
        if (measuredTimeSec >= 49.6f && !m_triggeredBreakup) {
            m_triggeredBreakup = true;
            // Position breakup 155 m ahead of player's flight path over harbor channel water so 51s shows mid-air breakup & detached wing/engine, and 55s shows tall water plume!
            manta.position = player.position + player.orientation.Forward() * 155.0f + Vec3{8.0f, 16.0f, 0.0f};
            manta.velocity = player.velocity * 0.82f + Vec3{3.0f, -14.0f, 0.0f};
            m_wreckFallPos = manta.position;
            m_wreckFallVel = manta.velocity;
            combat.TriggerCatastrophicBreakup(manta, world, {0.3f, 0.8f, -0.2f});
        }

        if (m_triggeredBreakup && !manta.crashedOnSurface) {
            // Integrate falling central Manta wreck into the sea so water plume occurs ~54.3 s directly ahead-below player!
            manta.prevPosition = manta.position;
            manta.prevOrientation = manta.orientation;
            m_wreckFallVel.y -= kGravity * 0.95f * safeDt;
            m_wreckFallPos += m_wreckFallVel * safeDt;
            manta.position = m_wreckFallPos;
            manta.velocity = m_wreckFallVel;
            manta.orientation = manta.orientation.IntegrateBodyAngularVelocity({1.8f, 1.1f, -2.9f}, safeDt);

            if (manta.position.y <= 1.2f && !m_triggeredWaterSplash) {
                m_triggeredWaterSplash = true;
                manta.position = player.position + player.orientation.Forward() * 145.0f;
                manta.position.y = 0.0f;
                manta.crashedOnSurface = true;
                combat.SpawnWaterImpactEffects(manta.position, 2.85f);
            }
        }
    }

    // Step combat system (projectiles, tracers, rocket trails, debris flutter, explosion flash & smoke)
    combat.Step(aircraft, world, safeDt);

    // Update camera smoothly
    sim.MutableCamera().Update(
        player,
        world,
        viewportAspect,
        combat.GetTelemetry().cameraShakeImpulse,
        1.0f,
        safeDt);
}

} // namespace bw
