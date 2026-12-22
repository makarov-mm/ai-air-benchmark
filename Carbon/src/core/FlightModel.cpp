#include "core/FlightModel.h"

namespace bw {

namespace {

const AircraftTuning kKestrelTuning = [] {
    AircraftTuning t{};
    t.name = "Kestrel K-1";
    t.massKg = 3400.0f;
    t.inertiaDiag = {10400.0f, 15800.0f, 7400.0f};
    t.lengthM = 9.2f;
    t.wingspanM = 11.4f;
    t.wingAreaM2 = 22.0f;
    t.aspectRatio = (11.4f * 11.4f) / 22.0f;
    t.oswaldEfficiency = 0.80f;

    t.numEngines = 1;
    t.maxPowerKwPerEngine = 1250.0f;
    t.idleRpm = 720.0f;
    t.maxRpm = 2700.0f;
    t.propEfficiencyPeak = 0.845f;
    t.maxStaticThrustPerEngineN = 9500.0f;

    t.clZeroAoA = 0.16f;
    t.clSlopePerRad = 5.35f;
    t.clMaxClean = 1.46f;        // Calibrated for ~145 km/h clean 1g stall
    t.flapClTakeoff = 0.32f;
    t.flapClLanding = 0.64f;     // Calibrated for ~120 km/h landing-flaps 1g stall
    t.stallAngleRad = 0.255f;

    t.cd0Clean = 0.0222f;        // ~540 km/h max level TAS
    t.cdGear = 0.017f;
    t.cdFlapTakeoff = 0.015f;
    t.cdFlapLanding = 0.048f;

    t.aileronAuthority = 1.0f;
    t.elevatorAuthority = 1.0f;
    t.rudderAuthority = 1.0f;

    t.maxFuselageHp = 100.0f;
    t.maxWingHp = 55.0f;
    t.maxTailHp = 45.0f;
    t.maxEngineHp = 50.0f;

    t.wheelAttachLocal[0] = {-1.64f, -1.48f, -0.92f};
    t.wheelAttachLocal[1] = { 1.64f, -1.48f, -0.92f};
    t.wheelAttachLocal[2] = { 0.00f, -0.78f,  4.45f};
    t.wheelRadius[0] = 0.34f;
    t.wheelRadius[1] = 0.34f;
    t.wheelRadius[2] = 0.16f;
    t.maxSuspensionTravel[0] = 0.26f;
    t.maxSuspensionTravel[1] = 0.26f;
    t.maxSuspensionTravel[2] = 0.15f;
    t.suspensionStiffness[0] = 160000.0f;
    t.suspensionStiffness[1] = 160000.0f;
    t.suspensionStiffness[2] = 72000.0f;
    t.suspensionDamping[0] = 21000.0f;
    t.suspensionDamping[1] = 21000.0f;
    t.suspensionDamping[2] = 9500.0f;
    return t;
}();

const AircraftTuning kViperTuning = [] {
    AircraftTuning t = kKestrelTuning;
    t.name = "Viper V-3";
    t.massKg = 3080.0f;
    t.inertiaDiag = {9100.0f, 13800.0f, 6100.0f};
    t.lengthM = 8.8f;
    t.wingspanM = 10.6f;
    t.wingAreaM2 = 19.6f;
    t.aspectRatio = (10.6f * 10.6f) / 19.6f;
    t.maxPowerKwPerEngine = 1130.0f;
    t.maxStaticThrustPerEngineN = 9800.0f;
    t.cd0Clean = 0.0242f;        // Slightly lower top speed (~512 km/h) than Kestrel
    t.aileronAuthority = 1.14f;  // Slightly better roll response than Kestrel
    t.elevatorAuthority = 1.04f;
    t.wheelAttachLocal[0] = {-1.52f, -1.42f, -0.54f};
    t.wheelAttachLocal[1] = { 1.52f, -1.42f, -0.54f};
    t.wheelAttachLocal[2] = { 0.00f, -0.74f,  4.25f};
    return t;
}();

const AircraftTuning kMantaTuning = [] {
    AircraftTuning t = kKestrelTuning;
    t.name = "Manta M-2";
    t.massKg = 7400.0f;
    t.inertiaDiag = {36000.0f, 58000.0f, 34000.0f};
    t.lengthM = 13.8f;
    t.wingspanM = 18.6f;
    t.wingAreaM2 = 44.0f;
    t.aspectRatio = (18.6f * 18.6f) / 44.0f;
    t.oswaldEfficiency = 0.78f;

    t.numEngines = 2;
    t.maxPowerKwPerEngine = 680.0f; // 2 x 680 kW = 1360 kW
    t.maxRpm = 2450.0f;
    t.propEfficiencyPeak = 0.81f;
    t.maxStaticThrustPerEngineN = 8200.0f;

    t.clZeroAoA = 0.20f;
    t.clSlopePerRad = 5.05f;
    t.clMaxClean = 1.58f;
    t.cd0Clean = 0.0355f;        // Calibrated for ~360 km/h (100 m/s) level speed!

    t.aileronAuthority = 0.56f;  // Heavier, slower to turn
    t.elevatorAuthority = 0.72f;
    t.rudderAuthority = 0.85f;

    t.maxFuselageHp = 170.0f;
    t.maxWingHp = 85.0f;
    t.maxTailHp = 65.0f;
    t.maxEngineHp = 65.0f;

    t.wheelAttachLocal[0] = {-2.85f, -1.78f, -0.65f};
    t.wheelAttachLocal[1] = { 2.85f, -1.78f, -0.65f};
    t.wheelAttachLocal[2] = { 0.00f, -0.92f,  6.35f};
    t.wheelRadius[0] = 0.44f;
    t.wheelRadius[1] = 0.44f;
    t.wheelRadius[2] = 0.22f;
    t.suspensionStiffness[0] = 320000.0f;
    t.suspensionStiffness[1] = 320000.0f;
    t.suspensionStiffness[2] = 140000.0f;
    t.suspensionDamping[0] = 42000.0f;
    t.suspensionDamping[1] = 42000.0f;
    t.suspensionDamping[2] = 18000.0f;
    return t;
}();

// Smooth wing lift coefficient curve with linear regime, rounded peak at clMax, and smooth post-stall falloff.
float EvaluateWingLiftCoeff(float alphaRad, float clZero, float clSlope, float clMax, float* outStallFrac = nullptr) {
    // Positive stall angle where linear curve reaches clMax + cushion
    float alphaPeak = (clMax - clZero) / clSlope + 0.038f;
    float alphaNegPeak = (-0.82f * clMax - clZero) / clSlope - 0.038f;

    float stallFrac = 0.0f;
    float cl = 0.0f;

    if (alphaRad >= 0.0f || alphaRad > alphaNegPeak * 0.7f) {
        if (alphaRad <= alphaPeak - 0.075f) {
            cl = clZero + clSlope * alphaRad;
        } else if (alphaRad <= alphaPeak) {
            // Smooth quadratic cap approaching clMax
            float t = (alphaRad - (alphaPeak - 0.075f)) / 0.075f;
            float clLin = clZero + clSlope * (alphaPeak - 0.075f);
            // Hermite blend to peak (derivative 0 at alphaPeak)
            float h00 = 2.0f * t * t * t - 3.0f * t * t + 1.0f;
            float h10 = t * t * t - 2.0f * t * t + t;
            float h01 = -2.0f * t * t * t + 3.0f * t * t;
            cl = h00 * clLin + h10 * (clSlope * 0.075f) + h01 * clMax;
            stallFrac = 0.25f * t * t;
        } else {
            // Post-stall falloff into separated flat-plate flow
            float over = alphaRad - alphaPeak;
            stallFrac = Saturate(0.25f + over / 0.16f);
            float postBlend = SmoothStep(0.0f, 0.22f, over);
            float flatPlate = 1.05f * std::sin(2.0f * alphaRad);
            float nearPost = clMax * (1.0f - 0.34f * SmoothStep(0.0f, 0.14f, over));
            cl = Lerp(nearPost, flatPlate, postBlend);
        }
    } else {
        // Inverted / negative AoA stall
        float under = alphaNegPeak - alphaRad;
        if (under <= 0.0f) {
            cl = std::max(-0.82f * clMax, clZero + clSlope * alphaRad);
        } else {
            stallFrac = Saturate(under / 0.18f);
            float postBlend = SmoothStep(0.0f, 0.22f, under);
            float flatPlate = 1.05f * std::sin(2.0f * alphaRad);
            cl = Lerp(-0.82f * clMax * 0.72f, flatPlate, postBlend);
        }
    }

    if (outStallFrac) *outStallFrac = stallFrac;
    return cl;
}

} // namespace

const AircraftTuning& GetAircraftTuning(AircraftType type) {
    switch (type) {
        case AircraftType::KestrelK1: return kKestrelTuning;
        case AircraftType::ViperV3:   return kViperTuning;
        case AircraftType::MantaM2:   return kMantaTuning;
    }
    return kKestrelTuning;
}

float ComputeAirDensity(float altitudeM) {
    float h = Clamp(altitudeM, -200.0f, 11000.0f);
    // ISA troposphere density
    float tempRatio = std::max(0.2f, 1.0f - 0.0000225577f * h);
    return kSeaLevelDensity * std::pow(tempRatio, 4.25588f);
}

void InitializeAircraft(
    AircraftState& ac,
    int id,
    AircraftType type,
    bool isPlayer,
    const Vec3& worldPos,
    float headingDeg,
    float initialSpeedMps,
    bool onGroundStart) {
    const AircraftTuning& t = GetAircraftTuning(type);
    ac = AircraftState{};
    ac.id = id;
    ac.type = type;
    ac.isPlayer = isPlayer;
    ac.active = true;

    ac.fuselageIntegrity = t.maxFuselageHp;
    ac.leftWingIntegrity = t.maxWingHp;
    ac.rightWingIntegrity = t.maxWingHp;
    ac.tailIntegrity = t.maxTailHp;

    for (int e = 0; e < 2; ++e) {
        ac.engines[e].maxIntegrity = t.maxEngineHp;
        ac.engines[e].integrity = (e < t.numEngines) ? t.maxEngineHp : 0.0f;
        ac.engines[e].rpm = onGroundStart ? t.idleRpm : Lerp(t.idleRpm, t.maxRpm, 0.72f);
        ac.engines[e].propAngleRad = static_cast<float>(id * 1.7 + e * 2.3);
        ac.engines[e].failed = (e >= t.numEngines);
    }

    if (type == AircraftType::KestrelK1) {
        ac.gunAmmoRemaining = 1600; // 4 guns x 400
        ac.rocketRailMask = 0xFFu;
        ac.rocketsRemaining = 8;
    } else if (type == AircraftType::ViperV3) {
        ac.gunAmmoRemaining = 700;  // 2 guns x 350
        ac.rocketRailMask = 0u;
        ac.rocketsRemaining = 0;
    } else {
        ac.gunAmmoRemaining = 0;    // Manta has no turret/guns
        ac.rocketRailMask = 0u;
        ac.rocketsRemaining = 0;
    }

    if (onGroundStart) {
        // Taildragger resting attitude on level runway: compute deck pitch from main vs tail wheel height
        float dy = (-t.wheelAttachLocal[0].y + t.wheelRadius[0] - 0.055f) -
                   (-t.wheelAttachLocal[2].y + t.wheelRadius[2] - 0.035f);
        float dz = t.wheelAttachLocal[2].z - t.wheelAttachLocal[0].z;
        float restPitchDeg = std::atan2(dy, dz) * kRadToDeg;

        ac.orientation = Quat::FromHeadingPitchRollDeg(headingDeg, restPitchDeg, 0.0f);
        // Set exact CoM height so main wheels sit in static equilibrium on surface worldPos.y
        Vec3 mainWheelWorldOffset = ac.orientation.Rotate(t.wheelAttachLocal[0] - Vec3{0.0f, t.wheelRadius[0] - 0.055f, 0.0f});
        ac.position = {worldPos.x, worldPos.y - mainWheelWorldOffset.y, worldPos.z};
        ac.velocity = {0.0f, 0.0f, 0.0f};

        ac.gearTargetDown = true;
        ac.gearExtension = 1.0f;
        ac.flapTarget = FlapMode::Takeoff;
        ac.flapExtension = 0.38f;
        ac.controls.throttle = 0.0f;
        ac.controls.brakes = true;
        ac.weightOnWheels = true;
        ac.mainWheelsOnGround = true;
        ac.mainWheelsOnRunway = true;
        ac.wheels[0].onGround = true; ac.wheels[0].onRunway = true; ac.wheels[0].compression = 0.055f;
        ac.wheels[1].onGround = true; ac.wheels[1].onRunway = true; ac.wheels[1].compression = 0.055f;
        ac.wheels[2].onGround = true; ac.wheels[2].onRunway = true; ac.wheels[2].compression = 0.035f;
    } else {
        ac.orientation = Quat::FromHeadingPitchRollDeg(headingDeg, 1.8f, 0.0f);
        ac.position = worldPos;
        Vec3 fwdHoriz = Quat::FromHeadingPitchRollDeg(headingDeg, 0.0f, 0.0f).Forward();
        ac.velocity = fwdHoriz * initialSpeedMps;
        ac.gearTargetDown = false;
        ac.gearExtension = 0.0f;
        ac.flapTarget = FlapMode::Up;
        ac.flapExtension = 0.0f;
        ac.controls.throttle = 0.72f;
        ac.controls.brakes = false;
    }

    ac.prevPosition = ac.position;
    ac.prevOrientation = ac.orientation;
    ac.altitudeM = ac.position.y;
    ac.groundSpeedMps = ac.velocity.Length();
    Vec3 vAir = ac.velocity - World::GetWindVelocityWorld();
    ac.trueAirspeedMps = vAir.Length();
    float rhoRatio = ComputeAirDensity(ac.altitudeM) / kSeaLevelDensity;
    ac.indicatedAirspeedMps = ac.trueAirspeedMps * std::sqrt(std::max(0.05f, rhoRatio));
}

void StepAircraftPhysics(
    AircraftState& ac,
    const World& world,
    float dt,
    StepEvents* outEvents) {
    if (outEvents) *outEvents = StepEvents{};
    if (!ac.active) return;

    ac.prevPosition = ac.position;
    ac.prevOrientation = ac.orientation;

    if (ac.impactCooldownSec > 0.0f) ac.impactCooldownSec = std::max(0.0f, ac.impactCooldownSec - dt);

    const AircraftTuning& t = GetAircraftTuning(ac.type);

    // If crashed and resting on surface, bleed remaining motion without gaining energy
    if (ac.crashedOnSurface) {
        float surfH = world.GetSurfaceHeightWorld(ac.position.x, ac.position.z);
        bool overWater = world.GetTerrainHeightWorld(ac.position.x, ac.position.z) <= 0.0f;
        if (overWater) {
            // Sinking heavy wreck
            ac.velocity.x *= std::exp(-2.5f * dt);
            ac.velocity.z *= std::exp(-2.5f * dt);
            ac.velocity.y = Clamp(ac.velocity.y - 3.0f * dt, -4.5f, 0.0f);
            ac.angularVelocityBody *= std::exp(-3.0f * dt);
            ac.position += ac.velocity * dt;
            ac.orientation = ac.orientation.IntegrateBodyAngularVelocity(ac.angularVelocityBody, dt);
        } else {
            // Sliding wreck on ground
            ac.velocity.x *= std::exp(-2.2f * dt);
            ac.velocity.z *= std::exp(-2.2f * dt);
            ac.velocity.y = 0.0f;
            ac.angularVelocityBody *= std::exp(-4.5f * dt);
            ac.position += ac.velocity * dt;
            ac.position.y = std::max(surfH + 0.55f, world.GetSurfaceHeightWorld(ac.position.x, ac.position.z) + 0.55f);
            ac.orientation = ac.orientation.IntegrateBodyAngularVelocity(ac.angularVelocityBody, dt);
        }
        ac.altitudeM = ac.position.y;
        ac.groundSpeedMps = ac.velocity.Length();
        ac.trueAirspeedMps = (ac.velocity - World::GetWindVelocityWorld()).Length();
        ac.indicatedAirspeedMps = ac.trueAirspeedMps;
        return;
    }

    // ---------------------------------------------------------
    // 1. Landing Gear & Flaps Actuation
    // ---------------------------------------------------------
    // Prevent gear retraction while weight is on wheels!
    if (ac.weightOnWheels && !ac.gearTargetDown) {
        ac.gearTargetDown = true;
    }
    float targetGear = ac.gearTargetDown ? 1.0f : 0.0f;
    float gearRate = 1.0f / 3.0f; // 3.0 seconds travel
    if (ac.gearExtension < targetGear) {
        ac.gearExtension = std::min(targetGear, ac.gearExtension + gearRate * dt);
    } else if (ac.gearExtension > targetGear) {
        ac.gearExtension = std::max(targetGear, ac.gearExtension - gearRate * dt);
    }

    float targetFlap = 0.0f;
    switch (ac.flapTarget) {
        case FlapMode::Up:      targetFlap = 0.0f;  break;
        case FlapMode::Takeoff: targetFlap = 0.50f; break;
        case FlapMode::Landing: targetFlap = 1.0f;  break;
    }
    float flapRate = 0.55f;
    if (ac.flapExtension < targetFlap) {
        ac.flapExtension = std::min(targetFlap, ac.flapExtension + flapRate * dt);
    } else if (ac.flapExtension > targetFlap) {
        ac.flapExtension = std::max(targetFlap, ac.flapExtension - flapRate * dt);
    }

    // ---------------------------------------------------------
    // 2. Air-relative Kinematics & Control Surface Smoothing
    // ---------------------------------------------------------
    Vec3 windWorld = World::GetWindVelocityWorld();
    Vec3 vAirWorld = ac.velocity - windWorld;
    Vec3 vAirBody = ac.orientation.InverseRotate(vAirWorld); //Aircraft motion through air in body frame (+X right, +Y up, -Z forward)

    float forwardAirspeed = -vAirBody.z; // Positive when flying nose-first
    float tas = vAirBody.Length();
    float rho = ComputeAirDensity(ac.position.y);
    float ias = tas * std::sqrt(std::max(0.05f, rho / kSeaLevelDensity));
    float dynPress = 0.5f * rho * tas * tas;

    // Angle of attack (alpha) & sideslip (beta)
    // When flying forward (vAirBody.z < 0) and pitching nose up relative to velocity (vAirBody.y < 0),
    // airflow comes from below the wing => positive AoA: alpha = atan2(-vAirBody.y, max(-vAirBody.z, eps)).
    float alpha = 0.0f;
    float beta = 0.0f;
    if (tas > 1.0f) {
        alpha = std::atan2(-vAirBody.y, std::max(std::fabs(vAirBody.z), 0.5f));
        if (vAirBody.z > 0.5f) {
            // Tail-sliding rare edge case
            alpha = WrapAngleRad(std::atan2(-vAirBody.y, -vAirBody.z));
        }
        beta = std::asin(Clamp(vAirBody.x / tas, -1.0f, 1.0f));
    }

    // High-speed control stiffening (control compressibility / stick force limit above 380 km/h)
    float highSpeedStiff = 1.0f / (1.0f + std::max(0.0f, (ias - 115.0f) * 0.011f));

    // Modest pitch trim & coordinated-turn rudder assist for keyboard approachability (never steers toward enemies!)
    float targetTrim = Clamp(0.085f - 0.00058f * ias, -0.04f, 0.08f);
    ac.pitchTrim = Lerp(ac.pitchTrim, targetTrim, Saturate(1.5f * dt));

    Vec3 rightWorld = ac.orientation.Right();
    float bankSin = Clamp(-rightWorld.y, -1.0f, 1.0f); // Positive when banked right
    float coordRudderAssist = (!ac.weightOnWheels && std::fabs(ac.controls.yawInput) < 0.05f)
        ? Clamp(0.14f * bankSin - 0.35f * beta, -0.22f, 0.22f)
        : 0.0f;

    float targetAileron = Clamp(ac.controls.rollInput, -1.0f, 1.0f) * highSpeedStiff;
    float targetElevator = Clamp(ac.controls.pitchInput * highSpeedStiff + ac.pitchTrim, -1.0f, 1.0f);
    float targetRudder = Clamp(ac.controls.yawInput + coordRudderAssist, -1.0f, 1.0f);

    float surfRate = 7.5f;
    ac.aileronDeflection = Lerp(ac.aileronDeflection, targetAileron, Saturate(surfRate * dt));
    ac.elevatorDeflection = Lerp(ac.elevatorDeflection, targetElevator, Saturate(surfRate * dt));
    ac.rudderDeflection = Lerp(ac.rudderDeflection, targetRudder, Saturate(surfRate * dt));

    // ---------------------------------------------------------
    // 3. Engine Power, RPM, Thrust & Propeller Slipstream
    // ---------------------------------------------------------
    Vec3 totalForceBody{0.0f, 0.0f, 0.0f};
    Vec3 totalMomentBody{0.0f, 0.0f, 0.0f};

    auto addForceAtLocalPos = [&](const Vec3& localPos, const Vec3& forceBody) {
        totalForceBody += forceBody;
        totalMomentBody += localPos.Cross(forceBody);
    };

    float altPowerFactor = std::pow(rho / kSeaLevelDensity, 0.75f); // Supercharged piston engine falloff
    float totalSlipstreamBoostMps = 0.0f;

    for (int e = 0; e < t.numEngines; ++e) {
        EngineState& eng = ac.engines[e];
        if (ac.catastrophicallyDestroyed || eng.integrity <= 0.0f) {
            eng.integrity = 0.0f;
            eng.failed = true;
        }

        Vec3 engPosLocal{0.0f, 0.0f, -2.85f};
        if (t.numEngines == 2) {
            engPosLocal = {e == 0 ? -2.85f : 2.85f, -0.08f, -1.55f};
        }

        float hpFrac = eng.IntegrityFraction();
        float powerHealth = 1.0f;
        float surgeMod = 1.0f;
        if (eng.failed) {
            powerHealth = 0.0f;
        } else if (hpFrac < 0.25f) {
            eng.surgePhase += dt * (9.5f + 4.0f * static_cast<float>(e));
            surgeMod = 0.72f + 0.28f * std::sin(eng.surgePhase) * std::cos(eng.surgePhase * 2.3f);
            powerHealth = Lerp(0.18f, 0.45f, hpFrac / 0.25f) * surgeMod;
        } else if (hpFrac < 0.60f) {
            powerHealth = Lerp(0.45f, 1.0f, (hpFrac - 0.25f) / 0.35f);
        }

        float throttle = Clamp(ac.controls.throttle, 0.0f, 1.0f);
        if (eng.failed) {
            // Windmilling / stopped propeller drag
            float windmillRpm = Clamp(forwardAirspeed * 7.5f, 0.0f, 620.0f);
            eng.rpm = Lerp(eng.rpm, windmillRpm, Saturate(1.6f * dt));
            eng.currentPowerKw = 0.0f;
            float windmillDrag = 0.5f * rho * std::max(0.0f, forwardAirspeed) * std::max(0.0f, forwardAirspeed) * 0.38f;
            eng.currentThrustN = -windmillDrag;
        } else {
            float targetRpm = Lerp(t.idleRpm, t.maxRpm, std::pow(throttle, 0.75f)) * surgeMod;
            eng.rpm = Lerp(eng.rpm, targetRpm, Saturate(3.2f * dt));

            float availPowerKw = t.maxPowerKwPerEngine * altPowerFactor * powerHealth * (0.04f + 0.96f * throttle);
            eng.currentPowerKw = availPowerKw;

            // Variable-pitch / constant-speed propeller efficiency curve eta(V)
            // Rises smoothly from static thrust at V=0 to peak eta_max at cruise/top speed.
            float vEff = std::max(0.0f, forwardAirspeed);
            float eta = t.propEfficiencyPeak * (1.0f - 0.52f * std::exp(-vEff / 52.0f));
            float propThrustFromPower = (availPowerKw * 1000.0f * eta) / std::max(vEff, 18.0f);
            float maxStatic = t.maxStaticThrustPerEngineN * altPowerFactor * powerHealth * (0.045f + 0.955f * throttle);
            float rawThrust = std::min(propThrustFromPower, maxStatic * (1.0f + 0.08f * SmoothStep(0.0f, 45.0f, vEff)));

            // Idle propeller braking drag at high airspeed & low throttle
            float idlePropDrag = (1.0f - throttle) * 0.5f * rho * vEff * vEff * 0.24f;
            eng.currentThrustN = rawThrust - idlePropDrag;

            if (eng.currentThrustN > 0.0f) {
                // Modest slipstream velocity over tail at low speed
                float diskArea = 7.5f;
                float inducedWash = std::sqrt(vEff * vEff + 2.0f * eng.currentThrustN / (rho * diskArea)) - vEff;
                totalSlipstreamBoostMps += inducedWash * (0.42f / static_cast<float>(t.numEngines));
            }

            // Modest propeller reaction torque around roll axis (+Z aft / -Z fwd)
            if (t.numEngines == 1) {
                totalMomentBody.z += eng.currentThrustN * 0.045f; // Subtle realistic left-roll reaction torque
            }
        }

        eng.propAngleRad = std::fmod(eng.propAngleRad + (eng.rpm / 60.0f) * kTwoPi * dt, kTwoPi);
        // Apply thrust along forward axis (-Z) at engine nacelle local position!
        // For Manta twin engines at x = +/- 2.85 m, one failed engine automatically creates yawing moment!
        addForceAtLocalPos(engPosLocal, {0.0f, 0.0f, -eng.currentThrustN});
    }

    // ---------------------------------------------------------
    // 4. Component-Level Aerodynamics (Left Wing, Right Wing, Tail, Fuselage)
    // ---------------------------------------------------------
    float leftWingHpFrac = ac.leftWingDetached ? 0.0f : Saturate(ac.leftWingIntegrity / t.maxWingHp);
    float rightWingHpFrac = ac.rightWingDetached ? 0.0f : Saturate(ac.rightWingIntegrity / t.maxWingHp);
    float tailHpFrac = ac.tailDetached ? 0.0f : Saturate(ac.tailIntegrity / t.maxTailHp);

    // Flap lift & drag increments (flapExtension: 0.0=UP, 0.5=TAKEOFF, 1.0=LANDING)
    float flapCl = (ac.flapExtension <= 0.5f)
        ? Lerp(0.0f, t.flapClTakeoff, ac.flapExtension * 2.0f)
        : Lerp(t.flapClTakeoff, t.flapClLanding, (ac.flapExtension - 0.5f) * 2.0f);
    float flapCd = (ac.flapExtension <= 0.5f)
        ? Lerp(0.0f, t.cdFlapTakeoff, ac.flapExtension * 2.0f)
        : Lerp(t.cdFlapTakeoff, t.cdFlapLanding, (ac.flapExtension - 0.5f) * 2.0f);

    float halfSpanCp = t.wingspanM * 0.235f;
    Vec3 leftWingCp{-halfSpanCp, -0.05f, 0.02f};
    Vec3 rightWingCp{ halfSpanCp, -0.05f, 0.02f};

    float stallLeft = 0.0f;
    float stallRight = 0.0f;

    auto computeWingHalfForce = [&](const Vec3& cpLocal, float aileronSign, float hpFrac, bool detached, float& outStall) {
        // Local velocity of air past this wing half: v_air_wing = vAirBody + omega x cpLocal
        Vec3 vLocal = vAirBody + ac.angularVelocityBody.Cross(cpLocal);
        float vMag = vLocal.Length();
        if (vMag < 0.5f) return;

        float qLocal = 0.5f * rho * vMag * vMag;
        float halfArea = t.wingAreaM2 * 0.5f;

        if (detached) {
            // Torn inner wing stub only: 10% lift, jagged drag
            Vec3 dragDir = (-vLocal).Normalized({0.0f, 0.0f, 1.0f});
            addForceAtLocalPos(cpLocal * 0.3f, dragDir * (qLocal * halfArea * 0.085f));
            outStall = 1.0f;
            return;
        }

        float alphaLocal = std::atan2(-vLocal.y, std::max(std::fabs(vLocal.z), 0.5f));
        // Aileron shifts effective camber/AoA of outer wing (reduced effectiveness in deep stall & damage)
        float damageLiftScale = 0.68f + 0.32f * hpFrac;
        float damageDragPenalty = (1.0f - hpFrac) * 0.022f;

        float baseClMax = (t.clMaxClean + flapCl) * damageLiftScale;
        float preStallEst = Saturate(( std::fabs(alphaLocal) - t.stallAngleRad ) / 0.18f);
        float aileronAlphaDelta = aileronSign * ac.aileronDeflection * 0.084f * t.aileronAuthority *
                                  (0.55f + 0.45f * hpFrac) * (1.0f - 0.62f * preStallEst);

        float cl = EvaluateWingLiftCoeff(
            alphaLocal + aileronAlphaDelta,
            t.clZeroAoA + flapCl * 0.68f,
            t.clSlopePerRad * damageLiftScale,
            baseClMax,
            &outStall);

        // Induced drag + profile drag + post-stall separated flow drag
        float cdi = (cl * cl) / (kPi * t.aspectRatio * t.oswaldEfficiency);
        float cdStall = outStall * outStall * 0.42f;
        float cdHalf = (t.cd0Clean * 0.58f) + flapCd + cdi + cdStall + damageDragPenalty;

        // Flow basis in local Y-Z plane: drag opposes vLocal, lift is perpendicular in vertical/wing plane
        Vec3 flowDir = vLocal / vMag; // Direction aircraft moves through air
        Vec3 dragDir = -flowDir;
        // Lift direction = (+X right wing axis) x flowDir, giving upward (+Y) when flowDir is forward (-Z)!
        // Check: (1, 0, 0) x (0, 0, -1) = (0, +1, 0)! Exact!
        Vec3 liftDir = Vec3{1.0f, 0.0f, 0.0f}.Cross(flowDir).Normalized({0.0f, 1.0f, 0.0f});
        // Dihedral roll-restoring effect from sideslip
        float dihedralSign = (cpLocal.x > 0.0f) ? 1.0f : -1.0f; // Right wing gets extra lift when slipping right (vLocal.x > 0)
        float dihedralCl = dihedralSign * Clamp(vLocal.x / std::max(vMag, 5.0f), -0.35f, 0.35f) * 0.24f;

        Vec3 force = liftDir * (qLocal * halfArea * (cl + dihedralCl)) +
                     dragDir * (qLocal * halfArea * cdHalf);
        addForceAtLocalPos(cpLocal, force);
    };

    // Left wing: positive rollInput (roll right) deflects left aileron DOWN (+lift => aileronSign = +1)
    // Wait: check roll moment! Left wing is at x < 0. Upward force (+Y) at x < 0 creates torque:
    // r x F = (-x, 0, 0) x (0, +F, 0) = (0, 0, -x*F) -> NEGATIVE Z torque!
    // And remember our body frame: local forward is -Z, so rolling RIGHT is positive rotation around -Z, which IS negative omega.z!
    // Verify: Quat::FromAxisAngle((0,0,-1), +angle) has axis.z < 0!
    // Let's double-check right wing at x > 0: downward force (-Y) at (+x, 0, 0) gives (+x,0,0) x (0,-F,0) = (0, 0, -x*F) -> ALSO negative Z torque (roll right)!
    // Both wings push omega.z negative = roll RIGHT! 100% consistent!
    computeWingHalfForce(leftWingCp,  +1.0f, leftWingHpFrac,  ac.leftWingDetached,  stallLeft);
    computeWingHalfForce(rightWingCp, -1.0f, rightWingHpFrac, ac.rightWingDetached, stallRight);

    ac.stallAmount = Saturate(std::max(stallLeft, stallRight));

    // Stall buffet & mild natural wing-drop tendency at deep stall
    if (ac.stallAmount > 0.05f && !ac.weightOnWheels) {
        ac.buffetPhase += dt * (26.0f + 12.0f * ac.stallAmount);
        float buffetMoment = ac.stallAmount * dynPress * t.wingAreaM2 * 0.022f * std::sin(ac.buffetPhase);
        totalMomentBody.x += buffetMoment;
        totalMomentBody.z += buffetMoment * 0.65f;
    }

    // --- Tail Surfaces (Horizontal Stabilizer + Elevator & Vertical Fin + Rudder) ---
    float tailArmZ = t.lengthM * 0.52f;
    Vec3 hTailPos{0.0f, 0.22f, tailArmZ};
    Vec3 vTailPos{0.0f, 0.78f, tailArmZ + 0.12f};

    // Velocity at tail includes angular motion + propeller slipstream along -Z!
    Vec3 vTailAir = vAirBody + Vec3{0.0f, 0.0f, -totalSlipstreamBoostMps} + ac.angularVelocityBody.Cross(hTailPos);
    float vTailMag = vTailAir.Length();
    if (vTailMag > 0.5f) {
        float qTail = 0.5f * rho * vTailMag * vTailMag;
        float hTailArea = t.wingAreaM2 * 0.20f;
        float vTailArea = t.wingAreaM2 * 0.11f;

        if (!ac.tailDetached) {
            float tailHealth = 0.35f + 0.65f * tailHpFrac;
            float alphaTail = std::atan2(-vTailAir.y, std::max(std::fabs(vTailAir.z), 0.5f)) * 0.42f;
            float elevEffect = -ac.elevatorDeflection * 0.82f * t.elevatorAuthority * tailHealth *
                               (1.0f - 0.30f * ac.stallAmount);
            float clTail = Clamp(3.3f * alphaTail + elevEffect, -1.40f, 1.40f) * tailHealth;

            Vec3 flowTail = vTailAir / vTailMag;
            Vec3 liftTailDir = Vec3{1.0f, 0.0f, 0.0f}.Cross(flowTail).Normalized({0.0f, 1.0f, 0.0f});
            Vec3 dragTailDir = -flowTail;
            addForceAtLocalPos(hTailPos,
                liftTailDir * (qTail * hTailArea * clTail) +
                dragTailDir * (qTail * hTailArea * 0.016f));

            // Vertical Fin + Rudder:
            // When slipping right (vTailAir.x > 0), fin pushes fuselage tail RIGHT (+X) to weathercock nose right!
            // Check torque of (+F, 0, 0) at (0, 0, +z):
            // (0, 0, +z) x (+F, 0, 0) = (0, +z*F, 0)... WAIT A SECOND!
            // Let's check what +Y torque does to nose (-Z)!
            // (+j) x (-k) = -(+i) = (-1, 0, 0) = YAW LEFT!
            // AHA! Thank goodness we checked the cross product!
            // Let's verify why: when aircraft slips right (vAirBody.x > 0, aircraft moving toward +X relative to air),
            // the relative wind blows FROM +X toward -X! So air hits the RIGHT side of the vertical fin and pushes the tail toward -X (LEFT)!
            // Force (-F, 0, 0) at (0, 0, +z): (0, 0, +z) x (-F, 0, 0) = (0, -z*F, 0) -> NEGATIVE Y torque = YAW RIGHT (weathercock into the wind)!
            // And when player presses E (yaw right, rudderDeflection > 0), rudder deflects right (+X), air pushes tail LEFT (-X), creating negative Y torque = YAW RIGHT!
            Vec3 vFinAir = vAirBody + Vec3{0.0f, 0.0f, -totalSlipstreamBoostMps} + ac.angularVelocityBody.Cross(vTailPos);
            float betaFin = std::asin(Clamp(vFinAir.x / std::max(vFinAir.Length(), 0.5f), -1.0f, 1.0f));
            float rudderSideCoeff = Clamp(-3.4f * betaFin - ac.rudderDeflection * 0.72f * t.rudderAuthority * tailHealth, -1.3f, 1.3f) * tailHealth;
            addForceAtLocalPos(vTailPos, {qTail * vTailArea * rudderSideCoeff, 0.0f, -qTail * vTailArea * 0.014f});
        } else {
            // Detached tail: severe pitch-down instability & drag at break point
            addForceAtLocalPos({0.0f, 0.0f, tailArmZ * 0.45f}, (-vTailAir / vTailMag) * (qTail * hTailArea * 0.25f));
        }
    }

    // --- Fuselage Parasitic Drag, Sideslip Body Force & Gear Drag ---
    if (tas > 0.2f) {
        Vec3 dragDir = (-vAirBody) / tas;
        float cdFuselage = (t.cd0Clean * 0.42f) + (ac.gearExtension * t.cdGear) + 0.14f * std::sin(beta) * std::sin(beta);
        totalForceBody += dragDir * (dynPress * t.wingAreaM2 * cdFuselage);
        // Fuselage side force from sideslip
        totalForceBody.x += -dynPress * t.wingAreaM2 * 0.28f * std::sin(beta);
    }

    // Clean aerodynamic angular rate damping (roll, pitch, yaw damping calibrated to match target roll rate!)
    if (tas > 1.0f) {
        // Calibrated roll damping so at 350 km/h (97.2 m/s) full aileron yields ~110 deg/s (1.92 rad/s) on Kestrel!
        float qSb = dynPress * t.wingAreaM2 * t.wingspanM;
        float bOver2V = t.wingspanM / (2.0f * std::max(tas, 8.0f));
        totalMomentBody.x -= qSb * 0.92f * (ac.angularVelocityBody.x * bOver2V);
        totalMomentBody.y -= qSb * 0.58f * (ac.angularVelocityBody.y * bOver2V);
        totalMomentBody.z -= qSb * 0.305f * (ac.angularVelocityBody.z * bOver2V);
    }
    // Always maintain slight viscous rotational damping so zero-airspeed spins don't explode numerically
    totalMomentBody -= ComponentMul(ac.angularVelocityBody, t.inertiaDiag) * 0.12f;

    // ---------------------------------------------------------
    // 5. Landing Gear Suspension, Braking, Tailwheel Steering & Ground Contact
    // ---------------------------------------------------------
    Vec3 totalForceWorld = ac.orientation.Rotate(totalForceBody) + Vec3{0.0f, -t.massKg * kGravity, 0.0f};
    Vec3 totalMomentFromGearBody{0.0f, 0.0f, 0.0f};

    bool anyWheelGround = false;
    bool mainGround = false;
    bool mainRunway = false;

    for (int w = 0; w < 3; ++w) {
        WheelState& ws = ac.wheels[w];
        bool wasOnGround = ws.onGround;
        ws.justTouchedDown = false;

        // Retracted main wheels don't touch ground (tailwheel partially semi-recessed or retracted with gear)
        if (ac.gearExtension < 0.65f) {
            ws.onGround = false;
            ws.onRunway = false;
            ws.compression = 0.0f;
            continue;
        }

        Vec3 attachLocal = t.wheelAttachLocal[w];
        // Scale strut length slightly if between 0.65 and 1.0
        attachLocal.y *= SmoothStep(0.4f, 1.0f, ac.gearExtension);
        Vec3 tireBottomLocal = attachLocal - Vec3{0.0f, t.wheelRadius[w], 0.0f};
        Vec3 tireBottomWorld = ac.position + ac.orientation.Rotate(tireBottomLocal);

        float terrainH = world.GetTerrainHeightWorld(tireBottomWorld.x, tireBottomWorld.z);
        if (terrainH <= 0.02f) {
            // Over water, wheels don't roll on ocean!
            ws.onGround = false;
            ws.onRunway = false;
            ws.compression = 0.0f;
            continue;
        }

        float penetration = terrainH - tireBottomWorld.y;
        if (penetration > 0.0f) {
            ws.onGround = true;
            anyWheelGround = true;
            bool onRwy = world.IsOnRunway(tireBottomWorld.x, tireBottomWorld.z, 0.5f);
            bool onPaved = onRwy || world.IsOnPavedAirfield(tireBottomWorld.x, tireBottomWorld.z);
            ws.onRunway = onRwy;
            if (w < 2) {
                mainGround = true;
                if (onRwy) mainRunway = true;
            }

            ws.compression = Clamp(penetration, 0.0f, t.maxSuspensionTravel[w] * 1.4f);

            Vec3 groundNormal = onPaved ? Vec3{0.0f, 1.0f, 0.0f} : world.GetTerrainNormalWorld(tireBottomWorld.x, tireBottomWorld.z);
            Vec3 rWorld = tireBottomWorld - ac.position;
            Vec3 omegaWorld = ac.orientation.Rotate(ac.angularVelocityBody);
            Vec3 contactVelWorld = ac.velocity + omegaWorld.Cross(rWorld);
            float vNormal = contactVelWorld.Dot(groundNormal);

            if (!wasOnGround) {
                ws.justTouchedDown = true;
                ws.touchdownSinkRate = std::max(0.0f, -vNormal);
                if (ws.touchdownSinkRate > 1.35f && outEvents && w < 2) {
                    outEvents->tireTouchdownSmoke = true;
                    outEvents->impactPoint = tireBottomWorld;
                    outEvents->impactNormal = groundNormal;
                }
                if (w < 2 && onRwy && !ac.recordedFirstRunwayTouchdown && ac.altitudeM > 0.0f) {
                    ac.recordedFirstRunwayTouchdown = true;
                    ac.firstTouchdownCenterlineOffsetM = std::fabs(ac.position.x);
                    ac.firstTouchdownSinkRateMps = ws.touchdownSinkRate;
                }
            }

            // Spring-damper normal force (slightly lower damping on excessive sink rate produces realistic bounce!)
            float dampScale = (vNormal < -3.2f) ? 0.42f : 1.0f;
            float normalForce = std::max(0.0f,
                t.suspensionStiffness[w] * ws.compression - t.suspensionDamping[w] * dampScale * vNormal);

            // Prevent bottoming-out tunneling on hard landings (without injecting excess rebound energy)
            if (penetration > t.maxSuspensionTravel[w]) {
                float extra = penetration - t.maxSuspensionTravel[w];
                normalForce += extra * t.suspensionStiffness[w] * 2.2f;
            }
            normalForce = std::min(normalForce, t.massKg * kGravity * 4.5f);

            // Wheel steering direction: tailwheel (behind CoM at +Z) steers opposite to a nosewheel (+yawInput swings tail -X => nose yaws RIGHT!)
            float speedTaper = SmoothStep(42.0f, 10.0f, ac.groundSpeedMps);
            float steerAngle = (w == 2) ? (+ac.controls.yawInput * 0.24f * speedTaper) : 0.0f;
            Quat wheelSteerRot = ac.orientation * Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, steerAngle);
            Vec3 wheelFwd = wheelSteerRot.Forward();
            wheelFwd = (wheelFwd - groundNormal * wheelFwd.Dot(groundNormal)).Normalized(ac.orientation.Forward());
            Vec3 wheelRight = wheelFwd.Cross(groundNormal).Normalized(ac.orientation.Right());

            float vLong = contactVelWorld.Dot(wheelFwd);
            float vLat = contactVelWorld.Dot(wheelRight);

            ws.rotationAngleRad = std::fmod(ws.rotationAngleRad + (vLong / t.wheelRadius[w]) * dt, kTwoPi);

            // Rolling resistance + anti-nose-over metered wheel braking
            float muRoll = onPaved ? 0.018f : 0.068f;
            float fwdPitchY = ac.orientation.Forward().y; // < 0 when nose pitches below horizon
            float antiNoseOver = SmoothStep(-0.12f, 0.02f, fwdPitchY);
            float muBrake = (ac.controls.brakes && w < 2) ? ((onPaved ? 0.48f : 0.36f) * (0.35f + 0.65f * antiNoseOver)) : 0.0f;
            float maxLongFriction = normalForce * (muRoll + muBrake);
            float stopGain = (std::fabs(vLong) < 0.8f) ? 0.18f : 0.38f;
            float desiredLongStopForce = -vLong * (t.massKg * stopGain / std::max(dt, 1e-4f));
            float longForce = Clamp(desiredLongStopForce, -maxLongFriction, maxLongFriction);

            // Lateral tire cornering grip
            float muLat = onPaved ? 0.78f : 0.55f;
            float maxLatFriction = normalForce * muLat;
            float desiredLatForce = -vLat * (t.massKg * 0.38f / std::max(dt, 1e-4f));
            float latForce = Clamp(desiredLatForce, -maxLatFriction, maxLatFriction);

            Vec3 wheelForceWorld = groundNormal * normalForce + wheelFwd * longForce + wheelRight * latForce;
            totalForceWorld += wheelForceWorld;

            Vec3 wheelForceBody = ac.orientation.InverseRotate(wheelForceWorld);
            totalMomentFromGearBody += tireBottomLocal.Cross(wheelForceBody);
        } else {
            ws.onGround = false;
            ws.onRunway = false;
            ws.compression = Lerp(ws.compression, 0.0f, Saturate(14.0f * dt));
        }
    }

    // Track post-touchdown bounce for precision landing bonus
    if (ac.recordedFirstRunwayTouchdown && ac.mainWheelsOnGround && !mainGround && ac.groundSpeedMps > 20.0f) {
        ac.bouncedAfterTouchdown = true;
    }

    ac.weightOnWheels = anyWheelGround;
    ac.mainWheelsOnGround = mainGround;
    ac.mainWheelsOnRunway = mainRunway;

    totalMomentBody += totalMomentFromGearBody;

    // ---------------------------------------------------------
    // 6. Rigid-Body Semi-Implicit Symplectic Integration
    // ---------------------------------------------------------
    Vec3 accelWorld = totalForceWorld / t.massKg;
    ac.lastLinearAccelWorld = accelWorld;
    ac.velocity += accelWorld * dt;
    // Cap unphysical runaway speed
    float speedSq = ac.velocity.LengthSq();
    if (speedSq > 280.0f * 280.0f) {
        ac.velocity = ac.velocity.Normalized() * 280.0f;
    }
    ac.position += ac.velocity * dt;

    // Rotational Euler equations: I * d(omega)/dt = M - omega x (I * omega)
    Vec3 Iomega = ComponentMul(t.inertiaDiag, ac.angularVelocityBody);
    Vec3 gyro = ac.angularVelocityBody.Cross(Iomega);
    Vec3 netTorque = totalMomentBody - gyro;
    Vec3 angAccel{
        netTorque.x / t.inertiaDiag.x,
        netTorque.y / t.inertiaDiag.y,
        netTorque.z / t.inertiaDiag.z
    };
    ac.angularVelocityBody += angAccel * dt;
    float omegaMag = ac.angularVelocityBody.Length();
    if (omegaMag > 14.0f) {
        ac.angularVelocityBody *= (14.0f / omegaMag);
    }
    ac.orientation = ac.orientation.IntegrateBodyAngularVelocity(ac.angularVelocityBody, dt);

    // Numeric safety guard
    if (!ac.position.IsFinite() || !ac.velocity.IsFinite() || !ac.orientation.IsFinite()) {
        ac.position = ac.prevPosition;
        ac.velocity = {0.0f, 0.0f, 0.0f};
        ac.angularVelocityBody = {0.0f, 0.0f, 0.0f};
        ac.orientation = ac.prevOrientation.Normalized();
    }

    // ---------------------------------------------------------
    // 7. Continuous Collision Detection: Terrain, Water & Solid Scenery
    // ---------------------------------------------------------
    // Check fuselage belly/nose/tail & intact wingtips against terrain/water
    float halfSpanL = ac.leftWingDetached ? 1.6f : (t.wingspanM * 0.48f);
    float halfSpanR = ac.rightWingDetached ? 1.6f : (t.wingspanM * 0.48f);
    float noseZ = -t.lengthM * 0.42f;
    float tailZ = ac.tailDetached ? (t.lengthM * 0.22f) : (t.lengthM * 0.50f);

    const Vec3 samplePointsLocal[6] = {
        {0.0f, -0.62f, 0.0f},            // Belly
        {0.0f, -0.15f, noseZ},           // Nose/spinner
        {0.0f,  0.10f, tailZ},           // Tail cone
        {0.0f,  0.95f, -0.35f},          // Canopy top (inverted crash check)
        {-halfSpanL, 0.05f, 0.05f},      // Left wingtip
        { halfSpanR, 0.05f, 0.05f}       // Right wingtip
    };

    for (int sp = 0; sp < 6; ++sp) {
        Vec3 wp = ac.position + ac.orientation.Rotate(samplePointsLocal[sp]);
        float terrH = world.GetTerrainHeightWorld(wp.x, wp.z);
        bool isWater = terrH <= 0.0f;
        float surfH = std::max(0.0f, terrH);

        if (wp.y < surfH) {
            Vec3 surfNormal = isWater ? Vec3{0.0f, 1.0f, 0.0f} : world.GetTerrainNormalWorld(wp.x, wp.z);
            float sinkSpeed = -ac.velocity.Dot(surfNormal);
            float totalSpd = ac.velocity.Length();

            // Push body out of surface so it never tunnels!
            ac.position.y += (surfH - wp.y) + 0.02f;

            if (isWater) {
                ac.catastrophicallyDestroyed = true;
                ac.crashedOnSurface = true;
                ac.fuselageIntegrity = 0.0f;
                ac.velocity *= 0.25f;
                if (outEvents) {
                    outEvents->hardCrash = true;
                    outEvents->waterImpact = true;
                    outEvents->impactPoint = {wp.x, 0.0f, wp.z};
                    outEvents->impactNormal = {0.0f, 1.0f, 0.0f};
                    outEvents->impactSpeedMps = totalSpd;
                }
                break;
            } else if (sp == 0 && !isWater && surfNormal.y > 0.92f && ac.gearExtension < 0.8f &&
                       sinkSpeed < 4.5f && totalSpd < 72.0f && ac.orientation.Up().y > 0.7f) {
                // Gentle belly landing on level ground -> sliding wreck!
                ac.engines[0].integrity = 0.0f;
                ac.engines[0].failed = true;
                ac.engines[1].integrity = 0.0f;
                ac.engines[1].failed = true;
                if (ac.velocity.y < 0.0f) ac.velocity.y = 0.0f;
                ac.velocity *= std::exp(-1.4f * dt);
                ac.angularVelocityBody *= 0.7f;
                if (ac.velocity.Length() < 4.0f) {
                    ac.crashedOnSurface = true;
                }
                if (outEvents && ac.impactCooldownSec <= 0.0f) {
                    outEvents->bellySlide = true;
                    outEvents->impactPoint = {wp.x, surfH, wp.z};
                    outEvents->impactNormal = surfNormal;
                    outEvents->impactSpeedMps = totalSpd;
                    ac.impactCooldownSec = 0.25f;
                }
            } else if (sinkSpeed > 6.5f || totalSpd > 55.0f || sp == 3) {
                // High-energy terrain impact -> catastrophic crash
                ac.catastrophicallyDestroyed = true;
                ac.crashedOnSurface = true;
                ac.fuselageIntegrity = 0.0f;
                ac.velocity *= 0.15f;
                ac.velocity.y = 0.0f;
                if (outEvents) {
                    outEvents->hardCrash = true;
                    outEvents->impactPoint = {wp.x, surfH, wp.z};
                    outEvents->impactNormal = surfNormal;
                    outEvents->impactSpeedMps = totalSpd;
                }
                break;
            } else {
                // Mild wingtip/tail scrape at low speed
                if (ac.velocity.y < 0.0f) ac.velocity.y *= -0.15f;
                ac.velocity *= 0.88f;
                ac.angularVelocityBody *= 0.6f;
                if (ac.impactCooldownSec <= 0.0f) {
                    ac.impactCooldownSec = 0.4f;
                    if (sp == 4) ac.leftWingIntegrity = std::max(0.0f, ac.leftWingIntegrity - 18.0f);
                    if (sp == 5) ac.rightWingIntegrity = std::max(0.0f, ac.rightWingIntegrity - 18.0f);
                }
            }
        }
    }

    // Swept check against solid scenery (hangars, tower, lighthouse, cargo ship, cranes, buildings)
    if (!ac.crashedOnSurface) {
        SegmentHit scenHit{};
        if (world.RaycastScenery(ac.prevPosition, ac.position, &scenHit, nullptr)) {
            ac.catastrophicallyDestroyed = true;
            ac.crashedOnSurface = true;
            ac.fuselageIntegrity = 0.0f;
            ac.position = scenHit.worldPoint + scenHit.worldNormal * 1.2f;
            float spd = ac.velocity.Length();
            ac.velocity = {0.0f, 0.0f, 0.0f};
            if (outEvents) {
                outEvents->hardCrash = true;
                outEvents->impactPoint = scenHit.worldPoint;
                outEvents->impactNormal = scenHit.worldNormal;
                outEvents->impactSpeedMps = spd;
            }
        }
    }

    // ---------------------------------------------------------
    // 8. Update Telemetry
    // ---------------------------------------------------------
    Vec3 vAirAfter = ac.velocity - windWorld;
    ac.trueAirspeedMps = vAirAfter.Length();
    float rhoNow = ComputeAirDensity(ac.position.y);
    ac.indicatedAirspeedMps = ac.trueAirspeedMps * std::sqrt(std::max(0.05f, rhoNow / kSeaLevelDensity));
    ac.groundSpeedMps = ac.velocity.Length();
    ac.altitudeM = ac.position.y;
    ac.heightAboveGroundM = std::max(0.0f, ac.position.y - world.GetSurfaceHeightWorld(ac.position.x, ac.position.z));
    ac.verticalSpeedMps = ac.velocity.y;
    ac.alphaRad = alpha;
    ac.betaRad = beta;
    ac.dynamicPressurePa = 0.5f * rhoNow * ac.trueAirspeedMps * ac.trueAirspeedMps;

    // Load factor G = aerodynamic + gear contact acceleration upward along body +Y divided by g
    Vec3 nonGravAccelWorld = ac.lastLinearAccelWorld - Vec3{0.0f, -kGravity, 0.0f};
    ac.loadFactorG = ac.orientation.InverseRotate(nonGravAccelWorld).y / kGravity;
}

int GetAircraftCollisionBoxes(
    const AircraftState& ac,
    std::array<ComponentCollisionBox, 7>& outBoxes) {
    int count = 0;
    if (ac.type == AircraftType::KestrelK1 || ac.type == AircraftType::ViperV3) {
        float span = (ac.type == AircraftType::KestrelK1) ? 11.4f : 10.6f;
        float len = (ac.type == AircraftType::KestrelK1) ? 9.2f : 8.8f;

        // Engine cowling nose
        outBoxes[count++] = {HitComponent::Engine0, {0.0f, 0.0f, -len * 0.30f}, {0.62f, 0.65f, 1.15f}};
        // Main fuselage
        outBoxes[count++] = {HitComponent::Fuselage, {0.0f, 0.08f, 0.45f}, {0.64f, 0.74f, 2.25f}};
        // Left & right wings (omitted once detached so no invisible collision wing remains!)
        if (!ac.leftWingDetached) {
            outBoxes[count++] = {HitComponent::LeftWing, {-span * 0.27f, -0.05f, 0.05f}, {span * 0.22f, 0.22f, 1.05f}};
        }
        if (!ac.rightWingDetached) {
            outBoxes[count++] = {HitComponent::RightWing, {span * 0.27f, -0.05f, 0.05f}, {span * 0.22f, 0.22f, 1.05f}};
        }
        // Tail section
        if (!ac.tailDetached) {
            outBoxes[count++] = {HitComponent::Tail, {0.0f, 0.48f, len * 0.44f}, {1.68f, 0.95f, 1.05f}};
        }
    } else {
        // Manta M-2 twin-engine strike aircraft (13.8 m long, 18.6 m span)
        outBoxes[count++] = {HitComponent::Fuselage, {0.0f, 0.12f, -0.15f}, {0.95f, 1.02f, 4.35f}};
        outBoxes[count++] = {HitComponent::Engine0, {-2.85f, -0.08f, -1.45f}, {0.72f, 0.72f, 1.55f}};
        outBoxes[count++] = {HitComponent::Engine1, { 2.85f, -0.08f, -1.45f}, {0.72f, 0.72f, 1.55f}};
        if (!ac.leftWingDetached) {
            outBoxes[count++] = {HitComponent::LeftWing, {-5.15f, 0.05f, 0.05f}, {4.15f, 0.32f, 1.55f}};
        }
        if (!ac.rightWingDetached) {
            outBoxes[count++] = {HitComponent::RightWing, { 5.15f, 0.05f, 0.05f}, {4.15f, 0.32f, 1.55f}};
        }
        if (!ac.tailDetached) {
            outBoxes[count++] = {HitComponent::Tail, {0.0f, 0.65f, 5.85f}, {2.95f, 1.25f, 1.35f}};
        }
    }
    return count;
}

float GetAircraftBroadphaseRadius(AircraftType type) {
    return (type == AircraftType::MantaM2) ? 10.8f : 6.8f;
}

int GetGunMuzzleLocalPositions(AircraftType type, std::array<Vec3, 4>& outLocalMuzzles) {
    if (type == AircraftType::KestrelK1) {
        // 4 wing-mounted guns, 2 per side
        outLocalMuzzles[0] = {-2.05f, -0.08f, -0.95f};
        outLocalMuzzles[1] = {-2.55f, -0.06f, -0.88f};
        outLocalMuzzles[2] = { 2.05f, -0.08f, -0.95f};
        outLocalMuzzles[3] = { 2.55f, -0.06f, -0.88f};
        return 4;
    } else if (type == AircraftType::ViperV3) {
        // 2 wing-mounted guns
        outLocalMuzzles[0] = {-1.95f, -0.07f, -0.90f};
        outLocalMuzzles[1] = { 1.95f, -0.07f, -0.90f};
        return 2;
    }
    return 0;
}

Vec3 GetRocketRailLocalPosition(int railIndex) {
    // 8 rails under Kestrel wings:
    // Left wing outer-to-inner: 0, 1, 2, 3
    // Right wing outer-to-inner: 4, 5, 6, 7
    static constexpr float kLeftX[4]  = {-4.15f, -3.65f, -3.15f, -2.65f};
    static constexpr float kRightX[4] = { 4.15f,  3.65f,  3.15f,  2.65f};
    int idx = std::clamp(railIndex, 0, 7);
    float x = (idx < 4) ? kLeftX[idx] : kRightX[idx - 4];
    float dihedralY = -0.24f + (std::fabs(x) - 2.65f) * 0.085f;
    return {x, dihedralY, -0.05f};
}

int GetRocketLaunchOrderRailIndex(int sequenceIdx) {
    // Alternating wings from outer rails inward:
    // 0: Left outer (0), 1: Right outer (4), 2: Left #2 (1), 3: Right #2 (5),
    // 4: Left #3 (2), 5: Right #3 (6), 6: Left inner (3), 7: Right inner (7)
    static constexpr int kOrder[8] = {0, 4, 1, 5, 2, 6, 3, 7};
    return kOrder[std::clamp(sequenceIdx, 0, 7)];
}

} // namespace bw
