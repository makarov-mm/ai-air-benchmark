#include "sim/mission.h"

#include "world/geography.h"

namespace bw {

const char* MissionPhaseName(MissionPhase phase) {
    static constexpr const char* kNames[] = {"READY", "TAKE OFF", "CLEAR THE CHANNEL", "INTERCEPT THE FORMATION", "RETURN AND LAND", "COMPLETE", "FAILED"};
    return kNames[static_cast<int>(phase)];
}

const char* FailureText(FailureReason reason) {
    static constexpr const char* kTexts[] = {"", "YOUR AIRCRAFT WAS DESTROYED", "YOU CRASHED INTO THE GROUND", "YOU CRASHED INTO THE SEA",
                                             "YOUR AIRCRAFT IS WRECKED", "YOU LEFT THE PATROL AREA", "OUT OF AMMUNITION"};
    return kTexts[static_cast<int>(reason)];
}

void Mission::Reset() { *this = Mission{}; }

void Mission::Start() {
    if (phase_ != MissionPhase::Ready) return;
    phase_ = MissionPhase::TakeOff;
    Announce("CLEARED FOR TAKEOFF", BannerTone::Good, 3.0);
}

void Mission::Announce(std::string_view text, BannerTone tone, double duration) { banner_ = {text, tone, duration}; }

std::string_view Mission::Objective() const {
    switch (phase_) {
    case MissionPhase::Ready: return "TAKE OFF, CLEAR THE CHANNEL, STOP THE STRIKE AIRCRAFT, LAND SAFELY";
    case MissionPhase::TakeOff: return airborne_ ? "FLY NORTH TO THE CHANNEL" : "TAKE OFF FROM RUNWAY 36";
    case MissionPhase::ClearChannel: return "DESTROY BOTH FIGHTERS";
    case MissionPhase::Intercept: return "DESTROY THE STRIKE AIRCRAFT AND ITS ESCORT";
    case MissionPhase::ReturnToBase: return "RETURN TO BASE AND LAND";
    case MissionPhase::Complete: return "MISSION COMPLETE";
    default: return "MISSION FAILED";
    }
}

void Mission::Fail(FailureReason reason) {
    if (Finished() || phase_ == MissionPhase::Ready) return;
    failure_ = reason;
    phase_ = MissionPhase::Failed;
    marker_.active = false;
}

void Mission::Finish(MissionPhase phase, const Combat& combat) {
    const CombatStats& stats = combat.Stats(kPlayer);
    result_.time = time_;
    result_.roundsFired = stats.roundsFired;
    result_.roundsHit = stats.roundsHit;
    result_.rocketsFired = stats.rocketsFired;
    result_.rocketsHit = stats.rocketsHit;
    result_.damageTaken = stats.damageTaken;
    result_.totalScore = score_;
    phase_ = phase;
    finalized_ = true;
}

void Mission::UpdateScore(std::span<const Aircraft> aircraft) {
    for (const Aircraft& a : aircraft) {
        if (a.id == kPlayer || !a.counted || credited_[static_cast<size_t>(a.id)]) continue;
        credited_[static_cast<size_t>(a.id)] = true;
        const bool manta = a.spec->type == AircraftType::Manta;
        score_ += manta ? kMantaScore : kViperScore;
        ++destroyed_;
        ++(manta ? result_.mantas : result_.vipers);
        Announce(manta ? "STRIKE AIRCRAFT DESTROYED" : "FIGHTER DESTROYED", BannerTone::Good, 3.0);
    }
}

void Mission::UpdateBoundary(const Aircraft& player, double dt) {
    const Vec3d p = player.Position();
    const double range = std::sqrt(Square(p.x - geo::kPatrolCenterEastNorth.x) + Square(-p.z - geo::kPatrolCenterEastNorth.y));
    outside_ = range > geo::kPatrolRadius || p.y > geo::kPatrolCeiling;
    nearBoundary_ = !outside_ && (range > geo::kPatrolRadius - geo::kPatrolLateralWarning || p.y > geo::kPatrolCeiling - geo::kPatrolCeilingWarning);
    boundary_ = outside_ ? boundary_ - dt : kBoundaryGrace;
    if (boundary_ <= 0.0) Fail(FailureReason::LeftPatrolArea);
}

void Mission::UpdateAmmunition(std::span<const Aircraft> aircraft, const Combat& combat, double dt) {
    const Aircraft& player = aircraft[kPlayer];
    bool capable = false;
    for (const Aircraft& a : aircraft) {
        if (a.id == kPlayer || !a.Alive()) continue;
        bool powered = false;
        for (int i = 0; i < a.spec->engines; ++i) powered |= a.integrity[Index(i == 0 ? Part::EngineLeft : Part::EngineRight)] > 0.0;
        capable |= powered;
    }
    const bool enemiesLeft = destroyed_ < kEnemyTotal && (capable || !strikeSpawned_ || !channelSpawned_);
    const bool empty = player.RoundsLeft() == 0 && player.RocketsLeft() == 0 && combat.LiveRounds(kPlayer) == 0 && combat.LiveRockets() == 0;
    // Burning engines may still finish an aircraft, so wait a moment before giving up.
    emptyTime_ = empty && enemiesLeft ? emptyTime_ + dt : 0.0;
    if (emptyTime_ > 6.0) Fail(FailureReason::OutOfAmmunition);
}

void Mission::UpdateLanding(const Aircraft& player, double dt) {
    const FlightState& s = player.flight;
    if (!s.onGround && s.heightAboveGround > 8.0) flewHome_ = true;
    if (!s.mainWheelsOnGround) lastSink_ = std::max(-s.velocity.y, 0.0);
    if (s.mainWheelsOnGround) {
        if (flewHome_ && !touched_) {
            touched_ = true;
            touchdownSink_ = lastSink_;
            const Vec3d& p = s.pose.position;
            precision_ = geo::OnRunway(p) && std::abs(p.x) <= 5.0 && touchdownSink_ <= 2.0;
        }
        airTime_ = 0.0;
    } else if (touched_) {
        airTime_ += dt;
        if (airTime_ > 0.18) bounced_ = true;
    }
    bool wheels = true;
    for (int i = 0; i < 2; ++i) {
        const Vec3d axle = s.pose.ToWorld(player.spec->wheels[static_cast<size_t>(i)].axle);
        wheels &= s.wheel[static_cast<size_t>(i)].contact && geo::OnRunway(axle);
    }
    const bool stopped = player.Alive() && wheels && s.gear >= 1.0 && s.groundSpeed < kStopSpeed;
    stopTime_ = stopped ? stopTime_ + dt : 0.0;
}

void Mission::UpdatePrompt(const Aircraft& player) {
    const FlightState& s = player.flight;
    const double speed = MsToKmh(s.indicatedAirspeed);
    const bool gearDown = player.controls.gearDown;
    prompt_ = {};
    if (phase_ == MissionPhase::TakeOff || phase_ == MissionPhase::ClearChannel) {
        if (s.onGround) {
            if (s.throttle < 0.9) prompt_ = "W - INCREASE THROTTLE";
            else if (speed >= 150.0) prompt_ = "DOWN - PULL UP";
            else prompt_ = "Q / E - KEEP TO THE CENTERLINE";
        } else if (gearDown && s.heightAboveGround > 6.0 && s.velocity.y > 0.5) {
            prompt_ = "G - RETRACT GEAR";
        } else if (!gearDown && player.controls.flaps != FlapSetting::Up && (speed > 195.0 || s.heightAboveGround > 45.0)) {
            prompt_ = "F - SET FLAPS UP";
        } else if (phase_ == MissionPhase::TakeOff && airborne_ && airborneTime_ > 25.0) {
            prompt_ = "TURN TOWARD THE CHANNEL MARKER";
        }
    } else if (phase_ == MissionPhase::ReturnToBase) {
        const double range = std::sqrt(Square(s.pose.position.x) + Square(s.pose.position.z));
        if (s.onGround) {
            if (!geo::OnRunway(s.pose.position) && s.groundSpeed < 14.0) prompt_ = "TAXI ONTO THE RUNWAY AND STOP";
            else if (s.groundSpeed > kStopSpeed) prompt_ = "B - BRAKE   S - THROTTLE IDLE";
            else if (stopTime_ <= 0.0) prompt_ = "STOP ON THE RUNWAY";
        } else if (range < 4200.0) {
            if (!gearDown) prompt_ = "G - LOWER GEAR";
            else if (player.controls.flaps != FlapSetting::Landing) prompt_ = "F - SET FLAPS TO LANDING";
            else if (speed > 230.0) prompt_ = "S - REDUCE SPEED BELOW 200";
        }
    }
}

void Mission::UpdateApproach(const FlightState& s) {
    // The marker leads to the approach point first and then to the touchdown zone. It returns after a missed approach.
    const Vec3d& p = s.pose.position;
    if (!onFinal_ && std::hypot(p.x - geo::kApproachMarker.x, p.z - geo::kApproachMarker.z) < 480.0) onFinal_ = true;
    if (onFinal_ && !s.onGround && (std::abs(p.x) > 950.0 || p.z > geo::kApproachMarker.z + 900.0 || p.z < -geo::kRunwayHalfLength - 300.0)) onFinal_ = false;
    marker_ = {!s.onGround, onFinal_ ? Vec3d{0.0, geo::kRunwayAltitude, geo::kRunwayHalfLength - 130.0} : geo::kApproachMarker, onFinal_ ? "RUNWAY 36" : "APPROACH"};
}

MissionCommands Mission::Update(std::span<const Aircraft> aircraft, const Combat& combat, double dt) {
    MissionCommands commands;
    const Aircraft& player = aircraft[kPlayer];
    banner_.remaining = std::max(0.0, banner_.remaining - dt);
    if (phase_ == MissionPhase::Ready) return commands;
    if (Finished()) {
        if (!finalized_) Finish(phase_, combat);
        sinceFinished_ += dt;
        return commands;
    }
    time_ += dt;
    const FlightState& s = player.flight;
    if (!airborne_ && !s.onGround && s.heightAboveGround > 4.0) airborne_ = true;
    if (airborne_) airborneTime_ += dt;
    marker_ = {};
    UpdateScore(aircraft);
    UpdateBoundary(player, dt);

    switch (phase_) {
    case MissionPhase::TakeOff:
        marker_ = {airborne_, geo::kChannelMarker, "CHANNEL"};
        if (airborne_ && !s.onGround && -s.pose.position.z > kTriggerNorth) {
            phase_ = MissionPhase::ClearChannel;
            channelSpawned_ = true;
            commands.spawnChannelFlight = true;
            Announce("TWO FIGHTERS INBOUND", BannerTone::Alert, 5.0);
        }
        break;
    case MissionPhase::ClearChannel:
        marker_ = {true, geo::kChannelMarker, "CHANNEL"};
        if (destroyed_ >= 2) {
            phase_ = MissionPhase::Intercept;
            strikeSpawned_ = true;
            commands.spawnStrikeFlight = true;
            Announce("INTERCEPT THE STRIKE AIRCRAFT", BannerTone::Alert, 5.0);
        }
        break;
    case MissionPhase::Intercept:
        if (destroyed_ >= kEnemyTotal) {
            phase_ = MissionPhase::ReturnToBase;
            Announce("AREA CLEAR - RETURN TO BASE", BannerTone::Good, 6.0);
        }
        break;
    case MissionPhase::ReturnToBase:
        UpdateApproach(s);
        UpdateLanding(player, dt);
        if (stopTime_ >= kStopTime) {
            result_.landingScore = kLandingScore + (PrecisionLanding() ? kPrecisionBonus : 0);
            score_ += result_.landingScore;
            Finish(MissionPhase::Complete, combat);
            Announce("MISSION COMPLETE", BannerTone::Good, 6.0);
            return commands;
        }
        break;
    default: break;
    }
    UpdatePrompt(player);
    if (phase_ == MissionPhase::ClearChannel || phase_ == MissionPhase::Intercept) UpdateAmmunition(aircraft, combat, dt);

    // An aircraft resting on its belly or without power away from the runway cannot continue.
    const bool dead = player.integrity[Index(Part::EngineLeft)] <= 0.0;
    const bool stranded = player.Alive() && s.onGround && s.groundSpeed < 1.5 && (s.contact.active || s.gear < 0.98 || (dead && stopTime_ <= 0.0));
    wreckTime_ = stranded ? wreckTime_ + dt : 0.0;
    if (wreckTime_ > 1.5) Fail(FailureReason::Wrecked);
    if (phase_ == MissionPhase::Failed) Finish(MissionPhase::Failed, combat);
    return commands;
}

}  // namespace bw
