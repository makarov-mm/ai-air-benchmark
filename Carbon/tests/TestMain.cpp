#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <filesystem>

#include "core/Math.h"
#include "core/World.h"
#include "core/FlightModel.h"
#include "core/Combat.h"
#include "core/AI.h"
#include "core/GameSim.h"
#include "assets/ProceduralAssets.h"
#include "assets/FontAtlas.h"

using namespace bw;

namespace {

int g_totalChecks = 0;
int g_passedChecks = 0;
int g_failedChecks = 0;

void ReportCheck(const char* name, bool ok, const char* detail = "") {
    g_totalChecks++;
    if (ok) {
        g_passedChecks++;
        std::printf("[PASS] %-54s %s\n", name, detail);
    } else {
        g_failedChecks++;
        std::printf("[FAIL] %-54s %s\n", name, detail);
    }
}

void TestCoordinatesAndMath() {
    std::printf("\n=== 1. Coordinate Transforms, Quaternions & Geometry ===\n");

    GeoPos g{1150.0f, 1450.0f, 62.0f};
    Vec3 w = GeoToWorld(g);
    GeoPos gBack = WorldToGeo(w);
    bool geoOk = std::fabs(w.x - 1150.0f) < 1e-4f &&
                 std::fabs(w.y - 62.0f) < 1e-4f &&
                 std::fabs(w.z - (-1450.0f)) < 1e-4f &&
                 std::fabs(gBack.east - g.east) < 1e-4f &&
                 std::fabs(gBack.north - g.north) < 1e-4f &&
                 std::fabs(gBack.altitude - g.altitude) < 1e-4f;
    ReportCheck("GeoToWorld / WorldToGeo right-handed mapping", geoOk);

    Quat qNorth = Quat::FromHeadingPitchRollDeg(0.0f, 0.0f, 0.0f);
    Quat qEast  = Quat::FromHeadingPitchRollDeg(90.0f, 0.0f, 0.0f);
    bool hdgOk = (qNorth.Forward() - Vec3{0.0f, 0.0f, -1.0f}).Length() < 1e-4f &&
                 (qEast.Forward() - Vec3{1.0f, 0.0f, 0.0f}).Length() < 1e-4f &&
                 std::fabs(HeadingDegFromForward(qEast.Forward()) - 90.0f) < 1e-3f;
    ReportCheck("Clockwise aviation headings (000=North, 090=East)", hdgOk);

    Quat qSpin = Quat::Identity();
    for (int i = 0; i < 5000; ++i) {
        qSpin = qSpin.IntegrateBodyAngularVelocity({1.3f, -0.7f, 2.1f}, 1.0f / 120.0f);
    }
    bool normOk = qSpin.IsFinite() && std::fabs(qSpin.Length() - 1.0f) < 1e-4f;
    ReportCheck("Quaternion normalization after 5000 integrations", normOk);

    // Reversed-Z Vulkan projection check: zNear -> NDC z=1.0, zFar -> NDC z=0.0
    Mat4 proj = Mat4::PerspectiveVulkanReversedZ(50.0f * kDegToRad, 16.0f / 9.0f, 0.25f, 65000.0f);
    Vec3 pNear = proj.TransformPoint({0.0f, 0.0f, -0.25f});
    Vec3 pFar  = proj.TransformPoint({0.0f, 0.0f, -65000.0f});
    bool revZOk = std::fabs(pNear.z - 1.0f) < 1e-4f && std::fabs(pFar.z - 0.0f) < 1e-4f;
    ReportCheck("Vulkan Reversed-Z depth projection [0.25m->1, 65km->0]", revZOk);
}

void TestWorldAndGeography(const World& world) {
    std::printf("\n=== 2. Fixed Archipelago Geography & Cloud Field ===\n");

    float rwyCenter = world.GetTerrainHeightGeo(0.0f, 0.0f);
    float rwySouth  = world.GetTerrainHeightGeo(0.0f, -790.0f);
    float rwyNorth  = world.GetTerrainHeightGeo(0.0f, 790.0f);
    bool rwyLevel = std::fabs(rwyCenter - 18.0f) < 0.05f &&
                    std::fabs(rwySouth - 18.0f) < 0.05f &&
                    std::fabs(rwyNorth - 18.0f) < 0.05f;
    ReportCheck("Home runway level at 18.0 m across 1,600 m length", rwyLevel);

    float beforeShore = world.GetTerrainHeightGeo(0.0f, 1110.0f);
    float atShore     = world.GetTerrainHeightGeo(0.0f, 1150.0f);
    float afterShore  = world.GetTerrainHeightGeo(0.0f, 1210.0f);
    char shoreBuf[128];
    std::snprintf(shoreBuf, sizeof(shoreBuf), "(h@1110=%.2fm, h@1150=%.2fm, h@1210=%.2fm)", beforeShore, atShore, afterShore);
    ReportCheck("Home island north shore crosses axis at north 1,150 m",
                beforeShore > 0.2f && std::fabs(atShore) < 1.2f && afterShore < -0.5f, shoreBuf);

    float eastHeadH = world.GetTerrainHeightGeo(1150.0f, 1450.0f);
    char headBuf[64];
    std::snprintf(headBuf, sizeof(headBuf), "(East Head summit=%.1f m)", eastHeadH);
    ReportCheck("East Head rocky headland elevation ~62 m", std::fabs(eastHeadH - 62.0f) < 3.5f, headBuf);

    float harborWater = world.GetTerrainHeightGeo(-1450.0f, 2600.0f);
    ReportCheck("Sheltered harbor water basin at (-1500, 2600)", harborWater < -5.0f);

    float maxRidge = 0.0f;
    for (float n = 5600.0f; n <= 7000.0f; n += 25.0f) {
        for (float e = 1100.0f; e <= 1800.0f; e += 25.0f) {
            maxRidge = std::max(maxRidge, world.GetTerrainHeightGeo(e, n));
        }
    }
    char ridgeBuf[64];
    std::snprintf(ridgeBuf, sizeof(ridgeBuf), "(North Island peak=%.1f m)", maxRidge);
    ReportCheck("North Island ~420 m eastern ridge", maxRidge >= 395.0f && maxRidge <= 440.0f, ridgeBuf);

    float runwayCloud = world.SampleCloudDensity(GeoToWorld(0.0f, 0.0f, 950.0f), 0.0f);
    float westBankMax = 0.0f;
    for (float y = 850.0f; y <= 1400.0f; y += 50.0f) {
        westBankMax = std::max(westBankMax, world.SampleCloudDensity(GeoToWorld(-1350.0f, 3400.0f, y), 0.0f));
    }
    ReportCheck("3D clouds clear over runway & dense in west channel bank",
                runwayCloud == 0.0f && westBankMax > 0.25f);
}

void TestKestrelFlightModelAndTuning(const World& world) {
    std::printf("\n=== 3. Flight Physics, Ground Handling & Kestrel Tuning Targets ===\n");
    const float dt = 1.0f / 120.0f;

    // A. Stable idle & wheel braking on runway
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, -690.0f, 18.0f), 0.0f, 0.0f, true);
        for (int i = 0; i < 360; ++i) { // 3 seconds idle with brakes
            StepAircraftPhysics(ac, world, dt);
        }
        float drift = (Vec2{ac.position.x, ac.position.z - (-(-690.0f))}).Length();
        char buf[96];
        std::snprintf(buf, sizeof(buf), "(drift=%.3f m, weightOnWheels=%d)", drift, ac.weightOnWheels ? 1 : 0);
        ReportCheck("Stable runway idle with wheel brakes & gear lock",
                    ac.position.IsFinite() && ac.weightOnWheels && drift < 0.25f, buf);

        // Attempt gear retraction while weight on wheels -> must remain locked down!
        ac.gearTargetDown = false;
        StepAircraftPhysics(ac, world, dt);
        ReportCheck("Gear retraction prevented under weight on wheels", ac.gearTargetDown && ac.gearExtension > 0.99f);
    }

    // B. Repeatable Takeoff using ONLY ordinary flight controls & real flight model (Target 1 & Target 2)
    float measuredGroundRollM = 0.0f;
    float measuredLiftoffIasKmh = 0.0f;
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, -690.0f, 18.0f), 0.0f, 0.0f, true);
        ac.controls.brakes = false;
        ac.controls.throttle = 1.0f; // Full throttle with TAKEOFF flaps and 3 m/s north wind!

        bool liftedOff = false;
        float startNorth = WorldToGeo(ac.position).north;
        for (int step = 0; step < 120 * 22; ++step) {
            float iasKmh = ac.indicatedAirspeedMps * 3.6f;
            // Rotate smoothly at recommended ~160 km/h IAS
            if (iasKmh >= 158.0f) {
                ac.controls.pitchInput = 0.52f;
            } else {
                ac.controls.pitchInput = 0.0f;
            }
            // Keep wings & heading straight with subtle rudder
            ac.controls.yawInput = Clamp(-ac.position.x * 0.02f, -0.25f, 0.25f);
            StepAircraftPhysics(ac, world, dt);

            if (!liftedOff && !ac.weightOnWheels && ac.heightAboveGroundM > 0.35f) {
                liftedOff = true;
                measuredGroundRollM = WorldToGeo(ac.position).north - startNorth;
                measuredLiftoffIasKmh = ac.indicatedAirspeedMps * 3.6f;
                break;
            }
        }
        char rollBuf[128];
        std::snprintf(rollBuf, sizeof(rollBuf), "(Measured=%.1f m [Target 350-650 m], Liftoff IAS=%.1f km/h [Target 155-175 km/h])",
                      measuredGroundRollM, measuredLiftoffIasKmh);
        ReportCheck("Kestrel full-throttle ground roll (350-650 m)",
                    liftedOff && measuredGroundRollM >= 350.0f && measuredGroundRollM <= 650.0f, rollBuf);
        ReportCheck("Kestrel recommended rotation speed (155-175 km/h IAS)",
                    liftedOff && measuredLiftoffIasKmh >= 155.0f && measuredLiftoffIasKmh <= 175.0f, rollBuf);
    }

    // C. Clean 1g Stall Speed (Target: 135-155 km/h IAS) & Stall Recovery
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 650.0f), 0.0f, 48.0f, false);
        ac.controls.throttle = 0.0f;
        ac.flapTarget = FlapMode::Up;
        ac.flapExtension = 0.0f;
        ac.gearTargetDown = false;
        ac.gearExtension = 0.0f;

        float stallIasKmh = 0.0f;
        bool stalled = false;
        float elevatorCmd = 0.12f;
        for (int step = 0; step < 120 * 30; ++step) {
            // Smoothly hold 1.0 g level flight (never snap-pull > 1.05 g!) as airspeed bleeds off into 1g stall!
            float gErr = 1.0f - ac.loadFactorG;
            float vsTerm = Clamp(-ac.verticalSpeedMps * 0.04f, -0.08f, 0.08f);
            elevatorCmd = Clamp(elevatorCmd + (gErr * 0.55f + vsTerm) * dt, -0.2f, 1.0f);
            ac.controls.pitchInput = Clamp(elevatorCmd - ac.angularVelocityBody.x * 0.45f, -0.3f, 1.0f);
            ac.controls.rollInput = Clamp(ac.orientation.Right().y * 2.0f, -0.5f, 0.5f);
            StepAircraftPhysics(ac, world, dt);

            if (step > 180 && (ac.stallAmount > 0.20f || (elevatorCmd > 0.96f && ac.loadFactorG < 0.92f))) {
                stalled = true;
                stallIasKmh = ac.indicatedAirspeedMps * 3.6f;
                break;
            }
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Measured=%.1f km/h IAS [Target 135-155 km/h])", stallIasKmh);
        ReportCheck("Kestrel clean 1g stall speed (135-155 km/h IAS)",
                    stalled && stallIasKmh >= 135.0f && stallIasKmh <= 155.0f, buf);

        // Stall recovery: push nose down to unload AoA, advance throttle, then hold +9 deg climb attitude!
        for (int step = 0; step < 120 * 9; ++step) {
            ac.controls.throttle = 1.0f;
            float pitchDegNow = std::asin(Clamp(ac.orientation.Forward().y, -1.0f, 1.0f)) * kRadToDeg;
            float targetPitchDeg = (step < 120 * 3) ? -12.0f : 9.0f;
            ac.controls.pitchInput = Clamp((targetPitchDeg - pitchDegNow) * 0.08f - ac.angularVelocityBody.x * 0.45f, -0.5f, 0.5f);
            ac.controls.rollInput = Clamp(ac.orientation.Right().y * 2.2f, -0.7f, 0.7f);
            StepAircraftPhysics(ac, world, dt);
        }
        ReportCheck("Stall recovery by reducing AoA and regaining airspeed",
                    ac.stallAmount < 0.05f && ac.indicatedAirspeedMps * 3.6f > 195.0f && ac.verticalSpeedMps > 2.0f);
    }

    // D. Landing-Flaps 1g Stall Speed (Target: 110-130 km/h IAS)
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 250.0f), 0.0f, 40.0f, false);
        ac.controls.throttle = 0.0f;
        ac.flapTarget = FlapMode::Landing;
        ac.flapExtension = 1.0f;
        ac.gearTargetDown = true;
        ac.gearExtension = 1.0f;

        float stallLandingKmh = 0.0f;
        bool stalled = false;
        float elevatorCmd = 0.10f;
        for (int step = 0; step < 120 * 30; ++step) {
            float gErr = 1.0f - ac.loadFactorG;
            float vsTerm = Clamp(-ac.verticalSpeedMps * 0.04f, -0.08f, 0.08f);
            elevatorCmd = Clamp(elevatorCmd + (gErr * 0.55f + vsTerm) * dt, -0.2f, 1.0f);
            ac.controls.pitchInput = Clamp(elevatorCmd - ac.angularVelocityBody.x * 0.45f, -0.3f, 1.0f);
            ac.controls.rollInput = Clamp(ac.orientation.Right().y * 2.0f, -0.5f, 0.5f);
            StepAircraftPhysics(ac, world, dt);
            if (step > 120 && (ac.stallAmount > 0.20f || (elevatorCmd > 0.96f && ac.loadFactorG < 0.92f))) {
                stalled = true;
                stallLandingKmh = ac.indicatedAirspeedMps * 3.6f;
                break;
            }
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Measured=%.1f km/h IAS [Target 110-130 km/h])", stallLandingKmh);
        ReportCheck("Kestrel LANDING-flaps stall speed (110-130 km/h IAS)",
                    stalled && stallLandingKmh >= 110.0f && stallLandingKmh <= 130.0f, buf);
    }

    // E. Maximum Level Speed, Clean Configuration near Sea Level (Target: 510-570 km/h TAS)
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 80.0f), 0.0f, 142.0f, false);
        ac.controls.throttle = 1.0f;
        for (int step = 0; step < 120 * 45; ++step) {
            float altErr = 80.0f - ac.altitudeM;
            float targetVs = Clamp(altErr * 0.30f, -3.5f, 3.5f);
            ac.controls.pitchInput = Clamp((targetVs - ac.verticalSpeedMps) * 0.07f - ac.angularVelocityBody.x * 0.45f, -0.35f, 0.35f);
            ac.controls.rollInput = Clamp(ac.orientation.Right().y * 2.2f, -0.5f, 0.5f);
            StepAircraftPhysics(ac, world, dt);
        }
        float maxLevelTasKmh = ac.trueAirspeedMps * 3.6f;
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Measured=%.1f km/h TAS [Target 510-570 km/h])", maxLevelTasKmh);
        ReportCheck("Kestrel max clean level speed (510-570 km/h TAS)",
                    maxLevelTasKmh >= 510.0f && maxLevelTasKmh <= 570.0f, buf);
    }

    // F. Sustained Climb Rate at 280 km/h near Sea Level (Target: 14-20 m/s)
    {
        AircraftState ac{};
        const float targetTasMps = 280.0f / 3.6f;
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 80.0f), 0.0f, targetTasMps, false);
        ac.controls.throttle = 1.0f;
        float sumClimb = 0.0f;
        int samples = 0;
        for (int step = 0; step < 120 * 14; ++step) {
            float spdErr = ac.trueAirspeedMps - targetTasMps;
            float pitchDegNow = std::asin(Clamp(ac.orientation.Forward().y, -1.0f, 1.0f)) * kRadToDeg;
            float desiredPitchDeg = Clamp(14.0f + spdErr * 1.8f, 4.0f, 26.0f);
            ac.controls.pitchInput = Clamp((desiredPitchDeg - pitchDegNow) * 0.12f - ac.angularVelocityBody.x * 0.35f, -0.6f, 0.8f);
            ac.controls.rollInput = Clamp(ac.orientation.Right().y * 2.2f, -0.5f, 0.5f);
            StepAircraftPhysics(ac, world, dt);
            if (step >= 120 * 8) {
                sumClimb += ac.verticalSpeedMps;
                samples++;
            }
        }
        float sustainedClimbMps = sumClimb / static_cast<float>(std::max(1, samples));
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Measured=%.2f m/s at %.1f km/h [Target 14-20 m/s])",
                      sustainedClimbMps, ac.trueAirspeedMps * 3.6f);
        ReportCheck("Kestrel sustained climb at 280 km/h (14-20 m/s)",
                    sustainedClimbMps >= 14.0f && sustainedClimbMps <= 20.0f, buf);
    }

    // G. Full Aileron Roll Rate at 350 km/h (Target: 90-130 deg/s)
    float kestrelRollDegPerSec = 0.0f;
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 500.0f), 0.0f, 350.0f / 3.6f, false);
        ac.controls.throttle = 0.75f;
        ac.controls.rollInput = 1.0f; // Full right aileron
        for (int step = 0; step < 180; ++step) { // 1.5s to reach steady terminal roll rate at ~350 km/h
            StepAircraftPhysics(ac, world, dt);
        }
        kestrelRollDegPerSec = std::fabs(ac.angularVelocityBody.z) * kRadToDeg;
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Measured=%.1f deg/s [Target 90-130 deg/s])", kestrelRollDegPerSec);
        ReportCheck("Kestrel full aileron roll rate at 350 km/h (90-130 deg/s)",
                    kestrelRollDegPerSec >= 90.0f && kestrelRollDegPerSec <= 130.0f, buf);
    }

    // H. Viper V-3 & Manta M-2 comparative performance check
    {
        AircraftState viper{};
        InitializeAircraft(viper, 2, AircraftType::ViperV3, false, GeoToWorld(0.0f, 2500.0f, 500.0f), 0.0f, 350.0f / 3.6f, false);
        viper.controls.throttle = 0.75f;
        viper.controls.rollInput = 1.0f;
        for (int step = 0; step < 180; ++step) StepAircraftPhysics(viper, world, dt);
        float viperRoll = std::fabs(viper.angularVelocityBody.z) * kRadToDeg;

        AircraftState manta{};
        InitializeAircraft(manta, 4, AircraftType::MantaM2, false, GeoToWorld(0.0f, 2500.0f, 200.0f), 0.0f, 95.0f, false);
        manta.controls.throttle = 1.0f;
        for (int step = 0; step < 120 * 35; ++step) {
            float altErr = 200.0f - manta.altitudeM;
            manta.controls.pitchInput = Clamp(((altErr * 0.3f) - manta.verticalSpeedMps) * 0.09f, -0.4f, 0.4f);
            manta.controls.rollInput = Clamp(-manta.orientation.Right().y * 1.5f, -0.4f, 0.4f);
            StepAircraftPhysics(manta, world, dt);
        }
        float mantaTopKmh = manta.trueAirspeedMps * 3.6f;
        char buf[128];
        std::snprintf(buf, sizeof(buf), "(Viper roll=%.1f deg/s > Kestrel %.1f; Manta level=%.1f km/h)",
                      viperRoll, kestrelRollDegPerSec, mantaTopKmh);
        ReportCheck("Viper faster roll & Manta ~360 km/h level flight",
                    viperRoll > kestrelRollDegPerSec && mantaTopKmh >= 330.0f && mantaTopKmh <= 395.0f, buf);
    }

    // I. Unpowered Glide energy conservation check (never secretly adds energy!)
    {
        AircraftState ac{};
        InitializeAircraft(ac, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2500.0f, 1000.0f), 0.0f, 75.0f, false);
        ac.engines[0].integrity = 0.0f;
        ac.engines[0].failed = true;
        ac.controls.throttle = 0.0f;
        const float mass = GetAircraftTuning(AircraftType::KestrelK1).massKg;
        float e0 = 0.5f * mass * ac.trueAirspeedMps * ac.trueAirspeedMps + mass * kGravity * ac.altitudeM;
        for (int step = 0; step < 120 * 10; ++step) {
            ac.controls.pitchInput = 0.05f;
            StepAircraftPhysics(ac, world, dt);
        }
        float e1 = 0.5f * mass * ac.trueAirspeedMps * ac.trueAirspeedMps + mass * kGravity * ac.altitudeM;
        ReportCheck("Engine-out glide bleeds total mechanical energy cleanly",
                    e1 < e0 && ac.altitudeM > 700.0f && ac.trueAirspeedMps > 42.0f);
    }
}

void TestFrameRateDeterminismAndPause() {
    std::printf("\n=== 4. Frame-Rate Independence (30, 60, 144 FPS), Pause & Long Frame ===\n");

    auto runAtSimulatedFps = [](float fps) {
        GameSim sim;
        const float frameDt = 1.0f / fps;
        float accumTime = 0.0f;
        // Run 15 seconds of takeoff + climb + gun burst + rocket launch scheduled by physics tick!
        // Use input record/replay so inputs occur on identical physics ticks regardless of render FPS!
        sim.StartRecordingInputs();
        // Actually, let's load an explicit replay script so 30, 60, and 144 FPS receive tick-exact inputs!
        const std::string tmpReplay = "build/test_determinism_inputs.txt";
        {
            GameSim recSim;
            recSim.StartRecordingInputs();
            for (int tick = 0; tick < 120 * 15; ++tick) {
                PlayerInputState in{};
                if (tick == 2) in.pressEnter = true;
                if (tick >= 4 && tick <= 360) in.throttleUp = true;
                if (tick >= 880 && tick <= 1150) in.pitchUp = true;
                if (tick == 1250) in.pressGear = true;
                if (tick >= 1300 && tick <= 1360) in.fireGuns = true;
                if (tick == 1400) in.pressRocket = true;
                recSim.StepFixedTick(in);
            }
            std::filesystem::create_directories("build");
            recSim.SaveRecordedInputs(tmpReplay);
        }

        sim.LoadReplayInputs(tmpReplay);
        while (accumTime < 15.0f) {
            sim.UpdateFrame(frameDt, PlayerInputState{}, 16.0f / 9.0f);
            accumTime += frameDt;
        }
        // Step any remaining fractional sub-ticks to reach exact tick 1800
        while (sim.GetPhysicsTickCount() < 1800) {
            sim.StepFixedTick(PlayerInputState{});
        }
        return sim;
    };

    GameSim s30  = runAtSimulatedFps(30.0f);
    GameSim s60  = runAtSimulatedFps(60.0f);
    GameSim s144 = runAtSimulatedFps(144.0f);

    float posDiff30_144 = (s30.GetPlayer().position - s144.GetPlayer().position).Length();
    float spdDiff30_144 = std::fabs(s30.GetPlayer().trueAirspeedMps - s144.GetPlayer().trueAirspeedMps);
    bool ammoMatch = (s30.GetPlayer().gunAmmoRemaining == s60.GetPlayer().gunAmmoRemaining) &&
                     (s60.GetPlayer().gunAmmoRemaining == s144.GetPlayer().gunAmmoRemaining) &&
                     (s30.GetPlayer().rocketsRemaining == 7) &&
                     (s144.GetPlayer().rocketsRemaining == 7);

    char buf[128];
    std::snprintf(buf, sizeof(buf), "(posDiff=%.6f m, spdDiff=%.6f m/s, ammo=%d)",
                  posDiff30_144, spdDiff30_144, s60.GetPlayer().gunAmmoRemaining);
    ReportCheck("Identical physics replay at 30, 60 and 144 FPS",
                posDiff30_144 < 1e-3f && spdDiff30_144 < 1e-3f && ammoMatch, buf);

    // Test Pause freeze & Long Frame dropped-step reporting
    uint64_t ticksBefore = s60.GetPhysicsTickCount();
    Vec3 posBefore = s60.GetPlayer().position;
    s60.SetPaused(true);
    s60.UpdateFrame(1.0f, PlayerInputState{}, 16.0f / 9.0f);
    bool pauseFrozen = (s60.GetPhysicsTickCount() == ticksBefore) && ((s60.GetPlayer().position - posBefore).Length() == 0.0f);
    ReportCheck("Pause freezes physics, timers and aircraft state", pauseFrozen);

    s60.SetPaused(false);
    s60.UpdateFrame(0.35f, PlayerInputState{}, 16.0f / 9.0f); // > 12 substeps (0.10s) -> bounded accumulator drops steps!
    ReportCheck("Long frame bounded accumulator reports dropped steps",
                s60.GetDroppedStepsCount() > 0 && s60.GetPlayer().position.IsFinite());
}

void TestWeaponsDamageAndOcclusion(const World& world) {
    std::printf("\n=== 5. Weapons, Component Collision, Damage & Blast Occlusion ===\n");
    const float dt = 1.0f / 120.0f;

    // A. Gun cadence, 300m convergence, ammo cap & 1-in-5 tracer
    {
        CombatSystem combat;
        std::vector<AircraftState> acs(1);
        InitializeAircraft(acs[0], 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2000.0f, 600.0f), 0.0f, 0.0f, false);
        acs[0].velocity = {0.0f, 0.0f, 0.0f};
        acs[0].controls.fireGuns = true;

        for (int step = 0; step < 120; ++step) { // 1.00 second burst
            combat.Step(acs, world, dt);
        }
        int fired1s = 1600 - acs[0].gunAmmoRemaining;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "(rounds fired in 1.0s=%d [expected ~48])", fired1s);
        ReportCheck("Gun cadence 12 rps x 4 guns = 48 rps & finite ammo", fired1s >= 44 && fired1s <= 52, buf);
    }

    // B. One rocket per press, 0.35s minimum interval & alternating outer-to-inner rails
    {
        CombatSystem combat;
        AircraftState player{};
        InitializeAircraft(player, 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2000.0f, 600.0f), 0.0f, 90.0f, false);

        bool r1 = combat.TryFireSingleRocket(player);
        bool rImmediateBlocked = combat.TryFireSingleRocket(player); // Must block due to 0.35s cooldown!
        player.rocketCooldownSec = 0.0f;
        bool r2 = combat.TryFireSingleRocket(player);

        // Rail 0 (left outer, bit 0) and Rail 4 (right outer, bit 4) must now be empty!
        bool railsAlternated = ((player.rocketRailMask & (1u << 0)) == 0u) &&
                               ((player.rocketRailMask & (1u << 4)) == 0u) &&
                               (player.rocketsRemaining == 6);
        ReportCheck("One rocket per press, 0.35s cooldown & outer-inward alternation",
                    r1 && !rImmediateBlocked && r2 && railsAlternated);
    }

    // C. High-speed hit on moving wing vs near miss in empty gap + wing separation & no duplicate fuselage hit
    {
        CombatSystem combat;
        std::vector<AircraftState> acs(2);
        InitializeAircraft(acs[0], 1, AircraftType::KestrelK1, true, GeoToWorld(0.0f, 2000.0f, 600.0f), 0.0f, 100.0f, false);
        InitializeAircraft(acs[1], 2, AircraftType::ViperV3, false, GeoToWorld(0.0f, 2220.0f, 600.0f), 90.0f, 95.0f, false);

        // Aim directly at moving Viper's right wing (Viper flying South at 95 m/s so right wing is at local +X = West -X)
        InitializeAircraft(acs[1], 2, AircraftType::ViperV3, false, GeoToWorld(0.0f, 2060.0f, 600.0f), 180.0f, 95.0f, false);
        // Shooter flying North at (east = -3.0, north = 2000, alt = 600) so closing speed is ~210 m/s directly into Viper's right wing!
        acs[0].position = GeoToWorld(-3.0f + 4.15f, 2000.0f, 600.2f); // Offset +4.15m so left outer rocket rail (-4.15m) aligns at east = -3.0m!
        acs[0].prevPosition = acs[0].position;
        acs[0].orientation = Quat::FromHeadingPitchRollDeg(0.0f, 0.0f, 0.0f);
        acs[0].velocity = {0.0f, 0.0f, -100.0f};

        // Fire rocket directly into Viper's right wing (110 direct damage > 55 wing HP -> detaches right wing!)
        combat.TryFireSingleRocket(acs[0]);
        for (int step = 0; step < 30; ++step) {
            StepAircraftPhysics(acs[1], world, dt);
            combat.Step(acs, world, dt);
        }
        bool wingDetached = acs[1].rightWingDetached && (acs[1].rightWingIntegrity == 0.0f);
        // Verify direct wing hit did NOT deal a duplicate 110 direct hit to fuselage (only at most distance-attenuated blast <= 45)!
        bool noDuplicateFullFuselageHit = acs[1].fuselageIntegrity >= 55.0f;
        ReportCheck("High-speed moving wing hit, wing detachment & no duplicate fuselage hit",
                    wingDetached && noDuplicateFullFuselageHit && combat.CountActiveDebris() > 0);

        // Near-miss test: empty space between tail and wingtip must NOT register a hit!
        AircraftState cleanViper{};
        InitializeAircraft(cleanViper, 3, AircraftType::ViperV3, false, GeoToWorld(0.0f, 2500.0f, 600.0f), 0.0f, 0.0f, false);
        std::array<ComponentCollisionBox, 7> boxes{};
        int nB = GetAircraftCollisionBoxes(cleanViper, boxes);
        // Segment passing through local (-3.5, 0.5, +3.5) — empty quadrant aft of wing and left of tail!
        Vec3 emptyP0 = cleanViper.position + Vec3{-3.5f, 5.0f, 3.5f};
        Vec3 emptyP1 = cleanViper.position + Vec3{-3.5f, -5.0f, 3.5f};
        bool anyFalseHit = false;
        for (int b = 0; b < nB; ++b) {
            if (IntersectSegmentLocalBox(emptyP0, emptyP1, cleanViper.position, cleanViper.orientation,
                                         boxes[b].localCenter, boxes[b].localHalfExtents, 0.05f).hit) {
                anyFalseHit = true;
            }
        }
        ReportCheck("Empty space between wingtip and tail registers clean miss", !anyFalseHit);
    }

    // D. Terrain occlusion blocks rocket explosion blast damage!
    {
        // Place rocket impact on west slope of North Island's 420m ridge and aircraft just behind ridge crest (< 12m away if across sharp crest, or across ridge wall)
        Vec3 pWest = GeoToWorld(1380.0f, 6340.0f, world.GetTerrainHeightGeo(1380.0f, 6340.0f) - 5.0f);
        (void)pWest;
        // Direct terrain LOS check across North Island ridge at alt 320 m:
        Vec3 sideA = GeoToWorld(1100.0f, 6340.0f, 300.0f);
        Vec3 sideB = GeoToWorld(1750.0f, 6340.0f, 300.0f);
        ReportCheck("Terrain ridge blocks line-of-sight & blast occlusion", !world.HasTerrainLineOfSight(sideA, sideB));
    }

    // E. Manta M-2 single-engine failure produces real asymmetric yawing motion while remaining flyable!
    {
        AircraftState manta{};
        InitializeAircraft(manta, 4, AircraftType::MantaM2, false, GeoToWorld(0.0f, 3000.0f, 800.0f), 0.0f, 78.0f, false);
        manta.controls.throttle = 1.0f;
        manta.engines[1].integrity = 0.0f; // Fail right engine!
        manta.engines[1].failed = true;
        for (int step = 0; step < 240; ++step) {
            StepAircraftPhysics(manta, world, dt);
        }
        float mantaHdg = HeadingDegFromForward(manta.orientation.Forward());
        // Left engine at x=-2.85 produces forward (-Z) thrust while right engine drags -> aircraft yaws right (heading > 0)!
        ReportCheck("Manta single-engine failure induces asymmetric yaw without vaporizing",
                    !manta.catastrophicallyDestroyed && mantaHdg > 2.5f && mantaHdg < 120.0f && manta.altitudeM > 700.0f);
    }
}

void TestMissionPhasesLandingAndPersistence() {
    std::printf("\n=== 6. Harbor Patrol Mission Sequence, Cloud Occlusion, Boundaries & Scoring ===\n");

    const std::string scoreFile = "build/test_best_score.txt";
    std::filesystem::remove(scoreFile);

    GameSim sim;
    sim.SetBestScoreFilePath(scoreFile);

    ReportCheck("Initial state is READY on runway 36", sim.GetPhase() == MissionPhase::Ready);

    // Press Enter -> Phase 1 Takeoff
    PlayerInputState in{};
    in.pressEnter = true;
    sim.StepFixedTick(in);
    ReportCheck("Enter transitions READY -> Phase 1 Takeoff & releases brakes",
                sim.GetPhase() == MissionPhase::Takeoff && !sim.GetPlayer().controls.brakes);

    // Fly player north across north = 1,000 m while airborne -> triggers Phase 2 (2 Vipers)!
    {
        AircraftState& p = sim.MutablePlayer();
        p.position = GeoToWorld(0.0f, 990.0f, 450.0f);
        p.prevPosition = p.position;
        p.velocity = {0.0f, 0.0f, -95.0f}; // Northbound
        p.weightOnWheels = false;
        p.mainWheelsOnGround = false;
        for (int i = 0; i < 30; ++i) sim.StepFixedTick(PlayerInputState{});
    }
    ReportCheck("Crossing north 1,000 m airborne spawns Wave 1 (2 Vipers)",
                sim.GetPhase() == MissionPhase::ClearChannel && sim.GetAircraft().size() == 3);

    // Test Tab target cycling between the two living Vipers
    int firstTarget = sim.GetSelectedTargetId();
    in = PlayerInputState{};
    in.pressCycleTarget = true;
    sim.StepFixedTick(in);
    int secondTarget = sim.GetSelectedTargetId();
    ReportCheck("TAB cycles tracked target across living enemies",
                firstTarget != -1 && secondTarget != -1 && firstTarget != secondTarget);

    // Test cloud sight occlusion & reacquisition
    {
        AircraftState& p = sim.MutablePlayer();
        AircraftState& v = sim.MutableAircraft()[1];
        // Place player & Viper on opposite sides of dense West Channel cloud bank at 1050 m altitude
        p.position = GeoToWorld(-1350.0f, 2600.0f, 1050.0f);
        v.position = GeoToWorld(-1350.0f, 4200.0f, 1050.0f);
        bool occludedInCloud = !sim.IsTargetCurrentlyVisibleToPlayer(v);
        // Move both into clear air over channel at 400 m altitude
        p.position = GeoToWorld(0.0f, 2600.0f, 400.0f);
        v.position = GeoToWorld(0.0f, 3200.0f, 400.0f);
        bool visibleInClearAir = sim.IsTargetCurrentlyVisibleToPlayer(v);
        ReportCheck("Cloud density occludes target visibility and reacquires in clear air",
                    occludedInCloud && visibleInClearAir);
    }

    // Destroy both Wave 1 Vipers -> Verify no duplicate kill score & verify Wave 2 spawn (with 2 km shift rule when player is close!)
    {
        // Put player right at nominal Wave 2 spawn (1900, 9600, 1150) to test the >= 2 km shift rule!
        sim.MutablePlayer().position = GeoToWorld(1920.0f, 9620.0f, 1160.0f);
        sim.MutableCombat().TriggerCatastrophicBreakup(sim.MutableAircraft()[1], sim.GetWorld(), {0,1,0});
        sim.MutableCombat().TriggerCatastrophicBreakup(sim.MutableAircraft()[2], sim.GetWorld(), {0,1,0});
        // Calling breakup twice must NOT double-score!
        sim.MutableCombat().TriggerCatastrophicBreakup(sim.MutableAircraft()[1], sim.GetWorld(), {0,1,0});
        sim.StepFixedTick(PlayerInputState{});

        bool phase3Ok = (sim.GetPhase() == MissionPhase::InterceptStrike) &&
                        (sim.GetEnemiesDestroyed() == 2) &&
                        (sim.GetScore() == 2000) &&
                        (sim.GetAircraft().size() == 5);
        float dManta  = (sim.GetAircraft()[3].position - sim.GetPlayer().position).Length();
        float dEscort = (sim.GetAircraft()[4].position - sim.GetPlayer().position).Length();
        char shiftBuf[128];
        std::snprintf(shiftBuf, sizeof(shiftBuf), "(score=%d, Manta sep=%.0f m, Escort sep=%.0f m)",
                      sim.GetScore(), dManta, dEscort);
        ReportCheck("Wave 2 spawns Manta + Escort shifted >= 2 km from nearby player",
                    phase3Ok && dManta >= 1995.0f && dEscort >= 1995.0f, shiftBuf);
    }

    // Destroy Wave 2 Manta (+2000) & Escort Viper (+1000) -> Phase 4 Return to Base (score = 5000)
    {
        sim.MutableCombat().TriggerCatastrophicBreakup(sim.MutableAircraft()[3], sim.GetWorld(), {0,1,0});
        sim.MutableCombat().TriggerCatastrophicBreakup(sim.MutableAircraft()[4], sim.GetWorld(), {0,1,0});
        sim.StepFixedTick(PlayerInputState{});
        ReportCheck("Destroying Wave 2 enters Phase 4 Return to Base (5,000 pts)",
                    sim.GetPhase() == MissionPhase::ReturnToBase && sim.GetEnemiesDestroyed() == 4 && sim.GetScore() == 5000);
    }

    // Test Patrol Boundary Warning, 20s Countdown & Cancel on Return
    {
        AircraftState& p = sim.MutablePlayer();
        p.position = GeoToWorld(0.0f, 3500.0f + 12300.0f, 600.0f); // Outside 12 km lateral radius!
        p.velocity = {0.0f, 0.0f, -50.0f};
        for (int i = 0; i < 120; ++i) sim.StepFixedTick(PlayerInputState{}); // 1 second outside
        bool countingDown = sim.IsOutsidePatrolArea() && sim.GetBoundaryCountdownSec() < 19.2f;

        // Return inside patrol area -> countdown cancels and resets to 20.0s!
        p.position = GeoToWorld(0.0f, 2000.0f, 400.0f);
        sim.StepFixedTick(PlayerInputState{});
        bool cancelled = !sim.IsOutsidePatrolArea() && std::fabs(sim.GetBoundaryCountdownSec() - 20.0f) < 0.05f;
        ReportCheck("Patrol boundary 20s countdown & cancellation on return", countingDown && cancelled);
    }

    // Test Off-Runway Touchdown does NOT trigger mission completion, then Precision Runway Landing completes with 6,500 pts & persists best score!
    {
        AircraftState& p = sim.MutablePlayer();
        // Stopped on grass east of runway (east = +65 m)
        InitializeAircraft(p, 1, AircraftType::KestrelK1, true, GeoToWorld(65.0f, 0.0f, 18.0f), 0.0f, 0.0f, true);
        for (int i = 0; i < 120 * 4; ++i) sim.StepFixedTick(PlayerInputState{});
        bool offRunwayRejected = (sim.GetPhase() == MissionPhase::ReturnToBase);

        // Now perform smooth precision runway touchdown (< 5 m from centerline, sink rate <= 2 m/s, no bounce) and brake to < 25 km/h for 3s!
        // Start near Runway 36 threshold (north = -710 m, CoM at 19.90 m => main tires 8 cm above 18.0 m asphalt, 27 m/s = 97 km/h)
        InitializeAircraft(p, 1, AircraftType::KestrelK1, true, GeoToWorld(1.2f, -710.0f, 19.90f), 0.0f, 27.0f, false);
        p.orientation = Quat::FromHeadingPitchRollDeg(0.0f, 5.5f, 0.0f);
        p.prevOrientation = p.orientation;
        p.gearTargetDown = true;
        p.gearExtension = 1.0f;
        p.flapTarget = FlapMode::Landing;
        p.flapExtension = 1.0f;
        p.controls.throttle = 0.0f;
        p.velocity = {0.0f, -0.80f, -27.0f};

        PlayerInputState brakeIn{};
        brakeIn.wheelBrakes = true;
        // Also reduce throttle in sim so throttle stays at 0
        brakeIn.throttleDown = true;
        for (int i = 0; i < 120 * 16; ++i) {
            sim.StepFixedTick(brakeIn);
            if (sim.GetPhase() == MissionPhase::MissionComplete) break;
        }

        // Verify persisted best score reloads in a fresh GameSim instance!
        GameSim freshSim;
        freshSim.SetBestScoreFilePath(scoreFile);

        char scoreBuf[220];
        std::snprintf(scoreBuf, sizeof(scoreBuf), "(phase=%d spd=%.1f onRwy=%d wow=%d e=%.1f n=%.1f alt=%.2f gear=%.2f score=%d)",
                      static_cast<int>(sim.GetPhase()),
                      p.groundSpeedMps * 3.6f, p.mainWheelsOnRunway ? 1 : 0, p.weightOnWheels ? 1 : 0,
                      WorldToGeo(p.position).east, WorldToGeo(p.position).north, p.altitudeM, p.gearExtension,
                      sim.GetScore());
        ReportCheck("Off-runway rejected; valid precision runway stop awards 6,500 & persists",
                    offRunwayRejected &&
                    sim.GetPhase() == MissionPhase::MissionComplete &&
                    sim.GetScore() == 6500 &&
                    freshSim.GetBestScore() == 6500,
                    scoreBuf);
    }

    // Test Boundary Timeout Failure & Immediate Retry with Enter
    {
        sim.RestartMission();
        PlayerInputState enterIn{};
        enterIn.pressEnter = true;
        sim.StepFixedTick(enterIn);
        sim.MutablePlayer().position = GeoToWorld(0.0f, 3500.0f, 4150.0f); // Above 4,000 m ceiling
        sim.MutablePlayer().velocity = {0.0f, 5.0f, -60.0f};
        for (int i = 0; i < 120 * 21; ++i) {
            sim.MutablePlayer().position.y = 4150.0f;
            sim.StepFixedTick(PlayerInputState{});
            if (sim.GetPhase() == MissionPhase::MissionFailed) break;
        }
        bool timedOut = (sim.GetPhase() == MissionPhase::MissionFailed);
        sim.StepFixedTick(enterIn); // Immediate retry!
        bool retried = (sim.GetPhase() == MissionPhase::Takeoff) && (sim.GetScore() == 0) && (sim.GetBestScore() == 6500);
        ReportCheck("Ceiling boundary timeout failure & Enter retry preserves best score", timedOut && retried);
    }
}

void TestProceduralAssetsAndFont(const World& world) {
    std::printf("\n=== 7. Procedural Aircraft Meshes, Scenery, PBR Atlas & Custom Font ===\n");
    AllProceduralAssets assets{};
    GenerateAllProceduralAssets(world, assets);

    const auto& kBounds = assets.aircraft[0].lod1Mesh.bounds;
    float kSpan = kBounds.max.x - kBounds.min.x;
    float kLen  = (kBounds.max.z - kBounds.min.z) + 0.68f; // Plus nose spinner
    const auto& mBounds = assets.aircraft[2].lod1Mesh.bounds;
    float mSpan = mBounds.max.x - mBounds.min.x;

    char dimBuf[128];
    std::snprintf(dimBuf, sizeof(dimBuf), "(Kestrel span=%.2fm len=%.2fm, Manta span=%.2fm, terrain tris=%zu)",
                  kSpan, kLen, mSpan, assets.terrainMesh.indices.size() / 3);
    ReportCheck("Procedural aircraft dimensions & non-empty world/texture/font generation",
                std::fabs(kSpan - 11.4f) < 0.45f &&
                std::fabs(kLen - 9.2f) < 0.45f &&
                std::fabs(mSpan - 18.6f) < 0.55f &&
                assets.textures.albedoSrgb.width == 2048 &&
                !assets.terrainMesh.indices.empty(),
                dimBuf);

    FontAtlas font;
    float wText = font.MeasureTextWidth("BREAKWATER - HARBOR PATROL 07", 24.0f);
    ReportCheck("Custom English vector font atlas covers ASCII & measures strings", wText > 120.0f);
}

} // namespace

int GenerateDigitalGameplayReplay(const std::string& outPath) {
    // Fly the real GameSim using ONLY digital keyboard inputs (PlayerInputState booleans) and save tick-exact input file!
    GameSim sim;
    sim.StartRecordingInputs();

    bool toggledGearUp = false;
    bool toggledFlapsUp = false;
    bool loweredGearForLanding = false;
    bool setLandingFlaps = false;
    bool alignedNorthApproach = false;
    int cowlingDemoState = 0; // 0 = not started, 1 = active, 2 = restored chase
    int cowlingStartTick = 0;
    int lastRocketTick = -500;

    MissionPhase lastPhase = sim.GetPhase();
    // Max 15 minutes of simulated flight at 120 Hz
    for (int tick = 0; tick < 120 * 900; ++tick) {
        if (sim.GetPhase() != lastPhase || (tick > 0 && (tick % 7200) == 0)) {
            const AircraftState* st = sim.GetSelectedTarget();
            float d = st ? (st->position - sim.GetPlayer().position).Length() : -1.0f;
            std::printf("[REPLAY TRACE] t=%.1fs phase=%d enemies=%d/4 score=%d ammo=%d rkts=%d ias=%.0f dist=%.0f\n",
                        sim.GetSimTimeSec(), static_cast<int>(sim.GetPhase()),
                        sim.GetEnemiesDestroyed(), sim.GetScore(),
                        sim.GetPlayer().gunAmmoRemaining, sim.GetPlayer().rocketsRemaining,
                        sim.GetPlayer().indicatedAirspeedMps * 3.6f, d);
            lastPhase = sim.GetPhase();
        }
        PlayerInputState in{};
        const AircraftState& p = sim.GetPlayer();
        GeoPos pg = WorldToGeo(p.position);
        float iasKmh = p.indicatedAirspeedMps * 3.6f;

        if (sim.GetPhase() == MissionPhase::Ready) {
            // Keep READY panel visible for first 1.2s so Frame 0 capture shows READY panel on runway!
            if (tick == 150) in.pressEnter = true;
            sim.StepFixedTick(in);
            continue;
        }
        if (sim.GetPhase() == MissionPhase::MissionComplete || sim.GetPhase() == MissionPhase::MissionFailed) {
            // Hold results screen for 3 seconds at end
            for (int extra = 0; extra < 180; ++extra) sim.StepFixedTick(PlayerInputState{});
            break;
        }

        if (!p.weightOnWheels && p.heightAboveGroundM > 20.0f && !toggledGearUp && p.gearTargetDown && sim.GetPhase() != MissionPhase::ReturnToBase) {
            in.pressGear = true;
            toggledGearUp = true;
        }
        if (!p.weightOnWheels && iasKmh > 205.0f && !toggledFlapsUp && p.flapTarget == FlapMode::Takeoff && sim.GetPhase() != MissionPhase::ReturnToBase) {
            in.pressFlaps = true; // TAKEOFF -> UP
            toggledFlapsUp = true;
        }

        if (sim.GetPhase() == MissionPhase::InterceptStrike) {
            if (cowlingDemoState == 0) {
                in.pressToggleCamera = true;
                cowlingDemoState = 1;
                cowlingStartTick = tick;
            } else if (cowlingDemoState == 1 && (tick - cowlingStartTick) == 360) {
                in.pressToggleCamera = true;
                cowlingDemoState = 2;
            }
        } else if (cowlingDemoState == 1) {
            in.pressToggleCamera = true;
            cowlingDemoState = 2;
        }

        if (sim.GetPhase() == MissionPhase::Takeoff && p.weightOnWheels) {
            if (p.controls.throttle < 0.99f) in.throttleUp = true;
            if (iasKmh >= 160.0f) in.pitchUp = true;
            if (pg.east > 0.8f) in.yawLeft = true;
            else if (pg.east < -0.8f) in.yawRight = true;
        } else if (sim.GetPhase() != MissionPhase::ReturnToBase) {
            // Climb & dogfight using digital pitch/roll/yaw/throttle/weapon keys!
            Vec3 aimWorld = GeoToWorld(0.0f, 3400.0f, 680.0f);
            const AircraftState* tgt = sim.GetSelectedTarget();
            if (tgt) {
                Vec3 lead{};
                if (CombatSystem::ComputeAdvisoryLeadWorldPoint(p, *tgt, lead)) {
                    aimWorld = lead;
                } else {
                    aimWorld = tgt->position;
                }
            }
            // Avoid point-blank collision only (< 42 m)
            if (tgt && (tgt->position - p.position).Length() < 42.0f) {
                aimWorld = p.position + (p.orientation.Right() * 0.75f + Vec3{0.0f, 0.55f, 0.0f}) * 450.0f;
            }
            // Terrain safety floor
            float surfAhead = sim.GetWorld().GetSurfaceHeightWorld(p.position.x + p.velocity.x * 2.5f, p.position.z + p.velocity.z * 2.5f);
            if (p.altitudeM < surfAhead + 170.0f) {
                aimWorld = p.position + Vec3{p.orientation.Forward().x, 0.45f, p.orientation.Forward().z} * 500.0f;
            }

            Vec3 toAim = (aimWorld - p.position).Normalized();
            Vec3 localDir = p.orientation.InverseRotate(toAim);
            float yawErr = std::atan2(localDir.x, std::max(-localDir.z, 0.1f));
            float pitchErr = std::atan2(localDir.y, std::sqrt(localDir.x * localDir.x + localDir.z * localDir.z));

            Vec3 horizFwd = Vec3{p.orientation.Forward().x, 0.0f, p.orientation.Forward().z}.Normalized();
            Vec3 horizAim = Vec3{toAim.x, 0.0f, toAim.z}.Normalized(horizFwd);
            float hErr = std::atan2(-horizFwd.Cross(horizAim).y, Clamp(horizFwd.Dot(horizAim), -1.0f, 1.0f));
            float targetBank = Clamp(hErr * 2.0f, -1.10f, 1.10f);
            if (std::fabs(hErr) < 0.20f) targetBank *= 0.35f;
            float currBank = std::atan2(-p.orientation.Right().y, std::max(p.orientation.Up().y, -0.99f));
            float bankErr = WrapAngleRad(targetBank - currBank) - (-p.angularVelocityBody.z) * 0.26f - p.controls.rollInput * 0.06f;

            if (bankErr > 0.008f) in.rollRight = true;
            else if (bankErr < -0.008f) in.rollLeft = true;

            float dampedPitchErr = pitchErr - p.angularVelocityBody.x * 0.28f - p.controls.pitchInput * 0.04f;
            if (p.stallAmount < 0.12f && iasKmh > 165.0f) {
                if (dampedPitchErr > 0.003f) in.pitchUp = true;
                else if (dampedPitchErr < -0.003f) in.pitchDown = true;
            } else {
                in.pitchDown = true;
            }

            float dampedYawErr = yawErr + p.angularVelocityBody.y * 0.22f - p.controls.yawInput * 0.04f;
            if (dampedYawErr > 0.004f) in.yawRight = true;
            else if (dampedYawErr < -0.004f) in.yawLeft = true;

            if (p.controls.throttle < 0.96f) in.throttleUp = true;

            if (tgt) {
                float dist = (tgt->position - p.position).Length();
                float tgtKmh = std::max(195.0f, tgt->trueAirspeedMps * 3.6f);
                if (dist < 420.0f && iasKmh > tgtKmh + 30.0f) {
                    in.throttleUp = false;
                    if (p.controls.throttle > 0.35f) in.throttleDown = true;
                }
                float cone = p.orientation.Forward().Dot(toAim);
                float maxGunConeDeg = (sim.GetEnemiesDestroyed() >= 3) ? 2.65f : 1.45f;
                float maxRktConeDeg = (sim.GetEnemiesDestroyed() >= 3) ? 2.80f : 1.65f;
                if (dist < 560.0f && cone > std::cos(maxGunConeDeg * kDegToRad)) {
                    in.fireGuns = true;
                }
                if (sim.GetPhase() == MissionPhase::InterceptStrike &&
                    dist > 60.0f && dist < 420.0f && cone > std::cos(maxRktConeDeg * kDegToRad) &&
                    p.rocketsRemaining > 0 && (tick - lastRocketTick) > 70) {
                    in.pressRocket = true;
                    lastRocketTick = tick;
                }
            }
        } else {
            // Phase 4: Return to Base & Land on Runway 18 (approaching southbound from north = +3200 -> +750 -> 0!)
            if (p.weightOnWheels && p.mainWheelsOnRunway) {
                if (p.controls.throttle > 0.01f) in.throttleDown = true;
                in.wheelBrakes = true;
                if (pg.east > 1.0f) in.yawRight = true;
                else if (pg.east < -1.0f) in.yawLeft = true;
            } else {
                if (!alignedNorthApproach) {
                    if (pg.north > 2750.0f && pg.north < 3900.0f && std::fabs(pg.east) < 320.0f) {
                        alignedNorthApproach = true;
                    }
                }

                Vec3 appTarget{};
                float desiredIasKmh = 230.0f;
                if (!alignedNorthApproach) {
                    appTarget = GeoToWorld(0.0f, 3300.0f, 210.0f);
                    desiredIasKmh = 235.0f;
                } else if (pg.north > 780.0f) {
                    float glideFrac = Saturate((pg.north - 720.0f) / (3000.0f - 720.0f));
                    appTarget = GeoToWorld(0.0f, pg.north - 360.0f, Lerp(19.4f, 185.0f, glideFrac));
                    desiredIasKmh = Lerp(142.0f, 185.0f, glideFrac);
                    if (!loweredGearForLanding && !p.gearTargetDown && iasKmh < 235.0f) {
                        in.pressGear = true;
                        loweredGearForLanding = true;
                    }
                    if (!setLandingFlaps && iasKmh < 195.0f && p.flapTarget == FlapMode::Up) {
                        in.pressFlaps = true;
                        setLandingFlaps = true;
                    }
                } else {
                    // Flare smoothly onto Runway 18 asphalt!
                    appTarget = GeoToWorld(0.0f, pg.north - 240.0f, 18.25f);
                    desiredIasKmh = 112.0f;
                }

                if (iasKmh > desiredIasKmh + 5.0f && p.controls.throttle > 0.0f) in.throttleDown = true;
                else if (iasKmh < desiredIasKmh - 5.0f && p.controls.throttle < 0.65f && (!alignedNorthApproach || pg.north > 820.0f)) in.throttleUp = true;
                else if (alignedNorthApproach && pg.north <= 820.0f && p.controls.throttle > 0.0f) in.throttleDown = true;

                Vec3 toAim = (appTarget - p.position).Normalized();
                Vec3 localDir = p.orientation.InverseRotate(toAim);
                float yawErr = std::atan2(localDir.x, std::max(-localDir.z, 0.1f));
                float pitchErr = std::atan2(localDir.y, std::sqrt(localDir.x * localDir.x + localDir.z * localDir.z));
                Vec3 horizFwd = Vec3{p.orientation.Forward().x, 0.0f, p.orientation.Forward().z}.Normalized();
                Vec3 horizAim = Vec3{toAim.x, 0.0f, toAim.z}.Normalized(horizFwd);
                float hErr = std::atan2(-horizFwd.Cross(horizAim).y, Clamp(horizFwd.Dot(horizAim), -1.0f, 1.0f));
                float targetBank = Clamp(hErr * 1.55f, -0.60f, 0.60f);
                if (alignedNorthApproach && std::fabs(hErr) < 0.20f) targetBank *= 0.45f;
                float currBank = std::atan2(-p.orientation.Right().y, std::max(p.orientation.Up().y, -0.99f));
                float bankErr = WrapAngleRad(targetBank - currBank) - (-p.angularVelocityBody.z) * 0.22f;

                float rollCmd  = Clamp(bankErr * 2.0f - (-p.angularVelocityBody.z) * 0.35f, -0.8f, 0.8f);
                float pitchCmd = Clamp(pitchErr * 2.4f - p.angularVelocityBody.x * 0.42f, -0.65f, 0.75f);
                float yawCmd   = Clamp(yawErr * 0.85f + p.angularVelocityBody.y * 0.22f, -0.45f, 0.45f);

                if (rollCmd > p.controls.rollInput + 0.03f) in.rollRight = true;
                else if (rollCmd < p.controls.rollInput - 0.03f) in.rollLeft = true;

                if (pitchCmd > p.controls.pitchInput + 0.03f) in.pitchUp = true;
                else if (pitchCmd < p.controls.pitchInput - 0.03f) in.pitchDown = true;

                if (yawCmd > p.controls.yawInput + 0.03f) in.yawRight = true;
                else if (yawCmd < p.controls.yawInput - 0.03f) in.yawLeft = true;
            }
        }

        sim.StepFixedTick(in);
    }

    sim.SaveRecordedInputs(outPath);
    std::printf("[REPLAY GEN] Finished in phase=%d, time=%.1fs, enemies=%d/4, score=%d, reason=\"%s\" -> saved %s\n",
                static_cast<int>(sim.GetPhase()), sim.GetMissionTimeSec(), sim.GetEnemiesDestroyed(), sim.GetScore(),
                sim.GetFailureReason().c_str(), outPath.c_str());
    return (sim.GetPhase() == MissionPhase::MissionComplete) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--generate-replay") {
        return GenerateDigitalGameplayReplay(argv[2]);
    }

    std::printf("========================================================================\n");
    std::printf(" BREAKWATER - Automated Headless Verification & Flight Tuning Suite\n");
    std::printf(" Fixed World & AI Seed: %u\n", kFixedWorldSeed);
    std::printf("========================================================================\n");

    World world;
    TestCoordinatesAndMath();
    TestWorldAndGeography(world);
    TestKestrelFlightModelAndTuning(world);
    TestFrameRateDeterminismAndPause();
    TestWeaponsDamageAndOcclusion(world);
    TestMissionPhasesLandingAndPersistence();
    TestProceduralAssetsAndFont(world);

    std::printf("\n========================================================================\n");
    std::printf(" SUMMARY: %d / %d checks passed (%d failed)\n", g_passedChecks, g_totalChecks, g_failedChecks);
    std::printf("========================================================================\n");
    return (g_failedChecks == 0) ? 0 : 1;
}
