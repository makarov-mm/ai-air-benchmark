// Visual effects driven by simulation events: smoke, fire, sprays, sparks, casings, light flashes and surface marks.
#pragma once

#include <array>
#include <vector>

#include "core/random.h"
#include "render/scene.h"
#include "sim/simulation.h"

namespace bw {

class Effects {
public:
    static constexpr size_t kMaxParticles = 14336;
    static constexpr size_t kMaxChunks = 768;

    void Reset();
    /// Ages and moves everything that already exists. Call once per frame before the events of the new ticks arrive.
    void Advance(const World& world, double dt);
    /// Turns the events of one physics tick into effects. `age` is the time between that tick and the displayed moment,
    /// slightly negative for the newest tick because poses are interpolated.
    void Consume(const Simulation& simulation, const std::vector<SimEvent>& events, double age);
    /// Continuous sources such as engine smoke, fires and rocket motors.
    void Emit(const Simulation& simulation, double alpha, double dt);
    void Fill(SceneView& scene, const Simulation& simulation, double alpha) const;

    size_t ParticleCount() const { return particles_.size(); }
    size_t ChunkCount() const { return chunks_.size(); }
    /// Camera shake requested by events since the last call.
    float TakeShake();

private:
    struct Particle {
        Vec3d position;
        Vec3 velocity;
        float age{}, life{1.0f};
        float startSize{}, endSize{};
        float rotation{}, spin{};
        Vec3 color;
        float alpha{1.0f};
        float heat{}, cooling{};        ///< Initial heat and how fast it fades
        float buoyancy{}, drag{};
        float fadeIn{0.02f}, gravity{};
        float softness{1.0f};
        float length{};                 ///< Seconds of motion shown by a streak
        Vec3 stretch;                   ///< Half extent along the path of the source, joins the puffs of a trail
        float seed{};
        ParticleKind kind{};
    };
    struct Chunk {
        Vec3d position;
        Vec3 velocity, omega, half;
        Quat orientation;
        uint32_t color{};
        float age{}, life{1.0f}, seed{}, drag{};
    };
    struct Light {
        Vec3d position;
        Vec3 color;
        float radius{}, age{}, life{};
    };
    /// Burning wreckage or lingering smoke at a fixed place.
    struct Source {
        Vec3d position;
        float remaining{}, total{}, scale{1.0f}, debt{};
        bool water{};
    };
    /// Place where the sea meets a steep rock face
    struct Shore {
        Vec3d position;
        Vec3 seaward;
    };
    struct Mark {
        Vec3d position;
        float radius{}, age{}, life{}, growth{};
    };
    struct Trail {
        Vec3d last;
        float debt{};
        bool active{};
    };
    /// Point of a continuous trail and the time since the source passed it.
    struct Sample {
        Vec3d position;
        float age{};
        Vec3 stretch;
    };
    using Samples = std::array<Sample, 48>;

    Particle& Add(ParticleKind kind, const Vec3d& position, const Vec3& velocity, float life, float startSize, float endSize, const Vec3& color, float alpha);
    void AddChunk(const Vec3d& position, const Vec3& velocity, const Vec3& half, uint32_t color, float life, float drag);
    void AddLight(const Vec3d& position, const Vec3& color, float radius, float life);
    void AddFoam(const Vec3d& position, float radius, float life);
    void AddScorch(const Vec3d& position, float radius);

    void Sparks(const Vec3d& at, const Vec3& base, const Vec3& direction, int count, float speed, float life);
    void AirExplosion(const Vec3d& at, const Vec3& drift, float scale);
    void GroundExplosion(const Vec3d& at, const Vec3& drift, float scale);
    void WaterColumn(const Vec3d& at, const Vec3& drift, float scale);
    Particle& SmokePuff(const Vec3d& at, const Vec3& velocity, float darkness, float size, float life, float alpha, float heat);
    void EmitAircraft(const Aircraft& aircraft, double alpha, float dt);
    void EmitDebris(const Simulation& simulation, double alpha, float dt);
    void EmitRockets(const Simulation& simulation, double alpha, float dt);
    /// Waves that burst on steep rocky shores near the player
    void EmitSurf(const Simulation& simulation, float dt);
    /// Number of evenly spaced samples along the path since the last frame.
    int Follow(Trail& trail, const Vec3d& position, float spacing, float dt, Samples& samples);

    std::vector<Particle> particles_;
    std::vector<Chunk> chunks_;
    std::vector<Light> lights_;
    std::vector<Source> sources_;
    std::vector<Mark> foam_, scorch_;
    std::vector<Shore> rocks_;                             ///< Found once, the coast never changes
    std::array<Trail, kAircraftCount * 4> trails_{};
    std::array<float, kAircraftCount * 2> engineOut_{};   ///< Seconds since an engine died, its fire burns out slowly
    std::array<Trail, Combat::kMaxRockets> rocketTrails_{};
    std::array<Trail, Combat::kMaxDebris> debrisTrails_{};
    Random random_{kWorldSeed, 401};
    float shake_{};
    float bornAge_{};               ///< Age given to new particles so that emission does not depend on the frame rate
    double time_{};
};

}  // namespace bw
