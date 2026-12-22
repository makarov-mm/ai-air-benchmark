#include "sim/aircraft_spec.h"

#include "world/geography.h"

namespace bw {
namespace {

using Kind = LiftPanel::Kind;

HitVolume Box(Part part, Vec3d center, Vec3d half, Surface surface = Surface::None, Quatd orientation = {}) {
    return {part, surface, center, half, orientation};
}

/// Splits a tapered wing into spanwise boxes that follow taper, sweep and dihedral.
void AddWingVolumes(AircraftSpec& spec, double rootX, double tipX, double rootChord, double tipChord, double rootLead,
                    double tipLead, double rootY, double tipY, double thickness, double aileronFrom) {
    constexpr int kSlices = 3;
    for (const double side : {-1.0, 1.0}) {
        const Part part = side < 0 ? Part::WingLeft : Part::WingRight;
        const double tilt = std::atan2(tipY - rootY, tipX - rootX) * side;
        const Quatd orientation = Quatd::AxisAngle({0, 0, 1}, tilt);
        for (int i = 0; i < kSlices; ++i) {
            const double t = (i + 0.5) / kSlices, x = Lerp(rootX, tipX, t);
            const double chord = Lerp(rootChord, tipChord, t), lead = Lerp(rootLead, tipLead, t), y = Lerp(rootY, tipY, t);
            const double halfSpan = (tipX - rootX) / kSlices * 0.5;
            const double thick = std::max(chord * thickness * 0.5, 0.06);
            spec.volumes.push_back(Box(part, {side * x, y, lead + chord * 0.39}, {halfSpan, thick, chord * 0.39}, Surface::None, orientation));
            const bool aileron = x > aileronFrom;
            const Surface surface = side < 0 ? (aileron ? Surface::AileronLeft : Surface::FlapLeft)
                                             : (aileron ? Surface::AileronRight : Surface::FlapRight);
            spec.volumes.push_back(Box(part, {side * x, y, lead + chord * 0.89}, {halfSpan, thick * 0.45, chord * 0.11}, surface, orientation));
        }
    }
}

void AddWingPanels(AircraftSpec& spec, double innerX, double outerX, double innerArea, double outerArea, double z, double y,
                   double dihedral, double incidence, double washout) {
    for (const double side : {-1.0, 1.0}) {
        const Part part = side < 0 ? Part::WingLeft : Part::WingRight;
        const Vec3d axis{std::cos(dihedral), side * std::sin(dihedral), 0.0};
        spec.panels.push_back({Kind::WingInner, part, {side * innerX, y, z}, axis, innerArea, incidence});
        spec.panels.push_back({Kind::WingOuter, part, {side * outerX, y + outerX * std::tan(dihedral), z}, axis, outerArea, incidence - washout});
    }
}

AircraftSpec MakeKestrel() {
    AircraftSpec s;
    s.type = AircraftType::Kestrel;
    s.name = "KESTREL K-1";
    s.displayName = "KESTREL";
    s.length = 9.2;
    s.span = 11.4;
    s.mass = 3400.0;
    s.inertia = {10800.0, 17200.0, 7500.0};
    s.wingArea = 22.0;
    s.meanChord = 2.02;

    s.wing = {4.75, 0.17, Radians(20.4), Radians(5.0), 0.066};
    s.horizontal = {3.7, 0.0, Radians(17.0), Radians(4.0), 0.09};
    s.vertical = {2.9, 0.0, Radians(20.0), Radians(5.0), 0.12};
    AddWingPanels(s, 1.72, 4.05, 6.05, 4.95, -0.20, -0.42, Radians(5.5), Radians(1.0), Radians(1.4));
    s.panels.push_back({Kind::Horizontal, Part::Tail, {-0.95, 0.42, 5.30}, {1, 0, 0}, 2.35, Radians(1.2)});
    s.panels.push_back({Kind::Horizontal, Part::Tail, {0.95, 0.42, 5.30}, {1, 0, 0}, 2.35, Radians(1.2)});
    s.panels.push_back({Kind::Vertical, Part::Tail, {0, 1.05, 5.55}, {0, 1, 0}, 2.25, 0.0});
    s.parasiteDrag = 0.0180;
    s.gearDrag = 0.021;
    s.takeoffFlapDrag = 0.014;
    s.landingFlapDrag = 0.072;
    s.takeoffFlapLift = 0.62;
    s.landingFlapLift = 1.86;
    s.flapStallShift = 0.10;
    s.fuselageSideForce = 0.55;
    s.fuselageYaw = 0.052;
    s.downwash = 0.40;
    s.aileronPower = Radians(5.25);
    s.elevatorPower = Radians(6.6);
    s.rudderPower = Radians(9.0);
    s.rollLimitSpeed = KmhToMs(395);
    s.pitchLimitSpeed = KmhToMs(352);
    s.torqueFactor = 0.30;

    s.engines = 1;
    s.propeller = {Vec3d{0, 0.05, -2.62}, Vec3d{}};
    s.maxPower = 1250e3;
    s.propEfficiency = 0.835;
    s.propReferenceSpeed = 92.0;
    s.propDiameter = 3.15;
    s.maxRpm = 2700.0;
    s.idleRpm = 720.0;

    // The axle position with the strut extended leaves the propeller clear in the level attitude.
    s.wheels[0] = {{-1.78, -1.62, -0.82}, 0.36, 0.27, 152e3, 13.5e3, 0.95, true, false};
    s.wheels[1] = {{1.78, -1.62, -0.82}, 0.36, 0.27, 152e3, 13.5e3, 0.95, true, false};
    s.wheels[2] = {{0, -0.42, 5.42}, 0.17, 0.16, 62e3, 5.4e3, 0.85, false, true};

    s.integrity = {100, 55, 55, 45, 50, 0};
    s.volumes = {
        Box(Part::EngineLeft, {0, 0.05, -1.75}, {0.50, 0.52, 0.80}),
        Box(Part::Fuselage, {0, 0.08, 0.05}, {0.46, 0.60, 1.00}),
        Box(Part::Fuselage, {0, 0.80, 0.45}, {0.30, 0.26, 0.85}),
        Box(Part::Fuselage, {0, 0.14, 2.05}, {0.38, 0.52, 1.00}),
        Box(Part::Fuselage, {0, 0.24, 3.75}, {0.25, 0.36, 0.70}),
        Box(Part::Tail, {0, 0.30, 5.05}, {0.16, 0.26, 0.95}),
        Box(Part::Tail, {-1.05, 0.42, 5.10}, {0.92, 0.07, 0.40}),
        Box(Part::Tail, {1.05, 0.42, 5.10}, {0.92, 0.07, 0.40}),
        Box(Part::Tail, {0, 0.42, 5.72}, {1.90, 0.05, 0.22}, Surface::Elevator),
        Box(Part::Tail, {0, 1.12, 5.18}, {0.07, 0.66, 0.42}),
        Box(Part::Tail, {0, 1.05, 5.85}, {0.05, 0.78, 0.26}, Surface::Rudder),
    };
    AddWingVolumes(s, 0.55, 5.55, 2.52, 1.35, -1.02, -0.62, -0.42, 0.06, 0.14, 3.2);
    s.contacts = {{{0, 0.05, -2.80}, Part::EngineLeft}, {{0, -0.70, -1.70}, Part::EngineLeft}, {{0, -0.74, 0.20}, Part::Fuselage},
                  {{0, -0.52, 2.40}, Part::Fuselage},   {{0, 1.08, 0.40}, Part::Fuselage},      {{0, 0.00, 5.60}, Part::Tail},
                  {{0, 1.85, 5.70}, Part::Tail},        {{-5.65, 0.10, -0.05}, Part::WingLeft}, {{5.65, 0.10, -0.05}, Part::WingRight},
                  {{-2.60, -0.42, 0.20}, Part::WingLeft}, {{2.60, -0.42, 0.20}, Part::WingRight}};
    s.boundingRadius = 6.8;

    s.guns = {{-2.62, -0.20, -1.12}, {2.62, -0.20, -1.12}, {-2.92, -0.17, -1.09}, {2.92, -0.17, -1.09}};
    s.roundsPerGun = 400;
    s.rocketRails = {{-4.55, -0.34, -0.45}, {4.55, -0.34, -0.45}, {-4.17, -0.37, -0.47}, {4.17, -0.37, -0.47},
                     {-3.79, -0.40, -0.49}, {3.79, -0.40, -0.49}, {-3.41, -0.43, -0.51}, {3.41, -0.43, -0.51}};
    s.cameraHeight = 1.05;
    return s;
}

AircraftSpec MakeViper() {
    AircraftSpec s = MakeKestrel();
    s.type = AircraftType::Viper;
    s.name = "VIPER V-3";
    s.displayName = "VIPER";
    s.length = 8.8;
    s.span = 10.6;
    s.mass = 3150.0;
    s.inertia = {9600.0, 15400.0, 6200.0};
    s.wingArea = 20.4;
    s.meanChord = 1.98;
    s.wing.induced = 0.074;
    s.panels.clear();
    AddWingPanels(s, 1.65, 3.85, 5.70, 4.50, -0.19, -0.36, Radians(5.0), Radians(1.0), Radians(1.2));
    s.panels.push_back({Kind::Horizontal, Part::Tail, {-0.90, 0.36, 5.05}, {1, 0, 0}, 2.25, Radians(1.2)});
    s.panels.push_back({Kind::Horizontal, Part::Tail, {0.90, 0.36, 5.05}, {1, 0, 0}, 2.25, Radians(1.2)});
    s.panels.push_back({Kind::Vertical, Part::Tail, {0, 1.15, 5.25}, {0, 1, 0}, 2.30, 0.0});
    s.parasiteDrag = 0.0202;
    s.aileronPower = Radians(5.55);
    s.rollLimitSpeed = KmhToMs(405);
    s.maxPower = 1150e3;
    s.propeller = {Vec3d{0, 0.02, -2.50}, Vec3d{}};
    s.propDiameter = 3.05;
    s.integrity = {100, 55, 55, 45, 50, 0};
    s.volumes = {
        Box(Part::EngineLeft, {0, 0.02, -1.66}, {0.47, 0.50, 0.76}),
        Box(Part::Fuselage, {0, 0.05, 0.00}, {0.43, 0.58, 0.92}),
        Box(Part::Fuselage, {0, 0.74, 0.50}, {0.29, 0.25, 0.80}),
        Box(Part::Fuselage, {0, 0.10, 1.90}, {0.35, 0.50, 0.98}),
        Box(Part::Fuselage, {0, 0.18, 3.55}, {0.23, 0.35, 0.70}),
        Box(Part::Tail, {0, 0.24, 4.85}, {0.15, 0.25, 0.92}),
        Box(Part::Tail, {-1.00, 0.36, 4.88}, {0.88, 0.07, 0.40}),
        Box(Part::Tail, {1.00, 0.36, 4.88}, {0.88, 0.07, 0.40}),
        Box(Part::Tail, {0, 0.36, 5.46}, {1.80, 0.05, 0.21}, Surface::Elevator),
        Box(Part::Tail, {0, 1.20, 4.95}, {0.07, 0.80, 0.40}),
        Box(Part::Tail, {0, 1.15, 5.58}, {0.05, 0.90, 0.25}, Surface::Rudder),
    };
    AddWingVolumes(s, 0.52, 5.25, 2.42, 1.42, -0.98, -0.58, -0.36, 0.05, 0.14, 3.0);
    s.contacts = {{{0, 0.02, -2.68}, Part::EngineLeft}, {{0, -0.66, -1.60}, Part::EngineLeft}, {{0, -0.70, 0.15}, Part::Fuselage},
                  {{0, -0.48, 2.20}, Part::Fuselage},   {{0, 1.00, 0.45}, Part::Fuselage},     {{0, 0.00, 5.30}, Part::Tail},
                  {{0, 2.02, 5.45}, Part::Tail},        {{-5.28, 0.08, -0.05}, Part::WingLeft}, {{5.28, 0.08, -0.05}, Part::WingRight},
                  {{-2.50, -0.36, 0.20}, Part::WingLeft}, {{2.50, -0.36, 0.20}, Part::WingRight}};
    s.boundingRadius = 6.4;
    s.guns = {{-2.30, -0.16, -1.05}, {2.30, -0.16, -1.05}};
    s.roundsPerGun = 350;
    s.rocketRails.clear();
    return s;
}

AircraftSpec MakeManta() {
    AircraftSpec s = MakeKestrel();
    s.type = AircraftType::Manta;
    s.name = "MANTA M-2";
    s.displayName = "MANTA";
    s.length = 13.8;
    s.span = 18.6;
    s.mass = 8600.0;
    s.inertia = {62000.0, 118000.0, 66000.0};
    s.wingArea = 46.0;
    s.meanChord = 2.62;
    s.wing = {4.7, 0.20, Radians(19.6), Radians(5.0), 0.058};
    s.panels.clear();
    AddWingPanels(s, 2.75, 6.60, 13.0, 10.0, -0.30, -0.10, Radians(4.0), Radians(1.2), Radians(1.6));
    s.panels.push_back({Kind::Horizontal, Part::Tail, {-1.55, 0.72, 7.90}, {1, 0, 0}, 5.0, Radians(1.2)});
    s.panels.push_back({Kind::Horizontal, Part::Tail, {1.55, 0.72, 7.90}, {1, 0, 0}, 5.0, Radians(1.2)});
    s.panels.push_back({Kind::Vertical, Part::Tail, {-3.05, 1.15, 8.10}, {0, 1, 0}, 3.0, 0.0});
    s.panels.push_back({Kind::Vertical, Part::Tail, {3.05, 1.15, 8.10}, {0, 1, 0}, 3.0, 0.0});
    s.parasiteDrag = 0.0318;
    s.fuselageSideForce = 0.45;
    s.fuselageYaw = 0.050;
    s.aileronPower = Radians(4.6);
    s.elevatorPower = Radians(5.0);
    s.rudderPower = Radians(11.0);
    s.rollLimitSpeed = KmhToMs(330);
    s.pitchLimitSpeed = KmhToMs(255);
    s.torqueFactor = 0.0;  // The propellers turn in opposite directions.
    s.engines = 2;
    s.propeller = {Vec3d{-2.95, 0.02, -3.05}, Vec3d{2.95, 0.02, -3.05}};
    s.maxPower = 760e3;
    s.propEfficiency = 0.80;
    s.propReferenceSpeed = 84.0;
    s.propDiameter = 3.20;
    s.maxRpm = 2500.0;
    s.wheels[0] = {{-2.95, -2.05, -1.25}, 0.46, 0.30, 330e3, 30e3, 0.9, true, false};
    s.wheels[1] = {{2.95, -2.05, -1.25}, 0.46, 0.30, 330e3, 30e3, 0.9, true, false};
    s.wheels[2] = {{0, -0.45, 7.40}, 0.24, 0.18, 120e3, 11e3, 0.85, false, true};
    s.integrity = {170, 85, 85, 65, 65, 65};
    s.volumes = {
        Box(Part::Fuselage, {0, 0.12, -3.60}, {0.56, 0.64, 0.95}),
        Box(Part::Fuselage, {0, 0.16, -1.40}, {0.70, 0.86, 1.30}),
        Box(Part::Fuselage, {0, 0.18, 1.30}, {0.66, 0.80, 1.45}),
        Box(Part::Fuselage, {0, 0.30, 4.10}, {0.48, 0.60, 1.40}),
        Box(Part::Tail, {0, 0.46, 6.80}, {0.28, 0.40, 1.35}),
        Box(Part::Tail, {0, 0.72, 7.70}, {3.05, 0.09, 0.55}),
        Box(Part::Tail, {0, 0.72, 8.52}, {2.95, 0.06, 0.27}, Surface::Elevator),
        Box(Part::Tail, {-3.05, 1.12, 7.85}, {0.09, 0.95, 0.60}),
        Box(Part::Tail, {3.05, 1.12, 7.85}, {0.09, 0.95, 0.60}),
        Box(Part::Tail, {-3.05, 1.12, 8.75}, {0.06, 0.90, 0.30}, Surface::Rudder),
        Box(Part::Tail, {3.05, 1.12, 8.75}, {0.06, 0.90, 0.30}, Surface::Rudder),
        Box(Part::EngineLeft, {-2.95, 0.00, -1.65}, {0.56, 0.60, 1.30}),
        Box(Part::EngineRight, {2.95, 0.00, -1.65}, {0.56, 0.60, 1.30}),
    };
    AddWingVolumes(s, 0.70, 9.15, 3.25, 1.65, -1.35, -0.75, -0.12, 0.42, 0.15, 5.2);
    s.contacts = {{{0, 0.10, -4.60}, Part::Fuselage},      {{0, -0.80, -1.60}, Part::Fuselage},      {{0, -0.70, 2.00}, Part::Fuselage},
                  {{0, 0.05, 8.60}, Part::Tail},           {{0, 1.05, -0.80}, Part::Fuselage},       {{-3.05, 2.05, 8.20}, Part::Tail},
                  {{3.05, 2.05, 8.20}, Part::Tail},        {{-9.25, 0.42, 0.10}, Part::WingLeft},    {{9.25, 0.42, 0.10}, Part::WingRight},
                  {{-2.95, -0.62, -2.40}, Part::EngineLeft}, {{2.95, -0.62, -2.40}, Part::EngineRight}};
    s.boundingRadius = 10.6;
    s.guns.clear();
    s.roundsPerGun = 0;
    s.rocketRails.clear();
    s.cameraHeight = 1.4;
    return s;
}

}  // namespace

std::string_view PartName(Part part) {
    static constexpr std::string_view kNames[] = {"FUSELAGE", "LEFT WING", "RIGHT WING", "TAIL", "ENGINE", "RIGHT ENGINE"};
    return part == Part::Count ? "NONE" : kNames[Index(part)];
}

const AircraftSpec& SpecOf(AircraftType type) {
    static const std::array<AircraftSpec, kAircraftTypeCount> specs{MakeKestrel(), MakeViper(), MakeManta()};
    return specs[static_cast<size_t>(type)];
}

}  // namespace bw
