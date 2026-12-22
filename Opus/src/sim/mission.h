// Harbor Patrol: phases, triggers, guidance, scoring, success and failure.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "sim/combat.h"
#include "sim/entities.h"

namespace bw {

enum class MissionPhase : uint8_t { Ready, TakeOff, ClearChannel, Intercept, ReturnToBase, Complete, Failed };
const char* MissionPhaseName(MissionPhase phase);

enum class FailureReason : uint8_t { None, AircraftDestroyed, CrashedIntoTerrain, CrashedIntoSea, Wrecked, LeftPatrolArea, OutOfAmmunition };
const char* FailureText(FailureReason reason);

enum class BannerTone : uint8_t { Neutral, Good, Alert };

struct Banner {
    std::string_view text;
    BannerTone tone{};
    double remaining{};
};

struct NavigationMarker {
    bool active{};
    Vec3d position;
    std::string_view label;
};

struct MissionResult {
    double time{};
    int vipers{}, mantas{};
    int roundsFired{}, roundsHit{};
    int rocketsFired{}, rocketsHit{};
    double damageTaken{};
    int landingScore{};
    int totalScore{};
    double Accuracy() const { return roundsFired > 0 ? static_cast<double>(roundsHit) / roundsFired : 0.0; }
};

/// Requests that the simulation carries out after the mission logic has run.
struct MissionCommands {
    bool spawnChannelFlight{};
    bool spawnStrikeFlight{};
};

class Mission {
public:
    static constexpr int kViperScore = 1000;
    static constexpr int kMantaScore = 2000;
    static constexpr int kLandingScore = 1000;
    static constexpr int kPrecisionBonus = 500;
    static constexpr int kMaximumScore = 6500;
    static constexpr int kEnemyTotal = 4;
    static constexpr double kBoundaryGrace = 20.0;
    static constexpr double kTriggerNorth = 1000.0;
    static constexpr double kStopSpeed = 25.0 / 3.6;
    static constexpr double kStopTime = 3.0;

    void Reset();
    void Start();
    MissionCommands Update(std::span<const Aircraft> aircraft, const Combat& combat, double dt = kTick);
    void Fail(FailureReason reason);

    MissionPhase Phase() const { return phase_; }
    FailureReason Failure() const { return failure_; }
    bool Running() const { return phase_ != MissionPhase::Ready && !Finished(); }
    bool Finished() const { return phase_ == MissionPhase::Complete || phase_ == MissionPhase::Failed; }
    double Time() const { return time_; }
    double SinceFinished() const { return sinceFinished_; }
    int Destroyed() const { return destroyed_; }
    int Score() const { return score_; }
    const MissionResult& Result() const { return result_; }
    const Banner& CurrentBanner() const { return banner_; }
    const NavigationMarker& Marker() const { return marker_; }
    std::string_view Objective() const;
    /// Contextual control hint for the current situation, empty when none applies.
    std::string_view Prompt() const { return prompt_; }

    bool OutsideArea() const { return outside_; }
    bool NearBoundary() const { return nearBoundary_; }
    double BoundaryCountdown() const { return boundary_; }
    bool Airborne() const { return airborne_; }
    double LandingHold() const { return stopTime_; }
    /// True while the player follows the final approach, after passing the approach marker.
    bool OnFinal() const { return onFinal_; }
    bool PrecisionLanding() const { return precision_ && !bounced_; }
    double TouchdownSink() const { return touchdownSink_; }

private:
    void Announce(std::string_view text, BannerTone tone, double duration = 4.0);
    void UpdateBoundary(const Aircraft& player, double dt);
    void UpdateScore(std::span<const Aircraft> aircraft);
    void UpdateApproach(const FlightState& state);
    void UpdateLanding(const Aircraft& player, double dt);
    void UpdateAmmunition(std::span<const Aircraft> aircraft, const Combat& combat, double dt);
    void UpdatePrompt(const Aircraft& player);
    void Finish(MissionPhase phase, const Combat& combat);

    MissionPhase phase_{MissionPhase::Ready};
    FailureReason failure_{FailureReason::None};
    double time_{}, sinceFinished_{};
    int score_{}, destroyed_{};
    std::array<bool, kAircraftCount> credited_{};
    MissionResult result_;
    Banner banner_;
    NavigationMarker marker_;
    std::string_view prompt_;

    bool airborne_{};
    double airborneTime_{};
    bool outside_{}, nearBoundary_{};
    double boundary_{kBoundaryGrace};
    double emptyTime_{};
    double wreckTime_{};

    // Landing assessment during the return phase
    bool flewHome_{}, touched_{}, precision_{}, bounced_{}, onFinal_{};
    double touchdownSink_{}, airTime_{}, stopTime_{}, lastSink_{};
    bool channelSpawned_{}, strikeSpawned_{};
    bool finalized_{};
};

}  // namespace bw
