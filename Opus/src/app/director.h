// Staged 60-second sequence for the standardized graphics benchmark and its screenshot capture variant.
// Living aircraft follow predefined paths. Gunfire, rockets, damage, wrecks, debris and effects use the normal game code.
#pragma once

#include <initializer_list>
#include <vector>

#include "app/presentation.h"
#include "sim/simulation.h"

namespace bw {

struct Waypoint {
    double time{}, east{}, north{}, altitude{};
};

/// Natural cubic spline through timed waypoints with continuous acceleration.
class FlightPath {
public:
    FlightPath() = default;
    FlightPath(std::initializer_list<Waypoint> points);
    Vec3d Position(double time) const { return Evaluate(time, 0); }
    Vec3d Velocity(double time) const { return Evaluate(time, 1); }
    Vec3d Acceleration(double time) const { return Evaluate(time, 2); }
    double Begin() const { return times_.empty() ? 0.0 : times_.front(); }

private:
    Vec3d Evaluate(double time, int derivative) const;
    std::vector<double> times_;
    std::vector<Vec3d> points_, curvature_;
};

class Director {
public:
    static constexpr double kDuration = 60.0;
    static constexpr uint32_t kTicks = static_cast<uint32_t>(kDuration * kTicksPerSecond);

    Director(Simulation& simulation, Presentation& presentation);

    /// Jumps to a moment of the sequence by replaying its scene from the beginning.
    void Seek(uint32_t tick);
    uint32_t Tick() const { return tick_; }
    double Time() const { return tick_ * kTick; }
    bool Finished() const { return tick_ >= kTicks; }
    /// Advances the staged scene by one physics tick.
    void Step();
    bool Cowling() const { return scene_ == Scene::Cloud; }

private:
    enum class Scene { None, Departure, Coast, Cloud, Strike };
    static Scene SceneAt(uint32_t tick);
    void Begin(Scene scene);
    void PlaceAircraft(Aircraft& aircraft);
    void Follow(Aircraft& aircraft, const FlightPath& path, double time);
    void SetSurfaces(Aircraft& aircraft);
    /// Turns the nose toward a direction while keeping the wings of the path attitude.
    void AimAt(Aircraft& aircraft, const Vec3d& direction, double weight);
    void Appear(int id, AircraftType type, const FlightPath& path, double time);
    void Advance();
    bool At(double time) const { return tick_ == static_cast<uint32_t>(time * kTicksPerSecond + 0.5); }
    double TakeoffLead();

    Simulation& simulation_;
    Presentation& presentation_;
    Scene scene_{Scene::None};
    uint32_t tick_{};
    double leadIn_{-1.0};           ///< Seconds of take-off run that happen before the first scene
    FlightPath player_;
    std::vector<FlightPath> others_;
};

}  // namespace bw
