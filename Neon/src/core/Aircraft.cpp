#include "Aircraft.h"
#include <cmath>
#include <algorithm>

namespace bw {

namespace {

AircraftSpec BuildKestrelSpec() {
    AircraftSpec s;
    s.type = AircraftType::Kestrel;
    s.name = "Kestrel K-1";
    s.length = 9.2f;
    s.wingspan = 11.4f;
    s.wingArea = 22.0f;
    s.meanChord = 1.93f;
    s.aspectRatio = (s.wingspan * s.wingspan) / s.wingArea; // 5.907

    s.mass = 3400.0f;
    s.inertia = {12500.0f, 19500.0f, 9400.0f};

    s.engineCount = 1;
    s.maxPowerPerEngine = 1250000.0f; // 1,250 kW
    s.maxStaticThrustPerEngine = 11200.0f;
    s.maxRpm = 2700.0f;
    s.idleRpm = 680.0f;
    s.enginePos[0] = {0.0f, 0.0f, -3.75f};

    // Calibrated against Section 7 Kestrel tuning targets
    s.cl0 = 0.145f;
    s.clAlpha = 5.35f;
    s.clMaxClean = 1.52f;       // Clean 1g stall ~145 km/h (target 135-155)
    s.stallAlphaDeg = 16.0f;
    s.dClFlapTakeoff = 0.36f;   // Rotation ~160-168 km/h (target 155-175)
    s.dClFlapLanding = 0.72f;   // Landing flap stall ~120 km/h (target 110-130)
    s.cd0 = 0.0208f;            // Max clean level speed ~542 km/h (target 510-570)
    s.cdFlapTakeoff = 0.017f;
    s.cdFlapLanding = 0.056f;
    s.cdGear = 0.028f;
    s.oswaldE = 0.82f;

    s.aileronClGain = 0.34f;    // Roll rate at 350 km/h ~115 deg/s (target 90-130)
    s.elevatorTorque = 2.65f;
    s.rudderTorque = 1.35f;
    s.propTorqueFactor = 0.016f;

    s.leftMainWheelPos  = {-1.92f, -1.72f, -1.38f};
    s.rightMainWheelPos = { 1.92f, -1.72f, -1.38f};
    s.tailWheelPos      = { 0.0f,  -0.78f,  4.05f};
    s.mainStrutTravel   = 0.32f;
    s.tailStrutTravel   = 0.18f;
    s.wheelRadius       = 0.34f;
    s.groundSitPitchDeg = 10.6f;

    s.maxIntegrity[static_cast<int>(DamageComponent::Fuselage)]  = 100.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::LeftWing)]  = 55.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::RightWing)] = 55.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Tail)]      = 45.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Engine0)]   = 50.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Engine1)]   = 0.0f;

    s.gunCount = 4;
    s.ammoPerGun = 400;
    s.gunRatePerSec = 12.0f;
    s.gunMuzzlePos[0] = {-2.25f, -0.22f, -1.42f};
    s.gunMuzzlePos[1] = {-2.80f, -0.18f, -1.36f};
    s.gunMuzzlePos[2] = { 2.25f, -0.22f, -1.42f};
    s.gunMuzzlePos[3] = { 2.80f, -0.18f, -1.36f};

    s.rocketCount = 8;
    // Alternating outer rails inward: L0, R0, L1, R1, L2, R2, L3, R3
    s.rocketRailPos[0] = {-4.30f, -0.34f, -0.62f};
    s.rocketRailPos[1] = { 4.30f, -0.34f, -0.62f};
    s.rocketRailPos[2] = {-3.75f, -0.37f, -0.66f};
    s.rocketRailPos[3] = { 3.75f, -0.37f, -0.66f};
    s.rocketRailPos[4] = {-3.20f, -0.40f, -0.70f};
    s.rocketRailPos[5] = { 3.20f, -0.40f, -0.70f};
    s.rocketRailPos[6] = {-2.05f, -0.44f, -0.74f};
    s.rocketRailPos[7] = { 2.05f, -0.44f, -0.74f};

    s.boundingRadius = 6.3f;

    // Tight component-level local OBBs (no empty space hits between wingtips, prop & tail!)
    s.colliders = {
        {DamageComponent::Engine0,   {{ 0.0f,  0.0f, -3.15f}, {0.62f, 0.68f, 1.05f}}, false, false},
        {DamageComponent::Fuselage,  {{ 0.0f,  0.05f, -0.55f}, {0.64f, 0.78f, 1.85f}}, false, false},
        {DamageComponent::Fuselage,  {{ 0.0f,  0.02f,  2.15f}, {0.42f, 0.52f, 1.40f}}, false, false},
        {DamageComponent::LeftWing,  {{-1.65f, -0.18f, -0.50f}, {1.05f, 0.28f, 1.05f}}, false, false},
        {DamageComponent::LeftWing,  {{-4.15f, -0.02f, -0.38f}, {1.55f, 0.22f, 0.78f}}, true,  false},
        {DamageComponent::RightWing, {{ 1.65f, -0.18f, -0.50f}, {1.05f, 0.28f, 1.05f}}, false, false},
        {DamageComponent::RightWing, {{ 4.15f, -0.02f, -0.38f}, {1.55f, 0.22f, 0.78f}}, true,  false},
        {DamageComponent::Tail,      {{ 0.0f,  0.15f,  3.95f}, {1.85f, 0.22f, 0.65f}}, false, true},
        {DamageComponent::Tail,      {{ 0.0f,  0.95f,  3.98f}, {0.22f, 0.85f, 0.70f}}, false, true}
    };
    return s;
}

AircraftSpec BuildViperSpec() {
    AircraftSpec s = BuildKestrelSpec();
    s.type = AircraftType::Viper;
    s.name = "Viper V-3";
    s.length = 8.8f;
    s.wingspan = 10.6f;
    s.wingArea = 20.2f;
    s.meanChord = 1.90f;
    s.aspectRatio = (s.wingspan * s.wingspan) / s.wingArea;

    // Slightly lighter, better roll response, slightly lower top speed than Kestrel
    s.mass = 3150.0f;
    s.inertia = {10800.0f, 17200.0f, 7600.0f};
    s.maxPowerPerEngine = 1130000.0f;
    s.maxStaticThrustPerEngine = 10300.0f;
    s.cd0 = 0.0228f;          // Top speed ~505 km/h (< Kestrel ~542 km/h)
    s.aileronClGain = 0.385f; // Faster roll rate (~130-140 deg/s)

    s.enginePos[0] = {0.0f, 0.0f, -3.55f};
    s.leftMainWheelPos  = {-1.78f, -1.65f, -1.28f};
    s.rightMainWheelPos = { 1.78f, -1.65f, -1.28f};
    s.tailWheelPos      = { 0.0f,  -0.75f,  3.90f};

    s.gunCount = 2;
    s.ammoPerGun = 350;
    s.gunRatePerSec = 12.0f;
    s.gunMuzzlePos[0] = {-1.85f, -0.20f, -1.35f};
    s.gunMuzzlePos[1] = { 1.85f, -0.20f, -1.35f};
    s.rocketCount = 0;

    s.boundingRadius = 5.9f;
    s.colliders = {
        {DamageComponent::Engine0,   {{ 0.0f,  0.0f, -3.00f}, {0.58f, 0.64f, 1.00f}}, false, false},
        {DamageComponent::Fuselage,  {{ 0.0f,  0.05f, -0.50f}, {0.60f, 0.74f, 1.75f}}, false, false},
        {DamageComponent::Fuselage,  {{ 0.0f,  0.02f,  2.05f}, {0.40f, 0.48f, 1.35f}}, false, false},
        {DamageComponent::LeftWing,  {{-1.55f, -0.18f, -0.46f}, {0.98f, 0.26f, 1.00f}}, false, false},
        {DamageComponent::LeftWing,  {{-3.85f, -0.02f, -0.35f}, {1.42f, 0.20f, 0.74f}}, true,  false},
        {DamageComponent::RightWing, {{ 1.55f, -0.18f, -0.46f}, {0.98f, 0.26f, 1.00f}}, false, false},
        {DamageComponent::RightWing, {{ 3.85f, -0.02f, -0.35f}, {1.42f, 0.20f, 0.74f}}, true,  false},
        {DamageComponent::Tail,      {{ 0.0f,  0.14f,  3.75f}, {1.72f, 0.20f, 0.60f}}, false, true},
        {DamageComponent::Tail,      {{ 0.0f,  1.05f,  3.78f}, {0.20f, 0.98f, 0.68f}}, false, true}
    };
    return s;
}

AircraftSpec BuildMantaSpec() {
    AircraftSpec s;
    s.type = AircraftType::Manta;
    s.name = "Manta M-2";
    s.length = 13.8f;
    s.wingspan = 18.6f;
    s.wingArea = 46.5f;
    s.meanChord = 2.50f;
    s.aspectRatio = (s.wingspan * s.wingspan) / s.wingArea; // 7.44

    s.mass = 8600.0f;
    s.inertia = {46000.0f, 78000.0f, 52000.0f};

    // Twin wing-mounted engines, capable of ~360 km/h (100 m/s) in level flight
    s.engineCount = 2;
    s.maxPowerPerEngine = 820000.0f;       // 820 kW per engine (1,640 kW total)
    s.maxStaticThrustPerEngine = 9400.0f;
    s.maxRpm = 2400.0f;
    s.idleRpm = 620.0f;
    s.enginePos[0] = {-3.15f, -0.12f, -2.55f}; // Left nacelle
    s.enginePos[1] = { 3.15f, -0.12f, -2.55f}; // Right nacelle

    s.cl0 = 0.18f;
    s.clAlpha = 5.45f;
    s.clMaxClean = 1.55f;
    s.stallAlphaDeg = 16.0f;
    s.dClFlapTakeoff = 0.35f;
    s.dClFlapLanding = 0.70f;
    s.cd0 = 0.0365f;           // Gives ~362 km/h level top speed at sea level!
    s.cdFlapTakeoff = 0.022f;
    s.cdFlapLanding = 0.068f;
    s.cdGear = 0.032f;
    s.oswaldE = 0.80f;

    s.aileronClGain = 0.22f;   // Heavier, slower to roll & turn
    s.elevatorTorque = 1.65f;
    s.rudderTorque = 1.30f;
    s.propTorqueFactor = 0.03f;

    s.leftMainWheelPos  = {-3.15f, -2.20f, -1.10f};
    s.rightMainWheelPos = { 3.15f, -2.20f, -1.10f};
    s.tailWheelPos      = { 0.0f,  -1.15f,  5.95f};
    s.mainStrutTravel   = 0.42f;
    s.tailStrutTravel   = 0.22f;
    s.wheelRadius       = 0.46f;
    s.groundSitPitchDeg = 8.4f;

    // Section 9 Manta integrity: 170 fuselage, 85/wing, 65 tail, 65/engine
    s.maxIntegrity[static_cast<int>(DamageComponent::Fuselage)]  = 170.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::LeftWing)]  = 85.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::RightWing)] = 85.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Tail)]      = 65.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Engine0)]   = 65.0f;
    s.maxIntegrity[static_cast<int>(DamageComponent::Engine1)]   = 65.0f;

    // Manta has no turret and does not fire
    s.gunCount = 0;
    s.ammoPerGun = 0;
    s.rocketCount = 0;

    s.boundingRadius = 10.2f;
    s.colliders = {
        {DamageComponent::Fuselage,  {{ 0.0f,  0.08f, -2.20f}, {0.95f, 1.05f, 3.60f}}, false, false},
        {DamageComponent::Fuselage,  {{ 0.0f,  0.05f,  3.00f}, {0.65f, 0.78f, 2.60f}}, false, false},
        {DamageComponent::Engine0,   {{-3.15f, -0.10f, -1.65f}, {0.68f, 0.72f, 1.45f}}, false, false},
        {DamageComponent::Engine1,   {{ 3.15f, -0.10f, -1.65f}, {0.68f, 0.72f, 1.45f}}, false, false},
        {DamageComponent::LeftWing,  {{-2.50f, -0.05f, -0.55f}, {1.80f, 0.38f, 1.45f}}, false, false},
        {DamageComponent::LeftWing,  {{-6.75f,  0.18f, -0.38f}, {2.55f, 0.30f, 1.05f}}, true,  false},
        {DamageComponent::RightWing, {{ 2.50f, -0.05f, -0.55f}, {1.80f, 0.38f, 1.45f}}, false, false},
        {DamageComponent::RightWing, {{ 6.75f,  0.18f, -0.38f}, {2.55f, 0.30f, 1.05f}}, true,  false},
        {DamageComponent::Tail,      {{ 0.0f,   0.35f,  5.95f}, {2.85f, 0.28f, 0.85f}}, false, true},
        {DamageComponent::Tail,      {{-2.65f,  0.95f,  5.95f}, {0.26f, 1.05f, 0.90f}}, false, true},
        {DamageComponent::Tail,      {{ 2.65f,  0.95f,  5.95f}, {0.26f, 1.05f, 0.90f}}, false, true}
    };
    return s;
}

// Smooth airfoil CL(alpha) with realistic linear range, stall peak, and post-stall drop
float EvalAirfoilCL(float alphaRad, float cl0, float clAlpha, float clMax, float stallAlphaRad, float dClFlap) noexcept {
    float maxCl = clMax + dClFlap;
    float alphaPeak = stallAlphaRad;
    float alphaLinear = alphaPeak * 0.78f;

    float aAbs = std::fabs(alphaRad);
    float sgn = (alphaRad >= 0.0f) ? 1.0f : -1.0f;

    // Linear region + offset
    float clLin = cl0 + dClFlap * 0.85f + clAlpha * alphaRad;

    if (aAbs <= alphaLinear) {
        return Clamp(clLin, -clMax * 0.85f, maxCl);
    }

    // Smooth crest into stall peak, then sharp falloff to post-stall plate lift
    float clPost = sgn * (0.78f * std::sin(2.0f * aAbs) + 0.12f * std::cos(aAbs));
    if (aAbs <= alphaPeak * 1.25f) {
        float peakTarget = (sgn > 0.0f) ? maxCl : -(clMax * 0.82f);
        float crest = Lerp(Clamp(clLin, -clMax * 0.85f, peakTarget), peakTarget, SmoothStep(alphaLinear, alphaPeak, aAbs));
        float stallDrop = SmoothStep(alphaPeak, alphaPeak * 1.25f, aAbs);
        return Lerp(crest, clPost * (1.0f + 0.25f * (dClFlap / 0.72f)), stallDrop * 0.72f);
    }
    return clPost;
}

// Propeller efficiency curve vs advance speed (peaks near cruise/top speed, climbs realistically at 280 km/h)
float PropEfficiency(float airspeedMps, AircraftType type) noexcept {
    if (type == AircraftType::Manta) {
        // Peak efficiency around 80-100 m/s
        float u = Clamp(airspeedMps / 95.0f, 0.0f, 1.4f);
        return Clamp(0.32f + 0.50f * std::sin(Clamp(u, 0.0f, 1.25f) * 1.35f), 0.25f, 0.81f);
    }
    // Single-engine fighter constant-speed propeller:
    // ~0.60 at 78 m/s (280 km/h climb -> ~17 m/s climb rate), ~0.86 at 150 m/s (540 km/h level max speed)
    float t = Saturate((airspeedMps - 20.0f) / 130.0f);
    float eta = 0.40f + 0.47f * std::pow(t, 0.85f);
    if (airspeedMps > 165.0f) {
        eta -= (airspeedMps - 165.0f) * 0.008f;
    }
    return Clamp(eta, 0.25f, 0.87f);
}

} // namespace

const AircraftSpec& GetAircraftSpec(AircraftType type) {
    static const AircraftSpec kKestrel = BuildKestrelSpec();
    static const AircraftSpec kViper   = BuildViperSpec();
    static const AircraftSpec kManta   = BuildMantaSpec();
    switch (type) {
        case AircraftType::Kestrel: return kKestrel;
        case AircraftType::Viper:   return kViper;
        case AircraftType::Manta:   return kManta;
    }
    return kKestrel;
}

void Aircraft::InitOnRunway(int id_, AircraftType type_, const Vec3& runwayPos, float headingDeg, bool isPlayer_) {
    *this = Aircraft{};
    id = id_;
    type = type_;
    isPlayer = isPlayer_;
    active = true;
    alive = true;

    const AircraftSpec& s = Spec();
    for (int i = 0; i < static_cast<int>(DamageComponent::Count); ++i) {
        integrity[i] = s.maxIntegrity[i];
    }
    for (int i = 0; i < 4; ++i) {
        gunAmmo[i] = (i < s.gunCount) ? s.ammoPerGun : 0;
        gunCooldown[i] = 0.0f;
    }
    rocketsRemaining = s.rocketCount;
    for (int i = 0; i < 8; ++i) rocketLoaded[i] = (i < s.rocketCount);

    // Resting taildragger attitude on runway with wheels touching runway surface
    rot = Quat::FromHeadingPitchBank(headingDeg, s.groundSitPitchDeg, 0.0f);
    // Compute wheel vertical offset at resting pitch so tires touch ground cleanly with tiny preload
    Vec3 mainW = rot.Rotate(s.leftMainWheelPos);
    Vec3 tailW = rot.Rotate(s.tailWheelPos);
    float lowestWheelY = std::min(mainW.y, tailW.y) - s.wheelRadius;
    pos = {runwayPos.x, runwayPos.y - lowestWheelY - 0.06f, runwayPos.z};
    prevPos = pos;
    prevRot = rot;
    vel = {0.0f, 0.0f, 0.0f};
    omegaBody = {0.0f, 0.0f, 0.0f};

    controls = FlightControls{};
    controls.throttle = 0.0f;
    controls.parkingBrake = true;
    controls.gearDownCmd = true;
    controls.flapCmd = FlapSetting::Takeoff;

    flapDeploy = 0.45f;
    gearDeploy = 1.0f;
    for (int i = 0; i < 2; ++i) {
        engineThrottleEff[i] = 0.0f;
        engineRpm[i] = s.idleRpm;
        propAngleRad[i] = 0.0f;
    }
    leftWheelOnGround = true;
    rightWheelOnGround = true;
    tailWheelOnGround = true;
    onRunway = true;
    altitudeASL = pos.y;
    heightAGL = pos.y - runwayPos.y;
}

void Aircraft::InitAirborne(int id_, AircraftType type_, const Vec3& worldPos, float headingDeg, float speedMps, bool isPlayer_) {
    *this = Aircraft{};
    id = id_;
    type = type_;
    isPlayer = isPlayer_;
    active = true;
    alive = true;

    const AircraftSpec& s = Spec();
    for (int i = 0; i < static_cast<int>(DamageComponent::Count); ++i) {
        integrity[i] = s.maxIntegrity[i];
    }
    for (int i = 0; i < 4; ++i) {
        gunAmmo[i] = (i < s.gunCount) ? s.ammoPerGun : 0;
        gunCooldown[i] = 0.0f;
    }
    rocketsRemaining = s.rocketCount;
    for (int i = 0; i < 8; ++i) rocketLoaded[i] = (i < s.rocketCount);

    rot = Quat::FromHeadingPitchBank(headingDeg, 1.5f, 0.0f);
    pos = worldPos;
    prevPos = pos;
    prevRot = rot;
    vel = rot.Forward() * speedMps;
    omegaBody = {0.0f, 0.0f, 0.0f};

    controls = FlightControls{};
    controls.throttle = 0.72f;
    controls.parkingBrake = false;
    controls.gearDownCmd = false;
    controls.flapCmd = FlapSetting::Up;

    flapDeploy = 0.0f;
    gearDeploy = 0.0f;
    hasTakenOff = true;
    for (int i = 0; i < 2; ++i) {
        engineThrottleEff[i] = 0.72f;
        engineRpm[i] = Lerp(s.idleRpm, s.maxRpm, 0.72f);
        propAngleRad[i] = static_cast<float>(id_ * 1.1f + i * 2.1f);
    }
    trueAirspeed = speedMps;
    indicatedAirspeed = speedMps * std::sqrt(AirDensityAtAltitude(pos.y) / 1.225f);
    groundSpeed = speedMps;
    altitudeASL = pos.y;
    heightAGL = std::max(0.0f, pos.y);
}

void Aircraft::AddDecal(const Vec3& localPos, const Vec3& localNormal, float radius, float scorch, DamageComponent comp) {
    if (decals.size() >= 32) {
        decals.erase(decals.begin());
    }
    decals.push_back({localPos, NormalizeOr(localNormal, {0.0f, 1.0f, 0.0f}), radius, scorch, comp});
}

void Aircraft::StepPhysics(float dt, const World& world, float simTimeSec, FlightStepEvents& outEvents, bool assistKeyboard) {
    outEvents = FlightStepEvents{};
    if (!active) return;

    prevPos = pos;
    prevRot = rot;

    const AircraftSpec& s = Spec();

    // Cooldowns & flash timers
    recentHitFlash = std::max(0.0f, recentHitFlash - dt * 3.5f);
    underFireTimer = std::max(0.0f, underFireTimer - dt);
    rocketCooldown = std::max(0.0f, rocketCooldown - dt);
    for (int i = 0; i < 4; ++i) {
        gunCooldown[i] = std::max(0.0f, gunCooldown[i] - dt);
        muzzleFlashTimer[i] = std::max(0.0f, muzzleFlashTimer[i] - dt);
    }

    // 1. Smooth control deflections toward inputs (returns to neutral on release)
    float targetAil = Clamp(controls.rollInput, -1.0f, 1.0f);
    float targetElv = Clamp(controls.pitchInput, -1.0f, 1.0f);
    float targetRud = Clamp(controls.yawInput, -1.0f, 1.0f);

    // Modest keyboard flight assistance (only when enabled & aircraft intact & airborne):
    // - Coordinated-turn gentle rudder coupling when banking
    // - Subtle 1g pitch trim stabilization when stick is released (never overrides stall or auto-aims!)
    if (assistKeyboard && alive && !WeightOnWheels() && !leftWingDetached && !rightWingDetached && !tailDetached) {
        if (std::fabs(targetRud) < 0.05f) {
            targetRud = Clamp(targetAil * 0.22f, -0.25f, 0.25f);
        }
        if (std::fabs(targetElv) < 0.05f && !stalling && indicatedAirspeed > 44.0f) {
            // Gently trim nose toward zero pitch rate and near-level AoA
            float trimPitch = Clamp(-omegaBody.x * 0.35f, -0.18f, 0.18f);
            targetElv += trimPitch;
        }
    }

    float surfRate = 6.5f;
    aileronDefl  += (targetAil - aileronDefl) * DampFactor(surfRate, dt);
    elevatorDefl += (targetElv - elevatorDefl) * DampFactor(surfRate, dt);
    rudderDefl   += (targetRud - rudderDefl) * DampFactor(surfRate * 0.85f, dt);

    // Flap deployment smooth transit (~1.8 s full travel)
    float flapTarget = (controls.flapCmd == FlapSetting::Up) ? 0.0f :
                       (controls.flapCmd == FlapSetting::Takeoff ? 0.45f : 1.0f);
    float flapStep = dt / 1.8f;
    if (flapDeploy < flapTarget) flapDeploy = std::min(flapTarget, flapDeploy + flapStep);
    else if (flapDeploy > flapTarget) flapDeploy = std::max(flapTarget, flapDeploy - flapStep);

    // Landing gear deployment (~3.0 s travel; prevent retraction under weight on wheels!)
    bool allowGearUp = !WeightOnWheels();
    float gearTarget = (controls.gearDownCmd || !allowGearUp) ? 1.0f : 0.0f;
    if (!controls.gearDownCmd && !allowGearUp) {
        controls.gearDownCmd = true; // Reject ground gear retraction
    }
    float gearStep = dt / 3.0f;
    if (gearDeploy < gearTarget) gearDeploy = std::min(gearTarget, gearDeploy + gearStep);
    else if (gearDeploy > gearTarget) gearDeploy = std::max(gearTarget, gearDeploy - gearStep);

    // 2. Air-relative kinematics & local frame
    float rho = AirDensityAtAltitude(pos.y);
    Vec3 windWorld = GetWindVelocityWorld();
    Vec3 airVelWorld = vel - windWorld;
    Vec3 vBody = rot.InvRotate(airVelWorld); // -Z is forward, +X right, +Y up

    float forwardSpeed = -vBody.z;
    float speedSq = vBody.LengthSq();
    float speed = std::sqrt(speedSq);
    trueAirspeed = speed;
    indicatedAirspeed = speed * std::sqrt(rho / 1.225f);
    groundSpeed = std::sqrt(vel.x * vel.x + vel.z * vel.z);
    verticalSpeed = vel.y;

    aoaRad = (speed > 2.5f) ? std::atan2(-vBody.y, std::max(1.5f, forwardSpeed)) : 0.0f;
    sideslipRad = (speed > 2.5f) ? std::atan2(vBody.x, std::max(1.5f, std::fabs(forwardSpeed))) : 0.0f;

    float qDyn = 0.5f * rho * speedSq;

    // 3. Engines, propeller thrust, torque & slipstream
    Vec3 forceBody{0.0f, 0.0f, 0.0f};
    Vec3 torqueBody{0.0f, 0.0f, 0.0f};

    float totalSlipstreamAdd = 0.0f;
    for (int e = 0; e < s.engineCount; ++e) {
        DamageComponent eComp = (e == 0) ? DamageComponent::Engine0 : DamageComponent::Engine1;
        float eFrac = IntegrityFrac(eComp);
        bool eAlive = alive && (eFrac > 0.0f);

        float targetThr = eAlive ? Clamp(controls.throttle, 0.0f, 1.0f) : 0.0f;
        // Progressive power loss below 60% integrity, sputter below 25%
        float healthPowerScale = 1.0f;
        if (!eAlive) {
            healthPowerScale = 0.0f;
        } else if (eFrac < 0.60f) {
            healthPowerScale = Lerp(0.28f, 1.0f, eFrac / 0.60f);
            if (eFrac < 0.25f) {
                // Irregular RPM sputtering under severe engine damage
                float sputter = 0.72f + 0.28f * std::sin(simTimeSec * 19.0f + static_cast<float>(id * 3 + e * 7));
                healthPowerScale *= sputter;
            }
        }

        // Smooth engine throttle spool response (~0.9 s time constant)
        engineThrottleEff[e] += (targetThr - engineThrottleEff[e]) * DampFactor(2.4f, dt);

        // Altitude power lapse (supercharged 1940s engine maintains power to ~2,500 m, then tapers)
        float altFactor = (pos.y < 2500.0f) ? 1.0f : Clamp(1.0f - (pos.y - 2500.0f) * 0.00018f, 0.52f, 1.0f);

        float rpmTarget = 0.0f;
        float thrustN = 0.0f;
        if (eAlive) {
            float powerFrac = 0.04f + 0.96f * engineThrottleEff[e];
            float availPower = s.maxPowerPerEngine * powerFrac * healthPowerScale * altFactor;
            enginePowerWatts[e] = availPower;

            float eta = PropEfficiency(std::max(0.0f, forwardSpeed), type);
            float vEff = std::max(forwardSpeed, 14.0f);
            float rawThrust = (eta * availPower) / vEff;
            float maxStatic = s.maxStaticThrustPerEngine * (0.04f + 0.96f * engineThrottleEff[e]) * healthPowerScale;
            // Idle ground thrust very low so plane holds firmly on brakes and barely creeps at idle
            if (engineThrottleEff[e] < 0.03f) {
                rawThrust = std::min(rawThrust, 320.0f);
            }
            thrustN = std::min(rawThrust, maxStatic);

            // Idle/windmilling prop drag at high speed & low throttle
            if (engineThrottleEff[e] < 0.15f && forwardSpeed > 35.0f) {
                float windDrag = 0.0038f * qDyn * (s.wingArea / static_cast<float>(s.engineCount)) * (1.0f - engineThrottleEff[e] / 0.15f);
                thrustN -= windDrag;
            }

            rpmTarget = Lerp(s.idleRpm, s.maxRpm, engineThrottleEff[e]) * (0.45f + 0.55f * healthPowerScale);
            totalSlipstreamAdd += std::max(0.0f, thrustN) / (std::max(1.0f, rho * 9.5f * std::max(forwardSpeed, 18.0f)));
        } else {
            // Failed engine windmills slowly in airflow and creates extra drag
            enginePowerWatts[e] = 0.0f;
            float windmillDrag = 0.0095f * qDyn * (s.wingArea / static_cast<float>(s.engineCount));
            thrustN = -windmillDrag;
            rpmTarget = Clamp(forwardSpeed * 6.5f, 0.0f, 520.0f);
        }

        engineRpm[e] += (rpmTarget - engineRpm[e]) * DampFactor(3.2f, dt);
        propAngleRad[e] = std::fmod(propAngleRad[e] + (engineRpm[e] * kTwoPi / 60.0f) * dt, kTwoPi);

        // Apply thrust at actual engine mount (creates natural asymmetric yaw on twin-engine Manta!)
        Vec3 engThrustBody{0.0f, 0.0f, -thrustN};
        forceBody += engThrustBody;
        torqueBody += Cross(s.enginePos[e], engThrustBody);

        // Propeller reaction torque (rolling moment opposite prop spin, restrained for playability)
        if (s.engineCount == 1 && eAlive) {
            float propTorque = (enginePowerWatts[e] / std::max(60.0f, engineRpm[e] * kTwoPi / 60.0f)) * s.propTorqueFactor;
            // Subtle torque roll reduced at low ground speed
            float groundDamp = WeightOnWheels() ? 0.15f : 1.0f;
            torqueBody.z += propTorque * groundDamp;
        }
    }

    // 4. Separate Aerodynamic Surfaces: Left Wing, Right Wing, Horizontal Tail, Vertical Fin, Fuselage
    //    Lift and drag computed per surface at its actual body position -> roll damping, pitch stability,
    //    asymmetric lift on wing damage/detachment, and genuine spin/stall dynamics emerge naturally!
    float wingDamageL = leftWingDetached ? 0.14f : Lerp(0.55f, 1.0f, IntegrityFrac(DamageComponent::LeftWing));
    float wingDamageR = rightWingDetached ? 0.14f : Lerp(0.55f, 1.0f, IntegrityFrac(DamageComponent::RightWing));
    float tailDamage  = tailDetached ? 0.08f : Lerp(0.45f, 1.0f, IntegrityFrac(DamageComponent::Tail));

    // Flap delta CL & CD
    float dClFlap = 0.0f;
    float dCdFlap = 0.0f;
    if (flapDeploy <= 0.45f) {
        float t = flapDeploy / 0.45f;
        dClFlap = Lerp(0.0f, s.dClFlapTakeoff, t);
        dCdFlap = Lerp(0.0f, s.cdFlapTakeoff, t);
    } else {
        float t = (flapDeploy - 0.45f) / 0.55f;
        dClFlap = Lerp(s.dClFlapTakeoff, s.dClFlapLanding, t);
        dCdFlap = Lerp(s.cdFlapTakeoff, s.cdFlapLanding, t);
    }

    float stallAlphaRad = s.stallAlphaDeg * kDegToRad;
    bool wingStalledL = false;
    bool wingStalledR = false;

    auto EvalWingHalf = [&](float sideSign, float areaScale, float aileronInputSign, bool& outStalled) {
        // Wing aerodynamic center slightly aft of CoM (+0.085 m = ~4.4% MAC static margin: crisp fighter pitch authority + natural stability!)
        Vec3 wingPos{sideSign * s.wingspan * 0.26f, -0.05f, +0.085f};
        Vec3 vLocal = vBody + Cross(omegaBody, wingPos);
        float vFwd = -vLocal.z;
        float vSq = vLocal.LengthSq();
        if (vSq < 0.25f) return;

        float localSpeed = std::sqrt(vSq);
        float localAlpha = std::atan2(-vLocal.y, std::max(1.5f, std::fabs(vFwd)));
        // Aileron deflection (reduced with wing damage)
        float ailEff = (sideSign < 0.0f ? (leftWingDetached ? 0.0f : wingDamageL) : (rightWingDetached ? 0.0f : wingDamageR));
        // Control effectiveness diminishes smoothly when deeply stalled
        float stallCtlFade = 1.0f - 0.65f * SmoothStep(stallAlphaRad * 0.95f, stallAlphaRad * 1.45f, std::fabs(localAlpha));
        float dClAil = aileronInputSign * aileronDefl * s.aileronClGain * ailEff * stallCtlFade;

        // Wing dihedral stabilizing roll coupling with sideslip
        float dihedralAlpha = localAlpha + sideSign * sideslipRad * 0.085f;

        float cl = EvalAirfoilCL(dihedralAlpha, s.cl0, s.clAlpha, s.clMaxClean, stallAlphaRad, dClFlap * ailEff) + dClAil;
        outStalled = (std::fabs(dihedralAlpha) > stallAlphaRad * 1.02f && localSpeed > 18.0f);

        // Induced + profile + flap + stall separation drag
        float cdInduced = (cl * cl) / (kPi * s.oswaldE * s.aspectRatio);
        float stallDrag = 0.42f * SmoothStep(stallAlphaRad * 0.95f, stallAlphaRad * 1.65f, std::fabs(dihedralAlpha));
        float cd = (s.cd0 * 0.44f + dCdFlap * 0.5f + cdInduced + stallDrag);

        float qLoc = 0.5f * rho * vSq;
        float halfArea = (s.wingArea * 0.5f) * areaScale;

        // Flow direction in local body frame
        Vec3 flowDir = vLocal / localSpeed;
        Vec3 dragDir = -flowDir;
        // Lift perpendicular to flow in the wing pitch plane (X-projected)
        Vec3 liftDir = NormalizeOr(Cross(Cross(flowDir, Vec3{0.0f, 1.0f, 0.0f}), flowDir), {0.0f, 1.0f, 0.0f});
        // Wait: verify lift direction sign! If plane flies forward (-Z), air comes from nose -> vBody = (0, 0, -V).
        // flowDir = (0, 0, -1). Cross(flowDir, +Y) = (0,0,-1) x (0,1,0) = (+1, 0, 0).
        // Cross((+1,0,0), (0,0,-1)) = (0, +1, 0) = +Y UP! Exact!!
        // When alpha > 0 (nose pitched up), vBody = (0, -V*sin(a), -V*cos(a)), flowDir = (0, -sin(a), -cos(a)).
        // liftDir = (0, cos(a), -sin(a)) -> tilted slightly forward/up perpendicular to airflow! Exact!
        // Make sure lift points +Y when level:
        if (Dot(liftDir, Vec3{0.0f, 1.0f, 0.0f}) < 0.0f && forwardSpeed > 0.0f) {
            liftDir = -liftDir;
        }

        Vec3 liftF = liftDir * (qLoc * halfArea * cl);
        Vec3 dragF = dragDir * (qLoc * halfArea * cd);
        Vec3 totalF = liftF + dragF;
        forceBody += totalF;
        torqueBody += Cross(wingPos, totalF);
    };

    // Roll right (+aileronDefl) => Left wing UP (+dCL), Right wing DOWN (-dCL)
    EvalWingHalf(-1.0f, wingDamageL, +1.0f, wingStalledL);
    EvalWingHalf(+1.0f, wingDamageR, -1.0f, wingStalledR);

    stalling = (wingStalledL || wingStalledR) && !WeightOnWheels();
    float targetBuffet = stalling ? Saturate((std::fabs(aoaRad) - stallAlphaRad * 0.92f) / (8.0f * kDegToRad)) : 0.0f;
    stallBuffet += (targetBuffet - stallBuffet) * DampFactor(8.0f, dt);

    // Stall buffet, nose-drop pitching moment & mild wing-drop asymmetry during stall
    if (stalling && alive) {
        float buffetWave = std::sin(simTimeSec * 29.0f + static_cast<float>(id)) * stallBuffet;
        float wingDropDir = (std::sin(simTimeSec * 1.7f + static_cast<float>(id * 5)) >= 0.0f) ? 1.0f : -1.0f;
        torqueBody.x -= stallBuffet * qDyn * s.wingArea * 0.055f; // Natural nose-down recovery tendency
        torqueBody.z += (wingDropDir * 0.045f + buffetWave * 0.03f) * stallBuffet * qDyn * s.wingArea;
    }

    // Horizontal Tail + Elevator (placed aft at +Z, receives prop slipstream at low speed -> enables tail lift on takeoff!)
    {
        Vec3 hTailPos{0.0f, 0.16f, s.length * 0.45f};
        Vec3 vLocal = vBody + Cross(omegaBody, hTailPos);
        // Add modest prop slipstream along -Z over tail surfaces (helps tail lift and low-speed authority)
        vLocal.z -= totalSlipstreamAdd * 0.55f;
        float vSq = vLocal.LengthSq();
        if (vSq > 0.25f) {
            float vMag = std::sqrt(vSq);
            float tailAlpha = std::atan2(-vLocal.y, std::max(1.5f, -vLocal.z));
            // Downwash from main wing + slight negative stabilizer incidence (-1.4 deg) for hands-off cruise trim
            tailAlpha = tailAlpha - 0.34f * aoaRad - 0.024f;
            // +elevatorDefl = pull nose up => tail generates DOWNWARD force (-Y) at aft +Z => +X pitch-up torque!
            float tailCl = Clamp(3.8f * tailAlpha - elevatorDefl * s.elevatorTorque * 0.62f * tailDamage, -1.75f, 1.75f);
            float tailArea = s.wingArea * 0.19f * tailDamage;
            float qTail = 0.5f * rho * vSq;

            Vec3 flowDir = vLocal / vMag;
            Vec3 liftDir = NormalizeOr(Cross(Cross(flowDir, Vec3{0.0f, 1.0f, 0.0f}), flowDir), {0.0f, 1.0f, 0.0f});
            Vec3 fTail = liftDir * (qTail * tailArea * tailCl) - flowDir * (qTail * tailArea * (0.015f + 0.08f * tailCl * tailCl));
            forceBody += fTail;
            torqueBody += Cross(hTailPos, fTail);
        }
    }

    // Vertical Fin + Rudder (placed aft at +Z -> weathervane yaw stability + rudder control)
    {
        Vec3 vTailPos{0.0f, 0.65f, s.length * 0.46f};
        Vec3 vLocal = vBody + Cross(omegaBody, vTailPos);
        vLocal.z -= totalSlipstreamAdd * 0.55f;
        float vSq = vLocal.LengthSq();
        if (vSq > 0.25f) {
            float localBeta = std::atan2(vLocal.x, std::max(1.5f, -vLocal.z));
            // Positive beta (+X airflow -> nose pointing left of velocity) => vertical tail generates -X force to weathervane nose right!
            // +rudderDefl (yaw right) => vertical tail pushes -X at aft (+Z) => -Y torque (nose right)!
            float sideCoeff = Clamp(-3.6f * localBeta - rudderDefl * s.rudderTorque * 0.42f * tailDamage, -1.35f, 1.35f);
            float vTailArea = s.wingArea * 0.115f * tailDamage;
            float qTail = 0.5f * rho * vSq;

            Vec3 fVTail{qTail * vTailArea * sideCoeff, 0.0f, 0.0f};
            forceBody += fVTail;
            torqueBody += Cross(vTailPos, fVTail);
        }
    }

    // Fuselage parasitic drag, gear drag, side drag, and aerodynamic angular damping
    if (speed > 0.5f) {
        Vec3 flowDir = vBody / speed;
        float cdFuse = s.cd0 * 0.56f + s.cdGear * gearDeploy;
        // Additional drag from detached wings / open damaged structure
        if (leftWingDetached)  cdFuse += 0.045f;
        if (rightWingDetached) cdFuse += 0.045f;
        if (tailDetached)      cdFuse += 0.035f;

        Vec3 fuseDrag = -flowDir * (qDyn * s.wingArea * cdFuse);
        // Side-force & vertical body drag at high sideslip/AoA
        fuseDrag.x -= qDyn * s.wingArea * 0.42f * std::sin(sideslipRad) * std::fabs(std::sin(sideslipRad));
        fuseDrag.y -= qDyn * s.wingArea * 0.25f * std::sin(aoaRad) * std::fabs(std::sin(aoaRad));
        forceBody += fuseDrag;

        // Clean physical aerodynamic rotary damping proportional to dynamic pressure & span/chord
        float dampScale = qDyn * s.wingArea * (1.0f / std::max(speed, 22.0f));
        float rollDamp  = (leftWingDetached || rightWingDetached) ? 0.35f : 1.0f;
        float pitchDamp = tailDetached ? 0.25f : 1.0f;
        torqueBody.x -= omegaBody.x * dampScale * s.meanChord * s.meanChord * 2.4f * pitchDamp;
        torqueBody.y -= omegaBody.y * dampScale * s.wingspan * 0.48f * pitchDamp;
        torqueBody.z -= omegaBody.z * dampScale * s.wingspan * 0.28f * rollDamp;
    }

    // Record aerodynamic load factor (G) before gravity & ground reactions
    loadFactorG = Clamp(forceBody.y / (s.mass * kGravity), -6.0f, 11.0f);

    // 5. World Gravity + Transform Aero Forces to World
    Vec3 totalForceWorld = rot.Rotate(forceBody) + Vec3{0.0f, -s.mass * kGravity, 0.0f};
    Vec3 totalTorqueBody = torqueBody;

    // 6. Landing Gear Ground Contact, Suspension, Braking, Rolling Resistance & Tailwheel Steering
    bool prevMainGround = MainWheelsOnGround();
    leftWheelOnGround = false;
    rightWheelOnGround = false;
    tailWheelOnGround = false;
    mainCompL = 0.0f;
    mainCompR = 0.0f;
    tailComp = 0.0f;

    onRunway = world.IsOnRunway(pos.x, pos.z, 2.0f);

    float maxWheelSinkRate = 0.0f;
    Vec3 wheelTouchPos = pos;

    if (gearDeploy > 0.65f) {
        auto SolveWheel = [&](const Vec3& localMount, float travel, bool isTail, bool& outOnGround, float& outComp) {
            // Wheel bottom contact point when strut is fully extended
            Vec3 localBottom = localMount + Vec3{0.0f, -s.wheelRadius, 0.0f};
            Vec3 wBottom = pos + rot.Rotate(localBottom);
            float groundH = world.GetTerrainHeight(wBottom.x, wBottom.z);
            if (groundH <= 0.05f) return; // Over water -> no wheel support

            float pen = groundH - wBottom.y;
            if (pen <= 0.0f) return;

            outOnGround = true;
            outComp = Saturate(pen / travel);

            Vec3 vWheel = vel + rot.Rotate(Cross(omegaBody, localBottom));
            Vec3 gNorm = world.GetTerrainNormal(wBottom.x, wBottom.z);
            float vNormal = Dot(vWheel, gNorm);
            if (-vNormal > maxWheelSinkRate) {
                maxWheelSinkRate = -vNormal;
                wheelTouchPos = {wBottom.x, groundH, wBottom.z};
            }

            // Spring-damper normal force sized to aircraft mass (damping ratio ~0.72)
            float weightShare = isTail ? 0.16f : 0.45f;
            float kSpring = (s.mass * kGravity * weightShare) / (travel * 0.28f);
            float cDamper = 2.0f * 0.72f * std::sqrt(kSpring * s.mass * weightShare);
            float fNormal = std::max(0.0f, kSpring * pen - cDamper * vNormal);

            // Prevent excessive bottom-out penetration
            if (pen > travel) {
                fNormal += kSpring * 4.0f * (pen - travel);
            }

            Vec3 fWorld = gNorm * fNormal;

            // Tangential wheel velocity
            Vec3 vTan = vWheel - gNorm * vNormal;
            Vec3 fwdHoriz = rot.Forward();
            fwdHoriz.y = 0.0f;
            fwdHoriz = NormalizeOr(fwdHoriz, {0.0f, 0.0f, -1.0f});
            Vec3 rightHoriz = Cross(fwdHoriz, Vec3{0.0f, 1.0f, 0.0f});

            // Tailwheel steering with rudder input on the ground
            if (isTail) {
                float steerRad = -rudderDefl * 24.0f * kDegToRad;
                float cs = std::cos(steerRad), sn = std::sin(steerRad);
                Vec3 steeredFwd = fwdHoriz * cs + rightHoriz * sn;
                Vec3 steeredRight = Cross(steeredFwd, Vec3{0.0f, 1.0f, 0.0f});
                fwdHoriz = steeredFwd;
                rightHoriz = steeredRight;
            }

            float vFwd = Dot(vTan, fwdHoriz);
            float vLat = Dot(vTan, rightHoriz);

            // Surface-dependent rolling resistance & braking
            SurfaceType surf = world.GetSurfaceType(wBottom.x, wBottom.z);
            bool paved = (surf == SurfaceType::RunwayAsphalt || surf == SurfaceType::ConcreteApron);
            float muRoll = paved ? 0.022f : 0.068f;
            bool braking = !isTail && (controls.wheelBrakes || controls.parkingBrake);
            float muLong = braking ? (paved ? 0.54f : 0.44f) : muRoll;
            float muLat  = paved ? 0.85f : 0.55f;

            // Smooth static/kinetic friction near zero velocity (eliminates jitter while parked!)
            float fLong = -Clamp(vFwd * 1.8f, -1.0f, 1.0f) * muLong * fNormal;
            float fLat  = -Clamp(vLat * 2.2f, -1.0f, 1.0f) * muLat  * fNormal;

            // Extra hold force when parking brake engaged at low throttle
            if (controls.parkingBrake && !isTail && std::fabs(vFwd) < 2.0f) {
                fLong -= vFwd * s.mass * 4.0f;
            }

            fWorld += fwdHoriz * fLong + rightHoriz * fLat;

            totalForceWorld += fWorld;
            totalTorqueBody += Cross(localBottom, rot.InvRotate(fWorld));

            // Spin main wheels visually when rolling
            if (!isTail) {
                wheelSpinRad = std::fmod(wheelSpinRad + (vFwd / s.wheelRadius) * dt, kTwoPi);
            }
        };

        SolveWheel(s.leftMainWheelPos,  s.mainStrutTravel, false, leftWheelOnGround,  mainCompL);
        SolveWheel(s.rightMainWheelPos, s.mainStrutTravel, false, rightWheelOnGround, mainCompR);
        SolveWheel(s.tailWheelPos,      s.tailStrutTravel, true,  tailWheelOnGround,  tailComp);
    }

    // Track takeoff, touchdown, bounce & runway stop
    bool currMainGround = MainWheelsOnGround();
    if (!WeightOnWheels()) {
        airborneTime += dt;
        if (airborneTime > 0.6f && heightAGL > 3.0f) {
            hasTakenOff = true;
        }
        // If we were previously landed after taking off and lifted back off -> bounce!
        if (firstTouchdownRecorded && airborneTime > 0.15f && heightAGL > 1.2f) {
            bouncedAfterTouchdown = true;
        }
    } else {
        if (!prevMainGround && currMainGround && hasTakenOff) {
            // Touchdown event!
            if (maxWheelSinkRate > 1.2f) {
                outEvents.hardTouchdown = true;
                outEvents.touchdownPos = wheelTouchPos;
                outEvents.touchdownSinkRate = maxWheelSinkRate;
            }
            if (!firstTouchdownRecorded) {
                firstTouchdownRecorded = true;
                firstTouchdownOnRunway = world.IsOnRunway(pos.x, pos.z, 0.0f);
                firstTouchdownCenterErr = std::fabs(pos.x); // Runway centerline is east = 0
                firstTouchdownSinkRate = maxWheelSinkRate;
            }
            // Excessive sink rate on landing damages gear/crashes
            if (maxWheelSinkRate > 9.5f && alive) {
                alive = false;
                outEvents.crashed = true;
                outEvents.crashPos = wheelTouchPos;
                outEvents.crashNormal = world.GetTerrainNormal(wheelTouchPos.x, wheelTouchPos.z);
                outEvents.crashEnergy = 0.5f * s.mass * vel.LengthSq();
            }
        }
        airborneTime = 0.0f;
        groundRollTime += dt;
    }

    // Mission completion runway stop timer (main wheels on runway, gear down, speed < 25 km/h = 6.944 m/s)
    if (alive && hasTakenOff && gearDeploy > 0.98f && MainWheelsOnGround() &&
        world.IsOnRunway(pos.x, pos.z, 0.0f) && (groundSpeed * 3.6f) < 25.0f) {
        stoppedOnRunwayTimer += dt;
    } else {
        stoppedOnRunwayTimer = 0.0f;
    }

    // 7. Integrate Rigid-Body Linear & Angular Velocity (Symplectic Euler)
    Vec3 accelWorld = totalForceWorld / s.mass;
    vel += accelWorld * dt;

    // Euler's rotational equations: I * dw/dt = tau - w x (I * w)
    Vec3 Iw{s.inertia.x * omegaBody.x, s.inertia.y * omegaBody.y, s.inertia.z * omegaBody.z};
    Vec3 gyro = Cross(omegaBody, Iw);
    Vec3 alphaBody{
        (totalTorqueBody.x - gyro.x) / s.inertia.x,
        (totalTorqueBody.y - gyro.y) / s.inertia.y,
        (totalTorqueBody.z - gyro.z) / s.inertia.z
    };
    omegaBody += alphaBody * dt;

    // Gentle stability clamp on angular velocity (prevents numerical explosion during breakup)
    float maxOmega = alive ? 6.5f : 10.0f;
    if (omegaBody.LengthSq() > maxOmega * maxOmega) {
        omegaBody = Normalize(omegaBody) * maxOmega;
    }

    // Extra resting brake settle so idle parked aircraft stays completely motionless
    if (controls.parkingBrake && WeightOnWheels() && engineThrottleEff[0] < 0.05f && vel.LengthSq() < 0.09f) {
        vel = vel * 0.7f;
        omegaBody = omegaBody * 0.7f;
        if (vel.LengthSq() < 1e-4f) vel = {0.0f, 0.0f, 0.0f};
    }

    Vec3 nextPos = pos + vel * dt;
    rot = IntegrateQuatBody(rot, omegaBody, dt);

    // 8. Continuous Terrain, Water & Scenery Collision Check (prevents tunneling at high speed!)
    auto CheckBodyContact = [&]() {
        // Check swept center + nose + wingtips against terrain/water
        float hitT = 0.0f;
        Vec3 hitP{}, hitN{};
        if (world.RaycastTerrain(pos, nextPos, hitT, hitP, hitN)) {
            float impactSpeed = vel.Length();
            float sinkSpeed = std::max(0.0f, -Dot(vel, hitN));
            bool water = (world.GetTerrainHeight(hitP.x, hitP.z) <= 0.05f);

            // Allow survivable gentle belly slide if gear up, low sink rate, over level ground
            bool gentleBelly = (!water && gearDeploy < 0.5f && sinkSpeed < 5.0f && hitN.y > 0.92f && impactSpeed < 55.0f);
            if (gentleBelly) {
                nextPos = hitP + hitN * 0.85f;
                vel = vel - hitN * Dot(vel, hitN);
                vel *= (1.0f - Clamp(2.2f * dt, 0.0f, 0.4f)); // Sliding friction -> loses energy monotonically!
                omegaBody *= 0.85f;
                if (alive) {
                    alive = false; // Belly slide ends in a sliding wreck
                    outEvents.crashed = true;
                    outEvents.hitWater = false;
                    outEvents.crashPos = hitP;
                    outEvents.crashNormal = hitN;
                    outEvents.crashEnergy = 0.5f * s.mass * sinkSpeed * sinkSpeed;
                }
            } else {
                nextPos = hitP + hitN * 0.8f;
                vel = {0.0f, 0.0f, 0.0f};
                omegaBody = {0.0f, 0.0f, 0.0f};
                if (alive || !brokeUp) {
                    alive = false;
                    outEvents.crashed = true;
                    outEvents.hitWater = water;
                    outEvents.crashPos = hitP;
                    outEvents.crashNormal = hitN;
                    outEvents.crashEnergy = 0.5f * s.mass * impactSpeed * impactSpeed;
                }
            }
            return;
        }

        // Check swept fuselage/wingtip hull points against surface height & solid buildings/cargo ship
        const Vec3 hullProbes[4] = {
            {0.0f, -0.55f, -s.length * 0.42f}, // Nose bottom
            {0.0f, -0.55f,  s.length * 0.40f}, // Rear belly
            {-s.wingspan * 0.48f, 0.0f, -0.3f}, // Left wingtip
            { s.wingspan * 0.48f, 0.0f, -0.3f}  // Right wingtip
        };
        for (int i = 0; i < 4; ++i) {
            if (i == 2 && leftWingDetached) continue;
            if (i == 3 && rightWingDetached) continue;
            Vec3 wp = nextPos + rot.Rotate(hullProbes[i]);
            float surfH = world.GetSurfaceHeight(wp.x, wp.z);
            if (wp.y < surfH) {
                bool water = (world.GetTerrainHeight(wp.x, wp.z) <= 0.05f);
                // If gently resting on gear on runway, wingtips won't touch; if belly/nose/wingtip digs in -> crash/scrape!
                if (water || !WeightOnWheels() || vel.Length() > 14.0f) {
                    float impactSpd = vel.Length();
                    Vec3 n = water ? Vec3{0, 1, 0} : world.GetTerrainNormal(wp.x, wp.z);
                    nextPos.y += (surfH - wp.y) + 0.15f;
                    // Never bounce wreckage with energy gain!
                    float vn = Dot(vel, n);
                    if (vn < 0.0f) vel -= n * vn;
                    vel *= 0.25f;
                    omegaBody *= 0.25f;
                    if (alive) {
                        alive = false;
                        outEvents.crashed = true;
                        outEvents.hitWater = water;
                        outEvents.crashPos = {wp.x, surfH, wp.z};
                        outEvents.crashNormal = n;
                        outEvents.crashEnergy = 0.5f * s.mass * impactSpd * impactSpd;
                    }
                    return;
                }
            }
        }

        // Solid scenery collision (hangars, lighthouse, tower, warehouses, cargo ship)
        PropKind hitKind = PropKind::Hangar;
        if (world.RaycastScenery(pos, nextPos, hitT, hitP, hitN, &hitKind)) {
            float impactSpd = vel.Length();
            nextPos = hitP + hitN * 1.2f;
            vel = {0.0f, 0.0f, 0.0f};
            omegaBody = {0.0f, 0.0f, 0.0f};
            if (alive) {
                alive = false;
                outEvents.crashed = true;
                outEvents.hitScenery = true;
                outEvents.crashPos = hitP;
                outEvents.crashNormal = hitN;
                outEvents.crashEnergy = 0.5f * s.mass * impactSpd * impactSpd;
            }
        }
    };

    CheckBodyContact();

    // NaN / Inf safety guard
    if (!nextPos.IsFinite() || !vel.IsFinite() || !omegaBody.IsFinite() || !rot.IsFinite()) {
        nextPos = prevPos;
        vel = {0.0f, 0.0f, 0.0f};
        omegaBody = {0.0f, 0.0f, 0.0f};
        rot = prevRot.Normalized();
    }

    pos = nextPos;
    altitudeASL = pos.y;
    heightAGL = std::max(0.0f, pos.y - world.GetSurfaceHeight(pos.x, pos.z));
}

} // namespace bw
