// BREAKWATER - aircraft definitions. All tuning parameters for the three designs live in this file.
#include "sim/aircraft_spec.h"

namespace bw {

const char* componentName(Component c) {
    switch (c) {
        case CompFuselage: return "FUSELAGE";
        case CompWingL: return "LEFT WING";
        case CompWingR: return "RIGHT WING";
        case CompTail: return "TAIL";
        case CompEngine0: return "ENGINE";
        case CompEngine1: return "ENGINE 2";
        default: return "?";
    }
}

namespace {

struct WingParams {
    float innerArea, outerArea, innerX, outerX, innerY, outerY, innerZ, outerZ;
    float dihedralDeg, aspect, clAlpha, alpha0InnerDeg, alpha0OuterDeg, stallDeg, cd0;
    float outerStallExtraDeg; // the outer panels (with the ailerons) stall this much later than the wing root
    float aileronAlpha, flapCl, flapStallShift, flapCd, slipInner;
};

void addWing(AircraftSpec& s, const WingParams& w) {
    float g = w.dihedralDeg * kDegToRad;
    for (int side = -1; side <= 1; side += 2) {
        float sx = static_cast<float>(side);
        Vec3 normal{-sx * std::sin(g), std::cos(g), 0.0f};
        Component comp = side < 0 ? CompWingL : CompWingR;
        AeroSurfaceSpec inner;
        inner.pos = {sx * w.innerX, w.innerY, w.innerZ};
        inner.normal = normal;
        inner.area = w.innerArea;
        inner.aspect = w.aspect;
        inner.clAlpha = w.clAlpha;
        inner.alpha0 = w.alpha0InnerDeg * kDegToRad;
        inner.alphaStall = w.stallDeg * kDegToRad;
        inner.cd0 = w.cd0;
        inner.flapCl = w.flapCl;
        inner.flapStallShift = w.flapStallShift;
        inner.flapCd = w.flapCd;
        inner.component = comp;
        inner.slipstream = w.slipInner;
        inner.isWing = true;
        s.surfaces[static_cast<size_t>(s.surfaceCount++)] = inner;

        AeroSurfaceSpec outer = inner;
        outer.pos = {sx * w.outerX, w.outerY, w.outerZ};
        outer.area = w.outerArea;
        outer.alpha0 = w.alpha0OuterDeg * kDegToRad;
        outer.alphaStall = (w.stallDeg + w.outerStallExtraDeg) * kDegToRad;
        outer.flapCl = 0.0f;
        outer.flapStallShift = 0.0f;
        outer.flapCd = 0.0f;
        outer.control = side < 0 ? ControlKind::AileronL : ControlKind::AileronR;
        outer.controlAlpha = w.aileronAlpha;
        outer.slipstream = 0.0f;
        s.surfaces[static_cast<size_t>(s.surfaceCount++)] = outer;
    }
}

void addSurface(AircraftSpec& s, const AeroSurfaceSpec& a) { s.surfaces[static_cast<size_t>(s.surfaceCount++)] = a; }
void addHit(AircraftSpec& s, Vec3 center, Vec3 half, Component comp, ControlKind control = ControlKind::None) {
    HitVolume h;
    h.center = center; h.half = half; h.component = comp; h.control = control;
    s.hitVolumes[static_cast<size_t>(s.hitVolumeCount++)] = h;
}
void addContact(AircraftSpec& s, Vec3 pos, Component comp) {
    ContactPoint c;
    c.pos = pos; c.component = comp;
    s.contactPoints[static_cast<size_t>(s.contactPointCount++)] = c;
}

// ---------------------------------------------------------------------------------------------
// Kestrel K-1: the player's fighter. Starting values from the specification: 3,400 kg, 22 m^2, 1,250 kW.
// ---------------------------------------------------------------------------------------------
AircraftSpec makeKestrel() {
    AircraftSpec s;
    s.type = AircraftType::Kestrel;
    s.name = "KESTREL K-1";
    s.mass = 3400.0f;
    s.inertia = {9500.0f, 13800.0f, 5200.0f};
    s.wingArea = 22.0f;
    s.wingSpan = 11.4f;
    s.length = 9.2f;
    s.boundingRadius = 7.2f;

    WingParams w{};
    w.innerArea = 6.05f; w.outerArea = 4.95f;
    w.innerX = 1.55f; w.outerX = 4.0f;
    w.innerY = -0.38f; w.outerY = -0.14f;
    w.innerZ = -0.26f; w.outerZ = -0.12f;
    w.dihedralDeg = 5.5f;
    w.aspect = 5.9f;
    w.clAlpha = 4.5f;
    w.alpha0InnerDeg = 3.4f; w.alpha0OuterDeg = 2.4f;
    w.stallDeg = 21.0f;
    w.outerStallExtraDeg = 2.5f;
    w.cd0 = 0.0075f;
    w.aileronAlpha = 0.088f;
    w.flapCl = 1.5f;
    w.flapStallShift = -0.05f;
    w.flapCd = 0.062f;
    w.slipInner = 0.45f;
    addWing(s, w);

    for (int side = -1; side <= 1; side += 2) {
        AeroSurfaceSpec t;
        t.pos = {static_cast<float>(side) * 0.95f, 0.30f, 5.15f};
        t.normal = {0.0f, 1.0f, 0.0f};
        t.area = 1.8f; t.aspect = 4.2f; t.clAlpha = 3.6f;
        t.alpha0 = -1.0f * kDegToRad;
        t.alphaStall = 17.0f * kDegToRad;
        t.cd0 = 0.008f;
        t.control = ControlKind::Elevator;
        t.controlAlpha = 0.22f;
        t.component = CompTail;
        t.slipstream = 0.6f;
        t.downwash = 1.0f;
        addSurface(s, t);
    }
    {
        AeroSurfaceSpec fin;
        fin.pos = {0.0f, 0.95f, 5.3f};
        fin.normal = {1.0f, 0.0f, 0.0f};
        fin.area = 1.9f; fin.aspect = 3.0f; fin.clAlpha = 2.9f;
        fin.alphaStall = 19.0f * kDegToRad;
        fin.cd0 = 0.008f;
        fin.control = ControlKind::Rudder;
        fin.controlAlpha = 0.20f;
        fin.component = CompTail;
        fin.slipstream = 0.6f;
        addSurface(s, fin);
        AeroSurfaceSpec side;
        side.pos = {0.0f, 0.0f, 0.9f};
        side.normal = {1.0f, 0.0f, 0.0f};
        side.area = 4.5f; side.aspect = 1.0f; side.clAlpha = 0.35f;
        side.alphaStall = 30.0f * kDegToRad;
        side.cd0 = 0.0f;
        side.component = CompFuselage;
        addSurface(s, side);
    }
    s.bodyDragArea = 0.236f;
    s.gearDragArea = 0.42f;
    s.downwashFactor = 0.33f;
    s.elevatorQRef = 6000.0f;
    s.aileronQRef = 7000.0f;
    s.rudderQRef = 5000.0f;

    s.wheels[0].pos = {-1.55f, -2.00f, -0.75f};
    s.wheels[1].pos = {1.55f, -2.00f, -0.75f};
    for (int i = 0; i < 2; ++i) {
        WheelSpec& wh = s.wheels[static_cast<size_t>(i)];
        wh.radius = 0.36f; wh.travel = 0.30f; wh.springK = 113000.0f; wh.damper = 15500.0f; wh.braked = true;
    }
    s.wheels[2].pos = {0.0f, -0.80f, 5.6f};
    s.wheels[2].radius = 0.14f; s.wheels[2].travel = 0.12f; s.wheels[2].springK = 78000.0f; s.wheels[2].damper = 6000.0f;
    s.wheels[2].steerable = true;

    s.engineCount = 1;
    s.engines[0].pos = {0.0f, 0.0f, -2.6f};
    s.engines[0].maxPower = 1.25e6f;
    s.engines[0].staticThrust = 10900.0f;
    s.engines[0].thrustLapse = 0.0004f;
    s.engines[0].propEfficiency = 0.80f;
    s.engines[0].propDiameter = 3.2f;
    s.engines[0].component = CompEngine0;

    s.gunCount = 4;
    s.guns = {Vec3{-2.55f, -0.30f, -0.90f}, Vec3{-2.15f, -0.32f, -0.95f}, Vec3{2.15f, -0.32f, -0.95f}, Vec3{2.55f, -0.30f, -0.90f}};
    s.ammoPerGun = 400;
    s.rocketCount = 8;
    // Firing order: alternate wings, outer rails first.
    const float railX[4] = {4.35f, 3.90f, 3.45f, 3.00f};
    for (int i = 0; i < 4; ++i) {
        float y = -0.72f + 0.096f * railX[i];
        s.rocketRails[static_cast<size_t>(i * 2)] = {-railX[i], y, -0.20f};
        s.rocketRails[static_cast<size_t>(i * 2 + 1)] = {railX[i], y, -0.20f};
    }

    addHit(s, {0.0f, 0.05f, 2.0f}, {0.52f, 0.66f, 3.9f}, CompFuselage);
    addHit(s, {0.0f, 0.78f, 0.25f}, {0.36f, 0.30f, 0.95f}, CompFuselage);
    addHit(s, {0.0f, 0.0f, -2.3f}, {0.56f, 0.60f, 0.56f}, CompEngine0);
    addHit(s, {-1.8f, -0.32f, 0.32f}, {1.3f, 0.17f, 1.27f}, CompWingL);
    addHit(s, {-4.4f, -0.10f, 0.25f}, {1.3f, 0.14f, 0.85f}, CompWingL);
    addHit(s, {1.8f, -0.32f, 0.32f}, {1.3f, 0.17f, 1.27f}, CompWingR);
    addHit(s, {4.4f, -0.10f, 0.25f}, {1.3f, 0.14f, 0.85f}, CompWingR);
    addHit(s, {0.0f, 0.30f, 5.30f}, {1.9f, 0.10f, 0.55f}, CompTail);
    addHit(s, {0.0f, 1.05f, 5.40f}, {0.10f, 0.85f, 0.70f}, CompTail);
    addHit(s, {0.0f, 0.30f, 5.95f}, {1.8f, 0.08f, 0.20f}, CompTail, ControlKind::Elevator);
    addHit(s, {0.0f, 1.00f, 6.20f}, {0.08f, 0.80f, 0.20f}, CompTail, ControlKind::Rudder);

    addContact(s, {0.0f, -0.75f, -2.4f}, CompEngine0);
    addContact(s, {0.0f, -0.80f, 0.3f}, CompFuselage);
    addContact(s, {0.0f, -0.25f, 6.0f}, CompTail);
    addContact(s, {-5.65f, -0.02f, 0.2f}, CompWingL);
    addContact(s, {5.65f, -0.02f, 0.2f}, CompWingR);
    addContact(s, {0.0f, 1.9f, 5.7f}, CompTail);
    addContact(s, {0.0f, 1.05f, 0.3f}, CompFuselage);

    s.integrity = {100.0f, 55.0f, 55.0f, 45.0f, 50.0f, 0.0f};
    s.exhaust = {Vec3{-0.52f, 0.05f, -1.55f}, Vec3{0.52f, 0.05f, -1.55f}};
    s.pilotEye = {0.0f, 0.78f, 0.25f};
    s.cowlCamera = {0.0f, 0.74f, -1.25f};
    return s;
}

// ---------------------------------------------------------------------------------------------
// Viper V-3: enemy fighter. Slightly better roll response and slightly lower top speed.
// ---------------------------------------------------------------------------------------------
AircraftSpec makeViper() {
    AircraftSpec s = makeKestrel();
    s.type = AircraftType::Viper;
    s.name = "VIPER V-3";
    s.mass = 3050.0f;
    s.inertia = {8400.0f, 12000.0f, 4200.0f};
    s.wingArea = 19.6f;
    s.wingSpan = 10.6f;
    s.length = 8.8f;
    s.boundingRadius = 6.9f;
    s.surfaceCount = 0;

    WingParams w{};
    w.innerArea = 5.4f; w.outerArea = 4.4f;
    w.innerX = 1.45f; w.outerX = 3.75f;
    w.innerY = -0.36f; w.outerY = -0.15f;
    w.innerZ = -0.24f; w.outerZ = -0.10f;
    w.dihedralDeg = 5.0f;
    w.aspect = 5.7f;
    w.clAlpha = 4.45f;
    w.alpha0InnerDeg = 3.2f; w.alpha0OuterDeg = 2.3f;
    w.stallDeg = 20.8f;
    w.outerStallExtraDeg = 2.5f;
    w.cd0 = 0.0078f;
    w.aileronAlpha = 0.104f;
    w.flapCl = 1.5f;
    w.flapStallShift = -0.05f;
    w.flapCd = 0.060f;
    w.slipInner = 0.45f;
    addWing(s, w);
    for (int side = -1; side <= 1; side += 2) {
        AeroSurfaceSpec t;
        t.pos = {static_cast<float>(side) * 0.9f, 0.28f, 4.9f};
        t.normal = {0.0f, 1.0f, 0.0f};
        t.area = 1.65f; t.aspect = 4.0f; t.clAlpha = 3.6f;
        t.alpha0 = -1.0f * kDegToRad;
        t.alphaStall = 17.0f * kDegToRad;
        t.cd0 = 0.008f;
        t.control = ControlKind::Elevator;
        t.controlAlpha = 0.22f;
        t.component = CompTail;
        t.slipstream = 0.6f;
        t.downwash = 1.0f;
        addSurface(s, t);
    }
    {
        AeroSurfaceSpec fin;
        fin.pos = {0.0f, 1.05f, 5.05f};
        fin.normal = {1.0f, 0.0f, 0.0f};
        fin.area = 1.95f; fin.aspect = 3.0f; fin.clAlpha = 2.9f;
        fin.alphaStall = 19.0f * kDegToRad;
        fin.cd0 = 0.008f;
        fin.control = ControlKind::Rudder;
        fin.controlAlpha = 0.20f;
        fin.component = CompTail;
        fin.slipstream = 0.6f;
        addSurface(s, fin);
        AeroSurfaceSpec side;
        side.pos = {0.0f, 0.0f, 0.85f};
        side.normal = {1.0f, 0.0f, 0.0f};
        side.area = 4.2f; side.aspect = 1.0f; side.clAlpha = 0.35f;
        side.alphaStall = 30.0f * kDegToRad;
        side.cd0 = 0.0f;
        side.component = CompFuselage;
        addSurface(s, side);
    }
    s.bodyDragArea = 0.262f;
    s.aileronQRef = 7600.0f;

    s.wheels[0].pos = {-1.45f, -1.92f, -0.72f};
    s.wheels[1].pos = {1.45f, -1.92f, -0.72f};
    s.wheels[2].pos = {0.0f, -0.78f, 5.3f};
    for (int i = 0; i < 2; ++i) s.wheels[static_cast<size_t>(i)].springK = 101000.0f;

    s.engines[0].pos = {0.0f, 0.0f, -2.5f};
    s.engines[0].maxPower = 1.12e6f;
    s.engines[0].staticThrust = 11800.0f;
    s.engines[0].propEfficiency = 0.79f;
    s.engines[0].propDiameter = 3.05f;

    s.gunCount = 2;
    s.guns = {Vec3{-1.95f, -0.30f, -0.90f}, Vec3{1.95f, -0.30f, -0.90f}, Vec3{}, Vec3{}};
    s.ammoPerGun = 350;
    s.rocketCount = 0;

    s.hitVolumeCount = 0;
    addHit(s, {0.0f, 0.05f, 1.9f}, {0.50f, 0.64f, 3.7f}, CompFuselage);
    addHit(s, {0.0f, 0.76f, 0.25f}, {0.34f, 0.30f, 0.9f}, CompFuselage);
    addHit(s, {0.0f, 0.0f, -2.2f}, {0.54f, 0.58f, 0.55f}, CompEngine0);
    addHit(s, {-1.7f, -0.30f, 0.30f}, {1.2f, 0.17f, 1.2f}, CompWingL);
    addHit(s, {-4.1f, -0.10f, 0.28f}, {1.2f, 0.14f, 0.85f}, CompWingL);
    addHit(s, {1.7f, -0.30f, 0.30f}, {1.2f, 0.17f, 1.2f}, CompWingR);
    addHit(s, {4.1f, -0.10f, 0.28f}, {1.2f, 0.14f, 0.85f}, CompWingR);
    addHit(s, {0.0f, 0.28f, 5.05f}, {1.8f, 0.10f, 0.55f}, CompTail);
    addHit(s, {0.0f, 1.15f, 5.15f}, {0.10f, 0.95f, 0.70f}, CompTail);
    addHit(s, {0.0f, 0.28f, 5.70f}, {1.7f, 0.08f, 0.20f}, CompTail, ControlKind::Elevator);
    addHit(s, {0.0f, 1.10f, 5.95f}, {0.08f, 0.90f, 0.20f}, CompTail, ControlKind::Rudder);

    s.contactPointCount = 0;
    addContact(s, {0.0f, -0.72f, -2.3f}, CompEngine0);
    addContact(s, {0.0f, -0.78f, 0.3f}, CompFuselage);
    addContact(s, {0.0f, -0.25f, 5.8f}, CompTail);
    addContact(s, {-5.25f, -0.02f, 0.2f}, CompWingL);
    addContact(s, {5.25f, -0.02f, 0.2f}, CompWingR);
    addContact(s, {0.0f, 2.1f, 5.4f}, CompTail);
    addContact(s, {0.0f, 1.0f, 0.3f}, CompFuselage);

    s.integrity = {100.0f, 55.0f, 55.0f, 45.0f, 50.0f, 0.0f};
    s.exhaust = {Vec3{-0.50f, 0.05f, -1.5f}, Vec3{0.50f, 0.05f, -1.5f}};
    return s;
}

// ---------------------------------------------------------------------------------------------
// Manta M-2: twin-engine strike aircraft. Heavier, slower to turn, about 360 km/h in level flight.
// ---------------------------------------------------------------------------------------------
AircraftSpec makeManta() {
    AircraftSpec s;
    s.type = AircraftType::Manta;
    s.name = "MANTA M-2";
    s.mass = 7600.0f;
    s.inertia = {52000.0f, 80000.0f, 36000.0f};
    s.wingArea = 50.0f;
    s.wingSpan = 18.6f;
    s.length = 13.8f;
    s.boundingRadius = 11.5f;

    WingParams w{};
    w.innerArea = 14.0f; w.outerArea = 11.0f;
    w.innerX = 2.6f; w.outerX = 6.6f;
    w.innerY = 0.10f; w.outerY = 0.42f;
    w.innerZ = -0.30f; w.outerZ = -0.15f;
    w.dihedralDeg = 4.5f;
    w.aspect = 6.9f;
    w.clAlpha = 4.7f;
    w.alpha0InnerDeg = 3.6f; w.alpha0OuterDeg = 2.6f;
    w.stallDeg = 20.5f;
    w.outerStallExtraDeg = 2.5f;
    w.cd0 = 0.009f;
    w.aileronAlpha = 0.070f;
    w.flapCl = 1.5f;
    w.flapStallShift = -0.05f;
    w.flapCd = 0.060f;
    w.slipInner = 0.7f;
    addWing(s, w);
    for (int side = -1; side <= 1; side += 2) {
        AeroSurfaceSpec t;
        t.pos = {static_cast<float>(side) * 1.9f, 0.55f, 7.6f};
        t.normal = {0.0f, 1.0f, 0.0f};
        t.area = 4.2f; t.aspect = 4.4f; t.clAlpha = 3.7f;
        t.alpha0 = -1.2f * kDegToRad;
        t.alphaStall = 17.0f * kDegToRad;
        t.cd0 = 0.009f;
        t.control = ControlKind::Elevator;
        t.controlAlpha = 0.20f;
        t.component = CompTail;
        t.slipstream = 0.35f;
        t.downwash = 1.0f;
        addSurface(s, t);
    }
    for (int side = -1; side <= 1; side += 2) {
        AeroSurfaceSpec fin;
        fin.pos = {static_cast<float>(side) * 2.4f, 1.05f, 7.9f};
        fin.normal = {1.0f, 0.0f, 0.0f};
        fin.area = 2.2f; fin.aspect = 3.0f; fin.clAlpha = 2.9f;
        fin.alphaStall = 19.0f * kDegToRad;
        fin.cd0 = 0.009f;
        fin.control = ControlKind::Rudder;
        fin.controlAlpha = 0.20f;
        fin.component = CompTail;
        fin.slipstream = 0.5f;
        addSurface(s, fin);
    }
    {
        AeroSurfaceSpec side;
        side.pos = {0.0f, 0.0f, 1.2f};
        side.normal = {1.0f, 0.0f, 0.0f};
        side.area = 12.0f; side.aspect = 1.0f; side.clAlpha = 0.35f;
        side.alphaStall = 30.0f * kDegToRad;
        side.cd0 = 0.0f;
        side.component = CompFuselage;
        addSurface(s, side);
    }
    s.bodyDragArea = 1.42f;
    s.gearDragArea = 0.9f;
    s.downwashFactor = 0.33f;
    s.elevatorQRef = 3800.0f;
    s.aileronQRef = 4200.0f;
    s.rudderQRef = 3600.0f;
    s.torqueFactor = 0.0f; // the two propellers cancel each other

    s.wheels[0].pos = {-2.9f, -2.45f, -0.6f};
    s.wheels[1].pos = {2.9f, -2.45f, -0.6f};
    for (int i = 0; i < 2; ++i) {
        WheelSpec& wh = s.wheels[static_cast<size_t>(i)];
        wh.radius = 0.5f; wh.travel = 0.35f; wh.springK = 250000.0f; wh.damper = 36000.0f; wh.braked = true;
    }
    s.wheels[2].pos = {0.0f, -1.0f, 7.6f};
    s.wheels[2].radius = 0.2f; s.wheels[2].travel = 0.15f; s.wheels[2].springK = 150000.0f; s.wheels[2].damper = 12000.0f;
    s.wheels[2].steerable = true;

    s.engineCount = 2;
    for (int i = 0; i < 2; ++i) {
        EngineSpec& e = s.engines[static_cast<size_t>(i)];
        e.pos = {i == 0 ? -2.9f : 2.9f, 0.05f, -2.9f};
        e.maxPower = 8.5e5f;
        e.staticThrust = 9600.0f;
        e.propEfficiency = 0.78f;
        e.propDiameter = 3.0f;
        e.rotationSign = i == 0 ? 1.0f : -1.0f;
        e.component = i == 0 ? CompEngine0 : CompEngine1;
    }
    s.gunCount = 0;
    s.ammoPerGun = 0;
    s.rocketCount = 0;

    addHit(s, {0.0f, 0.05f, 1.8f}, {0.80f, 0.86f, 6.5f}, CompFuselage);
    addHit(s, {0.0f, 0.95f, -1.6f}, {0.50f, 0.32f, 1.3f}, CompFuselage);
    addHit(s, {-2.9f, 0.02f, -1.6f}, {0.62f, 0.62f, 1.25f}, CompEngine0);
    addHit(s, {2.9f, 0.02f, -1.6f}, {0.62f, 0.62f, 1.25f}, CompEngine1);
    addHit(s, {-2.6f, 0.12f, 0.55f}, {1.75f, 0.22f, 1.75f}, CompWingL);
    addHit(s, {-6.8f, 0.42f, 0.45f}, {2.5f, 0.17f, 1.2f}, CompWingL);
    addHit(s, {2.6f, 0.12f, 0.55f}, {1.75f, 0.22f, 1.75f}, CompWingR);
    addHit(s, {6.8f, 0.42f, 0.45f}, {2.5f, 0.17f, 1.2f}, CompWingR);
    addHit(s, {0.0f, 0.55f, 7.8f}, {2.9f, 0.12f, 0.70f}, CompTail);
    addHit(s, {-2.4f, 1.10f, 7.95f}, {0.10f, 0.95f, 0.80f}, CompTail);
    addHit(s, {2.4f, 1.10f, 7.95f}, {0.10f, 0.95f, 0.80f}, CompTail);
    addHit(s, {0.0f, 0.55f, 8.6f}, {2.6f, 0.08f, 0.22f}, CompTail, ControlKind::Elevator);

    addContact(s, {0.0f, -0.75f, -4.4f}, CompFuselage);
    addContact(s, {0.0f, -0.92f, 0.5f}, CompFuselage);
    addContact(s, {0.0f, -0.2f, 8.6f}, CompTail);
    addContact(s, {-9.25f, 0.65f, 0.3f}, CompWingL);
    addContact(s, {9.25f, 0.65f, 0.3f}, CompWingR);
    addContact(s, {-2.9f, -0.75f, -2.6f}, CompEngine0);
    addContact(s, {2.9f, -0.75f, -2.6f}, CompEngine1);
    addContact(s, {0.0f, 1.35f, -1.2f}, CompFuselage);

    s.integrity = {170.0f, 85.0f, 85.0f, 65.0f, 65.0f, 65.0f};
    s.exhaust = {Vec3{-2.9f, 0.45f, -0.9f}, Vec3{2.9f, 0.45f, -0.9f}};
    s.pilotEye = {0.0f, 1.0f, -1.6f};
    s.cowlCamera = {0.0f, 1.3f, -3.0f};
    return s;
}

} // namespace

const AircraftSpec& aircraftSpec(AircraftType type) {
    static const AircraftSpec kestrel = makeKestrel();
    static const AircraftSpec viper = makeViper();
    static const AircraftSpec manta = makeManta();
    switch (type) {
        case AircraftType::Viper: return viper;
        case AircraftType::Manta: return manta;
        default: return kestrel;
    }
}

} // namespace bw
