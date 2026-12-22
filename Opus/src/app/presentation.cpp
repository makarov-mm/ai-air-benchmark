#include "app/presentation.h"

#include "app/scene_builder.h"
#include "world/world.h"

namespace bw {

void Presentation::Reset() {
    effects_.Reset();
    camera_.Reset();
    hud_.Reset();
    events_.clear();
    fresh_ = true;
}

void Presentation::Observe(Simulation& simulation, double age) {
    std::vector<SimEvent>& events = simulation.Weapons().events;
    effects_.Consume(simulation, events, age);
    events_.insert(events_.end(), events.begin(), events.end());
    events.clear();
}

void Presentation::Trace(Simulation& simulation, double dt) {
    Observe(simulation, 0.0);
    effects_.Emit(simulation, 1.0, dt);
    effects_.TakeShake();
    events_.clear();
}

void Presentation::Compose(const Simulation& simulation, const ViewState& view, double alpha, double dt, double clock, uint32_t width, uint32_t height) {
    const Aircraft& player = simulation.Player();
    const FlightState& s = player.flight;
    effects_.Emit(simulation, alpha, dt);

    scene_.aircraft.clear();
    scene_.debris.clear();
    scene_.rockets.clear();
    scene_.chunks.clear();
    scene_.particles.clear();
    scene_.lights.clear();
    scene_.foam.clear();
    scene_.scorch.clear();
    scene_.wheels = {};

    CameraInput input;
    input.aircraft = ViewOf(player, alpha);
    input.velocity = s.velocity;
    input.angularVelocity = Vec3(s.omega);
    input.indicatedAirspeed = s.indicatedAirspeed;
    input.separation = s.separation;
    input.onGround = s.onGround;
    input.groundSpeed = s.groundSpeed;
    // After the aircraft is gone the view stays behind the wreckage.
    input.cowling = view.cowling && player.bodyIntact;
    input.rear = view.rear && player.bodyIntact;
    input.aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1u));
    input.shake = effects_.TakeShake();
    camera_.Update(input, world_, dt);

    scene_.camera = camera_.State();
    scene_.time = std::max((static_cast<double>(simulation.Tick()) - 1.0 + alpha) * kTick, 0.0);
    scene_.deltaTime = dt;
    scene_.focus = input.aircraft.position;
    scene_.camera.cut = scene_.camera.cut || interrupted_;
    scene_.rebuildEnvironment = fresh_ || interrupted_;
    scene_.cowlingView = input.cowling && !input.rear;
    AddSimulation(scene_, simulation, alpha);
    effects_.Fill(scene_, simulation, alpha);
    if (player.bodyIntact && s.heightAboveGround < 40.0) {
        const Pose pose{input.aircraft.position, Quatd(input.aircraft.orientation)};
        for (size_t i = 0; i < 3; ++i) {
            const WheelSpec& wheel = player.spec->wheels[i];
            if (s.gear < 0.95) continue;
            const Vec3d contact = pose.ToWorld(wheel.axle + Vec3d{0.0, s.wheel[i].compression - wheel.radius, 0.0});
            const double clearance = contact.y - world_.terrain.Height(contact);
            const float strength = static_cast<float>(1.0 - SmoothStep(0.0, 0.7, clearance));
            scene_.wheels[i] = Vec4(Vec3(contact - scene_.camera.position), static_cast<float>(i < 2 ? 0.62 : 0.30) * strength);
        }
        const double wash = Saturate(s.engine[0].rpm / player.spec->maxRpm) * (1.0 - SmoothStep(4.0, 16.0, s.heightAboveGround));
        scene_.propWash = static_cast<float>(wash);
    } else {
        scene_.propWash = 0.0f;
    }

    hud_.Update(simulation, events_, dt);
    events_.clear();
    overlay_ = nullptr;
    if (view.hud) {
        HudInput hud;
        hud.simulation = &simulation;
        hud.camera = &scene_.camera;
        hud.alpha = alpha;
        hud.clock = clock;
        hud.paused = view.paused;
        hud.cowling = input.cowling;
        hud.rear = input.rear;
        hud.controls = view.controls;
        hud.clean = view.clean;
        hud.diagnostics = view.diagnostics;
        hud.replay = view.replay;
        hud.menuSelection = view.menuSelection;
        hud.bestScore = view.bestScore;
        hud.newBest = view.newBest;
        hud.measurements = &view.measurements;
        overlay_ = &hud_.Build(hud, width, height);
    }
    fresh_ = interrupted_ = false;
}

}  // namespace bw
