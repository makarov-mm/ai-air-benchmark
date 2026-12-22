// BREAKWATER - headless automated tests.
//
// This program needs neither a window nor a graphics device. It links the same simulation code as the
// game (flight and ground physics, collisions, weapons, damage, debris, artificial pilots and the
// mission logic) and checks it in three kinds of set-ups, which the report labels explicitly:
//
//   [fixture]   an isolated arrangement that does not occur in play (an aircraft placed in the air, a
//               single round placed on a chosen path, a component damaged by a direct call, the test
//               hook that makes the player's aircraft invulnerable);
//   [keys]      the complete simulation driven only by the key bits a keyboard produces, on a schedule
//               that depends on nothing but the physics tick or the aircraft's own instruments;
//   [gameplay]  the complete mission flown by the automated test pilot (key bits only) against the
//               real artificial pilots without any fixture.
//
// Usage: breakwater_tests.exe [text]     run only the test groups whose name contains the text
// The exit code is the number of failed checks (0 = all passed). A copy of the report is written to
// tests_report.txt next to the executable.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/math.h"
#include "core/noise.h"
#include "core/util.h"
#include "sim/ai.h"
#include "sim/pilot_bot.h"
#include "sim/sim.h"
#include "sim/stepper.h"

using namespace bw;

namespace {

// ---------------------------------------------------------------------------------------------------
// Report
// ---------------------------------------------------------------------------------------------------
std::string g_report;
int g_passed = 0, g_failed = 0;
const World* g_world = nullptr;

void emitLine(const std::string& text) {
    std::printf("%s\n", text.c_str());
    std::fflush(stdout);
    g_report += text;
    g_report += "\n";
}

std::string vformat(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int needed = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    if (needed <= 0) return std::string();
    std::string out(static_cast<size_t>(needed) + 1, '\0');
    std::vsnprintf(out.data(), out.size(), fmt, args);
    out.resize(static_cast<size_t>(needed));
    return out;
}

void section(const char* title) {
    emitLine("");
    emitLine(std::string("== ") + title + " ==");
}

void info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::string text = vformat(fmt, args);
    va_end(args);
    emitLine("INFO  " + text);
}

bool check(const char* name, bool ok, const char* fmt = "", ...) {
    va_list args;
    va_start(args, fmt);
    std::string detail = vformat(fmt, args);
    va_end(args);
    std::string line = ok ? "PASS  " : "FAIL  ";
    line += name;
    if (!detail.empty()) line += " - " + detail;
    emitLine(line);
    if (ok) ++g_passed; else ++g_failed;
    return ok;
}

// A measured value against a target range. The deviation from the nearest limit is reported on failure
// and the position inside the range on success.
bool measure(const char* name, float value, const char* unit, float lo, float hi) {
    bool ok = value >= lo && value <= hi && std::isfinite(value);
    std::string detail;
    if (ok) {
        detail = formatString("measured %.1f %s, target %.0f to %.0f %s (%.0f%% of the way through the range)", static_cast<double>(value), unit,
                              static_cast<double>(lo), static_cast<double>(hi), unit, static_cast<double>((value - lo) / (hi - lo) * 100.0f));
    } else {
        float dev = value < lo ? value - lo : value - hi;
        detail = formatString("measured %.1f %s, target %.0f to %.0f %s (deviation %+.1f %s)", static_cast<double>(value), unit, static_cast<double>(lo),
                              static_cast<double>(hi), unit, static_cast<double>(dev), unit);
    }
    return check(name, ok, "%s", detail.c_str());
}

double d(float v) { return static_cast<double>(v); }
float kmh(float ms) { return ms * kMsToKmh; }
float deg(float rad) { return rad * kRadToDeg; }

bool finiteAircraft(const Aircraft& a) {
    float qn = dot(a.rot, a.rot);
    return isFinite(a.pos) && isFinite(a.vel) && isFinite(a.omega) && std::isfinite(qn) && absf(qn - 1.0f) < 2e-3f &&
           std::isfinite(a.ias) && std::isfinite(a.aoa) && std::isfinite(a.loadFactor);
}

// Specific energy relative to the air mass (the wind is uniform, so this frame is inertial).
float airEnergy(const Aircraft& a) { return 0.5f * lengthSq(a.vel - windVelocity()) + kGravity * a.pos.y; }

// ---------------------------------------------------------------------------------------------------
// Controllers used by flight-model fixtures (continuous stick demands, like the artificial pilots use).
// ---------------------------------------------------------------------------------------------------
float holdAltitude(const Aircraft& a, float altitude) {
    float vsTarget = clampf((altitude - a.pos.y) * 0.25f, -8.0f, 8.0f);
    float err = vsTarget - a.vel.y;
    return clampf(err * 0.08f - a.omega.x * 0.6f, -1.0f, 1.0f);
}

float holdBank(const Aircraft& a, float bank) {
    float err = bank - aircraftBank(a);
    return clampf(err * 2.5f + a.omega.z * 0.5f, -1.0f, 1.0f);
}

Aircraft makeAirborne(AircraftType type, Vec3 pos, float heading, float speed, float throttle) {
    Aircraft a;
    aircraftReset(a, aircraftSpec(type), 0, 0);
    aircraftPlaceAirborne(a, pos, heading, speed, throttle);
    return a;
}

// Starts the mission in a fresh simulation and puts the player in the air (fixture).
void startAirborne(Sim& sim, Vec3 pos, float heading, float speed, float throttle) {
    PlayerInput in;
    in.bits = InStart;
    sim.step(in);
    Aircraft& p = sim.player();
    aircraftPlaceAirborne(p, pos, heading, speed, throttle);
    sim.throttleLever = throttle;
    sim.mission.airborne = true;
}

// [fixture] Keeps the scripted waves out of a test that places its own aircraft: the mission is put into the
// CLEAR_CHANNEL phase with the first wave marked as already activated.
void holdWaves(Sim& sim) {
    sim.mission.phase = MissionPhase::ClearChannel;
    sim.mission.wave1Spawned = true;
}

// Key bits that fly the player's aircraft toward a direction (the same digitizing idea as the test pilot).
uint32_t keysToward(const Sim& sim, const SteerRequest& req, FlightControlState& state) {
    const Aircraft& a = sim.player();
    ControlInput c = flyToward(a, req, state, kPhysicsDt);
    uint32_t bits = 0;
    const float band = 0.06f;
    if (c.pitch > a.stickPitch + band) bits |= InPitchUp;
    else if (c.pitch < a.stickPitch - band) bits |= InPitchDown;
    if (c.roll > a.stickRoll + band) bits |= InRollRight;
    else if (c.roll < a.stickRoll - band) bits |= InRollLeft;
    if (sim.throttleLever < c.throttle - 0.025f) bits |= InThrottleUp;
    else if (sim.throttleLever > c.throttle + 0.025f) bits |= InThrottleDown;
    return bits;
}

uint64_t hashBytes(uint64_t h, const void* data, size_t size) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

// Order-sensitive digest of the gameplay-relevant state of a simulation.
uint64_t simDigest(const Sim& sim) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const Aircraft& a : sim.aircraft) {
        h = hashBytes(h, &a.state, sizeof(a.state));
        h = hashBytes(h, &a.pos, sizeof(a.pos));
        h = hashBytes(h, &a.vel, sizeof(a.vel));
        h = hashBytes(h, &a.rot, sizeof(a.rot));
        h = hashBytes(h, a.integrity, sizeof(a.integrity));
        h = hashBytes(h, a.ammo, sizeof(a.ammo));
        h = hashBytes(h, &a.rocketsLeft, sizeof(a.rocketsLeft));
    }
    h = hashBytes(h, &sim.mission.phase, sizeof(sim.mission.phase));
    h = hashBytes(h, &sim.mission.kills, sizeof(sim.mission.kills));
    h = hashBytes(h, &sim.mission.score, sizeof(sim.mission.score));
    h = hashBytes(h, &sim.tick, sizeof(sim.tick));
    return h;
}

bool g_filterActive = false;
std::string g_filter;
bool wanted(const char* group) {
    if (!g_filterActive) return true;
    return std::string(group).find(g_filter) != std::string::npos;
}

// ---------------------------------------------------------------------------------------------------
// 1. Mathematics and coordinate conventions
// ---------------------------------------------------------------------------------------------------
void testMath() {
    section("Mathematics and coordinate conventions");
    // World axes: +X east, +Y up, +Z south. Design coordinates are (east, north, altitude).
    Vec3 p = enu(120.0f, 3400.0f, 55.0f);
    check("design coordinates map to world axes", p.x == 120.0f && p.y == 55.0f && p.z == -3400.0f, "enu(120, 3400, 55) = (%.0f, %.0f, %.0f)", d(p.x), d(p.y), d(p.z));
    Vec3 northDir = headingDir(0.0f), eastDir = headingDir(kHalfPi);
    check("heading 0 is north (-Z) and heading 90 is east (+X)", absf(northDir.z + 1.0f) < 1e-6f && absf(eastDir.x - 1.0f) < 1e-6f, "north (%.2f, %.2f, %.2f), east (%.2f, %.2f, %.2f)",
          d(northDir.x), d(northDir.y), d(northDir.z), d(eastDir.x), d(eastDir.y), d(eastDir.z));
    float worst = 0.0f;
    for (int i = 0; i < 360; i += 7) {
        float h = static_cast<float>(i) * kDegToRad;
        worst = maxf(worst, absf(wrapPi(headingOf(headingDir(h)) - h)));
    }
    check("heading round trip", worst < 1e-4f, "largest error %.6f rad", d(worst));
    Vec3 xy = cross(Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f});
    check("right-handed axes", xy.z > 0.999f, "east x up = (%.0f, %.0f, %.0f), which is south", d(xy.x), d(xy.y), d(xy.z));

    // Attitude: the body frame is +X right wing, +Y up, +Z aft; the nose points along -Z.
    Quat q = quatFromHeadingPitchBank(kHalfPi, 10.0f * kDegToRad, 30.0f * kDegToRad);
    Vec3 nose = rotate(q, Vec3{0.0f, 0.0f, -1.0f}), rightWing = rotate(q, Vec3{1.0f, 0.0f, 0.0f});
    check("attitude from heading, pitch and bank", nose.x > 0.9f && nose.y > 0.15f && rightWing.y < -0.4f,
          "heading 90, pitch +10, bank +30: nose (%.2f, %.2f, %.2f), right wing tip direction (%.2f, %.2f, %.2f) points down", d(nose.x), d(nose.y), d(nose.z), d(rightWing.x),
          d(rightWing.y), d(rightWing.z));
    Aircraft a;
    aircraftReset(a, aircraftSpec(AircraftType::Kestrel), 0, 0);
    float worstAngle = 0.0f;
    for (int i = 0; i < 40; ++i) {
        float h = static_cast<float>(i) * 0.31f, pt = (static_cast<float>(i % 7) - 3.0f) * 0.2f, bk = (static_cast<float>(i % 9) - 4.0f) * 0.3f;
        a.rot = quatFromHeadingPitchBank(h, pt, bk);
        worstAngle = maxf(worstAngle, absf(wrapPi(aircraftHeading(a) - h)));
        worstAngle = maxf(worstAngle, absf(aircraftPitch(a) - pt));
        worstAngle = maxf(worstAngle, absf(wrapPi(aircraftBank(a) - bk)));
    }
    check("heading, pitch and bank read back from the quaternion", worstAngle < 2e-3f, "largest error %.5f rad over 40 attitudes", d(worstAngle));

    // Quaternion normalization under long integration with varying body rates.
    Rng rng(42);
    Quat r = quatFromHeadingPitchBank(0.3f, 0.1f, -0.2f);
    float worstNorm = 0.0f;
    for (int i = 0; i < 200000; ++i) {
        Vec3 w{rng.range(-4.0f, 4.0f), rng.range(-4.0f, 4.0f), rng.range(-6.0f, 6.0f)};
        r = integrateBodyRate(r, w, kPhysicsDt);
        worstNorm = maxf(worstNorm, absf(dot(r, r) - 1.0f));
    }
    check("quaternion stays normalized", worstNorm < 1e-4f && std::isfinite(worstNorm), "largest deviation of the squared norm from 1 after 200000 steps: %.2e", d(worstNorm));
    Vec3 v{1.5f, -2.0f, 0.7f};
    Vec3 back = rotateInv(r, rotate(r, v));
    check("rotation and inverse rotation", distance(back, v) < 1e-4f, "round trip error %.2e", d(distance(back, v)));

    // Matrices: column vectors, column-major storage, model matrix = translation * rotation.
    Mat4 m = mat4Compose(Vec3{10.0f, 20.0f, 30.0f}, q);
    Vec3 viaMatrix = transformPoint(m, v), viaQuat = Vec3{10.0f, 20.0f, 30.0f} + rotate(q, v);
    Mat4 id = inverseRigid(m) * m;
    float idErr = 0.0f;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col) idErr = maxf(idErr, absf(id.at(row, col) - (row == col ? 1.0f : 0.0f)));
    check("matrix and quaternion agree", distance(viaMatrix, viaQuat) < 1e-4f && idErr < 1e-4f, "point error %.2e, inverse error %.2e", d(distance(viaMatrix, viaQuat)), d(idErr));

    // Projection: Vulkan clip space with +Y down, reversed depth (1 at the near plane, 0 at infinity).
    Mat4 view = mat4LookDir(Vec3{0.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f}, Vec3{0.0f, 1.0f, 0.0f});
    Mat4 proj = mat4PerspectiveReversedZ(60.0f * kDegToRad, 16.0f / 9.0f, 0.5f);
    auto ndc = [&](Vec3 world) {
        Vec4 c = proj * (view * Vec4{world.x, world.y, world.z, 1.0f});
        return Vec3{c.x / c.w, c.y / c.w, c.z / c.w};
    };
    Vec3 nearPoint = ndc(Vec3{0.0f, 0.0f, -0.5f}), farPoint = ndc(Vec3{0.0f, 0.0f, -1.0e6f});
    Vec3 above = ndc(Vec3{0.0f, 1.0f, -10.0f}), toRight = ndc(Vec3{1.0f, 0.0f, -10.0f});
    check("reversed depth", absf(nearPoint.z - 1.0f) < 1e-5f && farPoint.z > 0.0f && farPoint.z < 1e-5f, "depth %.5f at the near plane, %.8f at 1000 km", d(nearPoint.z), d(farPoint.z));
    check("clip space orientation", above.y < 0.0f && toRight.x > 0.0f, "a point above the view axis has y = %.3f (down is positive), a point to the right has x = %.3f", d(above.y), d(toRight.x));
}

// ---------------------------------------------------------------------------------------------------
// 2. World
// ---------------------------------------------------------------------------------------------------
int countScenery(const World& w, SceneryKind kind) {
    int n = 0;
    for (const SceneryItem& s : w.scenery())
        if (s.kind == kind) ++n;
    return n;
}

void testWorld() {
    section("World: terrain, geography and scenery (seed 19440817)");
    const World& w = *g_world;
    check("world seed", kWorldSeed == 19440817u, "seed %u", kWorldSeed);
    info("world generated in %.2f s", d(w.generationSeconds()));

    // Runway: 1,600 x 44 m, north-south, altitude 18 m.
    float worst = 0.0f;
    for (float north = -800.0f; north <= 800.0f; north += 50.0f)
        for (float east = -22.0f; east <= 22.0f; east += 11.0f) worst = maxf(worst, absf(w.height(east, -north) - kRunwayAltitude));
    check("runway elevation", worst < 0.03f, "largest deviation from 18.00 m over the paved surface: %.3f m", d(worst));
    check("runway extent", w.onRunway(0.0f, 0.0f) && w.onRunway(21.0f, 790.0f) && w.onRunway(-21.0f, -790.0f) && !w.onRunway(24.0f, 0.0f) && !w.onRunway(0.0f, 815.0f),
          "inside at the center and near all four edges, outside 2 m beyond the side and 15 m beyond the end");
    check("player start is on the runway", w.onRunway(0.0f, 690.0f) && absf(w.height(0.0f, 690.0f) - kRunwayAltitude) < 0.03f, "start at east 0, north -690, height %.2f m",
          d(w.height(0.0f, 690.0f)));
    check("surface types", w.surfaceAt(0.0f, 0.0f) == SurfaceType::Runway && w.surfaceAt(0.0f, -3500.0f) == SurfaceType::Water && w.surfaceHeight(0.0f, -3500.0f) == 0.0f,
          "runway at the field, open water in the channel at north 3500 (terrain %.1f m)", d(w.height(0.0f, -3500.0f)));

    // Geography.
    float lighthouse = w.height(1150.0f, -1450.0f);
    check("East Head elevation", absf(lighthouse - 62.0f) < 4.0f, "terrain at (1150, 1450): %.1f m, design 62 m", d(lighthouse));
    check("North Island ridge", absf(w.northIslandPeak() - 420.0f) < 12.0f, "highest point %.1f m, design 420 m", d(w.northIslandPeak()));
    float nearestHarbor = 1e9f;
    int harborItems = 0;
    for (const SceneryItem& s : w.scenery()) {
        if (s.kind != SceneryKind::HarborCrane && s.kind != SceneryKind::Pier && s.kind != SceneryKind::Warehouse) continue;
        float dist = distance(Vec3{s.pos.x, 0.0f, s.pos.z}, Vec3{-1500.0f, 0.0f, -2600.0f});
        nearestHarbor = minf(nearestHarbor, dist);
        if (dist < 600.0f) ++harborItems;
    }
    check("harbor near (-1500, 2600)", harborItems >= 6 && nearestHarbor < 250.0f && w.height(-1500.0f, -2600.0f) < 0.0f,
          "%d piers, cranes and warehouses within 600 m of the design point, the nearest %.0f m away; the point itself is in the harbor basin", harborItems, d(nearestHarbor));

    // Scenery placement.
    int hangars = countScenery(w, SceneryKind::Hangar), towers = countScenery(w, SceneryKind::ControlTower), socks = countScenery(w, SceneryKind::Windsock);
    int lights = countScenery(w, SceneryKind::Lighthouse), cranes = countScenery(w, SceneryKind::HarborCrane);
    bool hangarsWest = true, towerWest = true, sockEast = true, lightAtHead = false;
    for (const SceneryItem& s : w.scenery()) {
        if (s.kind == SceneryKind::Hangar && s.pos.x > -30.0f) hangarsWest = false;
        if (s.kind == SceneryKind::ControlTower && s.pos.x > -30.0f) towerWest = false;
        if (s.kind == SceneryKind::Windsock && s.pos.x < 22.0f) sockEast = false;
        if (s.kind == SceneryKind::Lighthouse && distance(Vec3{s.pos.x, 0.0f, s.pos.z}, Vec3{1150.0f, 0.0f, -1450.0f}) < 60.0f) lightAtHead = true;
    }
    check("airfield buildings", hangars >= 2 && towers == 1 && hangarsWest && towerWest, "%d hangars and %d control tower, all west of the runway", hangars, towers);
    check("windsock", socks == 1 && sockEast, "%d windsock east of the runway", socks);
    check("lighthouse on East Head", lights == 1 && lightAtHead, "%d lighthouse within 60 m of (1150, 1450)", lights);
    check("harbor cranes", cranes >= 2, "%d cranes", cranes);
    info("scenery items %zu, colliders %zu, trees %zu, cloud cells %zu", w.scenery().size(), w.colliders().size(), w.trees().size(), w.cloudCells().size());

    // Terrain intersection and line of sight.
    float t = 0.0f;
    bool water = true;
    bool hit = w.segmentHitsSurface(enu(0.0f, 0.0f, 200.0f), enu(0.0f, 0.0f, -50.0f), t, water);
    float hitHeight = 200.0f - 250.0f * t;
    check("segment against terrain", hit && !water && absf(hitHeight - kRunwayAltitude) < 0.3f, "vertical probe over the runway hits at %.2f m", d(hitHeight));
    hit = w.segmentHitsSurface(enu(0.0f, 3500.0f, 100.0f), enu(40.0f, 3500.0f, -20.0f), t, water);
    check("segment against the sea", hit && water && absf(100.0f - 120.0f * t) < 0.3f, "probe over the channel hits the water at %.2f m", d(100.0f - 120.0f * t));
    bool blocked = !w.terrainLineOfSight(enu(1440.0f, 4700.0f, 150.0f), enu(1440.0f, 7700.0f, 150.0f));
    bool clear = w.terrainLineOfSight(enu(1440.0f, 4700.0f, 900.0f), enu(1440.0f, 7700.0f, 900.0f));
    check("terrain line of sight", blocked && clear, "the North Island ridge blocks a sight line at 150 m and not at 900 m");

    // Determinism: a second generation from the same seed produces identical data.
    World second;
    second.generate();
    uint64_t h1 = 0xCBF29CE484222325ull, h2 = 0xCBF29CE484222325ull;
    h1 = hashBytes(h1, w.fine().data.data(), w.fine().data.size() * sizeof(float));
    h2 = hashBytes(h2, second.fine().data.data(), second.fine().data.size() * sizeof(float));
    bool sameScenery = w.scenery().size() == second.scenery().size() && w.trees().size() == second.trees().size() && w.cloudCells().size() == second.cloudCells().size();
    for (size_t i = 0; sameScenery && i < w.trees().size(); i += 97) sameScenery = distance(w.trees()[i].pos, second.trees()[i].pos) == 0.0f;
    check("deterministic generation", h1 == h2 && sameScenery, "terrain digest %016llx, %zu trees and %zu scenery items identical in a second generation", static_cast<unsigned long long>(h1),
          w.trees().size(), w.scenery().size());
}

// ---------------------------------------------------------------------------------------------------
// 3. Flight and ground physics
// ---------------------------------------------------------------------------------------------------
// Keeps a long level run inside the map by shifting the aircraft back over open water (fixture only).
void keepOverWater(Aircraft& a) {
    if (-a.pos.z > 9000.0f) {
        a.pos.z += 6000.0f;
        a.prevPos = a.pos;
    }
}

// [fixture] Maximum level speed (true airspeed, km/h) at low altitude, clean configuration.
float measureMaxLevelSpeed(AircraftType type) {
    const World& w = *g_world;
    Aircraft a = makeAirborne(type, enu(0.0f, 3000.0f, 80.0f), 0.0f, 120.0f, 1.0f);
    float t = 0.0f;
    for (int i = 0; i < 120 * 150; ++i) {
        a.input.throttle = 1.0f;
        a.input.pitch = holdAltitude(a, 80.0f);
        a.input.roll = holdBank(a, 0.0f);
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
        keepOverWater(a);
    }
    return kmh(a.tas);
}

// [fixture] Sustained climb rate (m/s) at a held indicated airspeed near sea level.
float measureClimbRate(AircraftType type, float iasKmh) {
    const World& w = *g_world;
    Aircraft a = makeAirborne(type, enu(0.0f, 3000.0f, 60.0f), 0.0f, iasKmh * kKmhToMs, 1.0f);
    float t = 0.0f, t0 = -1.0f, h0 = 0.0f, t1 = -1.0f, h1 = 0.0f;
    for (int i = 0; i < 120 * 90; ++i) {
        a.input.throttle = 1.0f;
        float err = (kmh(a.ias) - iasKmh) / 3.6f;
        float pitchTarget = clampf(0.20f + err * 0.025f, -0.2f, 0.6f);
        a.input.pitch = clampf((pitchTarget - aircraftPitch(a)) * 5.0f - a.omega.x, -1.0f, 1.0f);
        a.input.roll = holdBank(a, 0.0f);
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
        keepOverWater(a);
        if (t > 12.0f && t0 < 0.0f) { t0 = t; h0 = a.pos.y; }
        if (a.pos.y > 700.0f && t1 < 0.0f && t0 > 0.0f) { t1 = t; h1 = a.pos.y; }
    }
    if (t1 < 0.0f) { t1 = t; h1 = a.pos.y; }
    return (h1 - h0) / maxf(t1 - t0, 0.1f);
}

// [fixture] Wings-level 1 g stall speed (indicated, km/h): idle power, slow deceleration in level flight.
// The value is the last speed at which level 1 g flight was still held before the lift broke away.
float measureStallSpeed(AircraftType type, FlapSetting flaps) {
    const World& w = *g_world;
    Aircraft a = makeAirborne(type, enu(0.0f, 3000.0f, 600.0f), 0.0f, flaps == FlapSetting::Up ? 62.0f : 55.0f, 0.0f);
    if (flaps != FlapSetting::Up) {
        a.flapSetting = flaps;
        a.flapPos = flapTarget(flaps);
        a.gearDown = true;
        a.gearPos = 1.0f;
    }
    float t = 0.0f, lastGood = 0.0f, integral = 0.0f;
    for (int i = 0; i < 120 * 200; ++i) {
        a.input.throttle = 0.02f;
        float vsTarget = clampf((600.0f - a.pos.y) * 0.3f, -4.0f, 4.0f);
        float err = vsTarget - a.vel.y;
        integral = clampf(integral + err * kPhysicsDt * 0.03f, -0.6f, 0.9f);
        a.input.pitch = clampf(err * 0.10f + integral - a.omega.x * 0.7f, -1.0f, 1.0f);
        a.input.roll = holdBank(a, 0.0f);
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
        if (a.loadFactor > 0.96f && a.vel.y > -1.0f) lastGood = kmh(a.ias);
        if (t > 15.0f && a.stall > 0.25f && (a.loadFactor < 0.90f || a.vel.y < -2.0f)) return lastGood;
    }
    return -1.0f;
}

struct RollMeasurement {
    float entryIas = 0.0f, peakRate = 0.0f, averageRate = 0.0f, altitudeChange = 0.0f, exitBank = 0.0f;
    bool finite = true;
};

// [fixture] Full-aileron roll through 360 degrees from level flight.
RollMeasurement measureRoll(AircraftType type, float iasKmh) {
    const World& w = *g_world;
    RollMeasurement r;
    float speed = iasKmh * kKmhToMs;
    Aircraft a = makeAirborne(type, enu(0.0f, 3000.0f, 500.0f), 0.0f, speed, 0.6f);
    float t = 0.0f;
    // Settle at the entry speed with the throttle that holds it.
    float throttle = 0.6f;
    for (int i = 0; i < 120 * 8; ++i) {
        throttle = clampf(throttle + (speed - a.ias) * 0.002f, 0.1f, 1.0f);
        a.input.throttle = throttle;
        a.input.pitch = holdAltitude(a, 500.0f);
        a.input.roll = holdBank(a, 0.0f);
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
    }
    r.entryIas = kmh(a.ias);
    float entryAltitude = a.pos.y, total = 0.0f, t360 = -1.0f;
    for (int i = 0; i < 120 * 6 && t360 < 0.0f; ++i) {
        a.input.roll = 1.0f;
        a.input.pitch = 0.0f;
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
        float rate = -a.omega.z; // omega.z is positive for a roll to the left
        r.peakRate = maxf(r.peakRate, deg(rate));
        total += rate * kPhysicsDt;
        if (total >= kTwoPi) t360 = static_cast<float>(i + 1) * kPhysicsDt;
        r.finite = r.finite && finiteAircraft(a);
    }
    r.averageRate = t360 > 0.0f ? 360.0f / t360 : 0.0f;
    // Recover to wings level.
    for (int i = 0; i < 120 * 4; ++i) {
        a.input.roll = holdBank(a, 0.0f);
        a.input.pitch = holdAltitude(a, a.pos.y);
        aircraftStep(a, w, kPhysicsDt, t);
        t += kPhysicsDt;
        r.finite = r.finite && finiteAircraft(a);
    }
    r.altitudeChange = a.pos.y - entryAltitude;
    r.exitBank = deg(aircraftBank(a));
    return r;
}

struct KeyTakeoff {
    bool idleStable = false, lifted = false, finite = true, gearRefusedOnGround = false, gearIntermediate = false;
    float idleDrift = 0.0f, idleRpm = 0.0f;
    float groundRoll = 0.0f, rotationIas = 0.0f, liftoffIas = 0.0f, liftoffTime = 0.0f, maxLateral = 0.0f;
    float pitchAtRest = 0.0f, tailUpIas = -1.0f, minPitchOnGround = 0.0f;
    float gearTravel = -1.0f, flapTravel = -1.0f, climbRate = 0.0f, altitudeAtEnd = 0.0f, iasAtEnd = 0.0f;
    uint32_t eventsSeen = 0;
};

// [keys] Complete simulation, ordinary key bits only: wait in READY, start with Enter, hold W, pull up at
// the recommended rotation speed (160 km/h), then climb, retract the gear with G and raise the flaps with F.
KeyTakeoff flyKeyTakeoff() {
    KeyTakeoff r;
    Sim sim;
    sim.init(g_world);
    const Aircraft& p = sim.player();
    PlayerInput none;
    // Stable idle in READY with the automatic parking brake.
    Vec3 startPos = p.pos;
    bool contact = true;
    for (int i = 0; i < 120 * 6; ++i) {
        sim.step(none);
        contact = contact && p.wheelContact[0] && p.wheelContact[1] && p.wheelContact[2];
        r.finite = r.finite && finiteAircraft(p);
    }
    r.idleDrift = distance(p.pos, startPos);
    r.idleRpm = p.engineRpm[0];
    r.idleStable = contact && r.idleDrift < 0.05f && length(p.vel) < 0.02f && sim.mission.phase == MissionPhase::Ready;
    r.pitchAtRest = deg(aircraftPitch(p));
    r.minPitchOnGround = r.pitchAtRest;

    PlayerInput in;
    in.bits = InStart;
    sim.step(in);
    // Gear retraction must be refused with weight on the wheels.
    in.bits = InGear;
    sim.step(in);
    r.gearRefusedOnGround = p.gearDown && sim.mission.gearBlockedTime > 0.0f;

    FlightControlState control;
    bool rotating = false, gearPressed = false, flapsPressed = false;
    float gearStart = -1.0f, flapStart = -1.0f, lastGroundNorth = -690.0f, climbStartTime = -1.0f, climbStartAltitude = 0.0f;
    for (int i = 0; i < 120 * 60; ++i) {
        uint32_t bits = 0;
        float ias = kmh(p.ias);
        bool mainsOnGround = p.wheelContact[0] || p.wheelContact[1];
        if (!r.lifted) {
            bits |= InThrottleUp;
            if (ias >= 160.0f && !rotating) { rotating = true; r.rotationIas = ias; }
            if (rotating && aircraftPitch(p) < 9.5f * kDegToRad) bits |= InPitchUp;
            if (mainsOnGround) {
                lastGroundNorth = -p.pos.z;
                r.maxLateral = maxf(r.maxLateral, absf(p.pos.x));
                r.minPitchOnGround = minf(r.minPitchOnGround, deg(aircraftPitch(p)));
                if (r.tailUpIas < 0.0f && !p.wheelContact[2] && !rotating) r.tailUpIas = ias;
            } else if (p.agl > 2.6f) {
                r.lifted = true;
                r.groundRoll = lastGroundNorth + 690.0f;
                r.liftoffIas = ias;
                r.liftoffTime = sim.mission.clock;
            }
        } else {
            // Climb straight ahead along the runway heading.
            SteerRequest req;
            req.dir = normalize(Vec3{-p.pos.x * 0.0015f, ias > 223.0f ? 0.15f : 0.07f, -1.0f});
            req.speed = 120.0f;
            req.maxG = 2.5f;
            req.maxBank = 25.0f * kDegToRad;
            req.throttleBias = 1.0f;
            bits |= keysToward(sim, req, control);
            bits |= InThrottleUp;
            if (!gearPressed && p.agl > 12.0f && p.verticalSpeed > 1.0f) { bits |= InGear; gearPressed = true; gearStart = sim.simTime; }
            if (gearPressed && r.gearTravel < 0.0f) {
                if (p.gearPos > 0.05f && p.gearPos < 0.95f) r.gearIntermediate = true;
                if (p.gearPos <= 0.0f) r.gearTravel = sim.simTime - gearStart;
            }
            if (!flapsPressed && p.agl > 60.0f && ias > 200.0f) { bits |= InFlaps; flapsPressed = true; flapStart = sim.simTime; }
            if (flapsPressed && r.flapTravel < 0.0f && p.flapPos <= 0.0f) r.flapTravel = sim.simTime - flapStart;
            if (climbStartTime < 0.0f && sim.mission.clock > r.liftoffTime + 12.0f) { climbStartTime = sim.mission.clock; climbStartAltitude = p.pos.y; }
        }
        in.bits = bits;
        sim.step(in);
        r.eventsSeen |= p.events;
        r.finite = r.finite && finiteAircraft(p);
        if (r.lifted && sim.mission.clock > r.liftoffTime + 24.0f) break;
    }
    if (climbStartTime > 0.0f) r.climbRate = (p.pos.y - climbStartAltitude) / maxf(sim.mission.clock - climbStartTime, 0.1f);
    r.altitudeAtEnd = p.pos.y;
    r.iasAtEnd = kmh(p.ias);
    return r;
}

void testGroundAndTakeoff(KeyTakeoff& out) {
    section("Ground handling and takeoff [keys: complete simulation, ordinary key input only]");
    KeyTakeoff r = flyKeyTakeoff();
    out = r;
    check("stable idle with the parking brake", r.idleStable, "drift %.3f m in 6 s, all three wheels on the ground, %.0f rpm", d(r.idleDrift), d(r.idleRpm));
    check("gear retraction refused on the ground", r.gearRefusedOnGround, "G with weight on the wheels leaves the gear down and raises the GEAR LOCKED prompt");
    check("tail lifts during the takeoff roll", r.tailUpIas > 40.0f && r.tailUpIas < 150.0f && r.minPitchOnGround < r.pitchAtRest - 5.0f,
          "three-point attitude %.1f deg at rest, tail wheel off the runway at %.0f km/h, lowest pitch on the ground %.1f deg", d(r.pitchAtRest), d(r.tailUpIas), d(r.minPitchOnGround));
    check("takeoff with ordinary key input", r.lifted && r.finite && (r.eventsSeen & (EvCrashGround | EvCrashWater | EvCrashBuilding | EvGearCollapse | EvBellyContact)) == 0,
          "airborne %.1f s after brake release at %.0f km/h, no crash or gear events", d(r.liftoffTime), d(r.liftoffIas));
    measure("Kestrel full-throttle ground roll, TAKEOFF flaps, 3 m/s north wind", r.groundRoll, "m", 350.0f, 650.0f);
    measure("Kestrel rotation speed used", r.rotationIas, "km/h", 155.0f, 175.0f);
    check("directional control on the runway", r.maxLateral < 6.0f, "largest distance from the centerline during the roll: %.2f m", d(r.maxLateral));
    check("gear travel takes about 3 seconds", r.gearTravel > 2.5f && r.gearTravel < 3.6f && r.gearIntermediate, "retraction took %.2f s and passed through intermediate positions", d(r.gearTravel));
    check("flaps retract from TAKEOFF to UP with one press", r.flapTravel > 0.5f && r.flapTravel < 4.0f, "one F press, travel %.2f s", d(r.flapTravel));
    check("climb-out", r.climbRate > 5.0f && r.altitudeAtEnd > 120.0f, "average %.1f m/s over the last 12 s, %.0f m ASL and %.0f km/h at the end", d(r.climbRate), d(r.altitudeAtEnd), d(r.iasAtEnd));

    // Braking: accelerate to 110 km/h, close the throttle, coast down to 90 km/h, then hold the brakes.
    // A second run coasts without brakes for comparison.
    {
        float stopDistance[2] = {0.0f, 0.0f}, stopTime[2] = {0.0f, 0.0f}, decel[2] = {0.0f, 0.0f};
        float minPitch = 90.0f, maxLateral = 0.0f, brakeSpeed = 0.0f;
        bool finite = true, stopped = false;
        uint32_t events = 0;
        for (int run = 0; run < 2; ++run) {
            Sim sim;
            sim.init(g_world);
            const Aircraft& p = sim.player();
            PlayerInput in;
            in.bits = InStart;
            sim.step(in);
            int stage = 0; // 0 accelerate, 1 coast with the throttle closing, 2 measured section
            float startNorth = 0.0f, startSpeed = 0.0f, startTime = 0.0f;
            for (int i = 0; i < 120 * 90; ++i) {
                float speed = kmh(length(p.vel));
                if (stage == 0 && speed >= 110.0f) stage = 1;
                if (stage == 1 && sim.throttleLever <= 0.0f && speed <= 90.0f) { stage = 2; startNorth = -p.pos.z; startSpeed = length(p.vel); startTime = sim.simTime; }
                in.bits = stage == 0 ? InThrottleUp : InThrottleDown;
                if (stage == 2 && run == 0) in.bits |= InBrake;
                sim.step(in);
                events |= p.events;
                finite = finite && finiteAircraft(p);
                if (stage == 2) {
                    if (run == 0) { minPitch = minf(minPitch, deg(aircraftPitch(p))); maxLateral = maxf(maxLateral, absf(p.pos.x)); }
                    bool done = run == 0 ? length(p.vel) < 0.3f : sim.simTime - startTime >= 5.0f;
                    if (done) {
                        stopDistance[run] = -p.pos.z - startNorth;
                        stopTime[run] = sim.simTime - startTime;
                        decel[run] = (startSpeed - length(p.vel)) / maxf(stopTime[run], 0.01f);
                        if (run == 0) { stopped = true; brakeSpeed = startSpeed; }
                        break;
                    }
                }
            }
        }
        check("braking", stopped && finite && decel[0] > 1.8f && decel[0] < 7.0f && decel[0] > decel[1] + 1.0f && minPitch > -6.0f && (events & (EvCrashGround | EvGearCollapse | EvBellyContact)) == 0 &&
                             maxLateral < 6.0f,
              "from %.0f km/h to a stop in %.0f m and %.1f s (%.1f m/s^2 with brakes, %.1f m/s^2 coasting), lowest pitch %.1f deg (no nose-over), %.2f m off the centerline", d(brakeSpeed * 3.6f),
              d(stopDistance[0]), d(stopTime[0]), d(decel[0]), d(decel[1]), d(minPitch), d(maxLateral));
    }
    // Ground steering with the rudder at taxi speed.
    {
        Sim sim;
        sim.init(g_world);
        const Aircraft& p = sim.player();
        PlayerInput in;
        in.bits = InStart;
        sim.step(in);
        float headingBefore = 0.0f, maxBank = 0.0f;
        bool finite = true, steering = false;
        int steerTicks = 0;
        uint32_t events = 0;
        for (int i = 0; i < 120 * 40 && steerTicks < 120 * 4; ++i) {
            uint32_t bits = 0;
            if (!steering) {
                if (sim.throttleLever < 0.28f) bits |= InThrottleUp;
                if (kmh(p.ias) >= 38.0f) { steering = true; headingBefore = aircraftHeading(p); }
            } else {
                bits |= InYawRight;
                if (sim.throttleLever > 0.12f) bits |= InThrottleDown;
                ++steerTicks;
            }
            in.bits = bits;
            sim.step(in);
            events |= p.events;
            finite = finite && finiteAircraft(p);
            maxBank = maxf(maxBank, absf(deg(aircraftBank(p))));
        }
        float turned = deg(wrapPi(aircraftHeading(p) - headingBefore));
        check("tailwheel steering", steering && finite && turned > 6.0f && turned < 170.0f && maxBank < 8.0f && (events & (EvCrashGround | EvGearCollapse | EvBellyContact)) == 0,
              "right rudder for 4 s at taxi speed turns the aircraft %.0f deg to the right, largest bank %.1f deg, no ground loop", d(turned), d(maxBank));
    }
}

void testTuning(const KeyTakeoff& takeoff) {
    section("Kestrel tuning targets [fixture: aircraft placed in the air, same flight model]");
    float vmax = measureMaxLevelSpeed(AircraftType::Kestrel);
    float climb = measureClimbRate(AircraftType::Kestrel, 280.0f);
    float stallClean = measureStallSpeed(AircraftType::Kestrel, FlapSetting::Up);
    float stallLanding = measureStallSpeed(AircraftType::Kestrel, FlapSetting::Landing);
    RollMeasurement roll = measureRoll(AircraftType::Kestrel, 350.0f);
    measure("ground roll (from the key-input takeoff above)", takeoff.groundRoll, "m", 350.0f, 650.0f);
    measure("recommended rotation speed (as flown above)", takeoff.rotationIas, "km/h", 155.0f, 175.0f);
    measure("clean wings-level stall speed at 1 g", stallClean, "km/h", 135.0f, 155.0f);
    measure("stall speed with LANDING flaps", stallLanding, "km/h", 110.0f, 130.0f);
    measure("maximum level speed, clean", vmax, "km/h", 510.0f, 570.0f);
    measure("sustained climb at 280 km/h near sea level", climb, "m/s", 14.0f, 20.0f);
    measure("full-aileron roll rate at 350 km/h (peak)", roll.peakRate, "deg/s", 90.0f, 130.0f);
    measure("full-aileron roll rate at 350 km/h (average over 360 deg)", roll.averageRate, "deg/s", 90.0f, 130.0f);
    check("full roll completes and recovers", roll.finite && absf(roll.exitBank) < 6.0f && roll.altitudeChange > -160.0f,
          "entry %.0f km/h, wings level again at %.1f deg bank, altitude change %.0f m", d(roll.entryIas), d(roll.exitBank), d(roll.altitudeChange));

    section("Viper and Manta relative to the Kestrel [fixture]");
    float viperMax = measureMaxLevelSpeed(AircraftType::Viper), mantaMax = measureMaxLevelSpeed(AircraftType::Manta);
    RollMeasurement viperRoll = measureRoll(AircraftType::Viper, 350.0f), mantaRoll = measureRoll(AircraftType::Manta, 300.0f);
    check("Viper top speed slightly below the Kestrel", viperMax < vmax && viperMax > vmax - 60.0f, "Viper %.0f km/h, Kestrel %.0f km/h", d(viperMax), d(vmax));
    check("Viper roll response better than the Kestrel", viperRoll.peakRate > roll.peakRate && viperRoll.peakRate < roll.peakRate * 1.45f, "Viper %.0f deg/s, Kestrel %.0f deg/s",
          d(viperRoll.peakRate), d(roll.peakRate));
    measure("Manta maximum level speed", mantaMax, "km/h", 335.0f, 385.0f);
    check("Manta is slower to roll", mantaRoll.peakRate < roll.peakRate * 0.6f, "Manta %.0f deg/s at 300 km/h", d(mantaRoll.peakRate));
    float mantaClimb = measureClimbRate(AircraftType::Manta, 220.0f);
    info("Manta climb at 220 km/h: %.1f m/s; Viper stall clean %.0f km/h", d(mantaClimb), d(measureStallSpeed(AircraftType::Viper, FlapSetting::Up)));
}

void testStallGlideEnergy() {
    section("Stall, recovery, glide and energy [fixture: aircraft placed in the air]");
    const World& w = *g_world;
    // --- Stall and recovery ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 3000.0f, 1500.0f), 0.0f, 62.0f, 0.0f);
        float t = 0.0f, integral = 0.0f, stallIas = 0.0f, pitchAtStall = 0.0f;
        bool stalled = false, finite = true;
        for (int i = 0; i < 120 * 200 && !stalled; ++i) {
            a.input.throttle = 0.02f;
            float err = clampf((1500.0f - a.pos.y) * 0.3f, -4.0f, 4.0f) - a.vel.y;
            integral = clampf(integral + err * kPhysicsDt * 0.03f, -0.6f, 0.9f);
            a.input.pitch = clampf(err * 0.10f + integral - a.omega.x * 0.7f, -1.0f, 1.0f);
            a.input.roll = holdBank(a, 0.0f);
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            finite = finite && finiteAircraft(a);
            if (t > 15.0f && a.stall > 0.25f && (a.loadFactor < 0.90f || a.vel.y < -2.0f)) { stalled = true; stallIas = kmh(a.ias); pitchAtStall = deg(aircraftPitch(a)); }
        }
        // Hold the stick fully back with the ailerons centered: the aircraft must not keep flying level.
        float altitudeAtStall = a.pos.y, peakStall = 0.0f, minPitch = 90.0f, maxBank = 0.0f, sinkSum = 0.0f, minLoad = 9.0f, peakAoa = 0.0f;
        int n = 0;
        for (int i = 0; i < 120 * 4; ++i) {
            a.input.throttle = 0.02f;
            a.input.pitch = 1.0f;
            a.input.roll = 0.0f;
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            finite = finite && finiteAircraft(a);
            peakStall = maxf(peakStall, a.stall);
            peakAoa = maxf(peakAoa, deg(a.aoa));
            minPitch = minf(minPitch, deg(aircraftPitch(a)));
            maxBank = maxf(maxBank, absf(deg(aircraftBank(a))));
            minLoad = minf(minLoad, a.loadFactor);
            if (i >= 120 * 2) { sinkSum += -a.vel.y; ++n; }
        }
        float meanSink = sinkSum / static_cast<float>(n);
        check("stall develops with the stick held back", stalled && peakStall > 0.6f && meanSink > 3.0f && minPitch < pitchAtStall - 4.0f && minLoad < 0.85f,
              "stall at %.0f km/h; full back stick for 4 s: stall indication %.2f (buffet), angle of attack up to %.0f deg, sink %.1f m/s over the last 2 s, nose drops from %.1f to %.1f deg, bank excursion %.0f deg, lowest load factor %.2f",
              d(stallIas), d(peakStall), d(peakAoa), d(meanSink), d(pitchAtStall), d(minPitch), d(maxBank), d(minLoad));
        // Recovery: stick forward to reduce the angle of attack, full power, wings level, then ease out of the dive.
        float recoverStart = t;
        bool flying = false;
        float lowest = a.pos.y;
        int stage = 0;
        for (int i = 0; i < 120 * 30 && !flying; ++i) {
            a.input.throttle = 1.0f;
            float ias = kmh(a.ias);
            if (stage == 0) {
                a.input.pitch = -0.35f;
                a.input.roll = 0.0f;
                if (a.stall < 0.05f && ias > 165.0f) stage = 1;
            } else if (stage == 1) {
                a.input.pitch = 0.0f;
                a.input.roll = holdBank(a, 0.0f);
                if (absf(aircraftBank(a)) < 0.3f && ias > 185.0f) stage = 2;
            } else {
                a.input.pitch = clampf((0.04f - aircraftPitch(a)) * 1.6f - a.omega.x * 0.9f, -0.3f, 0.4f);
                a.input.roll = holdBank(a, 0.0f);
            }
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            finite = finite && finiteAircraft(a);
            lowest = minf(lowest, a.pos.y);
            if (stage == 2 && ias > 190.0f && a.vel.y > -0.5f && a.stall < 0.1f) flying = true;
        }
        check("stall recovery", flying && finite && altitudeAtStall - lowest < 450.0f, "level flight at %.0f km/h regained %.1f s after lowering the nose and adding power, %.0f m lost from the stall",
              d(kmh(a.ias)), d(t - recoverStart), d(altitudeAtStall - lowest));
    }
    // --- Glide with a dead engine ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 2000.0f, 1500.0f), 0.0f, 56.0f, 0.0f);
        a.integrity[CompEngine0] = 0.0f;
        float t = 0.0f, startAltitude = 0.0f, airDistance = 0.0f, thrustMax = 0.0f;
        bool finite = true;
        for (int i = 0; i < 120 * 60; ++i) {
            a.input.throttle = 1.0f; // the lever position must not matter with a dead engine
            float err = (kmh(a.ias) - 200.0f) / 3.6f;
            float pitchTarget = clampf(-0.08f + err * 0.03f, -0.4f, 0.2f);
            a.input.pitch = clampf((pitchTarget - aircraftPitch(a)) * 5.0f - a.omega.x, -1.0f, 1.0f);
            a.input.roll = holdBank(a, 0.0f);
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            finite = finite && finiteAircraft(a);
            if (i == 120 * 15) startAltitude = a.pos.y;
            if (i >= 120 * 15) {
                Vec3 airVel = a.vel - windVelocity();
                airDistance += length(Vec3{airVel.x, 0.0f, airVel.z}) * kPhysicsDt;
                thrustMax = maxf(thrustMax, a.engineThrust[0]);
            }
        }
        float ratio = airDistance / maxf(startAltitude - a.pos.y, 1.0f);
        check("glide with a dead engine", finite && a.flyable() && !a.destroyedCounted && thrustMax <= 1.0f && ratio > 6.0f && ratio < 16.0f,
              "at 200 km/h the aircraft covers %.1f m per meter of height lost, thrust %.0f N, still controllable and not counted as destroyed", d(ratio), d(thrustMax));
    }
    // --- Energy: without thrust the energy relative to the air mass must never grow ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 2500.0f, 2500.0f), 0.0f, 110.0f, 0.0f);
        a.integrity[CompEngine0] = 0.0f;
        float t = 0.0f, lowestEnergy = airEnergy(a), startEnergy = lowestEnergy, worstRise = 0.0f;
        bool finite = true;
        Rng rng(7);
        float pitchCmd = 0.0f, rollCmd = 0.0f, yawCmd = 0.0f, hold = 0.0f;
        for (int i = 0; i < 120 * 60 && a.pos.y > 300.0f; ++i) {
            hold -= kPhysicsDt;
            if (hold <= 0.0f) {
                // A new arbitrary stick position every 0.4 to 2.5 s: pull-ups, pushovers, rolls, slips, stalls.
                pitchCmd = rng.range(-0.6f, 1.0f);
                rollCmd = rng.range(-1.0f, 1.0f);
                yawCmd = rng.range(-1.0f, 1.0f);
                hold = rng.range(0.4f, 2.5f);
            }
            a.input.throttle = 0.0f;
            a.input.pitch = pitchCmd;
            a.input.roll = rollCmd;
            a.input.yaw = yawCmd;
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            finite = finite && finiteAircraft(a);
            float e = airEnergy(a);
            worstRise = maxf(worstRise, e - lowestEnergy);
            lowestEnergy = minf(lowestEnergy, e);
        }
        // Tolerance: 0.1 % of the initial specific energy (about 3 m of height) for integration error.
        float tolerance = 0.001f * startEnergy;
        check("no energy gain without thrust", finite && worstRise < tolerance,
              "arbitrary maneuvers for %.0f s with a dead engine: largest rise above the running minimum %.2f J/kg (tolerance %.1f J/kg), energy fell from %.0f to %.0f J/kg", d(t),
              d(worstRise), d(tolerance), d(startEnergy), d(airEnergy(a)));
    }
    // --- Energy: with full power the gain is bounded by the engine ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 2500.0f, 300.0f), 0.0f, 80.0f, 1.0f);
        float t = 0.0f, worstRate = 0.0f;
        std::vector<float> history;
        for (int i = 0; i < 120 * 40; ++i) {
            a.input.throttle = 1.0f;
            a.input.pitch = holdAltitude(a, 300.0f);
            a.input.roll = holdBank(a, 0.0f);
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            keepOverWater(a);
            history.push_back(airEnergy(a));
            if (history.size() > 120) worstRate = maxf(worstRate, history.back() - history[history.size() - 121]);
        }
        const AircraftSpec& s = aircraftSpec(AircraftType::Kestrel);
        float limit = s.engines[0].maxPower / s.mass;
        check("energy gain bounded by engine power", worstRate < limit && worstRate > 20.0f, "largest gain over any one second at full throttle %.0f W/kg, engine limit %.0f W/kg", d(worstRate),
              d(limit));
    }
    // --- Robustness: arbitrary inputs and unusual attitudes for all three aircraft ---
    {
        bool finite = true;
        int steps = 0;
        const AircraftType types[3] = {AircraftType::Kestrel, AircraftType::Viper, AircraftType::Manta};
        for (int k = 0; k < 3; ++k) {
            for (int variant = 0; variant < 4; ++variant) {
                Aircraft a = makeAirborne(types[k], enu(0.0f, 3000.0f, 2200.0f), 0.0f, variant == 1 ? 0.0f : 95.0f, 0.7f);
                if (variant == 1) { a.rot = quatFromHeadingPitchBank(0.0f, 1.4f, 0.0f); a.vel = Vec3{0.0f, 0.5f, 0.0f}; }           // tail slide from zero airspeed
                if (variant == 2) { a.rot = quatFromHeadingPitchBank(1.0f, -0.3f, kPi); a.omega = Vec3{1.5f, 2.5f, -4.0f}; }      // inverted and tumbling
                if (variant == 3) { a.vel = a.vel * 2.6f; }                                                                        // far above the level speed
                Rng rng(static_cast<uint64_t>(100 + k * 10 + variant));
                float t = 0.0f, hold = 0.0f;
                for (int i = 0; i < 120 * 45 && a.active() && a.pos.y > 200.0f; ++i) {
                    hold -= kPhysicsDt;
                    if (hold <= 0.0f) {
                        a.input.pitch = rng.range(-1.0f, 1.0f);
                        a.input.roll = rng.range(-1.0f, 1.0f);
                        a.input.yaw = rng.range(-1.0f, 1.0f);
                        a.input.throttle = rng.next01();
                        hold = rng.range(0.2f, 2.0f);
                    }
                    aircraftStep(a, w, kPhysicsDt, t);
                    t += kPhysicsDt;
                    finite = finite && finiteAircraft(a);
                    ++steps;
                }
            }
        }
        check("no NaN or infinity under arbitrary inputs", finite, "%d physics steps over 12 runs (three aircraft; normal flight, tail slide from zero airspeed, inverted tumble, overspeed)", steps);
    }
    // --- Drag of gear and flaps ---
    {
        float speeds[3] = {0.0f, 0.0f, 0.0f};
        for (int cfg = 0; cfg < 3; ++cfg) {
            Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 3000.0f, 300.0f), 0.0f, 80.0f, 0.55f);
            if (cfg >= 1) { a.gearDown = true; a.gearPos = 1.0f; }
            if (cfg == 2) { a.flapSetting = FlapSetting::Landing; a.flapPos = 1.0f; }
            float t = 0.0f;
            for (int i = 0; i < 120 * 80; ++i) {
                a.input.throttle = 0.55f;
                a.input.pitch = holdAltitude(a, 300.0f);
                a.input.roll = holdBank(a, 0.0f);
                aircraftStep(a, w, kPhysicsDt, t);
                t += kPhysicsDt;
                keepOverWater(a);
            }
            speeds[cfg] = kmh(a.ias);
        }
        check("gear and flaps add drag", speeds[1] < speeds[0] - 8.0f && speeds[2] < speeds[1] - 8.0f, "level speed at 55%% throttle: clean %.0f km/h, gear down %.0f km/h, gear and LANDING flaps %.0f km/h",
              d(speeds[0]), d(speeds[1]), d(speeds[2]));
    }
}

void testImpacts() {
    section("Touchdown, impacts and collision with the world [fixture: aircraft placed near the surface]");
    const World& w = *g_world;
    // --- Hard touchdown: excessive sink rate produces a hard-landing event and a bounce ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, -300.0f, kRunwayAltitude + 2.7f), 0.0f, 40.0f, 0.0f);
        a.gearDown = true;
        a.gearPos = 1.0f;
        a.flapSetting = FlapSetting::Landing;
        a.flapPos = 1.0f;
        a.rot = quatFromHeadingPitchBank(0.0f, 5.0f * kDegToRad, 0.0f);
        a.vel = Vec3{0.0f, -6.2f, -40.0f};
        float t = 0.0f, firstSink = 0.0f;
        int touchdowns = 0;
        uint32_t events = 0;
        bool finite = true, airborneAgain = false;
        for (int i = 0; i < 120 * 12; ++i) {
            a.input.throttle = 0.0f;
            a.input.pitch = touchdowns > 0 ? clampf((6.0f * kDegToRad - aircraftPitch(a)) * 4.0f - a.omega.x * 0.8f, -1.0f, 1.0f) : 0.0f; // no flare
            a.input.roll = holdBank(a, 0.0f);
            a.input.brake = touchdowns > 0 && a.weightOnWheels;
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            events |= a.events;
            finite = finite && finiteAircraft(a);
            if (a.events & EvTouchdown) {
                if (touchdowns == 0) firstSink = a.eventSinkRate;
                ++touchdowns;
            }
            if (touchdowns > 0 && !a.wheelContact[0] && !a.wheelContact[1] && a.agl > 2.2f) airborneAgain = true;
        }
        check("hard touchdown", finite && firstSink > 3.0f && (events & EvHardLanding) != 0 && (airborneAgain || (events & EvGearCollapse) != 0) && (events & (EvCrashGround | EvCrashWater)) == 0,
              "first contact at %.1f m/s sink: hard-landing event, %s, %d touchdown events", d(firstSink), (events & EvGearCollapse) ? "gear collapsed" : "the aircraft bounced back into the air",
              touchdowns);
    }
    // --- Gentle belly landing on level ground: a sliding wreck that only loses energy ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, -400.0f, kRunwayAltitude + 2.6f), 0.0f, 42.0f, 0.0f);
        a.rot = quatFromHeadingPitchBank(0.0f, 4.0f * kDegToRad, 0.0f);
        a.vel = Vec3{0.0f, -1.0f, -42.0f};
        float t = 0.0f, contactEnergy = -1.0f, worstRise = 0.0f, lowest = 0.0f, slide = 0.0f, contactNorth = 0.0f;
        uint32_t events = 0;
        bool finite = true;
        int crashEvents = 0;
        for (int i = 0; i < 120 * 40; ++i) {
            a.input = ControlInput{};
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            events |= a.events;
            if (a.events & (EvCrashGround | EvCrashWater | EvCrashBuilding)) ++crashEvents;
            finite = finite && isFinite(a.pos) && isFinite(a.vel);
            if ((a.events & EvBellyContact) && contactEnergy < 0.0f) { contactEnergy = aircraftSpecificEnergy(a); lowest = contactEnergy; contactNorth = -a.pos.z; }
            if (contactEnergy >= 0.0f) {
                float e = aircraftSpecificEnergy(a);
                worstRise = maxf(worstRise, e - lowest);
                lowest = minf(lowest, e);
            }
        }
        slide = -a.pos.z - contactNorth;
        check("gentle belly landing", finite && (events & EvBellyContact) != 0 && crashEvents == 0 && a.state == AircraftState::Wreck && length(a.vel) < 0.2f && worstRise < 3.0f && slide > 30.0f,
              "wheels-up contact at 151 km/h and 1 m/s sink: sliding wreck, %.0f m slide to rest, largest energy rise after contact %.2f J/kg", d(slide), d(worstRise));
    }
    // --- High-energy impacts ---
    auto crash = [&](Vec3 pos, Vec3 vel, uint32_t expected, const char* name, const char* text) {
        Aircraft a = makeAirborne(AircraftType::Kestrel, pos, headingOf(vel), length(vel), 0.5f);
        a.rot = quatLookRotation(normalize(vel), Vec3{0.0f, 1.0f, 0.0f});
        a.prevRot = a.rot;
        a.vel = vel;
        float t = 0.0f, lowestClearance = 1e9f;
        int count = 0;
        uint32_t events = 0;
        for (int i = 0; i < 120 * 8; ++i) {
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            events |= a.events;
            if (a.events & (EvCrashGround | EvCrashWater | EvCrashBuilding | EvDitch)) ++count;
            if (a.active()) lowestClearance = minf(lowestClearance, a.pos.y - w.surfaceHeight(a.pos.x, a.pos.z));
        }
        check(name, (events & expected) != 0 && count == 1 && lowestClearance > -3.0f, "%s: event raised exactly once, deepest penetration below the surface %.2f m", text,
              d(maxf(0.0f, -lowestClearance)));
    };
    crash(enu(0.0f, -200.0f, kRunwayAltitude + 150.0f), Vec3{0.0f, -60.0f, -104.0f}, EvCrashGround, "high-energy ground impact", "30 degree dive at 432 km/h into the airfield");
    crash(enu(0.0f, 3500.0f, 400.0f), Vec3{0.0f, -250.0f, -20.0f}, EvCrashWater, "high-speed water impact without tunneling", "vertical dive at 900 km/h (2.1 m per physics step) into the sea");
    crash(enu(0.0f, 3500.0f, 600.0f), Vec3{0.0f, -330.0f, 0.0f}, EvCrashWater, "very high-speed water impact", "1,190 km/h straight down");
    {
        // A hangar: fly level into the middle of its wall.
        const BoxCollider* hangar = nullptr;
        for (const BoxCollider& c : w.colliders())
            if (c.kind == SceneryKind::Hangar) { hangar = &c; break; }
        if (hangar) {
            Vec3 target = hangar->center;
            crash(Vec3{target.x + 160.0f, target.y, target.z}, Vec3{-75.0f, 0.0f, 0.0f}, EvCrashBuilding, "collision with a building", "level flight at 270 km/h into a hangar");
        } else {
            check("collision with a building", false, "no hangar collider found");
        }
    }
    // --- Low-energy water landing ---
    {
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 3500.0f, 3.2f), 0.0f, 40.0f, 0.0f);
        a.rot = quatFromHeadingPitchBank(0.0f, 5.0f * kDegToRad, 0.0f);
        a.vel = Vec3{0.0f, -1.0f, -40.0f};
        float t = 0.0f;
        uint32_t events = 0;
        for (int i = 0; i < 120 * 6; ++i) {
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
            events |= a.events;
        }
        check("low-energy ditching differs from a crash", (events & EvDitch) != 0 && (events & EvCrashWater) == 0, "144 km/h and 1 m/s sink onto the sea raises the ditching event, not the crash event");
    }
}

// ---------------------------------------------------------------------------------------------------
// 4. Frame-rate independence
// ---------------------------------------------------------------------------------------------------
struct ReplayResult {
    uint64_t digest = 0, ticks = 0, dropped = 0;
    Vec3 pos;
    float speed = 0.0f, heading = 0.0f, pitch = 0.0f, bank = 0.0f, damage = 0.0f;
    int ammunition = 0, rockets = 0, kills = 0, score = 0, frames = 0;
    MissionPhase phase = MissionPhase::Ready;
    std::string lastMessage;
    bool wave1 = false;
    float enemyDamage = 0.0f;
};

ReplayResult summarize(const Sim& sim, uint64_t ticks, uint64_t dropped, int frames) {
    ReplayResult r;
    const Aircraft& p = sim.player();
    r.digest = simDigest(sim);
    r.ticks = ticks;
    r.dropped = dropped;
    r.frames = frames;
    r.pos = p.pos;
    r.speed = length(p.vel);
    r.heading = aircraftHeading(p);
    r.pitch = aircraftPitch(p);
    r.bank = aircraftBank(p);
    r.damage = p.damageTaken;
    for (int g = 0; g < p.spec->gunCount; ++g) r.ammunition += p.ammo[g];
    r.rockets = p.rocketsLeft;
    r.kills = sim.mission.kills;
    r.score = sim.mission.score;
    r.phase = sim.mission.phase;
    r.lastMessage = sim.mission.eventMessage;
    r.wave1 = sim.mission.wave1Spawned;
    for (int i = 1; i < kMaxAircraft; ++i) r.enemyDamage += sim.aircraft[static_cast<size_t>(i)].damageTaken;
    return r;
}

// Replays a key schedule (one entry per physics tick) at a simulated frame rate through the same
// accumulator the game loop uses. Optionally inserts a pause or one long frame.
ReplayResult replaySchedule(const std::vector<uint32_t>& schedule, double frameSeconds, uint64_t pauseAtTick, int pauseFrames, uint64_t longFrameAtTick, double longFrameSeconds) {
    Sim sim;
    sim.init(g_world);
    FixedStepper stepper;
    uint64_t tick = 0;
    int frames = 0;
    bool pauseDone = pauseFrames <= 0, longDone = longFrameSeconds <= 0.0;
    while (tick < schedule.size()) {
        ++frames;
        if (!pauseDone && tick >= pauseAtTick) {
            // Paused: frames keep coming but no time reaches the simulation.
            for (int i = 0; i < pauseFrames; ++i) ++frames;
            pauseDone = true;
        }
        double dt = frameSeconds;
        if (!longDone && tick >= longFrameAtTick) { dt = longFrameSeconds; longDone = true; }
        int n = stepper.advance(dt);
        for (int k = 0; k < n && tick < schedule.size(); ++k) {
            PlayerInput in;
            in.bits = schedule[static_cast<size_t>(tick)];
            sim.step(in);
            ++tick;
        }
    }
    return summarize(sim, tick, stepper.droppedTicks, frames);
}

void testFrameRateIndependence() {
    section("Frame-rate independence [keys: one recorded key schedule per physics tick, replayed at several frame rates]");
    // Record 150 s of the automated test pilot's key bits: takeoff, gear, flaps, the first fighters, gunfire.
    std::vector<uint32_t> schedule;
    ReplayResult reference;
    float highestPoint = 0.0f;
    {
        Sim sim;
        sim.init(g_world);
        PilotBot bot;
        for (int i = 0; i < 120 * 150; ++i) {
            PlayerInput in = bot.update(sim);
            // The weapons are part of the schedule whatever the pilot decides later: one second of gun
            // fire and one rocket shortly after the takeoff, long before the first fighters arrive.
            if (i >= 120 * 30 && i < 120 * 31) in.bits |= InFire;
            if (i == 120 * 32) in.bits |= InRocket;
            schedule.push_back(in.bits);
            sim.step(in);
            highestPoint = maxf(highestPoint, sim.player().pos.y);
        }
        reference = summarize(sim, schedule.size(), 0, 0);
    }
    info("schedule: %zu ticks; reference end state: position (E %.1f, N %.1f, alt %.1f), %.1f km/h, heading %.1f, ammunition %d, damage taken %.0f, enemy damage %.0f, phase %s, last message \"%s\"",
         schedule.size(), d(reference.pos.x), d(-reference.pos.z), d(reference.pos.y), d(kmh(reference.speed)), d(deg(reference.heading)), reference.ammunition, d(reference.damage),
         d(reference.enemyDamage), missionPhaseName(reference.phase), reference.lastMessage.c_str());
    // The schedule is a fair fight, so it may end with the aircraft shot down; that is a valid end state for
    // the comparison as well. What matters is that the keys flew the aircraft, fired the guns and reached the fight.
    check("the schedule exercises flight, weapons and mission events", reference.wave1 && reference.ammunition < 1600 && highestPoint > 100.0f,
          "took off and climbed to %.0f m, first wave active, %d rounds fired, mission phase %s at the end", d(highestPoint), 1600 - reference.ammunition,
          missionPhaseName(reference.phase));
    // Tolerance: none. Physics, weapon cadence and mission timers advance only in whole 1/120 s ticks and the
    // keys are scheduled by tick, so every end state must be identical bit for bit.
    const double rates[3] = {30.0, 60.0, 144.0};
    for (double rate : rates) {
        ReplayResult r = replaySchedule(schedule, 1.0 / rate, 0, 0, 0, 0.0);
        bool same = r.digest == reference.digest && r.ticks == reference.ticks && distance(r.pos, reference.pos) == 0.0f && r.speed == reference.speed && r.heading == reference.heading &&
                    r.pitch == reference.pitch && r.bank == reference.bank && r.ammunition == reference.ammunition && r.rockets == reference.rockets && r.damage == reference.damage &&
                    r.kills == reference.kills && r.score == reference.score && r.phase == reference.phase && r.lastMessage == reference.lastMessage && r.enemyDamage == reference.enemyDamage;
        std::string name = formatString("identical end state at a simulated %.0f FPS", rate);
        check(name.c_str(), same, "%d frames, %llu ticks, position difference %.6f m, speed difference %.6f m/s, attitude difference %.6f rad, ammunition %d, damage %.0f, tolerance 0 (exact)", r.frames,
              static_cast<unsigned long long>(r.ticks), d(distance(r.pos, reference.pos)), d(absf(r.speed - reference.speed)),
              d(absf(r.heading - reference.heading) + absf(r.pitch - reference.pitch) + absf(r.bank - reference.bank)), r.ammunition, d(r.damage));
    }
    {
        ReplayResult r = replaySchedule(schedule, 1.0 / 60.0, 5000, 600, 0, 0.0);
        check("a pause does not change the result", r.digest == reference.digest && r.dropped == 0, "600 paused frames inserted at tick 5000: end state identical, %d frames in total", r.frames);
    }
    {
        ReplayResult r = replaySchedule(schedule, 1.0 / 60.0, 0, 0, 7000, 2.0);
        check("a long frame is bounded and reported", r.digest == reference.digest && r.dropped >= 228 && r.dropped <= 231, "one 2.0 s frame at tick 7000: %d ticks run in that frame, %llu ticks dropped and counted, end state identical",
              FixedStepper::kMaxTicksPerFrame, static_cast<unsigned long long>(r.dropped));
    }
    {
        // Restart determinism: the same keys after a restart reproduce the same flight.
        Sim sim;
        sim.init(g_world);
        for (int i = 0; i < 120 * 40; ++i) {
            PlayerInput in;
            in.bits = schedule[static_cast<size_t>(i)];
            sim.step(in);
        }
        PlayerInput restart;
        restart.bits = InRestart;
        sim.step(restart);
        bool resetOk = sim.mission.phase == MissionPhase::Ready && sim.tick == 0 && sim.throttleLever == 0.0f && sim.livingEnemies() == 0 && sim.player().ammo[0] == 400 &&
                       sim.liveBullets == 0 && sim.liveDebris == 0;
        for (size_t i = 0; i < schedule.size(); ++i) {
            PlayerInput in;
            in.bits = schedule[i];
            sim.step(in);
        }
        check("restart resets the session and reproduces the flight", resetOk && simDigest(sim) == reference.digest,
              "after Restart Mission: READY, tick 0, throttle 0, full ammunition, no enemies, projectiles or debris; replaying the keys gives the identical end state");
    }
}

// ---------------------------------------------------------------------------------------------------
// 5. Weapons, hits and damage
// ---------------------------------------------------------------------------------------------------
// Level flight over the sea with ordinary keys plus the given extra key bits.
void flyLevelKeys(Sim& sim, FlightControlState& control, uint32_t extraBits, float altitude) {
    const Aircraft& p = sim.player();
    SteerRequest req;
    // A racetrack along the channel: keep the present direction, turn back near either end.
    float north = -p.pos.z;
    float along = p.vel.z <= 0.0f ? 1.0f : -1.0f;
    if (north > 7500.0f) along = -1.0f;
    if (north < 500.0f) along = 1.0f;
    req.dir = Vec3{-p.pos.x * 0.0004f, clampf((altitude - p.pos.y) * 0.004f, -0.15f, 0.15f), -along};
    req.speed = 100.0f;
    req.maxG = 2.5f;
    req.maxBank = 35.0f * kDegToRad;
    PlayerInput in;
    in.bits = keysToward(sim, req, control) | extraBits;
    sim.step(in);
}

float totalIntegrity(const Aircraft& a) {
    float sum = 0.0f;
    for (int c = 0; c < CompCount; ++c) sum += a.integrity[c];
    return sum;
}

// Moves every active aircraft along its velocity without physics (kinematic fixture).
void kinematicAdvance(Sim& sim) {
    for (Aircraft& a : sim.aircraft) {
        if (!a.active()) continue;
        a.prevPos = a.pos;
        a.prevRot = a.rot;
        a.pos += a.vel * kPhysicsDt;
    }
}

// Puts a target aircraft into a slot as a passive kinematic body (its pilot stays inactive).
Aircraft& placeTarget(Sim& sim, int slot, AircraftType type, Vec3 pos, float heading, Vec3 vel) {
    sim.spawnEnemy(slot, type, AiRole::Lead, pos, heading, length(vel));
    Aircraft& t = sim.aircraft[static_cast<size_t>(slot)];
    t.rot = quatFromHeadingPitchBank(heading, 0.0f, 0.0f);
    t.prevRot = t.rot;
    t.vel = vel;
    t.prevPos = t.pos;
    sim.pilots[static_cast<size_t>(slot)].state = AiState::Inactive;
    return t;
}

struct AlignedShot {
    bool hit = false;
    int component = -1;
    float damage = 0.0f;
    bool roundStillFlying = false;
    int decals = 0;
};

// [fixture] One round on a path that passes through a chosen point of a moving target in the middle of
// a physics step. The round's own path (drag and gravity included) is flown first without the target so
// that the target can be placed exactly; the hit test itself is the game's swept test.
AlignedShot fireAlignedRound(AircraftType type, Vec3 bodyPoint, Vec3 roundDir, float targetHeading, Vec3 targetVel) {
    const int hitTick = 30;
    const Vec3 muzzle = enu(0.0f, 3600.0f, 1400.0f);
    Vec3 roundVel = normalize(roundDir) * kGunMuzzleSpeed;
    Vec3 before{}, after{};
    {
        Sim probe;
        probe.init(g_world);
        Bullet& b = probe.bullets[0];
        b = Bullet{};
        b.active = true;
        b.owner = 0;
        b.pos = b.prevPos = muzzle;
        b.vel = roundVel;
        for (int i = 0; i < hitTick; ++i) probe.stepBullets(kPhysicsDt);
        before = b.prevPos;
        after = b.pos;
    }
    Vec3 mid = (before + after) * 0.5f;
    Sim sim;
    sim.init(g_world);
    PlayerInput start;
    start.bits = InStart;
    sim.step(start);
    aircraftPlaceAirborne(sim.player(), enu(0.0f, 1500.0f, 1400.0f), 0.0f, 90.0f, 0.5f); // the shooter, far away
    Quat rot = quatFromHeadingPitchBank(targetHeading, 0.0f, 0.0f);
    // The body point must be at 'mid' halfway through step number hitTick.
    Vec3 targetAtHit = mid - rotate(rot, bodyPoint);
    Vec3 targetStart = targetAtHit - targetVel * ((static_cast<float>(hitTick) - 0.5f) * kPhysicsDt);
    Aircraft& t = placeTarget(sim, 1, type, targetStart, targetHeading, targetVel);
    float integrityBefore[CompCount];
    for (int c = 0; c < CompCount; ++c) integrityBefore[c] = t.integrity[c];
    Bullet& b = sim.bullets[0];
    b = Bullet{};
    b.active = true;
    b.owner = 0;
    b.pos = b.prevPos = muzzle;
    b.vel = roundVel;
    for (int i = 0; i < hitTick + 3; ++i) {
        kinematicAdvance(sim);
        sim.stepBullets(kPhysicsDt);
    }
    AlignedShot r;
    for (int c = 0; c < CompCount; ++c) {
        float lost = integrityBefore[c] - t.integrity[c];
        if (lost > 0.0f) { r.hit = true; r.component = c; r.damage += lost; }
    }
    r.roundStillFlying = b.active;
    r.decals = sim.decalCount[1];
    return r;
}

const HitVolume* findVolume(const AircraftSpec& s, Component c) {
    for (int i = 0; i < s.hitVolumeCount; ++i)
        if (s.hitVolumes[static_cast<size_t>(i)].component == c && s.hitVolumes[static_cast<size_t>(i)].control == ControlKind::None) return &s.hitVolumes[static_cast<size_t>(i)];
    return nullptr;
}

// Distance from a body-frame point to the nearest hit volume of an aircraft design.
float clearanceFromVolumes(const AircraftSpec& s, Vec3 p) {
    float best = 1e9f;
    for (int i = 0; i < s.hitVolumeCount; ++i) {
        const HitVolume& hv = s.hitVolumes[static_cast<size_t>(i)];
        Vec3 q = vmax(vabs(p - hv.center) - hv.half, Vec3{0.0f, 0.0f, 0.0f});
        best = minf(best, length(q));
    }
    return best;
}

void testGuns() {
    section("Guns [keys for cadence and ammunition; fixture for convergence and single-round hit tests]");
    // --- Cadence: exactly one second of trigger ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 3000.0f, 1500.0f), 0.0f, 100.0f, 0.6f);
        holdWaves(sim);
        FlightControlState control;
        for (int i = 0; i < 240; ++i) flyLevelKeys(sim, control, 0, 1500.0f);
        const Aircraft& p = sim.player();
        int tracers = 0, newRounds = 0;
        for (int i = 0; i < 120; ++i) {
            flyLevelKeys(sim, control, InFire, 1500.0f);
            for (const Bullet& b : sim.bullets) {
                if (b.active && b.age <= kPhysicsDt * 1.5f) { ++newRounds; if (b.tracer) ++tracers; }
            }
        }
        for (int i = 0; i < 30; ++i) flyLevelKeys(sim, control, 0, 1500.0f);
        bool perGun = p.ammo[0] == 388 && p.ammo[1] == 388 && p.ammo[2] == 388 && p.ammo[3] == 388;
        check("gun cadence", p.roundsFired == 48 && newRounds == 48 && perGun, "1.000 s of trigger: %d rounds from four guns (12 per second per gun), ammunition %d/%d/%d/%d", p.roundsFired,
              p.ammo[0], p.ammo[1], p.ammo[2], p.ammo[3]);
        check("one tracer every fifth round", tracers == 8, "%d tracers among 48 rounds (rounds 5 and 10 of each gun)", tracers);
        // --- Ammunition limit ---
        int ticks = 0;
        while (p.roundsFired < 1600 && ticks < 120 * 60) { flyLevelKeys(sim, control, InFire, 1500.0f); ++ticks; }
        int firedAtEmpty = p.roundsFired;
        for (int i = 0; i < 240; ++i) flyLevelKeys(sim, control, InFire, 1500.0f);
        check("ammunition limit", firedAtEmpty == 1600 && p.roundsFired == 1600 && p.ammo[0] + p.ammo[1] + p.ammo[2] + p.ammo[3] == 0 && !sim.missionOver(),
              "1,600 rounds in total, empty after %.1f s of fire in all, the trigger then produces nothing; rockets remain so the mission continues", d(static_cast<float>(ticks + 120) * kPhysicsDt));
    }
    // --- Convergence at 300 m ---
    {
        Sim sim;
        sim.init(g_world);
        PlayerInput start;
        start.bits = InStart;
        sim.step(start);
        Aircraft& p = sim.player();
        aircraftPlaceAirborne(p, enu(0.0f, 3000.0f, 1500.0f), 0.0f, 0.0f, 0.5f);
        p.rot = quatFromHeadingPitchBank(0.0f, 0.0f, 0.0f);
        p.prevRot = p.rot;
        p.vel = Vec3{};
        std::vector<int> side(static_cast<size_t>(kMaxBullets), 0);
        double sum100[2] = {0.0, 0.0}, sum300[2] = {0.0, 0.0}, sumY300 = 0.0;
        int n100[2] = {0, 0}, n300[2] = {0, 0};
        for (int i = 0; i < 120 * 4; ++i) {
            p.input.fire = i < 240;
            kinematicAdvance(sim);
            sim.stepWeapons(kPhysicsDt);
            for (size_t k = 0; k < sim.bullets.size(); ++k) {
                const Bullet& b = sim.bullets[k];
                if (!b.active) continue;
                if (b.age <= kPhysicsDt * 1.5f) side[k] = b.prevPos.x < p.pos.x ? 0 : 1;
                for (int plane = 0; plane < 2; ++plane) {
                    float z = p.pos.z - (plane == 0 ? 100.0f : 300.0f);
                    if (b.prevPos.z > z && b.pos.z <= z) {
                        float f = (b.prevPos.z - z) / (b.prevPos.z - b.pos.z);
                        Vec3 at = lerp(b.prevPos, b.pos, f);
                        if (plane == 0) { sum100[side[k]] += static_cast<double>(at.x - p.pos.x); ++n100[side[k]]; }
                        else { sum300[side[k]] += static_cast<double>(at.x - p.pos.x); ++n300[side[k]]; sumY300 += static_cast<double>(at.y - p.pos.y); }
                    }
                }
            }
        }
        float sep100 = static_cast<float>(sum100[1] / maxf(1.0f, static_cast<float>(n100[1])) - sum100[0] / maxf(1.0f, static_cast<float>(n100[0])));
        float sep300 = static_cast<float>(sum300[1] / maxf(1.0f, static_cast<float>(n300[1])) - sum300[0] / maxf(1.0f, static_cast<float>(n300[0])));
        float y300 = static_cast<float>(sumY300 / maxf(1.0f, static_cast<float>(n300[0] + n300[1])));
        check("gun convergence", n300[0] == 48 && n300[1] == 48 && sep100 > 1.5f && absf(sep300) < 0.5f && absf(y300) < 0.6f,
              "left and right gun streams are %.2f m apart at 100 m and %.2f m apart at 300 m; mean height at 300 m is %+.2f m from the sight line (gravity drop included)", d(sep100), d(sep300),
              d(y300));
        Vec3 cp = sim.convergencePoint(p);
        check("gunsight reference point", absf(distance(cp, p.pos) - 300.0f) < 0.01f, "convergence point %.1f m ahead on the aircraft's longitudinal axis", d(distance(cp, p.pos)));
    }
    // --- Single rounds against a fast crossing target ---
    {
        const AircraftSpec& s = aircraftSpec(AircraftType::Viper);
        const HitVolume* wing = findVolume(s, CompWingL);
        Vec3 dir{0.0f, 0.6f, -0.8f};                     // the round climbs toward the north
        Vec3 targetVel{150.0f, 0.0f, 0.0f};              // the target crosses toward the east at 540 km/h
        if (wing) {
            AlignedShot hit = fireAlignedRound(AircraftType::Viper, wing->center, dir, kHalfPi, targetVel);
            check("high-speed hit on a moving wing", hit.hit && hit.component == CompWingL && absf(hit.damage - kGunDamage) < 0.01f && !hit.roundStillFlying && hit.decals == 1,
                  "round at 820 m/s against a wing crossing at 540 km/h: one hit on the left wing, %.0f damage, round consumed, one bullet-hole mark", d(hit.damage));
            // A head-on round that skims 0.45 m above the upper surface of the outer wing, parallel to the wing plane.
            Vec3 above = wing->center + Vec3{-0.4f * wing->half.x, wing->half.y + 0.45f, 0.0f};
            AlignedShot miss = fireAlignedRound(AircraftType::Viper, above, Vec3{-1.0f, 0.0f, 0.0f}, kHalfPi, targetVel);
            check("near miss", !miss.hit && miss.roundStillFlying && miss.decals == 0,
                  "head-on round at 970 m/s closing speed passing 0.45 m above the wing surface: no damage, the round flies on");
            // A diving target at higher speed.
            AlignedShot dive = fireAlignedRound(AircraftType::Viper, wing->center, Vec3{0.3f, 0.5f, -0.8f}, 0.6f, Vec3{110.0f, -90.0f, -150.0f});
            check("hit on a diving target", dive.hit && dive.component == CompWingL, "target at 754 km/h in a dive: hit on the left wing");
        } else {
            check("high-speed hit on a moving wing", false, "no wing volume found");
        }
        // The gap behind the wing and ahead of the tailplane, outboard of the fuselage.
        const HitVolume* tail = findVolume(s, CompTail);
        Vec3 bestPoint{};
        float bestClear = 0.0f;
        if (wing && tail) {
            for (float z = wing->center.z + wing->half.z + 0.2f; z < tail->center.z; z += 0.1f) {
                for (float x = 0.9f; x < wing->half.x + absf(wing->center.x); x += 0.1f) {
                    Vec3 c{-x, wing->center.y, z};
                    float clear = clearanceFromVolumes(s, c);
                    if (clear > bestClear) { bestClear = clear; bestPoint = c; }
                }
            }
        }
        if (bestClear > 0.25f) {
            AlignedShot gap = fireAlignedRound(AircraftType::Viper, bestPoint, Vec3{0.0f, 1.0f, -0.05f}, kHalfPi, targetVel);
            check("no hit in the empty space between wing, tail and fuselage", !gap.hit && gap.roundStillFlying,
                  "round through body point (%.1f, %.1f, %.1f), %.2f m clear of every collision volume: no damage", d(bestPoint.x), d(bestPoint.y), d(bestPoint.z), d(bestClear));
        } else {
            check("no hit in the empty space between wing, tail and fuselage", false, "no gap wider than 0.25 m found between the volumes");
        }
        info("Viper collision volumes: %d; Kestrel: %d; Manta: %d (fuselage, each wing, tail, each engine and control surfaces)", s.hitVolumeCount,
             aircraftSpec(AircraftType::Kestrel).hitVolumeCount, aircraftSpec(AircraftType::Manta).hitVolumeCount);
    }
    // --- Terrain between shooter and target stops the rounds ---
    {
        const World& w = *g_world;
        // Find a sharp crest on North Island and a pair of points on either side of it.
        Vec3 shooterPos{}, targetPos{};
        bool found = false;
        for (float z = -6600.0f; z < -5200.0f && !found; z += 12.0f) {
            for (float x = 0.0f; x < 2400.0f && !found; x += 12.0f) {
                float h = w.height(x, z);
                if (h < 150.0f) continue;
                for (float sep : {250.0f, 350.0f, 500.0f}) {
                    for (float drop : {15.0f, 30.0f, 50.0f}) {
                        Vec3 a{x, h - drop, z + sep}, b{x, h - drop, z - sep};
                        if (a.y < w.surfaceHeight(a.x, a.z) + 12.0f || b.y < w.surfaceHeight(b.x, b.z) + 12.0f) continue;
                        if (w.terrainLineOfSight(a, b)) continue;
                        shooterPos = a; targetPos = b; found = true;
                        break;
                    }
                    if (found) break;
                }
            }
        }
        auto volley = [&](Vec3 from, Vec3 to, int& roundsHit, float& damage) {
            Sim sim;
            sim.init(g_world);
            PlayerInput start;
            start.bits = InStart;
            sim.step(start);
            Aircraft& p = sim.player();
            aircraftPlaceAirborne(p, from, 0.0f, 0.0f, 0.5f);
            p.vel = Vec3{};
            Aircraft& t = placeTarget(sim, 1, AircraftType::Viper, to, kHalfPi, Vec3{});
            float before = totalIntegrity(t);
            Vec3 lead = to;
            float tof = 0.0f;
            sim.computeLead(p, t, lead, tof);
            p.rot = quatLookRotation(normalize(lead - p.pos), Vec3{0.0f, 1.0f, 0.0f});
            p.prevRot = p.rot;
            for (int i = 0; i < 120 * 5; ++i) {
                p.input.fire = i < 360;
                kinematicAdvance(sim);
                sim.stepWeapons(kPhysicsDt);
            }
            roundsHit = p.roundsHit;
            damage = before - totalIntegrity(t);
        };
        if (found) {
            int blockedHits = 0, clearHits = 0;
            float blockedDamage = 0.0f, clearDamage = 0.0f;
            volley(shooterPos, targetPos, blockedHits, blockedDamage);
            Vec3 lift{0.0f, 120.0f, 0.0f};
            volley(shooterPos + lift, targetPos + lift, clearHits, clearDamage);
            check("terrain stops gunfire", blockedHits == 0 && blockedDamage == 0.0f && clearHits > 0,
                  "144 rounds across a ridge at %.0f m range: %d hits with the ridge in the way, %d hits with both aircraft raised 120 m above it", d(distance(shooterPos, targetPos)), blockedHits,
                  clearHits);
        } else {
            check("terrain stops gunfire", false, "no suitable ridge found");
        }
    }
}

void testRockets() {
    section("Rockets [keys for launch behavior; fixture for blast tests]");
    // --- One rocket per press, minimum interval, alternating rails from the outside inward ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 2500.0f, 3000.0f), 0.0f, 100.0f, 0.6f);
        holdWaves(sim);
        FlightControlState control;
        for (int i = 0; i < 240; ++i) flyLevelKeys(sim, control, 0, 3000.0f);
        const Aircraft& p = sim.player();
        flyLevelKeys(sim, control, InRocket, 3000.0f);
        int afterFirst = p.rocketsLeft;
        int inFlight = 0;
        for (const Rocket& r : sim.rockets) inFlight += r.active ? 1 : 0;
        // The key bit is edge-triggered: holding the key gives no further bits. A second press 0.1 s later is refused.
        for (int i = 0; i < 11; ++i) flyLevelKeys(sim, control, 0, 3000.0f);
        flyLevelKeys(sim, control, InRocket, 3000.0f);
        int afterEarlyPress = p.rocketsLeft;
        for (int i = 0; i < 30; ++i) flyLevelKeys(sim, control, 0, 3000.0f);
        flyLevelKeys(sim, control, InRocket, 3000.0f); // 0.36 s after the first launch
        int afterSecond = p.rocketsLeft;
        check("one rocket per press", afterFirst == 7 && inFlight == 1, "one R press launches exactly one rocket (%d left, %d in flight)", afterFirst, inFlight);
        check("minimum launch interval of 0.35 s", afterEarlyPress == 7 && afterSecond == 6, "a press 0.10 s after a launch is refused, a press 0.36 s after it launches the next rocket");
    }
    {
        const AircraftSpec& s = aircraftSpec(AircraftType::Kestrel);
        bool alternating = s.rocketCount == 8, inward = true;
        for (int i = 0; i + 1 < s.rocketCount; i += 2) {
            float a = s.rocketRails[static_cast<size_t>(i)].x, b = s.rocketRails[static_cast<size_t>(i + 1)].x;
            if (a * b >= 0.0f || absf(absf(a) - absf(b)) > 0.01f) alternating = false;
            if (i >= 2 && absf(a) >= absf(s.rocketRails[static_cast<size_t>(i - 2)].x)) inward = false;
        }
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 2500.0f, 3000.0f), 0.0f, 100.0f, 0.6f);
        holdWaves(sim);
        FlightControlState control;
        for (int i = 0; i < 240; ++i) flyLevelKeys(sim, control, 0, 3000.0f);
        const Aircraft& p = sim.player();
        std::string order;
        bool sidesAlternate = true;
        float lastSide = 0.0f, firstSpeed = 0.0f, burnoutGain = 0.0f, lateralDrift = 0.0f;
        Vec3 launchVel{}, launchPos{};
        int tracked = -1;
        float trackedAge = 0.0f;
        bool expiredQuietly = false;
        // A passive aircraft beside the line of fire: an unguided rocket must ignore it.
        placeTarget(sim, 1, AircraftType::Viper, p.pos + Vec3{70.0f, 0.0f, -600.0f}, 0.0f, Vec3{0.0f, 0.0f, -100.0f});
        float targetIntegrity = totalIntegrity(sim.aircraft[1]);
        for (int shot = 0; shot < 9; ++shot) {
            int before = p.rocketsLeft;
            flyLevelKeys(sim, control, InRocket, 3000.0f);
            if (p.rocketsLeft < before) {
                for (int k = 0; k < kMaxRockets; ++k) {
                    const Rocket& r = sim.rockets[static_cast<size_t>(k)];
                    if (r.active && r.age <= kPhysicsDt * 1.5f) {
                        float sideOffset = dot(r.pos - p.pos, aircraftRight(p));
                        order += formatString("%s%+.1f", order.empty() ? "" : ", ", d(sideOffset));
                        if (lastSide != 0.0f && sideOffset * lastSide > 0.0f) sidesAlternate = false;
                        lastSide = sideOffset;
                        if (tracked < 0) { tracked = k; launchVel = p.vel; launchPos = r.pos; firstSpeed = length(r.vel); }
                    }
                }
            }
            for (int i = 0; i < 50; ++i) {
                flyLevelKeys(sim, control, 0, 3000.0f);
                // Keep the bystander beside the line of fire without its own physics.
                Aircraft& t = sim.aircraft[1];
                t.prevPos = t.pos;
                t.pos = Vec3{p.pos.x + 70.0f, p.pos.y, t.pos.z - 100.0f * kPhysicsDt};
                t.vel = Vec3{0.0f, 0.0f, -100.0f};
                t.rot = t.prevRot = quatFromHeadingPitchBank(0.0f, 0.0f, 0.0f);
                t.omega = Vec3{};
                if (tracked >= 0) {
                    const Rocket& r = sim.rockets[static_cast<size_t>(tracked)];
                    trackedAge += kPhysicsDt;
                    if (r.active && absf(r.age - kRocketBurnTime) < kPhysicsDt * 0.6f) burnoutGain = length(r.vel - launchVel);
                    if (r.active && r.age < 3.0f) lateralDrift = maxf(lateralDrift, absf(r.pos.x - launchPos.x));
                }
            }
        }
        for (int i = 0; i < 120 * 9; ++i) flyLevelKeys(sim, control, 0, 3000.0f);
        if (tracked >= 0) expiredQuietly = !sim.rockets[static_cast<size_t>(tracked)].active && trackedAge > 0.0f;
        int active = 0;
        for (const Rocket& r : sim.rockets) active += r.active ? 1 : 0;
        check("eight rockets, none after the last", p.rocketsLeft == 0 && p.rocketsFired == 8 && sim.mission.rocketsFired == 8, "nine presses launched %d rockets", p.rocketsFired);
        check("alternating wings from the outer rails inward", alternating && inward && sidesAlternate, "launch positions across the span in firing order (m, + is the right wing): %s", order.c_str());
        check("rocket motor", burnoutGain > 380.0f && burnoutGain < 430.0f && firstSpeed > 90.0f && firstSpeed < 115.0f,
              "leaves the rail at the aircraft's speed (%.0f m/s) and has gained %.0f m/s relative to the launch velocity at burnout after 1.2 s", d(firstSpeed), d(burnoutGain));
        check("rockets are unguided", lateralDrift < 1.5f && totalIntegrity(sim.aircraft[1]) == targetIntegrity,
              "an aircraft 70 m beside the line of fire is ignored: sideways drift of the rocket %.2f m in 3 s, bystander undamaged", d(lateralDrift));
        check("rockets expire after 8 seconds", expiredQuietly && active == 0, "no rocket is left in flight %.1f s after the last launch", d(9.0f + 50.0f * kPhysicsDt));
    }
    // --- Blast: falloff with distance, once per component, never through terrain ---
    {
        auto blast = [&](float distanceAbove, int direct, float damageOut[CompCount]) {
            Sim sim;
            sim.init(g_world);
            PlayerInput start;
            start.bits = InStart;
            sim.step(start);
            aircraftPlaceAirborne(sim.player(), enu(0.0f, 1000.0f, 2500.0f), 0.0f, 90.0f, 0.5f);
            Aircraft& t = placeTarget(sim, 1, AircraftType::Manta, enu(0.0f, 4000.0f, 2500.0f), 0.0f, Vec3{});
            const HitVolume* body = findVolume(*t.spec, CompFuselage);
            float before[CompCount];
            for (int c = 0; c < CompCount; ++c) before[c] = t.integrity[c];
            Rocket r;
            r.active = true;
            r.owner = 0;
            r.vel = Vec3{0.0f, -200.0f, 0.0f};
            Vec3 top = t.pos + (body ? body->center + Vec3{0.0f, body->half.y, 0.0f} : Vec3{});
            sim.explodeRocket(r, top + Vec3{0.0f, distanceAbove, 0.0f}, direct, CompFuselage, false);
            for (int c = 0; c < CompCount; ++c) damageOut[c] = before[c] - t.integrity[c];
        };
        const float distances[7] = {0.0f, 2.0f, 5.0f, 8.0f, 11.0f, 12.5f, 14.5f};
        float fuselage[7];
        std::string table;
        bool monotonic = true, bounded = true;
        for (int i = 0; i < 7; ++i) {
            float dmg[CompCount];
            blast(distances[i], -1, dmg);
            fuselage[i] = dmg[CompFuselage];
            table += formatString("%s%.1f m: %.1f", i ? ", " : "", d(distances[i]), d(fuselage[i]));
            if (i > 0 && fuselage[i] > fuselage[i - 1] + 1e-3f) monotonic = false;
            for (int c = 0; c < CompCount; ++c) bounded = bounded && dmg[c] <= kRocketBlastDamage + 1e-3f;
        }
        check("blast damage falls smoothly to zero at 14 m", monotonic && absf(fuselage[0] - kRocketBlastDamage) < 0.01f && fuselage[5] > 0.0f && fuselage[5] < 3.0f && fuselage[6] == 0.0f,
              "fuselage damage by distance from its surface: %s", table.c_str());
        check("blast applies once per component", bounded, "no component receives more than %.0f from one explosion although several collision volumes belong to it", d(kRocketBlastDamage));
        float direct[CompCount];
        blast(0.0f, 1, direct);
        check("direct rocket hit", absf(direct[CompFuselage] - (kRocketDirectDamage + kRocketBlastDamage)) < 0.01f,
              "direct hit on the fuselage: %.0f direct + %.0f blast at the center = %.0f; wings %.1f and %.1f, engines %.1f and %.1f from the blast alone", d(kRocketDirectDamage),
              d(kRocketBlastDamage), d(direct[CompFuselage]), d(direct[CompWingL]), d(direct[CompWingR]), d(direct[CompEngine0]), d(direct[CompEngine1]));
    }
    {
        const World& w = *g_world;
        // A sharp crest: the explosion on one side, an aircraft just behind the crest on the other side.
        bool found = false;
        Vec3 blastPos{}, targetPos{};
        for (float z = -6600.0f; z < -5200.0f && !found; z += 4.0f) {
            for (float x = 0.0f; x < 2400.0f && !found; x += 4.0f) {
                float h = w.height(x, z);
                if (h < 100.0f) continue;
                float north = w.height(x, z - 4.5f), south = w.height(x, z + 4.5f);
                if (h - north > 1.6f && h - south > 1.6f) {
                    blastPos = Vec3{x, south + 0.2f, z + 4.5f};
                    targetPos = Vec3{x, north + 0.6f, z - 4.5f};
                    found = !w.terrainLineOfSight(blastPos + Vec3{0.0f, 0.3f, 0.0f}, targetPos);
                }
            }
        }
        auto fuselageDamage = [&](Vec3 at, Vec3 target) {
            Sim sim;
            sim.init(g_world);
            PlayerInput start;
            start.bits = InStart;
            sim.step(start);
            aircraftPlaceAirborne(sim.player(), enu(0.0f, 1000.0f, 2500.0f), 0.0f, 90.0f, 0.5f);
            Aircraft& t = placeTarget(sim, 1, AircraftType::Viper, target, kHalfPi, Vec3{});
            const HitVolume* body = findVolume(*t.spec, CompFuselage);
            // Put the center of the fuselage volume exactly at the chosen point.
            if (body) t.pos = target - rotate(t.rot, body->center);
            t.prevPos = t.pos;
            float before = t.integrity[CompFuselage];
            Rocket r;
            r.active = true;
            r.owner = 0;
            r.vel = Vec3{0.0f, -100.0f, 0.0f};
            sim.explodeRocket(r, at, -1, CompFuselage, false);
            return before - t.integrity[CompFuselage];
        };
        if (found) {
            float hidden = fuselageDamage(blastPos, targetPos);
            // The same geometry in open air.
            Vec3 lift{0.0f, 600.0f, 0.0f};
            float open = fuselageDamage(blastPos + lift, targetPos + lift);
            check("explosions do not pass through terrain", hidden == 0.0f && open > 5.0f,
                  "aircraft %.1f m from the explosion: %.1f damage in open air, %.1f behind a ridge crest", d(distance(blastPos, targetPos)), d(open), d(hidden));
        } else {
            check("explosions do not pass through terrain", false, "no sharp crest found in the terrain");
        }
    }
}

int countDebris(const Sim& sim, DebrisKind kind) {
    int n = 0;
    for (const Debris& piece : sim.debris)
        if (piece.active && piece.kind == kind) ++n;
    return n;
}

int countActiveDebris(const Sim& sim) {
    int n = 0;
    for (const Debris& piece : sim.debris)
        if (piece.active) ++n;
    return n;
}

void testDamage() {
    section("Damage, separation, debris and scoring [fixture: damage applied to one component by a direct call; physics and scoring are the game's]");
    // --- Integrity values of the three designs ---
    {
        const AircraftSpec& k = aircraftSpec(AircraftType::Kestrel);
        const AircraftSpec& v = aircraftSpec(AircraftType::Viper);
        const AircraftSpec& m = aircraftSpec(AircraftType::Manta);
        bool fighters = true;
        for (const AircraftSpec* s : {&k, &v})
            fighters = fighters && s->integrity[CompFuselage] == 100.0f && s->integrity[CompWingL] == 55.0f && s->integrity[CompWingR] == 55.0f && s->integrity[CompTail] == 45.0f &&
                       s->integrity[CompEngine0] == 50.0f;
        bool manta = m.integrity[CompFuselage] == 170.0f && m.integrity[CompWingL] == 85.0f && m.integrity[CompWingR] == 85.0f && m.integrity[CompTail] == 65.0f &&
                     m.integrity[CompEngine0] == 65.0f && m.integrity[CompEngine1] == 65.0f;
        check("integrity points", fighters && manta && kGunDamage == 8.0f && kRocketDirectDamage == 110.0f && kRocketBlastDamage == 45.0f && kRocketBlastRadius == 14.0f,
              "fighters 100/55/55/45/50, Manta 170/85/85/65/65/65; 8 per gun hit, 110 direct rocket hit, blast up to 45 within 14 m");
        check("weapon loads", k.gunCount == 4 && k.ammoPerGun == 400 && k.rocketCount == 8 && v.gunCount == 2 && v.ammoPerGun == 350 && v.rocketCount == 0 && m.gunCount == 0,
              "Kestrel 4 guns x 400 rounds and 8 rockets, Viper 2 guns x 350 rounds, Manta unarmed");
    }
    // --- Wing separation, tumble, impact, debris cleanup and a single kill ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1500.0f, 900.0f), 0.0f, 95.0f, 0.6f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        sim.spawnEnemy(1, AircraftType::Viper, AiRole::Lead, enu(600.0f, 3800.0f, 700.0f), kPi, 90.0f);
        sim.mission.selectedTarget = 1;
        FlightControlState control;
        for (int i = 0; i < 60; ++i) flyLevelKeys(sim, control, 0, 900.0f);
        Aircraft& e = sim.aircraft[1];
        // Seven gun hits fail a 55-point wing; apply them as seven separate 8-point hits.
        int hits = 0;
        while (!e.detached[CompWingL] && hits < 20) { sim.applyDamage(1, CompWingL, kGunDamage, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false); ++hits; }
        Vec3 velAtBreak = e.vel;
        bool wingPiece = countDebris(sim, DebrisKind::WingL) == 1;
        float pieceSpeedDiff = 1e9f;
        for (const Debris& piece : sim.debris)
            if (piece.active && piece.kind == DebrisKind::WingL) pieceSpeedDiff = length(piece.vel - velAtBreak);
        bool countedOnce = sim.mission.kills == 1 && sim.mission.score == 1000 && e.destroyedCounted && !sim.enemyAlive(1) && sim.mission.selectedTarget != 1;
        check("wing separates at zero integrity", hits == 7 && e.detached[CompWingL] && wingPiece && pieceSpeedDiff < 25.0f && e.state == AircraftState::Falling,
              "seven 8-point hits detach the 55-point wing; one wing-shaped piece of debris starts within %.1f m/s of the aircraft's velocity", d(pieceSpeedDiff));
        check("destroyed aircraft is counted once and leaves targeting at once", countedOnce, "kills %d, score %d, no longer selectable while the wreck is still falling", sim.mission.kills, sim.mission.score);
        // More damage to the falling wreck and its final impact must not score again.
        sim.applyDamage(1, CompWingL, 50.0f, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false);
        sim.applyDamage(1, CompTail, 500.0f, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false);
        float peakRoll = 0.0f;
        bool finite = true, impact = false;
        float impactTime = -1.0f;
        int maxDebris = 0;
        for (int i = 0; i < 120 * 90; ++i) {
            flyLevelKeys(sim, control, 0, 900.0f);
            if (e.active()) {
                peakRoll = maxf(peakRoll, absf(e.omega.z));
                finite = finite && isFinite(e.pos) && isFinite(e.vel);
            } else if (!impact) {
                impact = true;
                impactTime = sim.simTime;
            }
            maxDebris = std::max(maxDebris, countActiveDebris(sim));
            if (impact && countActiveDebris(sim) == 0) break;
        }
        check("remaining airframe tumbles and falls", finite && peakRoll > 1.0f && impact, "peak roll rate %.0f deg/s after the wing left, the wreck reached the surface and was removed", d(deg(peakRoll)));
        check("no duplicate kill", sim.mission.kills == 1 && sim.mission.score == 1000, "further hits, a second lost section and the final impact leave kills at %d and the score at %d", sim.mission.kills,
              sim.mission.score);
        check("debris is cleaned up", impact && countActiveDebris(sim) == 0 && maxDebris >= 2, "up to %d pieces were active; none is left %.0f s after the impact", maxDebris, d(sim.simTime - impactTime));
    }
    // --- Catastrophic breakup: recognizable pieces, nothing duplicated ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1500.0f, 900.0f), 0.0f, 95.0f, 0.6f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        sim.spawnEnemy(3, AircraftType::Manta, AiRole::Strike, enu(600.0f, 3800.0f, 900.0f), kPi, 80.0f);
        Aircraft& e = sim.aircraft[3];
        sim.applyDamage(3, CompWingR, 500.0f, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false); // the right wing goes first
        int wingsBefore = countDebris(sim, DebrisKind::WingR);
        int particlesBefore = sim.liveParticles;
        sim.applyDamage(3, CompFuselage, 500.0f, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, true);
        int major = 0;
        for (const Debris& piece : sim.debris)
            if (piece.active && piece.kind != DebrisKind::Panel) ++major;
        PlayerInput none;
        sim.step(none);
        check("catastrophic breakup", !e.active() && major >= 3 && major <= 8 && countDebris(sim, DebrisKind::WingR) == wingsBefore && countDebris(sim, DebrisKind::WingL) == 1 &&
                                          countDebris(sim, DebrisKind::Engine0) + countDebris(sim, DebrisKind::Engine1) == 2 && sim.liveParticles > particlesBefore + 24,
              "%d major pieces (left wing, tail, two engines, fuselage ...); the right wing that had already separated is not duplicated; %d particles of fire, smoke and fragments", major,
              sim.liveParticles - particlesBefore);
        check("strike aircraft scores 2,000 once", sim.mission.kills == 1 && sim.mission.score == 2000, "kills %d, score %d", sim.mission.kills, sim.mission.score);
    }
    // --- Engine damage: progressive power loss, failure without instant destruction ---
    {
        const World& w = *g_world;
        float thrust[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        const float health[4] = {1.0f, 0.5f, 0.2f, 0.0f};
        for (int k = 0; k < 4; ++k) {
            Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 3000.0f, 800.0f), 0.0f, 90.0f, 1.0f);
            a.integrity[CompEngine0] = a.spec->integrity[CompEngine0] * health[k];
            float t = 0.0f, sum = 0.0f;
            for (int i = 0; i < 120 * 12; ++i) {
                a.input.throttle = 1.0f;
                a.input.pitch = holdAltitude(a, 800.0f);
                a.input.roll = holdBank(a, 0.0f);
                aircraftStep(a, w, kPhysicsDt, t);
                t += kPhysicsDt;
                if (i >= 120 * 6) sum += a.engineThrust[0];
            }
            thrust[k] = sum / (120.0f * 6.0f);
        }
        check("engine power falls with engine damage", thrust[1] < thrust[0] * 0.97f && thrust[2] < thrust[1] * 0.9f && thrust[3] <= 1.0f,
              "mean thrust at full throttle: %.0f N intact, %.0f N at 50%% integrity, %.0f N at 20%%, %.0f N at zero", d(thrust[0]), d(thrust[1]), d(thrust[2]), d(thrust[3]));
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1500.0f, 900.0f), 0.0f, 95.0f, 0.6f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        sim.spawnEnemy(1, AircraftType::Viper, AiRole::Lead, enu(800.0f, 3600.0f, 900.0f), kPi, 90.0f);
        Aircraft& e = sim.aircraft[1];
        sim.applyDamage(1, CompEngine0, 500.0f, e.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false);
        FlightControlState control;
        for (int i = 0; i < 120 * 4; ++i) flyLevelKeys(sim, control, 0, 900.0f);
        check("engine failure alone does not destroy the aircraft", e.active() && e.state == AircraftState::Flying && sim.enemyAlive(1) && sim.mission.kills == 0 && !sim.enemyCanFly(1),
              "four seconds after its engine stopped the fighter is still a live target (not counted, not removed), gliding at %.0f km/h with %.0f N of thrust", d(kmh(e.ias)), d(e.engineThrust[0]));
        bool down = false;
        for (int i = 0; i < 120 * 240 && !down; ++i) {
            flyLevelKeys(sim, control, 0, 900.0f);
            down = !e.active() || e.destroyedCounted;
        }
        check("glider is counted when it comes down", down && sim.mission.kills == 1 && sim.mission.score == 1000, "the engine-out fighter reached the surface %.0f s later and was counted once", d(sim.simTime));
    }
    // --- Asymmetric thrust on the twin ---
    {
        const World& w = *g_world;
        const AircraftSpec& s = aircraftSpec(AircraftType::Manta);
        float side = s.engines[0].pos.x < 0.0f ? -1.0f : 1.0f;
        Aircraft a = makeAirborne(AircraftType::Manta, enu(0.0f, 3000.0f, 900.0f), 0.0f, 80.0f, 1.0f);
        float t = 0.0f;
        for (int i = 0; i < 120 * 5; ++i) {
            a.input.throttle = 1.0f;
            a.input.pitch = holdAltitude(a, 900.0f);
            a.input.roll = holdBank(a, 0.0f);
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
        }
        float headingBefore = aircraftHeading(a);
        a.integrity[s.engines[0].component] = 0.0f;
        for (int i = 0; i < 120 * 5; ++i) {
            a.input.throttle = 1.0f;
            a.input.pitch = holdAltitude(a, 900.0f);
            a.input.roll = 0.0f;
            a.input.yaw = 0.0f;
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
        }
        float swing = deg(wrapPi(aircraftHeading(a) - headingBefore));
        check("asymmetric thrust", swing * side > 2.0f, "with the %s engine dead and the controls neutral the nose swings %.0f deg toward the dead engine in 5 s (thrust %.0f N and %.0f N)",
              side < 0.0f ? "left" : "right", d(absf(swing)), d(a.engineThrust[0]), d(a.engineThrust[1]));
        // The same aircraft flown by the shared flight controller: it stays in the air on one engine.
        Aircraft b = makeAirborne(AircraftType::Manta, enu(0.0f, 3000.0f, 900.0f), 0.0f, 75.0f, 1.0f);
        b.integrity[s.engines[0].component] = 0.0f;
        b.autoTrim = false;
        FlightControlState control;
        float lowest = b.pos.y;
        bool finite = true;
        for (int i = 0; i < 120 * 90; ++i) {
            SteerRequest req;
            req.dir = Vec3{0.0f, clampf((900.0f - b.pos.y) * 0.004f, -0.1f, 0.1f), -1.0f};
            req.speed = 62.0f;
            req.maxG = 2.5f;
            req.maxBank = 25.0f * kDegToRad;
            req.throttleBias = 1.0f;
            b.input = flyToward(b, req, control, kPhysicsDt);
            aircraftStep(b, w, kPhysicsDt, t);
            t += kPhysicsDt;
            keepOverWater(b);
            lowest = minf(lowest, b.pos.y);
            finite = finite && finiteAircraft(b);
        }
        check("the twin keeps flying on one engine", finite && b.flyable() && lowest > 780.0f && kmh(b.ias) > 190.0f && kmh(b.ias) < 330.0f,
              "90 s on one engine: lowest altitude %.0f m (started at 900 m), %.0f km/h at the end (two engines: about 359 km/h)", d(lowest), d(kmh(b.ias)));
    }
    // --- Wing damage reduces lift on that side ---
    {
        const World& w = *g_world;
        Aircraft a = makeAirborne(AircraftType::Kestrel, enu(0.0f, 3000.0f, 900.0f), 0.0f, 95.0f, 0.7f);
        float t = 0.0f;
        for (int i = 0; i < 120 * 4; ++i) {
            a.input.throttle = 0.7f;
            a.input.pitch = holdAltitude(a, 900.0f);
            a.input.roll = holdBank(a, 0.0f);
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
        }
        a.integrity[CompWingL] = a.spec->integrity[CompWingL] * 0.25f;
        for (int i = 0; i < 120 * 2; ++i) {
            a.input.roll = 0.0f;
            a.input.pitch = 0.0f;
            aircraftStep(a, w, kPhysicsDt, t);
            t += kPhysicsDt;
        }
        check("wing damage causes asymmetric lift", aircraftBank(a) < -0.05f, "with the left wing at 25%% integrity and the stick centered the aircraft rolls %.0f deg toward the damaged wing in 2 s",
              d(deg(-aircraftBank(a))));
    }
    // --- Airframe collision: detected at high closing speed, damage applied once ---
    {
        auto collide = [&](float lateralOffset, bool& contact, int& kills, float& playerLoss, float& enemyLoss) {
            Sim sim;
            sim.init(g_world);
            PlayerInput start;
            start.bits = InStart;
            sim.step(start);
            Aircraft& p = sim.player();
            aircraftPlaceAirborne(p, enu(0.0f, 3000.0f, 1500.0f), 0.0f, 150.0f, 0.6f);
            p.rot = p.prevRot = quatFromHeadingPitchBank(0.0f, 0.0f, 0.0f);
            Aircraft& e = placeTarget(sim, 1, AircraftType::Viper, enu(lateralOffset, 3300.0f, 1500.0f), kPi, Vec3{0.0f, 0.0f, 150.0f});
            float pBefore = totalIntegrity(p), eBefore = totalIntegrity(e);
            for (int i = 0; i < 140; ++i) {
                kinematicAdvance(sim);
                sim.stepCollisions();
            }
            playerLoss = pBefore - totalIntegrity(p);
            enemyLoss = eBefore - totalIntegrity(e);
            contact = playerLoss > 0.0f && enemyLoss > 0.0f;
            kills = sim.mission.kills;
        };
        bool contact = false, nearContact = false;
        int kills = 0, nearKills = 0;
        float pl = 0.0f, el = 0.0f, npl = 0.0f, nel = 0.0f;
        collide(0.0f, contact, kills, pl, el);
        collide(16.0f, nearContact, nearKills, npl, nel);
        check("airframe collision at 1,080 km/h closing speed", contact && kills == 1, "head-on at 2.5 m per physics step each: both airframes damaged (%.0f and %.0f points), one kill counted", d(pl),
              d(el));
        check("close pass without contact", !nearContact && nearKills == 0 && npl == 0.0f && nel == 0.0f, "the same pass 16 m to the side: no damage");
    }
}

// ---------------------------------------------------------------------------------------------------
// 6. Mission logic and artificial pilots
// ---------------------------------------------------------------------------------------------------
std::string g_scratchDir = ".";

// [fixture] Destroys an enemy by a direct call (used to move the mission forward without a dogfight).
void destroyEnemy(Sim& sim, int slot) {
    Aircraft& e = sim.aircraft[static_cast<size_t>(slot)];
    sim.applyDamage(slot, CompFuselage, 1000.0f, e.pos, Vec3{0.0f, 1.0f, 0.0f}, 0, true);
}

// [fixture] Brings a fresh simulation to the RETURN TO BASE phase with the player in the air.
void reachReturnToBase(Sim& sim, Vec3 playerPos, float heading, float speed) {
    startAirborne(sim, enu(0.0f, 1100.0f, 500.0f), 0.0f, 90.0f, 0.6f);
    sim.testNoEnemyFire = true;
    PlayerInput none;
    sim.step(none); // crossing north 1,000 m in the air activates the first wave
    destroyEnemy(sim, 1);
    destroyEnemy(sim, 2);
    sim.step(none); // second wave
    destroyEnemy(sim, 3);
    destroyEnemy(sim, 4);
    sim.step(none);
    Aircraft& p = sim.player();
    aircraftPlaceAirborne(p, playerPos, heading, speed, 0.5f);
    sim.throttleLever = 0.5f;
}

void testMissionRules() {
    section("Mission rules [fixture: the player is placed in the air and enemies are destroyed by direct calls; triggers and rules are the game's]");
    const World& w = *g_world;
    // --- Wave 1 trigger, positions, speed, message, selection ---
    {
        Sim sim;
        sim.init(g_world);
        bool noneBefore = sim.livingEnemies() == 0 && sim.mission.phase == MissionPhase::Ready;
        startAirborne(sim, enu(0.0f, 960.0f, 320.0f), 0.0f, 80.0f, 0.7f);
        FlightControlState control;
        bool earlySpawn = false;
        int guard = 0;
        while (-sim.player().pos.z < 1000.0f && guard++ < 600) {
            flyLevelKeys(sim, control, 0, 320.0f);
            if (-sim.player().pos.z < 999.0f && sim.mission.wave1Spawned) earlySpawn = true;
        }
        const Aircraft& a1 = sim.aircraft[1];
        const Aircraft& a2 = sim.aircraft[2];
        bool positions = distance(a1.pos, enu(-320.0f, 4700.0f, 720.0f)) < 1.5f && distance(a2.pos, enu(260.0f, 4950.0f, 860.0f)) < 1.5f;
        bool motion = absf(wrapPi(aircraftHeading(a1) - kPi)) < 0.02f && absf(kmh(length(a1.vel)) - 320.0f) < 3.0f && absf(kmh(length(a2.vel)) - 320.0f) < 3.0f;
        check("no enemy exists before the trigger", noneBefore && !earlySpawn, "no hostile aircraft in READY, during the takeoff or before the player crosses north 1,000 m in the air");
        check("first wave trigger", sim.mission.wave1Spawned && sim.mission.phase == MissionPhase::ClearChannel && sim.livingEnemies() == 2 && positions && motion &&
                                        a1.spec->type == AircraftType::Viper && a2.spec->type == AircraftType::Viper,
              "crossing north 1,000 m airborne activates two Vipers at (-320, 4700, 720) and (260, 4950, 860), flying south at %.0f km/h", d(kmh(length(a1.vel))));
        check("announcement and automatic selection", std::strcmp(sim.mission.eventMessage, "TWO FIGHTERS INBOUND") == 0 && sim.mission.selectedTarget == 1,
              "message \"%s\"; the closer fighter is selected (%.0f m against %.0f m)", sim.mission.eventMessage, d(distance(a1.pos, sim.player().pos)), d(distance(a2.pos, sim.player().pos)));
        float popDistance = minf(distance(a1.pos, sim.player().pos), distance(a2.pos, sim.player().pos));
        check("activation is distant", popDistance > 3000.0f, "nearest fighter %.0f m away at activation", d(popDistance));
        // --- Target switching with Tab ---
        PlayerInput tab, none;
        tab.bits = InNextTarget;
        sim.step(tab);
        int second = sim.mission.selectedTarget;
        sim.step(none);
        sim.step(tab);
        int third = sim.mission.selectedTarget;
        destroyEnemy(sim, third);
        sim.step(none);
        check("target switching", second == 2 && third == 1 && sim.mission.selectedTarget == 2 && sim.mission.phase == MissionPhase::ClearChannel,
              "Tab cycles 1 -> 2 -> 1; when the selected fighter is destroyed the selection moves to the survivor (%d); the phase stays CLEAR_CHANNEL with one fighter left", sim.mission.selectedTarget);
        // --- Wave 2 at the nominal positions ---
        destroyEnemy(sim, 2);
        sim.step(none);
        const Aircraft& manta = sim.aircraft[3];
        const Aircraft& escort = sim.aircraft[4];
        bool nominal = distance(manta.pos, enu(1900.0f, 9600.0f, 1150.0f)) < 2.0f && distance(escort.pos, enu(2180.0f, 9850.0f, 1280.0f)) < 2.0f;
        float routeHeading = deg(aircraftHeading(manta));
        check("second wave trigger", sim.mission.phase == MissionPhase::Intercept && sim.mission.wave2Spawned && nominal && manta.spec->type == AircraftType::Manta &&
                                         escort.spec->type == AircraftType::Viper && absf(kmh(length(manta.vel)) - 285.0f) < 3.0f && routeHeading > 185.0f && routeHeading < 265.0f,
              "both fighters destroyed: Manta at (1900, 9600, 1150) and escorting Viper at (2180, 9850, 1280), %.0f km/h on heading %.0f (southwesterly), message \"%s\"",
              d(kmh(length(manta.vel))), d(routeHeading), sim.mission.eventMessage);
        check("four hostile aircraft in total", sim.mission.kills == 2 && sim.livingEnemies() == 2 && kMaxAircraft == 5, "three Vipers and one Manta over the whole mission; no further slots exist");
        // --- Return to base ---
        destroyEnemy(sim, 4);
        sim.step(none);
        bool stillIntercept = sim.mission.phase == MissionPhase::Intercept;
        destroyEnemy(sim, 3);
        sim.step(none);
        sim.step(none);
        Vec3 marker = sim.mission.marker.pos;
        check("return to base", stillIntercept && sim.mission.phase == MissionPhase::ReturnToBase && sim.mission.kills == 4 && sim.mission.score == 5000 && sim.mission.marker.active &&
                                    distance(marker, enu(0.0f, -3300.0f, 178.0f)) < 0.5f && std::strstr(sim.mission.eventMessage, "RETURN TO BASE") != nullptr,
              "all four destroyed: score %d, message \"%s\", approach marker 2,500 m south of the threshold at %.0f m ASL", sim.mission.score, sim.mission.eventMessage, d(marker.y));
    }
    // --- Wave 2 moved away from a player who is waiting at the spawn point ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1100.0f, 500.0f), 0.0f, 90.0f, 0.6f);
        sim.testNoEnemyFire = true;
        PlayerInput none;
        sim.step(none);
        aircraftPlaceAirborne(sim.player(), enu(1700.0f, 9500.0f, 1100.0f), 0.0f, 90.0f, 0.6f);
        destroyEnemy(sim, 1);
        destroyEnemy(sim, 2);
        sim.step(none);
        const Aircraft& manta = sim.aircraft[3];
        const Aircraft& escort = sim.aircraft[4];
        float sep = minf(distance(manta.pos, sim.player().pos), distance(escort.pos, sim.player().pos));
        bool inside = true, above = true;
        for (const Aircraft* a : {&manta, &escort}) {
            float east = a->pos.x - kPatrolCenterEast, north = -a->pos.z - kPatrolCenterNorth;
            inside = inside && std::sqrt(east * east + north * north) < kPatrolRadius;
            above = above && a->pos.y > w.surfaceHeight(a->pos.x, a->pos.z) + 300.0f;
        }
        check("second wave keeps 2 km from the player", sim.mission.wave2Spawned && sep >= 1999.0f && inside && above && distance(escort.pos - manta.pos, Vec3{280.0f, 130.0f, -250.0f}) < 2.0f,
              "player 220 m from the nominal spawn: the formation is shifted along its route to %.0f m separation, inside the patrol area, above the terrain, formation geometry unchanged", d(sep));
    }
    // --- Patrol area: warnings, countdown, cancellation, timeout ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(11300.0f, 3500.0f, 1000.0f), kHalfPi, 95.0f, 0.6f);
        sim.testNoEnemyFire = true;
        PlayerInput none;
        sim.step(none);
        bool warn = sim.mission.boundaryWarning && !sim.mission.outside && sim.mission.boundaryCountdown == 20.0f;
        Aircraft& p = sim.player();
        aircraftPlaceAirborne(p, enu(12100.0f, 3500.0f, 1000.0f), kHalfPi, 95.0f, 0.6f);
        for (int i = 0; i < 120 * 5; ++i) sim.step(none);
        bool counting = sim.mission.outside && absf(sim.mission.boundaryCountdown - 15.0f) < 0.05f && !sim.missionOver();
        aircraftPlaceAirborne(p, enu(10000.0f, 3500.0f, 1000.0f), kHalfPi, 95.0f, 0.6f);
        sim.step(none);
        bool cancelled = !sim.mission.outside && sim.mission.boundaryCountdown == 20.0f && !sim.mission.boundaryWarning;
        aircraftPlaceAirborne(p, enu(0.0f, 3500.0f, 3800.0f), 0.0f, 95.0f, 0.6f);
        sim.step(none);
        bool ceilingWarn = sim.mission.ceilingWarning && !sim.mission.outside;
        aircraftPlaceAirborne(p, enu(0.0f, 3500.0f, 4060.0f), 0.0f, 95.0f, 0.6f);
        sim.step(none);
        bool ceilingOut = sim.mission.outside;
        check("patrol boundary warning and countdown", warn && counting && cancelled, "warning within 1,000 m of the 12 km limit; outside it a 20 s countdown runs (15.0 s left after 5 s) and is cancelled on return");
        check("ceiling", ceilingWarn && ceilingOut, "warning above 3,700 m, outside the area above 4,000 m");
        aircraftPlaceAirborne(p, enu(12300.0f, 3500.0f, 1500.0f), kHalfPi, 95.0f, 0.6f);
        int ticks = 0;
        while (!sim.missionOver() && ticks < 120 * 30) { sim.step(none); ++ticks; }
        check("boundary timeout fails the mission", sim.mission.phase == MissionPhase::Failed && sim.mission.failReason == FailReason::BoundaryTimeout &&
                                                         absf(static_cast<float>(ticks) * kPhysicsDt - 20.0f) < 0.1f && std::strcmp(failReasonText(sim.mission.failReason), "LEFT THE PATROL AREA") == 0,
              "failure \"%s\" after %.2f s outside", failReasonText(sim.mission.failReason), d(static_cast<float>(ticks) * kPhysicsDt));
        // --- Retry with Enter ---
        PlayerInput enter;
        enter.bits = InStart;
        for (int i = 0; i < 120; ++i) sim.step(none);
        float aftermath = sim.mission.aftermath;
        sim.step(enter);
        check("immediate retry without restarting the program", aftermath > 0.9f && sim.mission.phase == MissionPhase::Ready && sim.tick == 0 && sim.livingEnemies() == 0 && sim.player().weightOnWheels &&
                                                                      distance(sim.player().pos, enu(0.0f, -690.0f, sim.player().pos.y)) < 0.5f && sim.restartCount == 2,
              "Enter after a failure returns to READY on the runway with a fresh session");
    }
    // --- Failure reasons ---
    {
        auto failure = [&](int scenario) {
            Sim sim;
            sim.init(g_world);
            startAirborne(sim, enu(0.0f, 2500.0f, 600.0f), 0.0f, 90.0f, 0.6f);
            sim.testNoEnemyFire = true;
            PlayerInput none;
            Aircraft& p = sim.player();
            if (scenario == 0) sim.applyDamage(0, CompFuselage, 1000.0f, p.pos, Vec3{0.0f, 1.0f, 0.0f}, 1, true);       // destroyed in the air
            if (scenario == 1) sim.applyDamage(0, CompWingR, 1000.0f, p.pos, Vec3{0.0f, 1.0f, 0.0f}, 1, false);         // lost a wing
            if (scenario == 2) { aircraftPlaceAirborne(p, enu(300.0f, -200.0f, 120.0f), 0.0f, 100.0f, 0.5f); p.rot = p.prevRot = quatFromHeadingPitchBank(0.0f, -0.6f, 0.0f); p.vel = rotate(p.rot, Vec3{0.0f, 0.0f, -100.0f}); }
            if (scenario == 3) { aircraftPlaceAirborne(p, enu(0.0f, 3500.0f, 3.0f), 0.0f, 40.0f, 0.0f); p.rot = p.prevRot = quatFromHeadingPitchBank(0.0f, 0.09f, 0.0f); p.vel = Vec3{0.0f, -1.0f, -40.0f}; sim.throttleLever = 0.0f; }
            int ticks = 0;
            while (!sim.missionOver() && ticks < 120 * 20) { sim.step(none); ++ticks; }
            return sim.mission.failReason;
        };
        FailReason r0 = failure(0), r1 = failure(1), r2 = failure(2), r3 = failure(3);
        check("failure reasons", r0 == FailReason::Destroyed && r1 == FailReason::Destroyed && r2 == FailReason::Crashed && r3 == FailReason::Ditched,
              "fuselage destroyed: \"%s\"; wing lost: \"%s\"; dive into the ground: \"%s\"; water landing: \"%s\"", failReasonText(r0), failReasonText(r1), failReasonText(r2), failReasonText(r3));
    }
    // --- Out of ammunition ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1100.0f, 600.0f), 0.0f, 90.0f, 0.6f);
        sim.testNoEnemyFire = true;
        FlightControlState control;
        flyLevelKeys(sim, control, 0, 600.0f);
        Aircraft& p = sim.player();
        for (int g = 0; g < 4; ++g) p.ammo[g] = 0;
        p.rocketsLeft = 1;
        for (int i = 0; i < 240; ++i) flyLevelKeys(sim, control, 0, 600.0f);
        bool rocketKeepsMissionAlive = !sim.missionOver();
        flyLevelKeys(sim, control, InRocket, 600.0f); // the last rocket leaves; nothing is left on board
        int ticksWithRocket = 0;
        bool failedWhileInFlight = false;
        while (ticksWithRocket < 120 * 12) {
            bool inFlight = false;
            for (const Rocket& r : sim.rockets) inFlight = inFlight || r.active;
            if (!inFlight) break;
            flyLevelKeys(sim, control, 0, 600.0f);
            if (sim.missionOver()) { failedWhileInFlight = true; break; }
            ++ticksWithRocket;
        }
        int ticksAfter = 0;
        while (!sim.missionOver() && ticksAfter < 120 * 10) { flyLevelKeys(sim, control, 0, 600.0f); ++ticksAfter; }
        check("out of ammunition", rocketKeepsMissionAlive && !failedWhileInFlight && sim.mission.failReason == FailReason::OutOfAmmunition && ticksAfter > 150 && ticksAfter < 260,
              "no failure while a rocket remains on board or in flight (%.1f s of flight); with fighters still airworthy the mission fails \"%s\" %.2f s after the last projectile is gone",
              d(static_cast<float>(ticksWithRocket) * kPhysicsDt), failReasonText(sim.mission.failReason), d(static_cast<float>(ticksAfter) * kPhysicsDt));
    }
    {
        // The last enemy is already going down (engine dead) when the ammunition runs out: no failure.
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 1100.0f, 600.0f), 0.0f, 90.0f, 0.6f);
        sim.testNoEnemyFire = true;
        FlightControlState control;
        flyLevelKeys(sim, control, 0, 600.0f);
        destroyEnemy(sim, 1);
        destroyEnemy(sim, 2);
        flyLevelKeys(sim, control, 0, 600.0f);
        destroyEnemy(sim, 3);
        Aircraft& last = sim.aircraft[4];
        sim.applyDamage(4, CompEngine0, 1000.0f, last.pos, Vec3{0.0f, 1.0f, 0.0f}, 0, false);
        Aircraft& p = sim.player();
        for (int g = 0; g < 4; ++g) p.ammo[g] = 0;
        p.rocketsLeft = 0;
        bool failed = false;
        int ticks = 0;
        while (sim.mission.phase == MissionPhase::Intercept && ticks < 120 * 400) {
            flyLevelKeys(sim, control, 0, 600.0f);
            failed = failed || sim.mission.phase == MissionPhase::Failed;
            ++ticks;
        }
        check("ongoing fatal damage resolves before an ammunition failure", !failed && sim.mission.phase == MissionPhase::ReturnToBase && sim.mission.kills == 4,
              "empty guns while the last fighter glides down with a dead engine: no failure; it came down after %.0f s and the mission moved on to RETURN TO BASE", d(static_cast<float>(ticks) * kPhysicsDt));
    }
    // --- Landing rules ---
    {
        auto parkOn = [&](float east, float north, float heading, float seconds, bool gearDown) {
            Sim sim;
            sim.init(g_world);
            reachReturnToBase(sim, enu(0.0f, -3000.0f, 300.0f), 0.0f, 80.0f);
            Aircraft& p = sim.player();
            aircraftPlaceOnGround(p, w, east, north, heading);
            if (!gearDown) { p.gearDown = false; p.gearPos = 0.0f; }
            sim.throttleLever = 0.0f;
            PlayerInput brake;
            brake.bits = InBrake;
            for (int i = 0; i < static_cast<int>(seconds * 120.0f) && !sim.missionOver(); ++i) sim.step(brake);
            return sim.mission;
        };
        Mission onGrass = parkOn(70.0f, 100.0f, 0.0f, 8.0f, true);
        Mission onRunwayNorth = parkOn(0.0f, 100.0f, 0.0f, 8.0f, true);
        Mission onRunwaySouth = parkOn(3.0f, -200.0f, kPi, 8.0f, true);
        check("stopping off the runway does not complete the mission", onGrass.phase == MissionPhase::ReturnToBase, "eight seconds at rest on the grass 70 m east of the centerline: still RETURN TO BASE");
        check("stopping on the runway completes the mission in either direction", onRunwayNorth.phase == MissionPhase::Complete && onRunwaySouth.phase == MissionPhase::Complete &&
                                                                                    absf(onRunwayNorth.endClock - onRunwaySouth.endClock) < 0.5f && onRunwayNorth.landingScore == 1000 &&
                                                                                    onRunwayNorth.score == 6000,
              "gear down, main wheels on the runway and below 25 km/h for 3 s: MISSION COMPLETE facing north and facing south; landing score %d, total %d (no precision bonus without a recorded touchdown)",
              onRunwayNorth.landingScore, onRunwayNorth.score);
    }
    {
        // Wheels-up landing on the runway: an unrecoverable crash.
        Sim sim;
        sim.init(g_world);
        reachReturnToBase(sim, enu(0.0f, -400.0f, kRunwayAltitude + 2.6f), 0.0f, 42.0f);
        Aircraft& p = sim.player();
        p.rot = p.prevRot = quatFromHeadingPitchBank(0.0f, 0.07f, 0.0f);
        p.vel = Vec3{0.0f, -1.0f, -42.0f};
        sim.throttleLever = 0.0f;
        PlayerInput none;
        int ticks = 0;
        while (!sim.missionOver() && ticks < 120 * 20) { sim.step(none); ++ticks; }
        check("wheels-up landing fails the mission", sim.mission.phase == MissionPhase::Failed && sim.mission.failReason == FailReason::Crashed, "belly contact on the runway: \"%s\"",
              failReasonText(sim.mission.failReason));
    }
    // --- Best score persistence ---
    {
        std::string path = joinPath(g_scratchDir, "tests_best_score.tmp");
        writeFileText(path, "");
        auto finish = [&](int bonusKills) {
            Sim sim;
            sim.init(g_world);
            sim.bestScorePath = path;
            sim.mission.bestScore = loadBestScore(path);
            reachReturnToBase(sim, enu(0.0f, -3000.0f, 300.0f), 0.0f, 80.0f);
            sim.mission.score -= bonusKills; // fixture: a lower total for the second run
            Aircraft& p = sim.player();
            aircraftPlaceOnGround(p, w, 0.0f, 0.0f, 0.0f);
            sim.throttleLever = 0.0f;
            PlayerInput brake;
            brake.bits = InBrake;
            for (int i = 0; i < 120 * 8 && !sim.missionOver(); ++i) sim.step(brake);
            // A restart keeps the best score in memory.
            PlayerInput enter;
            enter.bits = InStart;
            Mission result = sim.mission;
            sim.step(enter);
            result.clock = static_cast<float>(sim.mission.bestScore); // carried back for the check below
            return result;
        };
        bool emptyReads = loadBestScore(path) == 0;
        Mission first = finish(0);
        int stored1 = loadBestScore(path);
        Mission second = finish(2500);
        int stored2 = loadBestScore(path);
        check("best score persistence", emptyReads && first.score == 6000 && first.newBest && stored1 == 6000 && second.score == 3500 && !second.newBest && second.bestScore == 6000 && stored2 == 6000 &&
                                            static_cast<int>(first.clock) == 6000,
              "first completed mission stores %d; a later run with %d does not overwrite it; the value is read back by a new session (%d) and survives a restart", stored1, second.score, stored2);
        writeFileText(path, "");
    }
}

void testPerceptionAndAi() {
    section("Visibility and artificial pilots [fixture: aircraft held at chosen positions; perception and decisions are the game's]");
    const World& w = *g_world;
    // --- Cloud occlusion, loss of sight and reacquisition ---
    {
        // The densest cumulus cell near the channel.
        const CloudCell* cell = nullptr;
        for (const CloudCell& c : w.cloudCells()) {
            float north = -c.z;
            if (north > 1500.0f && north < 6000.0f && absf(c.x) < 3000.0f && c.radius > 400.0f && (!cell || c.density * c.radius > cell->density * cell->radius)) cell = &c;
        }
        if (!cell) {
            check("cloud occlusion", false, "no cumulus cell found over the channel");
        } else {
            float mid = cell->base + 0.3f * (cell->top - cell->base);
            Vec3 a{cell->x - cell->radius - 250.0f, mid, cell->z}, b{cell->x + cell->radius + 250.0f, mid, cell->z};
            Vec3 lowA{a.x, cell->base - 300.0f, a.z}, lowB{b.x, cell->base - 300.0f, b.z};
            float through = w.cloudOpticalDepth(a, b, 0.0f), below = w.cloudOpticalDepth(lowA, lowB, 0.0f);
            check("cloud optical depth", through > 2.5f && below < 0.5f && !w.canSee(a, b, 0.0f) && w.canSee(lowA, lowB, 0.0f),
                  "sight line through the cumulus at (%.0f, %.0f): optical depth %.1f (hidden); 300 m below the cloud base: %.2f (visible)", d(cell->x), d(-cell->z), d(through), d(below));
            Sim sim;
            sim.init(g_world);
            PlayerInput start;
            start.bits = InStart;
            sim.step(start);
            sim.mission.airborne = true;
            sim.testNoEnemyFire = true;
            Aircraft& p = sim.player();
            aircraftPlaceAirborne(p, lowA, kHalfPi, 90.0f, 0.5f);
            sim.spawnEnemy(1, AircraftType::Viper, AiRole::Lead, lowB, -kHalfPi, 90.0f);
            auto hold = [&](Vec3 playerPos, Vec3 enemyPos, float seconds) {
                for (int i = 0; i < static_cast<int>(seconds * 120.0f); ++i) {
                    p.pos = p.prevPos = playerPos;
                    sim.aircraft[1].pos = sim.aircraft[1].prevPos = enemyPos;
                    sim.updateAi(kPhysicsDt);
                    sim.updateContacts(kPhysicsDt);
                    sim.simTime += kPhysicsDt;
                }
            };
            const AiPilot& pilot = sim.pilots[1];
            hold(lowA, lowB, 1.0f);
            bool seen1 = pilot.seesTarget && sim.mission.contactVisible[1];
            Vec3 known1 = pilot.lastKnownPos;
            hold(a, b, 1.5f);
            bool lost = !pilot.seesTarget && !sim.mission.contactVisible[1] && pilot.blindTime > 1.0f;
            bool remembered = distance(pilot.lastKnownPos, known1) < 1.0f && distance(sim.mission.contactLastPos[1], lowB) < 1.0f;
            hold(lowA, lowB, 1.0f);
            bool seen2 = pilot.seesTarget && sim.mission.contactVisible[1] && pilot.blindTime == 0.0f;
            check("loss of sight in cloud and reacquisition", seen1 && lost && remembered && seen2,
                  "pilot and player see each other below the cloud, lose each other with the cloud between them (last known positions kept, blind for %.1f s), and reacquire when the line is clear", 1.5);
        }
    }
    // --- Terrain avoidance ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(-3000.0f, 1500.0f, 1500.0f), 0.0f, 90.0f, 0.6f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        // A fighter low over the sea heading straight for the high ground of North Island.
        sim.spawnEnemy(1, AircraftType::Viper, AiRole::Lead, enu(350.0f, 4300.0f, 90.0f), 0.0f, 90.0f);
        FlightControlState control;
        bool avoided = false, crashed = false;
        float lowestClearance = 1e9f;
        for (int i = 0; i < 120 * 40; ++i) {
            flyLevelKeys(sim, control, 0, 1500.0f);
            const Aircraft& e = sim.aircraft[1];
            if (sim.pilots[1].state == AiState::TerrainAvoid) avoided = true;
            if (!e.active() || e.state != AircraftState::Flying) crashed = true;
            if (e.active()) lowestClearance = minf(lowestClearance, e.pos.y - w.surfaceHeight(e.pos.x, e.pos.z));
        }
        check("terrain avoidance", avoided && !crashed && lowestClearance > 15.0f, "a fighter sent low toward North Island enters the terrain-avoidance state and clears the ground by at least %.0f m", d(lowestClearance));
    }
    // --- Evasion when the player sits on a fighter's tail ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(0.0f, 2500.0f, 900.0f), 0.0f, 100.0f, 0.7f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        sim.spawnEnemy(1, AircraftType::Viper, AiRole::Lead, enu(0.0f, 2800.0f, 900.0f), 0.0f, 95.0f);
        FlightControlState control;
        bool evaded = false;
        float evadeTime = 0.0f, headingBefore = aircraftHeading(sim.aircraft[1]), turned = 0.0f;
        for (int i = 0; i < 120 * 8; ++i) {
            flyLevelKeys(sim, control, 0, 900.0f);
            if (!evaded && sim.pilots[1].state == AiState::Evade) { evaded = true; evadeTime = sim.simTime; }
            turned = maxf(turned, absf(wrapPi(aircraftHeading(sim.aircraft[1]) - headingBefore)));
        }
        check("evasion", evaded && turned > 0.5f, "a fighter with the player 300 m behind it enters the evade state after %.1f s and turns %.0f deg away within 8 s", d(evadeTime), d(deg(turned)));
    }
    // --- Strike aircraft: no guns, banks away under fire ---
    {
        Sim sim;
        sim.init(g_world);
        startAirborne(sim, enu(1900.0f, 9000.0f, 1150.0f), 0.0f, 100.0f, 0.7f);
        holdWaves(sim);
        sim.testNoEnemyFire = true;
        sim.spawnEnemy(3, AircraftType::Manta, AiRole::Strike, enu(1900.0f, 9600.0f, 1150.0f), strikeRouteDirection().x == 0.0f ? kPi : headingOf(strikeRouteDirection()), 79.0f);
        FlightControlState control;
        for (int i = 0; i < 120 * 3; ++i) flyLevelKeys(sim, control, 0, 1150.0f);
        Aircraft& m = sim.aircraft[3];
        float bankBefore = absf(aircraftBank(m));
        sim.applyDamage(3, CompFuselage, kGunDamage, m.pos, Vec3{0.0f, 0.0f, -1.0f}, 0, false);
        float peakBank = 0.0f;
        for (int i = 0; i < 120 * 6; ++i) {
            flyLevelKeys(sim, control, 0, 1150.0f);
            peakBank = maxf(peakBank, absf(aircraftBank(m)));
        }
        check("strike aircraft banks away under fire", m.spec->gunCount == 0 && m.roundsFired == 0 && peakBank > bankBefore + 0.25f && sim.enemyAlive(3),
              "no guns; after one hit it banks to %.0f deg (cruise %.0f deg) and remains a live target", d(deg(peakBank)), d(deg(bankBefore)));
    }
}

struct MissionRun {
    std::vector<MissionPhase> phases;
    Mission mission;
    bool finite = true, teleport = false, inputRange = true, fireBeforeAirborne = false, particleOverflow = false;
    float liftoffClock = -1.0f, firstWaveClock = -1.0f, firstEnemyShot = -1.0f, firstAttackClock = -1.0f, firstMergeClock = -1.0f, maxEnemyRadius = 0.0f, simSeconds = 0.0f;
    float groundRoll = 0.0f, rotationIas = 0.0f, maxLateral = 0.0f;
    int statesSeen = 0, sameTickDecisions = 0, wave1Decisions = 0, undamagedCrashes = 0, maxBullets = 0, maxParticles = 0, maxDebris = 0, enemyRoundsFired = 0, enemyRoundsHit = 0;
    int playerRounds = 0, playerHits = 0, rocketsFired = 0, rocketHits = 0;
    float damageTaken = 0.0f;
    bool gearDownAtEnd = false;
    float speedAtEnd = 0.0f;
    uint64_t digest = 0;
};

// Flies the whole mission with the automated test pilot (ordinary key bits through the normal input path).
MissionRun flyMission(bool invulnerableFixture, float maxSeconds) {
    MissionRun r;
    Sim sim;
    sim.init(g_world);
    sim.testInvulnerable = invulnerableFixture;
    PilotBot bot;
    MissionPhase lastPhase = sim.mission.phase;
    r.phases.push_back(lastPhase);
    AiState lastState[kMaxAircraft] = {};
    Vec3 lastPos[kMaxAircraft] = {};
    bool wasActive[kMaxAircraft] = {};
    for (int tick = 0; tick < static_cast<int>(maxSeconds * 120.0f); ++tick) {
        PlayerInput in = bot.update(sim);
        sim.step(in);
        const Mission& m = sim.mission;
        if (m.phase != lastPhase) { lastPhase = m.phase; r.phases.push_back(lastPhase); }
        if (r.liftoffClock < 0.0f && m.airborne) r.liftoffClock = m.clock;
        if (r.firstWaveClock < 0.0f && m.wave1Spawned) r.firstWaveClock = m.clock;
        int changedThisTick = 0;
        for (int i = 0; i < kMaxAircraft; ++i) {
            const Aircraft& a = sim.aircraft[static_cast<size_t>(i)];
            if (!a.active()) { wasActive[i] = false; continue; }
            r.finite = r.finite && isFinite(a.pos) && isFinite(a.vel) && std::isfinite(dot(a.rot, a.rot));
            if (wasActive[i]) {
                // No teleportation: an aircraft moves by its own velocity only.
                float moved = distance(a.pos, lastPos[i]);
                if (moved > (length(a.vel) + 30.0f) * kPhysicsDt * 1.5f + 0.05f) r.teleport = true;
            }
            lastPos[i] = a.pos;
            wasActive[i] = true;
            if (i == 0) continue;
            const AiPilot& pilot = sim.pilots[static_cast<size_t>(i)];
            r.statesSeen |= 1 << static_cast<int>(pilot.state);
            if (pilot.state != lastState[i]) {
                if (i <= 2 && m.phase == MissionPhase::ClearChannel) { ++changedThisTick; ++r.wave1Decisions; }
                lastState[i] = pilot.state;
                if (pilot.state == AiState::Attack && r.firstAttackClock < 0.0f) r.firstAttackClock = m.clock;
            }
            const ControlInput& c = a.input;
            if (absf(c.pitch) > 1.001f || absf(c.roll) > 1.001f || absf(c.yaw) > 1.001f || c.throttle < -0.001f || c.throttle > 1.001f) r.inputRange = false;
            if (a.roundsFired > 0 && r.firstEnemyShot < 0.0f) { r.firstEnemyShot = m.clock; if (!m.airborne) r.fireBeforeAirborne = true; }
            if (a.state == AircraftState::Flying) {
                float east = a.pos.x - kPatrolCenterEast, north = -a.pos.z - kPatrolCenterNorth;
                r.maxEnemyRadius = maxf(r.maxEnemyRadius, std::sqrt(east * east + north * north));
                if (r.firstMergeClock < 0.0f && distance(a.pos, sim.player().pos) < 600.0f) r.firstMergeClock = m.clock;
            }
            if ((a.events & (EvCrashGround | EvCrashWater | EvCrashBuilding)) && a.damageTaken == 0.0f) ++r.undamagedCrashes;
        }
        if (changedThisTick >= 2) ++r.sameTickDecisions;
        r.maxBullets = std::max(r.maxBullets, sim.liveBullets);
        r.maxParticles = std::max(r.maxParticles, sim.liveParticles);
        r.maxDebris = std::max(r.maxDebris, sim.liveDebris);
        if (sim.liveBullets > kMaxBullets || sim.liveParticles > kMaxParticles || sim.liveDebris > kMaxDebris) r.particleOverflow = true;
        if (sim.missionOver() && m.aftermath > 4.0f) break;
    }
    const Aircraft& p = sim.player();
    r.mission = sim.mission;
    r.simSeconds = sim.simTime;
    r.groundRoll = bot.liftoffNorth + 690.0f;
    r.rotationIas = bot.rotationIas;
    r.maxLateral = bot.maxLateralError;
    r.playerRounds = p.roundsFired;
    r.playerHits = p.roundsHit;
    r.rocketsFired = p.rocketsFired;
    r.rocketHits = p.rocketsHit;
    r.damageTaken = p.damageTaken;
    r.gearDownAtEnd = p.gearPos >= 0.99f;
    r.speedAtEnd = length(p.vel);
    for (int i = 1; i < kMaxAircraft; ++i) {
        r.enemyRoundsFired += sim.aircraft[static_cast<size_t>(i)].roundsFired;
        r.enemyRoundsHit += sim.aircraft[static_cast<size_t>(i)].roundsHit;
    }
    r.digest = simDigest(sim);
    return r;
}

std::string phaseList(const std::vector<MissionPhase>& phases) {
    std::string s;
    for (size_t i = 0; i < phases.size(); ++i) s += std::string(i ? " -> " : "") + missionPhaseName(phases[i]);
    return s;
}

std::string stateList(int mask) {
    std::string s;
    for (int i = 1; i < static_cast<int>(AiState::Count); ++i)
        if (mask & (1 << i)) s += std::string(s.empty() ? "" : ", ") + aiStateName(static_cast<AiState>(i));
    return s;
}

void testFullMission() {
    section("Complete mission, test pilot with the invulnerability fixture [keys + one fixture: the player's aircraft takes no damage]");
    info("Everything else is the real game: the automated test pilot presses ordinary keys, the four hostile aircraft are flown by their artificial pilots,");
    info("and every kill needs real projectiles. The fixture only keeps the run alive long enough to exercise every mission phase reproducibly.");
    MissionRun r = flyMission(true, 1500.0f);
    const std::vector<MissionPhase> expected = {MissionPhase::Ready, MissionPhase::Takeoff, MissionPhase::ClearChannel, MissionPhase::Intercept, MissionPhase::ReturnToBase, MissionPhase::Complete};
    check("mission state sequence", r.phases == expected, "%s", phaseList(r.phases).c_str());
    check("all four hostile aircraft destroyed by weapons fire", r.mission.kills == 4 && r.playerHits > 0, "%d kills with %d gun hits from %d rounds (%.1f%%) and %d of %d rockets", r.mission.kills,
          r.playerHits, r.playerRounds, d(r.playerRounds > 0 ? 100.0f * static_cast<float>(r.playerHits) / static_cast<float>(r.playerRounds) : 0.0f), r.rocketHits, r.rocketsFired);
    check("valid landing", r.mission.landed && r.mission.touchOnRunway && r.gearDownAtEnd && r.speedAtEnd * kMsToKmh < 25.0f && r.mission.touchSink < 3.0f,
          "touchdown on the runway %.1f m from the centerline at %.2f m/s sink, %d bounce(s), gear down, stopped; landing score %d%s", d(absf(r.mission.touchPos.x)), d(r.mission.touchSink),
          r.mission.bounces, r.mission.landingScore, r.mission.precision ? " (precision bonus)" : "");
    check("scoring", r.mission.score == 5000 + r.mission.landingScore && r.mission.score <= 6500 && r.mission.score >= 6000, "3 x 1,000 + 2,000 + landing %d = %d (maximum 6,500)", r.mission.landingScore,
          r.mission.score);
    info("mission time %.0f s; ground roll %.0f m, rotation at %.0f km/h, %.1f m off the centerline; liftoff %.1f s after brake release", d(r.mission.endClock), d(r.groundRoll), d(r.rotationIas),
         d(r.maxLateral), d(r.liftoffClock));
    info("first wave active %.1f s, first attack run begins %.1f s, first aircraft within 600 m %.1f s, first enemy round %.1f s after brake release", d(r.firstWaveClock), d(r.firstAttackClock),
         d(r.firstMergeClock), d(r.firstEnemyShot));
    check("first engagement timing", r.firstAttackClock > 35.0f && r.firstAttackClock < 60.0f, "the lead fighter commits to its attack run %.1f s after brake release (design: roughly 35 to 60 s); it is within 600 m at %.1f s",
          d(r.firstAttackClock), d(r.firstMergeClock));
    check("no enemy gunfire before the player is airborne", !r.fireBeforeAirborne && (r.firstEnemyShot < 0.0f || r.firstEnemyShot > r.liftoffClock), "first enemy round at %.1f s, liftoff at %.1f s",
          d(r.firstEnemyShot), d(r.liftoffClock));
    check("artificial pilots fly through the normal flight model", r.finite && !r.teleport && r.inputRange, "no jump in any aircraft position, all control demands within -1..1, all states finite");
    const int required = (1 << static_cast<int>(AiState::Patrol)) | (1 << static_cast<int>(AiState::Approach)) | (1 << static_cast<int>(AiState::Attack)) | (1 << static_cast<int>(AiState::Break)) |
                         (1 << static_cast<int>(AiState::Extend)) | (1 << static_cast<int>(AiState::Regroup)) | (1 << static_cast<int>(AiState::Disabled));
    check("pilot states visited during the mission", (r.statesSeen & required) == required, "%s", stateList(r.statesSeen).c_str());
    check("decisions are staggered", r.wave1Decisions > 10 && r.sameTickDecisions * 10 <= r.wave1Decisions, "%d state changes of the first two fighters, %d of them on the same physics tick", r.wave1Decisions,
          r.sameTickDecisions);
    check("enemies stay inside the patrol area", r.maxEnemyRadius < kPatrolRadius, "largest distance of a flying enemy from the patrol center: %.0f m (limit 12,000 m)", d(r.maxEnemyRadius));
    check("no undamaged enemy flies into the surface", r.undamagedCrashes == 0, "%d crashes of aircraft that had taken no damage", r.undamagedCrashes);
    check("bounded pools", !r.particleOverflow, "peak live rounds %d of %d, particles %d of %d, debris pieces %d of %d", r.maxBullets, kMaxBullets, r.maxParticles, kMaxParticles, r.maxDebris, kMaxDebris);
    info("enemy gunnery against the invulnerable player: %d rounds fired, %d hits registered", r.enemyRoundsFired, r.enemyRoundsHit);
    MissionRun again = flyMission(true, 1500.0f);
    check("the mission run is reproducible", again.digest == r.digest && again.mission.endClock == r.mission.endClock, "a second run ends in the identical state after %.1f s of mission time", d(again.mission.endClock));

    section("Complete mission, test pilot without any fixture [gameplay]");
    info("The same automated pilot in a fair fight. The outcome is reported as it is; only invariants are checked.");
    MissionRun fair = flyMission(false, 1500.0f);
    const char* outcome = fair.mission.phase == MissionPhase::Complete ? "MISSION COMPLETE" : (fair.mission.phase == MissionPhase::Failed ? failReasonText(fair.mission.failReason) : "still in progress at the time limit");
    info("outcome: %s; phases %s; mission time %.0f s; kills %d; score %d; damage taken %.0f; %d of %d rounds hit; enemies fired %d rounds and hit %d", outcome, phaseList(fair.phases).c_str(),
         d(fair.mission.phase == MissionPhase::Failed || fair.mission.phase == MissionPhase::Complete ? fair.mission.endClock : fair.mission.clock), fair.mission.kills, fair.mission.score,
         d(fair.damageTaken), fair.playerHits, fair.playerRounds, fair.enemyRoundsFired, fair.enemyRoundsHit);
    check("fair-fight run keeps its invariants", fair.finite && !fair.teleport && fair.inputRange && !fair.fireBeforeAirborne && !fair.particleOverflow && fair.phases.size() >= 3 &&
                                                     fair.phases[1] == MissionPhase::Takeoff && fair.phases[2] == MissionPhase::ClearChannel,
          "takeoff and first wave reached, no invalid state, no jump, pools bounded");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        g_filter = argv[1];
        g_filterActive = !g_filter.empty();
    }
    if (argc > 0 && argv[0]) {
        std::string self = argv[0];
        size_t pos = self.find_last_of("\\/");
        if (pos != std::string::npos) g_scratchDir = self.substr(0, pos);
    }
    emitLine("BREAKWATER automated tests (no window, no graphics device)");
    emitLine("Build: " + buildInfoText());
    emitLine("Legend: [fixture] isolated arrangement, [keys] complete simulation driven by key bits, [gameplay] complete mission without fixtures");
    double t0 = nowSeconds();
    World world;
    world.generate();
    g_world = &world;

    KeyTakeoff takeoff;
    if (wanted("math")) testMath();
    if (wanted("world")) testWorld();
    if (wanted("ground") || wanted("tuning")) testGroundAndTakeoff(takeoff);
    if (wanted("tuning")) testTuning(takeoff);
    if (wanted("stall")) testStallGlideEnergy();
    if (wanted("impact")) testImpacts();
    if (wanted("framerate")) testFrameRateIndependence();
    if (wanted("guns")) testGuns();
    if (wanted("rockets")) testRockets();
    if (wanted("damage")) testDamage();
    if (wanted("rules")) testMissionRules();
    if (wanted("ai")) testPerceptionAndAi();
    if (wanted("mission")) testFullMission();

    emitLine("");
    emitLine(formatString("Result: %d checks passed, %d failed, %.1f s", g_passed, g_failed, nowSeconds() - t0));
    emitLine(g_failed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED");
    writeFileText(joinPath(g_scratchDir, "tests_report.txt"), g_report);
    return g_failed > 250 ? 250 : g_failed;
}
