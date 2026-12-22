#include "app/scene_builder.h"

namespace bw {

AircraftView ViewOf(const Aircraft& a, double alpha) {
    const FlightState& s = a.flight;
    const Pose pose = Interpolate(a.previousPose, s.pose, alpha);
    AircraftView v;
    v.spec = a.spec;
    v.id = a.id;
    v.position = pose.position;
    v.orientation = Quat(pose.orientation);
    v.aileron = static_cast<float>(s.aileron);
    v.elevator = static_cast<float>(s.elevator);
    v.rudder = static_cast<float>(s.rudder);
    v.flap = static_cast<float>(s.flap);
    v.gear = static_cast<float>(s.gear);
    // Fast rotations are extrapolated backwards from the current tick.
    const double back = (1.0 - alpha) * kTick;
    for (size_t e = 0; e < 2; ++e) {
        v.propRpm[e] = static_cast<float>(s.engine[e].rpm);
        v.propAngle[e] = static_cast<float>(s.engine[e].propAngle - s.engine[e].rpm * 2.0 * kPi / 60.0 * back);
    }
    for (size_t w = 0; w < 3; ++w) {
        v.compression[w] = static_cast<float>(s.wheel[w].compression);
        v.wheelSpin[w] = static_cast<float>(std::fmod(s.wheel[w].spin - s.wheel[w].spinRate * back, 2.0 * kPi));
    }
    v.tailwheelSteer = s.onGround ? static_cast<float>(-s.rudder * Radians(28.0)) : 0.0f;
    v.rockets = a.rocketOnRail;
    v.lost = s.health.detached;
    for (size_t p = 0; p < kPartCount; ++p) v.integrity[p] = static_cast<float>(a.Fraction(static_cast<Part>(p)));
    v.marks = a.marks.data();
    v.markCount = a.markCount;
    return v;
}

void AddSimulation(SceneView& scene, const Simulation& simulation, double alpha) {
    for (const Aircraft& a : simulation.AllAircraft()) {
        if (a.Present()) scene.aircraft.push_back(ViewOf(a, alpha));
    }
    for (const Debris& d : simulation.Weapons().DebrisPieces()) {
        if (!d.alive) continue;
        const Pose pose = Interpolate(d.previousPose, d.pose, alpha);
        DebrisView v;
        v.section = d.section;
        v.source = d.source;
        v.position = pose.position;
        v.orientation = Quat(pose.orientation);
        v.pivot = Vec3(d.pivot);
        v.half = d.half;
        v.fade = static_cast<float>(Saturate((d.life - d.age) / 2.0));
        v.seed = d.seed;
        if (d.source >= 0) {
            const Aircraft& source = simulation.AllAircraft()[static_cast<size_t>(d.source)];
            v.spec = source.spec;
            v.marks = source.marks.data();
            v.markCount = source.markCount;
            v.lost = source.flight.health.detached;
        }
        scene.debris.push_back(v);
    }
    for (const Rocket& r : simulation.Weapons().Rockets()) {
        if (r.alive) scene.rockets.push_back({Lerp(r.previous, r.position, alpha), Quat(r.orientation)});
    }
}

}  // namespace bw
