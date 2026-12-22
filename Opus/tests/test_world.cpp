// Coordinate conventions, rotations, terrain, clouds and scenery.
#include "core/random.h"
#include "sim/combat.h"
#include "test_support.h"

namespace bw {
namespace {

void TestConventions(TestReport& r) {
    r.Section("Coordinates and rotations");
    const Vec3d p = FromEna(120.0, 340.0, 56.0);
    r.Check("(east, north, altitude) maps to (x, y, z) = (east, altitude, -north)", p.x == 120.0 && p.y == 56.0 && p.z == -340.0);
    r.Check("Headings: north 000, east 090, south 180, west 270",
            std::abs(HeadingOf(FromEna(0, 1, 0))) < 1e-12 && std::abs(HeadingOf(FromEna(1, 0, 0)) - Radians(90.0)) < 1e-12 &&
                std::abs(std::abs(WrapAngle(HeadingOf(FromEna(0, -1, 0)))) - kPi) < 1e-12 && std::abs(WrapAngle(HeadingOf(FromEna(-1, 0, 0))) + Radians(90.0)) < 1e-12);
    r.Check("Body axes are right-handed (right x up = aft)", Length(Cross(Vec3d{1, 0, 0}, Vec3d{0, 1, 0}) - Vec3d{0, 0, 1}) < 1e-15);
    const Quatd pitchUp = Quatd::AxisAngle({1, 0, 0}, 0.2), yawLeft = Quatd::AxisAngle({0, 1, 0}, 0.2), rollLeft = Quatd::AxisAngle({0, 0, 1}, 0.2);
    r.Check("Positive body rotations pitch up, yaw left and roll left", pitchUp.Forward().y > 0.19 && yawLeft.Forward().x < -0.19 && rollLeft.Right().y > 0.19 && BankOf(rollLeft) < 0.0);

    double worst = 0.0;
    Random random(kWorldSeed, 700);
    for (int i = 0; i < 2000; ++i) {
        const double heading = random.Range(-3.0, 3.0), pitch = random.Range(-1.4, 1.4), bank = random.Range(-3.0, 3.0);
        const Quatd q = QuatFromHeadingPitchBank(heading, pitch, bank);
        worst = std::max({worst, std::abs(WrapAngle(HeadingOf(q.Forward()) - heading)), std::abs(PitchOf(q) - pitch), std::abs(WrapAngle(BankOf(q) - bank))});
    }
    r.Check("Heading, pitch and bank survive the quaternion round trip", worst < 1e-9, std::format("largest error {:.1e} rad", worst));

    Quatd q;
    for (int i = 0; i < 1000000; ++i) q = (q * Quatd::FromRotationVector({0.0071, -0.0113, 0.0197})).Normalized();
    const double length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    const Vec3d v{3.0, -4.0, 12.0};
    r.Check("Orientation stays normalized after one million steps", std::abs(length - 1.0) < 1e-12 && std::abs(Length(q.Rotate(v)) - 13.0) < 1e-9, std::format("length error {:.1e}", std::abs(length - 1.0)));
    r.Check("Rotation and inverse rotation cancel", Length(q.InverseRotate(q.Rotate(v)) - v) < 1e-9);
    const Pose pose{{10, 20, 30}, q};
    r.Check("World and body transforms cancel", Length(pose.ToLocal(pose.ToWorld(v)) - v) < 1e-9);
}

void TestTerrain(TestReport& r, const World& world) {
    r.Section("Terrain, shoreline and scenery");
    const Terrain& t = world.terrain;
    double low = 1e9, high = -1e9;
    for (double north = -800.0; north <= 800.0; north += 5.0) {
        for (double east = -22.0; east <= 22.0; east += 2.0) {
            const double h = t.Height(east, -north);
            low = std::min(low, h);
            high = std::max(high, h);
        }
    }
    r.Check("Runway surface is level at 18 m", std::abs(low - 18.0) < 0.02 && std::abs(high - 18.0) < 0.02, std::format("{:.3f} to {:.3f} m", low, high));
    double shore = 0.0;
    for (double north = 900.0; north < 1500.0; north += 1.0) {
        if (t.Height(0.0, -north) <= 0.0) {
            shore = north;
            break;
        }
    }
    r.Measure("North shore on the runway axis", shore, 1135, 1165, "m north");
    r.Measure("Ground at the lighthouse", t.Height(1150, -1450), 60, 64, "m");
    double ridge = 0.0;
    for (double north = 4800.0; north < 7800.0; north += 20.0) {
        for (double east = 600.0; east < 2400.0; east += 20.0) ridge = std::max(ridge, t.Height(east, -north));
    }
    r.Measure("Highest point of the eastern ridge", ridge, 400, 440, "m");
    r.Check("Harbor basin and channel are water", t.IsWater(-1500, -2600) && t.IsWater(0, -3200) && t.Height(-1500, -2600) < -3.0);

    // The height function must be continuous, also where the fine and the coarse grid meet.
    double jump = 0.0;
    for (int i = 0; i < 40000; ++i) {
        const double a = i * 0.37, radius = 400.0 + i * 0.34;
        const double x = std::sin(a) * radius, z = std::cos(a) * radius - 3500.0;
        jump = std::max(jump, std::abs(t.Height(x, z) - t.Height(x + 0.05, z)));
    }
    r.Check("Terrain elevation is continuous", jump < 0.35, std::format("largest step over 5 cm: {:.3f} m", jump));
    double hit = 0.0;
    const Vec3d above = FromEna(1500, 6300, 600), below = FromEna(1500, 6300, -50);
    const bool found = t.IntersectSegment(above, below, hit);
    const Vec3d at = Lerp(above, below, hit);
    r.Check("Vertical segment meets the ridge at its surface", found && std::abs(at.y - t.Height(at.x, at.z)) < 0.05, std::format("{:.2f} m", at.y));
    r.Check("The ridge blocks the line of sight", !t.LineOfSight(FromEna(-500, 6300, 120), FromEna(3500, 6300, 120)) && t.LineOfSight(FromEna(0, 1500, 60), FromEna(0, 4200, 60)));

    int blocked = 0;
    for (double north = -780.0; north < 1140.0; north += 10.0) {
        for (double east = -24.0; east <= 24.0; east += 6.0) {
            double s = 0.0;
            if (world.scenery.IntersectSegment(FromEna(east, north, 18.6), FromEna(east, north + 10.0, 18.6), s) || world.scenery.TouchesTree(FromEna(east, north, 20.0), 1.0)) ++blocked;
        }
    }
    r.Check("Take-off corridor is free of buildings and trees", blocked == 0, std::format("{} obstacles", blocked));
    double s = 0.0;
    r.Check("Solid scenery stops a segment at the lighthouse", world.scenery.IntersectSegment(FromEna(1050, 1450, 80), FromEna(1250, 1450, 80), s));
}

void TestClouds(TestReport& r, const World& world) {
    r.Section("Cloud field");
    const CloudField& c = world.clouds;
    r.Measure("Sky coverage", c.Coverage() * 100.0, 27, 43, "percent");
    int lowest = CloudField::kLayers, highest = 0;
    for (int y = 0; y < CloudField::kLayers; ++y) {
        for (int i = 0; i < CloudField::kSize * CloudField::kSize; ++i) {
            if (c.Voxels()[static_cast<size_t>(y) * CloudField::kSize * CloudField::kSize + static_cast<size_t>(i)] < 100) continue;
            lowest = std::min(lowest, y);
            highest = std::max(highest, y);
            break;
        }
    }
    r.Measure("Lowest dense layer", CloudField::kBottom + lowest * CloudField::kLayer, 560, 900, "m");
    r.Measure("Highest dense layer", CloudField::kBottom + (highest + 1) * CloudField::kLayer, 1500, 2200, "m");
    double overhead = 0.0, west = 0.0, ridge = 0.0;
    for (double altitude = 600.0; altitude < 2200.0; altitude += 50.0) {
        for (double north = -700.0; north <= 700.0; north += 100.0) overhead = std::max(overhead, c.Density(FromEna(0, north, altitude), 0.0));
        for (double north = 3500.0; north < 5500.0; north += 100.0) west = std::max(west, c.Density(FromEna(-2300, north, altitude), 0.0));
        for (double north = 5400.0; north < 7000.0; north += 100.0) ridge = std::max(ridge, c.Density(FromEna(1500, north, altitude), 0.0));
    }
    r.Check("Clear opening over the runway", overhead < 0.02, std::format("largest density {:.2f}", overhead));
    r.Check("Cloud banks west of the channel and over the eastern ridge", west > 0.8 && ridge > 0.8, std::format("{:.2f} and {:.2f}", west, ridge));
    const Vec3d a = FromEna(-1200, 4500, 1000), b = FromEna(-3400, 4500, 1000);
    r.Check("Dense cloud blocks the view, clear air does not", c.Transmittance(a, b, 0.0) < 0.01 && c.Transmittance(FromEna(0, 0, 300), FromEna(0, 3000, 300), 0.0) > 0.99);
    r.Check("Clouds drift with the wind", std::abs(c.Density(b, 0.0) - c.Density(b + geo::kWind * 300.0, 300.0)) < 1e-6);
}

}  // namespace

void TestWorld(TestReport& report, const World& world) {
    TestConventions(report);
    TestTerrain(report, world);
    TestClouds(report, world);
}

}  // namespace bw
