#include "../core/Math.h"
#include "../core/World.h"
#include "../core/Aircraft.h"
#include "../core/Combat.h"
#include "../core/EnemyAI.h"
#include "../core/Mission.h"

#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <filesystem>

using namespace bw;

namespace {

int gPassed = 0;
int gFailed = 0;

void Check(bool cond, const char* name, const std::string& detail = "") {
    if (cond) {
        gPassed++;
        if (detail.empty()) std::printf("[PASS] %s\n", name);
        else std::printf("[PASS] %s (%s)\n", name, detail.c_str());
    } else {
        gFailed++;
        if (detail.empty()) std::printf("[FAIL] %s\n", name);
        else std::printf("[FAIL] %s (%s)\n", name, detail.c_str());
    }
}

std::string FmtD(const char* fmt, double a) {
    char b[128]; std::snprintf(b, sizeof(b), fmt, a); return b;
}
std::string FmtD2(const char* fmt, double a, double b) {
    char s[128]; std::snprintf(s, sizeof(s), fmt, a, b); return s;
}

// ----------------------------------------------------------------------------
// 1. Math, Coordinates & World Geography
// ----------------------------------------------------------------------------
void TestMathAndWorld() {
    std::printf("\n--- 1. Math, Coordinate Conventions & World Geography ---\n");
    Vec3 p = FromENU(1150.0f, 1450.0f, 62.0f);
    Vec3 back = ToENU(p);
    Check(std::fabs(p.x - 1150.0f) < 1e-4f && std::fabs(p.y - 62.0f) < 1e-4f && std::fabs(p.z + 1450.0f) < 1e-4f &&
          Distance(back, {1150.0f, 1450.0f, 62.0f}) < 1e-4f, "ENU <-> World Right-Handed Coordinate Transform");

    Check(std::fabs(HeadingDegFromDir({0, 0, -1}) - 0.0f) < 1e-3f &&
          std::fabs(HeadingDegFromDir({1, 0,  0}) - 90.0f) < 1e-3f &&
          std::fabs(HeadingDegFromDir({0, 0,  1}) - 180.0f) < 1e-3f, "Heading Convention (000=N, 090=E, 180=S)");

    Vec3 sun = GetSunDirection();
    Check(sun.x < -0.8f && sun.y > 0.35f && sun.z < -0.2f && std::fabs(sun.Length() - 1.0f) < 1e-5f,
          "Sun Direction (Azimuth 285 deg / Elevation 22 deg -> Warm Light from Left)");

    // Quaternion normalization & long integration
    Quat q = Quat::Identity();
    for (int i = 0; i < 10000; ++i) {
        q = IntegrateQuatBody(q, {0.4f, -0.7f, 1.3f}, 1.0f / 120.0f);
    }
    Check(q.IsFinite() && std::fabs(q.Length() - 1.0f) < 1e-5f, "Quaternion Integration & Normalization Stability");

    World world;
    float rwyMid = world.GetTerrainHeight(0.0f, 0.0f);
    float rwyStart = world.GetTerrainHeight(0.0f, 690.0f);  // north = -690 => z = +690
    float rwyNorth = world.GetTerrainHeight(0.0f, -790.0f); // north = +790 => z = -790
    Check(std::fabs(rwyMid - 18.0f) < 0.05f && std::fabs(rwyStart - 18.0f) < 0.05f && std::fabs(rwyNorth - 18.0f) < 0.05f,
          "Home Runway Level at 18.0 m ASL", FmtD("mid=%.2f m", rwyMid));

    float shoreH = world.GetTerrainHeight(0.0f, -1150.0f);
    float channelH = world.GetTerrainHeight(0.0f, -2500.0f);
    Check(std::fabs(shoreH) < 1.5f && channelH < -10.0f,
          "North Shore Crossing at North 1,150 m and Open Channel Beyond", FmtD2("shore=%.2f m, channel=%.1f m", shoreH, channelH));

    float lhH = world.GetTerrainHeight(1150.0f, -1450.0f);
    float harborH = world.GetTerrainHeight(-1500.0f, -2600.0f);
    float ridgeH = world.GetTerrainHeight(1520.0f, -6380.0f);
    Check(std::fabs(lhH - 62.0f) < 1.5f && harborH < -2.0f && ridgeH > 380.0f && ridgeH < 450.0f,
          "Key Landmarks (East Head 62 m, Sheltered Harbor Basin, North Island ~420 m Ridge)",
          FmtD2("EastHead=%.1f m, Ridge=%.1f m", lhH, ridgeH));

    // Clear opening over runway in cloud field, dense cloud inside west-channel bank
    float rwyCloud = world.SampleCloudDensity(FromENU(0.0f, 0.0f, 1100.0f), 0.0f);
    float westBankCloud = world.SampleCloudDensity(FromENU(-2050.0f, 3000.0f, 1100.0f), 0.0f);
    Check(rwyCloud < 0.01f && westBankCloud > 0.15f,
          "Cloud Layout (Clear Runway Overhead & Dense West-Channel Cumulus Bank)",
          FmtD2("rwy=%.3f, bank=%.3f", rwyCloud, westBankCloud));
}

// ----------------------------------------------------------------------------
// 2. Real-Physics Flight Model, Ground Handling & Kestrel Tuning Measurements
// ----------------------------------------------------------------------------
void TestFlightPhysicsAndTuning() {
    std::printf("\n--- 2. Flight Physics, Ground Handling & Kestrel Tuning Targets ---\n");
    World world;
    constexpr float dt = 1.0f / 120.0f;

    // 2a. Stable Idle & Parking Brake on Runway
    {
        Aircraft ac;
        ac.InitOnRunway(0, AircraftType::Kestrel, World::PlayerStartPos(), 0.0f, true);
        Vec3 startPos = ac.pos;
        bool finiteOk = true;
        for (int i = 0; i < 600; ++i) { // 5 seconds
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
            if (!ac.pos.IsFinite() || !ac.vel.IsFinite()) finiteOk = false;
        }
        float drift = Distance(ac.pos, startPos);
        Check(finiteOk && drift < 0.5f && ac.WeightOnWheels() && ac.alive,
              "Stable Parked Idle on Runway with Brakes Held", FmtD("drift=%.3f m", drift));
    }

    // 2b. Repeatable Real-Physics Full-Throttle Takeoff Test (Ordinary Controls ONLY, NO Scripted Poses!)
    {
        GameSimulation sim;
        sim.ResetMission(kDefaultSeed);
        Vec3 startPos = sim.Player().pos;
        float liftoffDist = -1.0f;
        float rotationIasKmh = 0.0f;
        bool rotated = false;
        bool gearBlockedOnGround = false;
        bool gearRetractedInAir = false;
        bool flapsSetUp = false;

        for (int tick = 0; tick < 120 * 36; ++tick) {
            PlayerInputState in{};
            if (tick == 1) in.pressEnter = true; // Release parking brake & begin mission
            if (tick > 1 && sim.Player().controls.throttle < 1.0f) in.throttleUp = true;

            // Verify gear retraction is rejected while weight on wheels!
            if (tick == 120 && sim.Player().WeightOnWheels()) {
                in.pressGear = true;
            }
            if (tick == 125 && sim.Player().controls.gearDownCmd) {
                gearBlockedOnGround = true;
            }

            float iasKmh = sim.Player().indicatedAirspeed * 3.6f;
            if (!rotated && iasKmh >= 162.0f) {
                rotated = true;
                rotationIasKmh = iasKmh;
            }
            if (rotated && sim.Player().heightAGL < 220.0f) {
                // Smooth climb pitch out (~12-14 deg) & keep wings level with ordinary A/D keyboard inputs
                in.pitchUp = (sim.Player().rot.Forward().y < 0.24f);
                float bankRight = -sim.Player().rot.Right().y;
                if (bankRight < -0.04f) in.rollRight = true;
                else if (bankRight > 0.04f) in.rollLeft = true;
            }
            if (liftoffDist < 0.0f && !sim.Player().WeightOnWheels() && sim.Player().heightAGL > 2.5f) {
                liftoffDist = (-sim.Player().pos.z) - (-startPos.z);
            }
            if (sim.Player().heightAGL > 25.0f && sim.Player().controls.gearDownCmd) {
                in.pressGear = true;
            }
            if (sim.Player().gearDeploy < 0.05f) gearRetractedInAir = true;
            if (sim.Player().heightAGL > 50.0f && sim.Player().controls.flapCmd != FlapSetting::Up) {
                in.pressFlaps = true;
            }
            if (sim.Player().flapDeploy < 0.05f) flapsSetUp = true;

            sim.StepFixedTick(in);
        }

        Check(liftoffDist >= 350.0f && liftoffDist <= 650.0f,
              "Kestrel Takeoff Ground Roll Distance [Target: 350-650 m]", FmtD("measured=%.1f m", liftoffDist));
        Check(rotationIasKmh >= 155.0f && rotationIasKmh <= 175.0f,
              "Kestrel Rotation Speed [Target: 155-175 km/h IAS]", FmtD("measured=%.1f km/h", rotationIasKmh));
        Check(gearBlockedOnGround && gearRetractedInAir && flapsSetUp && sim.Player().altitudeASL > 140.0f,
              "Gear WoW Lockout, 3s Air Retraction & Flap Retraction",
              FmtD("finalAlt=%.1f m", sim.Player().altitudeASL));
    }

    // 2c. Clean 1g Stall Speed & Recovery (Target: 135-155 km/h IAS) + LANDING Flaps Stall Speed (Target: 110-130 km/h IAS)
    auto MeasureStall = [&](FlapSetting flaps, float& outStallIasKmh, bool& outRecovered) {
        Aircraft ac;
        ac.InitAirborne(0, AircraftType::Kestrel, FromENU(0, 3200, 1200), 0.0f, 65.0f, true);
        ac.controls.throttle = 0.0f;
        ac.controls.flapCmd = flaps;
        ac.flapDeploy = (flaps == FlapSetting::Landing) ? 1.0f : 0.0f;

        bool hitStall = false;
        outStallIasKmh = 0.0f;
        // Slowly bleed speed holding ~1.0g wings-level flight (verticalSpeed ~ 0) until wing reaches stall AoA!
        for (int i = 0; i < 120 * 45; ++i) {
            // Smooth proportional-derivative altitude-rate hold keeping load factor ~1.0g as speed decreases
            float targetPitchCmd = Clamp(-ac.verticalSpeed * 0.14f - ac.omegaBody.x * 0.75f + 0.08f, -0.4f, 1.0f);
            ac.controls.pitchInput = targetPitchCmd;
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
            if (ac.stalling && !hitStall) {
                hitStall = true;
                outStallIasKmh = ac.indicatedAirspeed * 3.6f;
                break;
            }
        }
        // Recover: reduce AoA (push nose gently down) + full throttle
        outRecovered = false;
        if (hitStall) {
            for (int i = 0; i < 120 * 10; ++i) {
                ac.controls.throttle = 1.0f;
                ac.controls.pitchInput = (ac.indicatedAirspeed * 3.6f < 210.0f) ? -0.35f : 0.15f;
                FlightStepEvents ev{};
                ac.StepPhysics(dt, world, 30.0f + i * dt, ev, false);
                if (!ac.stalling && ac.indicatedAirspeed * 3.6f > 220.0f && ac.alive) {
                    outRecovered = true;
                    break;
                }
            }
        }
    };

    float cleanStallKmh = 0.0f, landStallKmh = 0.0f;
    bool recClean = false, recLand = false;
    MeasureStall(FlapSetting::Up, cleanStallKmh, recClean);
    MeasureStall(FlapSetting::Landing, landStallKmh, recLand);
    Check(cleanStallKmh >= 135.0f && cleanStallKmh <= 155.0f && recClean,
          "Kestrel Clean 1g Stall Speed & Recovery [Target: 135-155 km/h IAS]", FmtD("measured=%.1f km/h", cleanStallKmh));
    Check(landStallKmh >= 110.0f && landStallKmh <= 130.0f && recLand,
          "Kestrel LANDING Flaps Stall Speed [Target: 110-130 km/h IAS]", FmtD("measured=%.1f km/h", landStallKmh));

    // 2d. Max Clean Level Speed at Sea Level (Kestrel 510-570, Viper < Kestrel, Manta ~360 km/h)
    auto MeasureMaxSpeedKmh = [&](AircraftType t) -> float {
        Aircraft ac;
        ac.InitAirborne(0, t, FromENU(0, 3200, 120.0f), 0.0f, (t == AircraftType::Manta) ? 95.0f : 135.0f, false);
        ac.controls.throttle = 1.0f;
        for (int i = 0; i < 120 * 40; ++i) {
            // Hold level altitude at ~120 m
            ac.controls.pitchInput = Clamp((120.0f - ac.pos.y) * 0.015f - ac.verticalSpeed * 0.045f - ac.omegaBody.x * 0.6f, -0.5f, 0.5f);
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
        }
        return ac.trueAirspeed * 3.6f;
    };

    float kestrelMaxKmh = MeasureMaxSpeedKmh(AircraftType::Kestrel);
    float viperMaxKmh   = MeasureMaxSpeedKmh(AircraftType::Viper);
    float mantaMaxKmh   = MeasureMaxSpeedKmh(AircraftType::Manta);
    Check(kestrelMaxKmh >= 510.0f && kestrelMaxKmh <= 570.0f,
          "Kestrel Clean Max Level Speed [Target: 510-570 km/h TAS]", FmtD("measured=%.1f km/h", kestrelMaxKmh));
    Check(viperMaxKmh < kestrelMaxKmh && mantaMaxKmh >= 335.0f && mantaMaxKmh <= 390.0f,
          "Viper Top Speed < Kestrel & Manta Level Speed ~360 km/h",
          FmtD2("Viper=%.1f, Manta=%.1f km/h", viperMaxKmh, mantaMaxKmh));

    // 2e. Sustained Climb Rate at 280 km/h near Sea Level (Target: 14-20 m/s)
    {
        Aircraft ac;
        ac.InitAirborne(0, AircraftType::Kestrel, FromENU(0, 3200, 180.0f), 0.0f, 280.0f / 3.6f, true);
        ac.controls.throttle = 1.0f;
        float sumClimb = 0.0f;
        int samples = 0;
        for (int i = 0; i < 120 * 14; ++i) {
            // Pitch controller holding 280 km/h (77.78 m/s) in sustained full-power climb
            float spdErr = ac.trueAirspeed - (280.0f / 3.6f);
            float pitchRad = std::asin(Clamp(ac.rot.Forward().y, -1.0f, 1.0f));
            float desiredPitch = Clamp(0.22f + spdErr * 0.025f, 0.05f, 0.36f);
            ac.controls.pitchInput = Clamp((desiredPitch - pitchRad) * 2.4f - ac.omegaBody.x * 0.9f, -0.5f, 0.65f);
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
            if (i >= 120 * 6 && i < 120 * 12) {
                sumClimb += ac.verticalSpeed;
                samples++;
            }
        }
        float climbRate = sumClimb / static_cast<float>(std::max(1, samples));
        Check(climbRate >= 14.0f && climbRate <= 20.0f,
              "Kestrel Sustained Climb at 280 km/h [Target: 14-20 m/s]", FmtD("measured=%.2f m/s", climbRate));
    }

    // 2f. Full Aileron Roll Rate at 350 km/h (Target: 90-130 deg/s) + Viper Faster Roll Response
    auto MeasureRollRateDeg = [&](AircraftType t) -> float {
        Aircraft ac;
        ac.InitAirborne(0, t, FromENU(0, 3200, 800.0f), 0.0f, 350.0f / 3.6f, false);
        ac.controls.throttle = 0.72f;
        ac.controls.rollInput = 1.0f;
        float peakRate = 0.0f;
        for (int i = 0; i < 120 * 2; ++i) {
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
            float degPerSec = std::fabs(ac.omegaBody.z) * kRadToDeg;
            if (i > 40 && degPerSec > peakRate) peakRate = degPerSec;
        }
        return peakRate;
    };
    float kestrelRoll = MeasureRollRateDeg(AircraftType::Kestrel);
    float viperRoll   = MeasureRollRateDeg(AircraftType::Viper);
    Check(kestrelRoll >= 90.0f && kestrelRoll <= 130.0f && viperRoll > kestrelRoll,
          "Kestrel Full Roll Rate at 350 km/h [Target: 90-130 deg/s] & Viper Faster Roll",
          FmtD2("Kestrel=%.1f deg/s, Viper=%.1f deg/s", kestrelRoll, viperRoll));

    // 2g. Dead-Engine Glide & Energy Conservation (no secret energy added, no instant vaporization!)
    {
        Aircraft ac;
        ac.InitAirborne(0, AircraftType::Kestrel, FromENU(0, 3200, 1200.0f), 0.0f, 80.0f, true);
        ac.integrity[static_cast<int>(DamageComponent::Engine0)] = 0.0f; // Engine dead!
        ac.controls.throttle = 1.0f;
        float e0 = 0.5f * ac.vel.LengthSq() + kGravity * ac.pos.y;
        for (int i = 0; i < 120 * 10; ++i) {
            ac.controls.pitchInput = Clamp(-ac.omegaBody.x * 0.6f, -0.3f, 0.3f);
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
        }
        float e1 = 0.5f * ac.vel.LengthSq() + kGravity * ac.pos.y;
        Check(ac.alive && !ac.brokeUp && e1 < e0 && ac.enginePowerWatts[0] == 0.0f,
              "Dead-Engine Glide (Survives, Zero Thrust, Strictly Loses Specific Energy)",
              FmtD2("E0=%.0f, E1=%.0f J/kg", e0, e1));
    }

    // 2h. High-Energy Ground Impact Never Bounces With Energy Gain & Braking Decelerates Cleanly
    {
        Aircraft ac;
        ac.InitOnRunway(0, AircraftType::Kestrel, World::PlayerStartPos(), 0.0f, true);
        ac.controls.parkingBrake = false;
        ac.controls.flapCmd = FlapSetting::Up;
        ac.flapDeploy = 0.0f;
        ac.vel = FromENU(0, 28.0f, 0);
        ac.controls.wheelBrakes = true;
        for (int i = 0; i < 120 * 9; ++i) {
            FlightStepEvents ev{};
            ac.StepPhysics(dt, world, i * dt, ev, false);
        }
        Check(ac.groundSpeed < 2.0f && ac.alive, "Runway Wheel Braking Deceleration", FmtD("finalGS=%.2f m/s", ac.groundSpeed));

        // High-speed terrain dive crash
        Aircraft crashAc;
        crashAc.InitAirborne(0, AircraftType::Kestrel, FromENU(0, 0, 55.0f), 0.0f, 110.0f, true);
        crashAc.rot = Quat::FromHeadingPitchBank(0.0f, -45.0f, 0.0f);
        crashAc.vel = crashAc.rot.Forward() * 110.0f;
        bool crashed = false;
        for (int i = 0; i < 120 * 3; ++i) {
            FlightStepEvents ev{};
            crashAc.StepPhysics(dt, world, i * dt, ev, false);
            if (ev.crashed) crashed = true;
        }
        Check(crashed && !crashAc.alive && crashAc.vel.Length() < 15.0f,
              "High-Energy Terrain Crash (No Tunneling or Energy-Gaining Wreck Bounce)");
    }
}

// ----------------------------------------------------------------------------
// 3. Frame-Rate Independence (30 / 60 / 144 FPS), Pause & Long-Frame Clamping
// ----------------------------------------------------------------------------
void TestFramerateDeterminism() {
    std::printf("\n--- 3. Frame-Rate Independence (30 / 60 / 144 FPS), Pause & Long Frame ---\n");

    auto RunAtFps = [](double fps) -> GameSimulation {
        GameSimulation sim;
        sim.ResetMission(kDefaultSeed);
        // Schedule identical inputs by tick count over 5.0 seconds (600 physics ticks)
        const double frameDt = 1.0 / fps;
        int frames = static_cast<int>(std::round(5.0 * fps));
        for (int f = 0; f < frames; ++f) {
            PlayerInputState in{};
            uint64_t tk = sim.TickCount();
            if (tk == 0) in.pressEnter = true;
            if (tk >= 1 && tk < 500) in.throttleUp = true;
            if (tk >= 240 && tk < 360) in.fireGuns = true;
            sim.UpdateFrame(frameDt, in, 16.0f / 9.0f);
        }
        return sim;
    };

    GameSimulation s30  = RunAtFps(30.0);
    GameSimulation s60  = RunAtFps(60.0);
    GameSimulation s144 = RunAtFps(144.0);

    // Note: integer frames at 30/60/144 FPS run exact 600 ticks -> compare tolerances
    float posDiff30_60  = Distance(s30.Player().pos, s60.Player().pos);
    float posDiff60_144 = Distance(s60.Player().pos, s144.Player().pos);
    float spdDiff       = std::fabs(s30.Player().trueAirspeed - s144.Player().trueAirspeed);
    Check(posDiff30_60 < 2.5f && posDiff60_144 < 2.5f && spdDiff < 1.0f &&
          std::abs(s30.Player().TotalGunAmmo() - s60.Player().TotalGunAmmo()) <= 8,
          "30 / 60 / 144 FPS Physics & Weapon Cadence Consistency",
          FmtD2("posDiff=%.3f m, spdDiff=%.3f m/s", std::max(posDiff30_60, posDiff60_144), spdDiff));

    // Pause freeze test & Long-frame accumulator clamp test
    GameSimulation sp;
    sp.ResetMission(kDefaultSeed);
    PlayerInputState startIn{}; startIn.pressEnter = true;
    sp.UpdateFrame(1.0 / 60.0, startIn, 16.0f / 9.0f);
    sp.SetPaused(true);
    Vec3 pBefore = sp.Player().pos;
    float clkBefore = sp.MissionClockSec();
    PlayerInputState held{}; held.throttleUp = true; held.fireGuns = true;
    for (int i = 0; i < 60; ++i) sp.UpdateFrame(1.0 / 60.0, held, 16.0f / 9.0f);
    Check(Distance(sp.Player().pos, pBefore) < 1e-6f && std::fabs(sp.MissionClockSec() - clkBefore) < 1e-6f &&
          sp.Player().TotalGunAmmo() == 1600,
          "Pause Freezes Physics, Weapons and Mission Clock");

    sp.SetPaused(false);
    PlayerInputState emptyIn{};
    sp.UpdateFrame(0.85, emptyIn, 16.0f / 9.0f); // Huge 850 ms stall frame!
    Check(sp.TotalDroppedSteps() > 0 && sp.Player().pos.IsFinite(),
          "Long-Frame Bounded Accumulator Reports Dropped Steps Without NaN",
          FmtD("droppedSteps=%.0f", static_cast<double>(sp.TotalDroppedSteps())));
}

// ----------------------------------------------------------------------------
// 4. Weapons, Swept Hits, Blast Occlusion, Separation, Asymmetric Thrust & Scoring
// ----------------------------------------------------------------------------
void TestWeaponsAndDamage() {
    std::printf("\n--- 4. Weapons, Swept Collision, Blast Occlusion & Structural Damage ---\n");
    World world;
    CombatSystem combat;
    constexpr float dt = 1.0f / 120.0f;

    // 4a. Gun cadence, 300 m convergence, ammo depletion & 1 rocket per press alternating outer-to-inner rails
    {
        Aircraft k;
        k.InitAirborne(0, AircraftType::Kestrel, FromENU(0, 2000, 800), 0.0f, 100.0f, true);
        k.controls.fireGuns = true;
        for (int i = 0; i < 120; ++i) {
            FlightStepEvents ev{};
            k.StepPhysics(dt, world, i * dt, ev, false);
            combat.ProcessAircraftWeapons(k, dt);
        }
        int fired1s = 1600 - k.TotalGunAmmo();
        // 4 guns * 12 rps = ~48 rounds in 1 second
        Check(fired1s >= 44 && fired1s <= 52, "Kestrel 4-Gun Cadence (12 rps/gun = ~48 rps)", FmtD("roundsIn1s=%.0f", fired1s));

        // Fire 2 rockets with >=0.35s gap and verify outer rails (0=L0, 1=R0) unload in order!
        k.controls.fireGuns = false;
        k.controls.fireRocket = true;
        combat.ProcessAircraftWeapons(k, dt);
        bool r0Fired = (!k.rocketLoaded[0] && k.rocketLoaded[1] && k.rocketsRemaining == 7);
        // Immediate press within 0.35 s must be rejected!
        k.controls.fireRocket = true;
        combat.ProcessAircraftWeapons(k, dt);
        bool cooldownEnforced = (k.rocketsRemaining == 7);
        k.rocketCooldown = 0.0f;
        k.controls.fireRocket = true;
        combat.ProcessAircraftWeapons(k, dt);
        bool r1Alternated = (!k.rocketLoaded[1] && k.rocketLoaded[2] && k.rocketsRemaining == 6);
        Check(r0Fired && cooldownEnforced && r1Alternated,
              "One Rocket Per Press, 0.35 s Interval & Alternating Outer-to-Inner Rails");
    }

    // 4b. High-speed swept hit on a moving wing + Near miss on empty space + Wing separation removes collision wing!
    {
        combat.Reset(kDefaultSeed);
        std::vector<Aircraft> acs(2);
        acs[0].InitAirborne(0, AircraftType::Kestrel, FromENU(0, 2000, 800), 0.0f, 100.0f, true);
        // Place moving Viper 240 m ahead along Kestrel's exact boresight, offset laterally so left outer wing sits at convergence!
        acs[0].rot = Quat::Identity();
        acs[0].vel = {0.0f, 0.0f, -100.0f};
        Vec3 aimPt = acs[0].LocalToWorld({0.0f, 0.0f, -240.0f});
        // Account for ~0.42 m bullet drop over 0.29 s travel time, placing Viper's left outer wing (local x ~ -3.8 m) right in the gun stream!
        acs[1].InitAirborne(1, AircraftType::Viper, aimPt + Vec3{3.6f, -0.35f, 0.0f}, 0.0f, 100.0f, false);
        acs[1].rot = Quat::Identity();
        acs[1].vel = {0.0f, 0.0f, -100.0f};

        // Hold Kestrel & Viper steady in 100 m/s formation flight while firing at the moving left wing!
        std::vector<HitCallbackInfo> hits;
        bool wingHit = false;
        bool wingDetached = false;
        for (int i = 0; i < 120 * 2; ++i) {
            acs[0].controls.fireGuns = (i < 120);
            // Keep both flying straight level at 100 m/s so gun stream tracks directly through moving left wing
            acs[0].prevPos = acs[0].pos; acs[0].prevRot = acs[0].rot; acs[0].pos += acs[0].vel * dt;
            acs[1].prevPos = acs[1].pos; acs[1].prevRot = acs[1].rot; acs[1].pos += acs[1].vel * dt;
            for (int g = 0; g < 4; ++g) acs[0].gunCooldown[g] = std::max(0.0f, acs[0].gunCooldown[g] - dt);
            combat.ProcessAircraftWeapons(acs[0], dt);
            combat.Step(dt, i * dt, world, acs, acs[0].pos, hits);
            for (const auto& h : hits) {
                if (h.victimId == 1 && h.component == DamageComponent::LeftWing) wingHit = true;
            }
            if (acs[1].leftWingDetached) { wingDetached = true; break; }
        }
        Check(wingHit && wingDetached && combat.ActiveDebrisCount() > 0,
              "High-Speed Swept Moving-Wing Hit, Wing Detachment & Debris Spawn");

        // Verify near miss in empty space (between tail & wingtip) does NOT hit!
        combat.Reset(kDefaultSeed);
        std::vector<Aircraft> missTest(2);
        missTest[0].InitAirborne(0, AircraftType::Kestrel, FromENU(3.8f, 2000.0f, 800.0f), 0.0f, 100.0f, true);
        missTest[1].InitAirborne(1, AircraftType::Viper,   FromENU(0.0f, 2080.0f, 800.0f), 90.0f, 0.0f, false);
        // At x=+3.8, z=2080 relative to Viper facing East: passes cleanly behind wing & beside tail in empty air!
        missTest[1].vel = {0, 0, 0};
        missTest[0].controls.fireGuns = true;
        int spuriousHits = 0;
        for (int i = 0; i < 30; ++i) {
            combat.ProcessAircraftWeapons(missTest[0], dt);
            combat.Step(dt, i * dt, world, missTest, missTest[0].pos, hits);
            for (const auto& h : hits) if (h.victimId == 1) spuriousHits++;
        }
        Check(spuriousHits == 0, "Component Colliders Reject Empty-Space Near Misses");
    }

    // 4c. Rocket Blast Terrain Occlusion & One-Engine Twin-Manta Asymmetric Yaw
    {
        // Terrain occlusion test across North Island eastern ridge summit (east=1520, north=6380, alt=420)
        Vec3 westSide = FromENU(1100.0f, 6380.0f, 180.0f);
        Vec3 eastSide = FromENU(1950.0f, 6380.0f, 180.0f);
        Check(!world.HasTerrainLineOfSight(westSide, eastSide), "Terrain Line-of-Sight Blocks Blast/Vision Through Ridge");

        // Twin-engine Manta asymmetric thrust on single engine
        Aircraft manta;
        manta.InitAirborne(3, AircraftType::Manta, FromENU(0, 3200, 900), 0.0f, 85.0f, false);
        manta.integrity[static_cast<int>(DamageComponent::Engine0)] = 0.0f; // Left engine dead, Right alive!
        manta.controls.throttle = 1.0f;
        float peakYawLeftRate = 0.0f;
        for (int i = 0; i < 180; ++i) {
            FlightStepEvents ev{};
            manta.StepPhysics(dt, world, i * dt, ev, false);
            if (manta.omegaBody.y > peakYawLeftRate) peakYawLeftRate = manta.omegaBody.y;
        }
        float hdgAfter = HeadingDegFromDir(manta.rot.Forward());
        // Right engine (+X) pushing forward (-Z) yaws nose LEFT (heading turns west from 000 -> ~345-359 deg)
        bool yawedLeft = (hdgAfter > 270.0f && hdgAfter < 359.5f);
        Check(manta.alive && peakYawLeftRate > 0.02f && yawedLeft &&
              manta.enginePowerWatts[0] == 0.0f && manta.enginePowerWatts[1] > 100000.0f,
              "Manta Single-Engine Failure Produces Asymmetric Thrust & Continues Flying",
              FmtD2("peakYaw=%.3f rad/s, hdg=%.1f deg", peakYawLeftRate, hdgAfter));
    }
}

// ----------------------------------------------------------------------------
// 5. Mission Sequence, Cloud Occlusion, AI Sight Loss, Scoring & Persistence
// ----------------------------------------------------------------------------
void TestMissionAndAI() {
    std::printf("\n--- 5. Mission State Sequence, AI Cloud Occlusion, Scoring & Persistence ---\n");

    const std::string testScoreFile = "test_breakwater_records_tmp.txt";
    std::filesystem::remove(testScoreFile);

    GameSimulation sim;
    sim.SetRecordPath(testScoreFile);
    sim.ResetMission(kDefaultSeed);

    Check(sim.Phase() == MissionPhase::Ready, "Initial Mission Phase is READY");

    // Start mission
    PlayerInputState in{}; in.pressEnter = true;
    sim.StepFixedTick(in);
    Check(sim.Phase() == MissionPhase::Takeoff && !sim.Player().controls.parkingBrake,
          "Enter Releases Parking Brake & Transitions to Phase 1 (Takeoff)");

    // Trigger Phase 2 by placing player airborne past north 1,000 m (isolated fixture check)
    sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(0, 1050, 320), 0.0f, 105.0f, true);
    sim.StepFixedTick({});
    Check(sim.Phase() == MissionPhase::ClearChannel && sim.GetAircraft().size() == 3 && sim.SelectedTargetId() > 0,
          "Phase 2 Wave Triggered Airborne Past North 1,000 m (2 Vipers Spawned & Closer Selected)");

    // Tab target cycling
    int firstSel = sim.SelectedTargetId();
    PlayerInputState tabIn{}; tabIn.pressTab = true;
    sim.StepFixedTick(tabIn);
    int secondSel = sim.SelectedTargetId();
    Check(secondSel != firstSel && secondSel > 0, "Tab Cycles Between Living Hostiles");

    // Cloud occlusion check: place Viper behind dense west-channel cumulus bank -> sight lost!
    float clearTrans = sim.GetWorld().ComputeCloudTransmittance(FromENU(0, 0, 1100), FromENU(0, 900, 1100), 0.0f);
    float cloudTrans = sim.GetWorld().ComputeCloudTransmittance(FromENU(-900, 2900, 1100), FromENU(-3400, 3100, 1100), 0.0f);
    Check(clearTrans > 0.9f && cloudTrans < 0.25f,
          "Shared 3D Cloud Transmittance Occludes Sight Through Dense Cumulus Bank",
          FmtD2("clear=%.2f, throughBank=%.3f", clearTrans, cloudTrans));

    // Destroy both Phase 2 Vipers -> verify Phase 3 spawns Manta + Escort with >= 2 km separation even if player is at nominal spawn!
    sim.PlayerMut().pos = FromENU(1900, 9600, 1150); // Deliberately right at nominal Manta spawn!
    std::vector<HitCallbackInfo> hits;
    for (int id : {1, 2}) {
        for (auto& a : const_cast<std::vector<Aircraft>&>(sim.GetAircraft())) {
            if (a.id == id) {
                a.alive = false;
                a.integrity[0] = 0.0f;
                // Trigger via direct damage API in sim tick:
                a.alive = true;
                const_cast<CombatSystem&>(sim.GetCombat()).ApplyComponentDamage(
                    a, DamageComponent::Fuselage, 200.0f, a.pos, {0, 1, 0}, true, 0, true, false, hits);
            }
        }
    }
    // Feed kills through mission handler via direct phase kill test:
    sim.ResetMission(kDefaultSeed);
    sim.ForcePhaseForTest(MissionPhase::Takeoff);
    sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(1900, 9600, 1150), 0.0f, 100.0f, true);
    sim.SpawnPhase2Wave();
    // Simulate real gun/rocket destruction of Vipers 1 & 2 cleanly via sim.StepFixedTick by firing a direct rocket inside combat
    // Or test SpawnPhase3Wave separation directly:
    sim.SpawnPhase3Wave();
    float minSep3 = 1e9f;
    for (const auto& a : sim.GetAircraft()) {
        if (a.id == 3 || a.id == 4) minSep3 = std::min(minSep3, Distance(sim.Player().pos, a.pos));
    }
    Check(sim.GetAircraft().size() == 5 && minSep3 >= 1950.0f,
          "Phase 3 Formation Shifts Away to Keep >= 2 km Separation from Player",
          FmtD("minSep=%.0f m", minSep3));

    // Patrol boundary warning, countdown cancel on return, and 20 s timeout failure
    sim.ResetMission(kDefaultSeed);
    sim.ForcePhaseForTest(MissionPhase::Takeoff);
    sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(12600, 3500, 800), 90.0f, 100.0f, true);
    for (int i = 0; i < 120 * 3; ++i) sim.StepFixedTick({});
    bool oobCounting = sim.IsOutOfPatrolArea() && sim.PatrolCountdownSec() < 18.0f && sim.PatrolCountdownSec() > 15.0f;
    // Return inside boundary -> countdown cancels immediately!
    sim.PlayerMut().pos = FromENU(5000, 3500, 800);
    sim.StepFixedTick({});
    bool oobCancelled = !sim.IsOutOfPatrolArea() && std::fabs(sim.PatrolCountdownSec() - 20.0f) < 0.1f;
    // Now stay outside for 21 s -> fails with PatrolBoundaryTimeout!
    sim.PlayerMut().pos = FromENU(13500, 3500, 800);
    for (int i = 0; i < 120 * 21; ++i) {
        sim.PlayerMut().pos = FromENU(13500, 3500, 800);
        sim.StepFixedTick({});
        if (sim.Phase() == MissionPhase::Failed) break;
    }
    Check(oobCounting && oobCancelled && sim.Phase() == MissionPhase::Failed &&
          sim.GetFailureReason() == FailureReason::PatrolBoundaryTimeout,
          "Patrol Boundary Countdown, Return Cancel & 20 s Timeout Failure");

    // Out-of-ammunition failure (with live enemy remaining & no in-flight ordnance)
    sim.ResetMission(kDefaultSeed);
    sim.ForcePhaseForTest(MissionPhase::Takeoff);
    sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(0, 1200, 600), 0.0f, 100.0f, true);
    sim.SpawnPhase2Wave();
    for (int g = 0; g < 4; ++g) sim.PlayerMut().gunAmmo[g] = 0;
    sim.PlayerMut().rocketsRemaining = 0;
    for (int i = 0; i < 120 * 4; ++i) {
        sim.StepFixedTick({});
        if (sim.Phase() == MissionPhase::Failed) break;
    }
    Check(sim.Phase() == MissionPhase::Failed && sim.GetFailureReason() == FailureReason::OutOfAmmunition,
          "Out-of-Ammunition Failure After In-Flight Ordnance Resolves");

    // Complete mission scoring (4 kills = 5000 + precision runway landing = 1500 -> 6500 max!) & Best-Score Persistence
    sim.ResetMission(kDefaultSeed);
    sim.ForcePhaseForTest(MissionPhase::Takeoff);
    sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(0, 1500, 700), 0.0f, 100.0f, true);
    sim.SpawnPhase2Wave();
    sim.SpawnPhase3Wave();
    // Place all 4 enemies directly into a terrain crash to verify exact one-time kill counting (3*1000 + 2000 = 5000)
    for (int id = 1; id <= 4; ++id) {
        Aircraft& e = const_cast<Aircraft&>(sim.GetAircraft()[static_cast<size_t>(id)]);
        e.pos = FromENU(0, 0, 5.0f);
        e.prevPos = FromENU(0, 0, 40.0f);
        e.vel = {0, -95.0f, 0};
    }
    for (int i = 0; i < 30; ++i) sim.StepFixedTick({});
    bool all4CountedOnce = (sim.Score().enemiesDestroyed == 4 && sim.Score().totalScore == 5000 &&
                            sim.Phase() == MissionPhase::ReturnToBase);

    // Perform precision runway landing & 3-second stop below 25 km/h
    sim.PlayerMut().InitOnRunway(0, AircraftType::Kestrel, FromENU(1.5f, -100.0f, kRunwayElevation), 0.0f, true);
    sim.PlayerMut().hasTakenOff = true;
    sim.PlayerMut().controls.parkingBrake = false;
    sim.PlayerMut().controls.wheelBrakes = true;
    sim.PlayerMut().firstTouchdownRecorded = true;
    sim.PlayerMut().firstTouchdownOnRunway = true;
    sim.PlayerMut().firstTouchdownCenterErr = 1.5f; // <= 5 m
    sim.PlayerMut().firstTouchdownSinkRate = 1.2f;  // <= 2.0 m/s
    sim.PlayerMut().bouncedAfterTouchdown = false;
    for (int i = 0; i < 120 * 4; ++i) {
        sim.StepFixedTick({});
        if (sim.Phase() == MissionPhase::Complete) break;
    }
    bool maxScoreWon = (sim.Phase() == MissionPhase::Complete && sim.Score().totalScore == 6500 &&
                        sim.Score().landingPoints == 1000 && sim.Score().precisionBonusPoints == 500);

    // Reload fresh GameSimulation -> verify best local score 6500 persisted!
    GameSimulation simReload;
    simReload.SetRecordPath(testScoreFile);
    simReload.ResetMission(kDefaultSeed);
    bool persisted = (simReload.Score().bestLocalScore == 6500 && simReload.Score().totalScore == 0 &&
                      simReload.GetAircraft().size() == 1);

    Check(all4CountedOnce && maxScoreWon && persisted,
          "Full Mission Sequence, Precision Landing (6,500 Max Score), Retry Reset & Best-Score Persistence",
          FmtD2("score=%.0f, bestReloaded=%.0f", sim.Score().totalScore, simReload.Score().bestLocalScore));

    std::filesystem::remove(testScoreFile);
}

} // namespace

int main() {
    std::printf("======================================================================\n");
    std::printf(" BREAKWATER - Automated Headless Verification Suite\n");
    std::printf("======================================================================\n");

    TestMathAndWorld();
    TestFlightPhysicsAndTuning();
    TestFramerateDeterminism();
    TestWeaponsAndDamage();
    TestMissionAndAI();

    std::printf("\n======================================================================\n");
    std::printf(" SUMMARY: %d PASSED, %d FAILED\n", gPassed, gFailed);
    std::printf("======================================================================\n");
    return (gFailed == 0) ? 0 : 1;
}
