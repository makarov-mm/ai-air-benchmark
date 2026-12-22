#include "app/camera.h"

#include "world/world.h"

namespace bw {
namespace {

/// Bank angle of the camera for a bank angle of the aircraft. Ordinary turns are followed by less than half,
/// inverted flight completely, so the view stays continuous through rolls and loops.
float FollowedBank(float bank) {
    const float share = Lerp(FlightCamera::kRollShare, 1.0f, SmoothStep(Radians(75.0f), Radians(165.0f), std::abs(bank)));
    return bank * share;
}

float SmoothNoise(float t, uint32_t seed) {
    const auto lattice = [&](int i) { return std::sin(static_cast<float>(i) * 78.233f + static_cast<float>(seed) * 12.9898f) * 43758.547f; };
    const float base = std::floor(t), f = t - base;
    const auto value = [&](int i) {
        const float v = lattice(i);
        return (v - std::floor(v)) * 2.0f - 1.0f;
    };
    return Lerp(value(static_cast<int>(base)), value(static_cast<int>(base) + 1), Smooth01(f));
}

}  // namespace

Quat FlightCamera::TargetFrame(const CameraInput& input) const {
    const Quat q = input.aircraft.orientation;
    const float bank = BankOf(q), steep = std::abs(q.Forward().y);
    const float relative = (bank - FollowedBank(bank)) * (1.0f - SmoothStep(0.78f, 0.97f, steep));
    const Quat flying = q * Quat::AxisAngle({0, 0, 1}, relative);
    // On the wheels the view stays level instead of following the parked attitude.
    const Quat level = QuatFromHeadingPitchBank(HeadingOf(q.Forward()), 0.0f, 0.0f);
    return Slerp(flying, level, ground_);
}

Vec3d FlightCamera::ResolveObstacles(const World& world, const Vec3d& target, const Vec3d& wanted, float dt) {
    // Buildings between the aircraft and the camera pull the camera closer.
    double t = 1.0;
    float allowed = 1.0f;
    if (world.scenery.IntersectSegment(target, wanted, t)) allowed = Clamp(static_cast<float>(t) - 0.06f, 0.25f, 1.0f);
    obstruction_ = allowed < obstruction_ ? allowed : Approach(obstruction_, allowed, 0.7f * dt);
    Vec3d position = Lerp(target, wanted, static_cast<double>(obstruction_));
    const double floor = std::max(world.terrain.SurfaceHeight(position.x, position.z), world.terrain.SurfaceHeight(position.x, position.z + 2.0)) + 1.15;
    position.y = std::max(position.y, floor);
    return position;
}

void FlightCamera::Update(const CameraInput& input, const World& world, double step) {
    const auto dt = static_cast<float>(step);
    state_.cut = !valid_ || input.cowling != cowling_ || input.rear != rear_;
    cowling_ = input.cowling;
    rear_ = input.rear;
    const bool level = input.onGround && input.groundSpeed < 85.0;
    if (!valid_) ground_ = level ? 1.0f : 0.0f;
    else ground_ = Approach(ground_, level ? 1.0f : 0.0f, dt * (level ? 1.6f : 0.85f));

    const Quat target = TargetFrame(input);
    if (!valid_) {
        frame_ = target;
        angular_ = {};
        obstruction_ = 1.0f;
        shake_ = 0.0f;
    } else if (dt > 0.0f) {
        // Critically damped spring on the rotation with most of the target rate fed forward.
        constexpr float kFrequency = 9.0f;
        const Vec3 rate = input.aircraft.orientation.Rotate({input.angularVelocity.x, input.angularVelocity.y, input.angularVelocity.z * kRollShare}) * (0.80f * (1.0f - ground_));
        const int substeps = std::max(1, static_cast<int>(std::ceil(dt / 0.008f)));
        const float h = dt / static_cast<float>(substeps);
        for (int i = 0; i < substeps; ++i) {
            const Vec3 error = (target * frame_.Conjugate()).ToRotationVector();
            angular_ += (error * (kFrequency * kFrequency) + (rate - angular_) * (2.0f * kFrequency)) * h;
            frame_ = (Quat::FromRotationVector(angular_ * h) * frame_).Normalized();
        }
    }

    // Portrait windows need a wider vertical angle and more distance to keep both wing tips in view.
    const float portrait = Saturate((1.55f - input.aspect) / (1.55f - 0.56f));
    const float span = static_cast<float>(input.aircraft.spec->span);
    const float distance = kDistance + 2.4f * portrait;
    float fov = std::max(Radians(50.0f), 2.0f * std::atan(span / (2.0f * distance * 0.80f * input.aspect)));
    fov += Radians(5.0f) * SmoothStep(260.0f, 620.0f, static_cast<float>(input.indicatedAirspeed * 3.6));

    const Vec3d anchor = input.aircraft.position;
    const Quat attitude = input.aircraft.orientation;
    Vec3d position;
    Quat orientation;
    state_.nearPlane = 0.35f;
    if (input.rear) {
        // In front of the nose, looking back over the aircraft
        const Vec3d wanted = anchor + Vec3d(frame_.Rotate({0.0f, kHeight * 0.85f, -distance * 0.92f}));
        position = ResolveObstacles(world, anchor + Vec3d(frame_.Rotate({0, 1.4f, 0})), wanted, dt);
        orientation = LookRotation(Normalize(Vec3(anchor + Vec3d(frame_.Rotate({0, 0, kLookAhead})) - position)), frame_.Up());
    } else if (input.cowling) {
        // Fixed to the airframe just ahead of the windshield, above the cowling
        position = anchor + Vec3d(attitude.Rotate({0.0f, static_cast<float>(input.aircraft.spec->cameraHeight), -0.70f}));
        orientation = attitude;
        fov = std::max(Radians(60.0f), 2.0f * std::atan(0.62f / input.aspect));
        state_.nearPlane = 0.10f;
    } else {
        const Vec3d wanted = anchor + Vec3d(frame_.Rotate({0.0f, kHeight + 0.4f * portrait, distance}));
        position = ResolveObstacles(world, anchor + Vec3d(frame_.Rotate({0, 1.4f, 0})), wanted, dt);
        // The flight path leads the view slightly.
        Vec3 lead;
        const double speed = Length(input.velocity);
        if (speed > 25.0) lead = ClampLength(Vec3(input.velocity / speed) - attitude.Forward(), 0.25f) * (3.2f * (1.0f - ground_));
        const Vec3 look = Vec3(anchor - position) + frame_.Rotate({0, 0, -kLookAhead}) + lead;
        orientation = LookRotation(Normalize(look), frame_.Up());
    }
    // A new window shape is framed at once, also while the game is paused.
    const bool reshaped = std::abs(input.aspect - aspect_) > 0.01f;
    aspect_ = input.aspect;
    fov_ = valid_ && !state_.cut && !reshaped ? fov_ + (fov - fov_) * Damp(4.0f, dt) : fov;

    // Brief, restrained shake
    shake_ = std::min(shake_ * std::exp(-7.0f * dt) + input.shake * (dt > 0.0f ? 1.0f : 0.0f), 2.6f);
    float amount = shake_;
    if (input.onGround) amount += 0.10f * Saturate(static_cast<float>(input.groundSpeed) / 50.0f);
    else amount += 0.55f * static_cast<float>(SmoothStep(0.08, 0.45, input.separation));
    if (amount > 1e-3f && dt >= 0.0f) {
        shakeTime_ += dt;
        const float scale = Radians(0.42f) * std::min(amount, 2.0f) * (input.cowling && !input.rear ? 0.7f : 1.0f);
        const Vec3 wobble{SmoothNoise(shakeTime_ * 23.0f, 1), SmoothNoise(shakeTime_ * 21.0f, 2), SmoothNoise(shakeTime_ * 17.0f, 3)};
        orientation = orientation * Quat::FromRotationVector(wobble * scale);
        position += Vec3d(orientation.Rotate({wobble.y * 0.05f * amount, wobble.x * 0.05f * amount, 0.0f}));
    }

    state_.position = position;
    state_.orientation = orientation.Normalized();
    state_.verticalFov = fov_;
    valid_ = true;
}

}  // namespace bw
