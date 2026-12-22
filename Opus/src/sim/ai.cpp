#include "sim/ai.h"

#include "sim/combat.h"
#include "world/world.h"

namespace bw {
namespace {

constexpr int kDecisionInterval = 24;   // Ticks between decisions, staggered per aircraft
constexpr int kSightInterval = 12;

Vec3d Horizontal(const Vec3d& v) { return Normalize(Vec3d{v.x, 0.0, v.z}, Vec3d{0, 0, -1}); }

Vec3d Climbing(const Vec3d& horizontal, double angle) { return horizontal * std::cos(angle) + Vec3d{0, std::sin(angle), 0}; }

}  // namespace

const char* AiStateName(AiState state) {
    static constexpr const char* kNames[] = {"PATROL", "APPROACH", "ATTACK", "BREAK", "EVADE", "EXTEND", "REGROUP", "TERRAIN AVOIDANCE", "DISABLED"};
    return kNames[static_cast<int>(state)];
}

void AiPilot::Reset(AiRole role, int id, uint32_t seed) {
    *this = AiPilot{};
    role_ = role;
    id_ = id;
    random_.Seed(seed, 100u + static_cast<uint32_t>(id));
    side_ = id % 2 == 0 ? 1.0 : -1.0;
    orbitAngle_ = 0.0;
}

void AiPilot::Enter(AiState state) {
    if (state == state_) return;
    state_ = state;
    stateTime_ = 0.0;
    switch (state) {
    case AiState::Break: stateLimit_ = random_.Range(1.1, 1.9); break;
    case AiState::Evade:
        stateLimit_ = random_.Range(2.0, 3.4);
        maneuver_ = random_.Int(0, 2);
        break;
    case AiState::Extend: stateLimit_ = random_.Range(3.8, 6.5); break;
    case AiState::Regroup: stateLimit_ = random_.Range(7.0, 11.0); break;
    case AiState::Attack:
        aimError_ = {random_.Gaussian() * kAimError, random_.Gaussian() * kAimError};
        lastLead_ = leadRate_ = {};
        inRange_ = 0.0;
        burst_ = 0.0;
        burstPause_ = random_.Range(0.5, 0.9);
        break;
    default: stateLimit_ = 0.0; break;
    }
    if (state == AiState::Break || state == AiState::Evade) side_ = random_.Chance(0.5f) ? 1.0 : -1.0;
}

void AiPilot::Observe(const AiContext& context, const Aircraft& self) {
    const Aircraft& player = context.aircraft[kPlayer];
    if (context.tick % 6 == static_cast<uint32_t>(id_) % 6) {
        historyHead_ = (historyHead_ + 1) % static_cast<int>(history_.size());
        history_[static_cast<size_t>(historyHead_)] = {player.Position(), player.Velocity(), player.flight.acceleration + Vec3d{0, -kGravity, 0}, context.time};
    }
    if (context.tick % kSightInterval == static_cast<uint32_t>(id_ * 3) % kSightInterval) {
        const Vec3d offset = player.Position() - self.Position();
        const double distance = Length(offset);
        bool sees = player.Present() && player.life == LifeState::Flying && distance < kSightRange;
        if (sees) {
            // The cockpit hides a cone behind and below unless the pilot is already tracking.
            const Vec3d direction = offset / std::max(distance, 1.0);
            const Quatd& q = self.flight.pose.orientation;
            const bool blind = Dot(direction, q.Forward()) < -0.45 && Dot(direction, q.Up()) < 0.05;
            if (blind && distance > 320.0 && context.time - lastSeen_ > 2.0) sees = false;
        }
        if (sees) sees = context.world.terrain.LineOfSight(self.Position(), player.Position());
        if (sees) {
            const double clear = context.world.clouds.Transmittance(self.Position(), player.Position(), context.time);
            sees = clear > (visible_ ? 0.10 : 0.22);
        }
        visible_ = sees;
    }
    visibleTime_ = visible_ ? visibleTime_ + kTick : 0.0;
    if (visible_) {
        // Use the newest observation that is older than the reaction delay and extrapolate it.
        const Sighting* best = nullptr;
        for (const Sighting& s : history_) {
            if (s.time < 0.0 || context.time - s.time < kReactionDelay) continue;
            if (!best || s.time > best->time) best = &s;
        }
        if (best) {
            known_ = *best;
            lastSeen_ = context.time;
        }
    }
}

bool AiPilot::Threatened(const Aircraft& self, const Aircraft& player) const {
    if (!visible_ || !player.Alive()) return false;
    const Vec3d offset = player.Position() - self.Position();
    const double distance = Length(offset);
    if (distance > 620.0) return false;
    const Vec3d direction = offset / std::max(distance, 1.0);
    const bool behind = Dot(direction, self.flight.pose.orientation.Forward()) < -0.25;
    const bool aiming = Dot(player.flight.pose.orientation.Forward(), direction * -1.0) > std::cos(Radians(11.0));
    return behind && aiming;
}

bool AiPilot::TerrainConflict(const AiContext& context, const Aircraft& self) const {
    const Terrain& terrain = context.world.terrain;
    const Vec3d v = self.Velocity(), p = self.Position();
    const double speed = std::max(Length(v), 30.0);
    // Height lost while rolling upright and pulling out of the current dive
    const double dive = std::max(-v.y / speed, 0.0);
    const double tilt = Saturate((1.0 - self.flight.pose.orientation.Up().y) * 0.5);
    const double load = std::min(4.4, std::max(AvailableLoadFactor(*self.spec, self.flight) * 0.8, 1.35));
    const double recovery = speed * speed * (1.0 - std::sqrt(std::max(1.0 - dive * dive, 0.0))) / (kGravity * (load - 1.0)) + dive * speed * (0.45 + 1.5 * tilt);
    const double margin = role_ == AiRole::Strike ? 120.0 : 62.0;
    const double here = p.y - terrain.SurfaceHeight(p.x, p.z);
    if (here - recovery < margin * (state_ == AiState::TerrainAvoidance ? 1.5 : 1.0)) return true;
    // Rising ground along the track
    const double horizon = role_ == AiRole::Strike ? 11.0 : 7.5;
    for (double t = 0.75; t <= horizon; t += 0.75) {
        const Vec3d q = p + v * t;
        const double clearance = q.y - terrain.SurfaceHeight(q.x, q.z);
        if (clearance < margin * 0.8 && terrain.Height(q.x, q.z) > 3.0) return true;
    }
    return false;
}

bool AiPilot::AvoidCollision(const AiContext& context, const Aircraft& self, SteeringGoal& goal) const {
    constexpr double kHorizon = 2.1, kClearance = 40.0;
    double soonest = kHorizon;
    Vec3d away;
    for (const Aircraft& other : context.aircraft) {
        if (other.id == id_ || !other.Present()) continue;
        const Vec3d offset = other.Position() - self.Position(), relative = other.Velocity() - self.Velocity();
        const double speed2 = LengthSq(relative);
        if (speed2 < 1.0) continue;
        const double time = -Dot(offset, relative) / speed2;
        if (time <= 0.0 || time >= soonest) continue;
        const Vec3d miss = offset + relative * time;
        if (Length(miss) > kClearance + (self.spec->boundingRadius + other.spec->boundingRadius - 13.0)) continue;
        soonest = time;
        // Turn away from the side on which the other aircraft will pass. Prefer the lift direction when it is centered.
        const Vec3d up = self.flight.pose.orientation.Up();
        away = Normalize(Normalize(miss * -1.0, up) + up * (Length(miss) < 10.0 ? 0.9 : 0.25));
    }
    if (soonest >= kHorizon) return false;
    goal.direction = Normalize(Normalize(self.Velocity()) + away * 0.9);
    goal.pointNose = false;
    goal.maxLoad = role_ == AiRole::Strike ? 2.8 : 5.4;
    goal.gain = 3.0;
    return true;
}

void AiPilot::Decide(const AiContext& context, const Aircraft& self) {
    const Aircraft& player = context.aircraft[kPlayer];
    FlightCoordination& flight = context.coordination;
    const Vec3d offset = known_.position - self.Position();
    const double distance = Length(offset);
    const double since = context.time - lastSeen_;
    const bool engageable = player.Alive() && context.playerAirborne;
    const Vec3d forward = self.flight.pose.orientation.Forward();
    const double angleOff = std::acos(Clamp(Dot(Normalize(offset, forward), forward), -1.0, 1.0));
    const auto release = [&] { if (flight.attacker == id_) flight.attacker = -1; };

    if (state_ != AiState::Patrol && state_ != AiState::Disabled && !engageable) {
        release();
        Enter(AiState::Patrol);
        return;
    }
    const bool rested = sinceEvade_ > kEvadeRest;
    const bool startled = sinceHit_ < 0.35 && random_.Chance(rested ? 0.7f : 0.15f);
    if (state_ != AiState::Evade && state_ != AiState::Break && ((threatTime_ > kNoticeTime && rested) || startled)) {
        release();
        Enter(AiState::Evade);
        return;
    }

    switch (state_) {
    case AiState::Patrol: {
        if (!engageable || known_.time < 0.0) break;
        double range = 2700.0;
        if (role_ == AiRole::Escort && context.leader >= 0) {
            const Aircraft& leader = context.aircraft[static_cast<size_t>(context.leader)];
            const double toLeader = leader.Alive() ? Distance(player.Position(), leader.Position()) : 0.0;
            range = toLeader < 1900.0 || sinceHit_ < 20.0 ? 3000.0 : 1500.0;
        }
        const bool contact = visible_ && distance < range;
        if (contact && flight.contactTime < 0.0) flight.contactTime = context.time;
        const double delay = role_ == AiRole::Wingman ? kWingmanDelay : 0.0;
        if (flight.contactTime >= 0.0 && context.time - flight.contactTime >= delay && since < 6.0) Enter(AiState::Approach);
        break;
    }
    case AiState::Approach: {
        if (since > 5.0) {
            Enter(AiState::Regroup);
            break;
        }
        const bool free = flight.attacker < 0 || flight.attacker == id_ || !context.aircraft[static_cast<size_t>(flight.attacker)].Alive() ||
                          context.time - flight.attackerSince > 9.0;
        // Head-on passes are only flown as the opening attack. Afterwards the pilot looks for a position behind the player.
        const bool oncoming = Dot(Normalize(known_.velocity), Normalize(offset)) < -0.70 && distance > 260.0;
        if (visible_ && distance < 950.0 && angleOff < Radians(48.0) && free && (passes_ == 0 || !oncoming)) {
            flight.attacker = id_;
            flight.attackerSince = context.time;
            Enter(AiState::Attack);
        } else if (stateTime_ > kMaximumChaseTime && distance < 1100.0) {
            Enter(AiState::Extend);   // A turning fight without a result: leave and start again
        }
        break;
    }
    case AiState::Attack: {
        const Vec3d relative = known_.velocity - self.Velocity();
        const double closing = -Dot(relative, Normalize(offset));
        const double impact = closing > 1.0 ? distance / closing : 100.0;
        const bool headOn = Dot(Normalize(known_.velocity), forward) < -0.4;
        if (distance < 125.0 || impact < (headOn ? 1.9 : 0.95)) {
            release();
            ++passes_;
            Enter(AiState::Break);
            // Turn away from the side on which the player is going to pass.
            const Vec3d pass = offset + relative * std::min(impact, 2.0);
            const double lateral = Dot(pass, self.flight.pose.orientation.Right());
            if (std::abs(lateral) > 4.0) side_ = lateral > 0.0 ? -1.0 : 1.0;
        } else if (since > 2.5) {
            release();
            Enter(AiState::Regroup);
        } else if (inRange_ > kMaximumAttackTime || stateTime_ > kMaximumChaseTime || self.flight.airspeed < KmhToMs(205)) {
            release();
            ++passes_;
            Enter(AiState::Extend);
        } else if (angleOff > Radians(80.0) && stateTime_ > 2.0) {
            release();
            Enter(distance > 450.0 ? AiState::Approach : AiState::Extend);
        }
        break;
    }
    case AiState::Break:
        if (stateTime_ > stateLimit_) Enter(AiState::Extend);
        break;
    case AiState::Evade:
        if (stateTime_ > stateLimit_) Enter(random_.Chance(0.45f) && angleOff < Radians(100.0) ? AiState::Approach : AiState::Extend);
        break;
    case AiState::Extend: {
        const bool energetic = self.flight.airspeed > KmhToMs(330) || self.Position().y > 900.0;
        if (stateTime_ > stateLimit_ || distance > 1500.0) Enter(energetic && since < 3.0 ? AiState::Approach : AiState::Regroup);
        break;
    }
    case AiState::Regroup:
        if (visible_ && stateTime_ > 2.0 && self.flight.airspeed > KmhToMs(290)) Enter(AiState::Approach);
        else if (stateTime_ > stateLimit_ && since > 14.0) Enter(AiState::Patrol);
        break;
    default: break;
    }
}

SteeringGoal AiPilot::FormationGoal(const AiContext& context, const Aircraft& self, const Aircraft& leader, Vec3d offset) const {
    (void)context;
    const Vec3d heading = Horizontal(leader.Velocity());
    const Vec3d right{-heading.z, 0.0, heading.x};
    const Vec3d slot = leader.Position() + right * offset.x + Vec3d{0, offset.y, 0} - heading * offset.z;
    const Vec3d error = slot - self.Position();
    SteeringGoal goal;
    goal.direction = Normalize(slot + leader.Velocity() * 6.0 - self.Position());
    goal.speed = Clamp(leader.flight.airspeed + Dot(error, heading) * 0.12, 62.0, 145.0);
    goal.maxLoad = 2.6;
    goal.gain = 1.1;
    return goal;
}

void AiPilot::AimAndFire(const AiContext& context, Aircraft& self, SteeringGoal& goal) {
    const Quatd& q = self.flight.pose.orientation;
    // The target position keeps moving while the pilot reacts, which adds error in hard turns.
    const double age = context.time - known_.time;
    const Vec3d target = known_.position + known_.velocity * age + known_.acceleration * (0.32 * age * age);
    Vec3d lead;
    double flightTime = 0.0;
    const bool solved = SolveLead(self.Position(), self.Velocity(), target, known_.velocity, lead, flightTime);

    // Slowly wandering aim error that shrinks during a steady attack
    if (random_.Chance(static_cast<float>(kTick * 1.6))) aimErrorTarget_ = {random_.Gaussian() * kAimError, random_.Gaussian() * kAimError};
    // and grows while the target maneuvers hard
    const double targetLoad = Length(known_.acceleration + Vec3d{0, kGravity, 0}) / kGravity;
    const double settle = 0.40 + 0.60 * std::exp(-stateTime_ / 3.5) + (passes_ == 0 ? 0.55 : 0.0) + 0.45 * Clamp(targetLoad - 1.6, 0.0, 3.0);
    aimError_ = aimError_ + (aimErrorTarget_ * settle - aimError_) * Damp(1.8, kTick);
    const Vec3d aim = Normalize(lead + q.Right() * aimError_.x + q.Up() * aimError_.y);
    if (LengthSq(lastLead_) > 0.0) leadRate_ += ((lead - lastLead_) / kTick - leadRate_) * Damp(4.0, kTick);
    lastLead_ = lead;
    goal.gain = 2.5;
    goal.direction = Normalize(aim + leadRate_ * (0.9 / goal.gain));
    goal.pointNose = true;
    goal.maxLoad = kAttackLoad;

    const double distance = Distance(target, self.Position());
    const double closeIn = Clamp((distance - 230.0) * 0.11, -18.0, 40.0);
    goal.speed = distance < 520.0 ? Clamp(Length(known_.velocity) + closeIn, 72.0, 140.0) : 140.0;

    if (distance < kFireRange) inRange_ += kTick;
    burstPause_ -= kTick;
    burst_ -= kTick;
    const double error = std::acos(Clamp(Dot(aim, q.Forward()), -1.0, 1.0));
    bool clear = solved && visible_ && context.playerAirborne && distance < kFireRange && distance > kMinimumFireRange && stateTime_ > 1.1;
    clear = clear && context.aircraft[kPlayer].flight.heightAboveGround > 12.0;
    if (clear) {
        for (const Aircraft& other : context.aircraft) {
            if (other.id == id_ || other.id == kPlayer || !other.Present()) continue;
            const Vec3d to = other.Position() - self.Position();
            const double range = Length(to);
            if (range < distance + 150.0 && Dot(to, q.Forward()) > range * std::cos(Radians(4.0) + 9.0 / std::max(range, 20.0))) clear = false;
        }
    }
    const double tolerance = Radians(0.75) + 4.5 / std::max(distance, 60.0);
    if (clear && burst_ <= 0.0 && burstPause_ <= 0.0 && error < tolerance) {
        burst_ = passes_ == 0 ? random_.Range(0.30, 0.45) : random_.Range(0.45, 0.80);
        burstPause_ = burst_ + random_.Range(0.7, 1.4);
    }
    self.trigger = burst_ > 0.0 && clear && error < tolerance * 1.8;
}

void AiPilot::KeepInsideArea(const Aircraft& self, SteeringGoal& goal) const {
    const Vec3d center{geo::kPatrolCenterEastNorth.x, 0.0, -geo::kPatrolCenterEastNorth.y};
    const Vec3d out = Vec3d{self.Position().x, 0.0, self.Position().z} - center;
    const double range = Length(out);
    if (range > kPatrolLimit) {
        const double pull = Saturate((range - kPatrolLimit) / 700.0);
        goal.direction = Normalize(Lerp(goal.direction, Climbing(out / -range, 0.0), 0.35 + 0.65 * pull));
        goal.pointNose = false;
        goal.maxLoad = std::max(goal.maxLoad, 3.0);
    }
    // Fights stay in the band where the scenery and the clouds matter.
    const double altitude = self.Position().y;
    if (altitude > 1750.0 && goal.direction.y > -0.05) goal.direction = Normalize(Vec3d{goal.direction.x, -0.10, goal.direction.z});
    if (altitude < 230.0 && goal.direction.y < 0.02 && state_ != AiState::Attack) goal.direction = Normalize(Vec3d{goal.direction.x, 0.10, goal.direction.z});
}

SteeringGoal AiPilot::FighterGoal(const AiContext& context, Aircraft& self) {
    const Vec3d position = self.Position(), velocity = self.Velocity();
    const Vec3d heading = Horizontal(velocity);
    const Vec3d right{-heading.z, 0.0, heading.x};
    const double age = std::min(context.time - known_.time, 4.0);
    const Vec3d target = known_.position + known_.velocity * age;
    const Vec3d offset = target - position;
    const double distance = Length(offset);
    SteeringGoal goal;
    goal.direction = heading;
    goal.speed = kCombatSpeed;
    goal.maxLoad = 3.3;

    switch (state_) {
    case AiState::Patrol: {
        if (context.leader >= 0 && context.leader != id_ && context.aircraft[static_cast<size_t>(context.leader)].Alive()) {
            const Vec3d slot = role_ == AiRole::Escort ? Vec3d{190.0, 120.0, 150.0} : Vec3d{580.0 * 0.5, 140.0, 250.0};
            return FormationGoal(context, self, context.aircraft[static_cast<size_t>(context.leader)], slot);
        }
        // Fly down the channel, then hold over its center.
        const Vec3d hold = FromEna(-120.0, 3100.0, 780.0);
        const Vec3d to = hold - position;
        const double range = std::sqrt(to.x * to.x + to.z * to.z);
        if (range > 1100.0) {
            goal.direction = Normalize(Vec3d{to.x, Clamp(to.y * 0.35, -120.0, 120.0), to.z});
        } else {
            const Vec3d radial = Horizontal(to * -1.0);
            const Vec3d tangent{-radial.z, 0.0, radial.x};
            goal.direction = Normalize(tangent + radial * Clamp((700.0 - range) / 700.0, -0.6, 0.6) + Vec3d{0, Clamp(to.y * 0.0015, -0.1, 0.1), 0});
        }
        goal.speed = KmhToMs(320);
        goal.maxLoad = 2.2;
        break;
    }
    case AiState::Approach: {
        const Vec3d course = Horizontal(known_.velocity);
        const Vec3d across{-course.z, 0.0, course.x};
        const double time = Clamp(distance / 230.0, 0.0, 6.0);
        const bool waiting = context.coordination.attacker >= 0 && context.coordination.attacker != id_ && context.time - context.coordination.attackerSince < 9.0;
        Vec3d point = target + known_.velocity * time;
        if (role_ == AiRole::Leader && passes_ == 0) {
            // Opening pass: cross the player's track from the side instead of flying head-on.
            point += across * (side_ * Clamp(distance * 0.30, 140.0, 520.0)) + Vec3d{0, 90.0, 0};
        } else if (waiting) {
            // Support position: high and to the side, behind the target.
            point = target - course * 620.0 + across * (side_ * 460.0) + Vec3d{0, 260.0, 0};
        } else {
            const double behind = Clamp(distance * 0.42, 120.0, 520.0);
            point += course * -behind + Vec3d{0, passes_ == 0 ? 180.0 : 45.0, 0};
            if (passes_ > 0) {
                // An oncoming player is passed at a distance that leaves room for the turn onto his tail.
                const double oncoming = SmoothStep(0.45, 0.85, Dot(course, Normalize(position - target)));
                const double lateral = Dot(position - target, across);
                point += across * ((std::abs(lateral) > 40.0 ? std::copysign(1.0, lateral) : side_) * 340.0 * oncoming);
            }
        }
        goal.direction = Normalize(point - position, heading);
        goal.speed = distance > 700.0 ? 142.0 : std::max(kCombatSpeed, Length(known_.velocity) + 12.0);
        goal.maxLoad = 3.6;
        break;
    }
    case AiState::Attack: AimAndFire(context, self, goal); break;
    case AiState::Break: {
        // Leave the collision plane to one side and climb slightly.
        const Vec3d away = Normalize(right * side_ + heading * 0.55 + Vec3d{0, position.y > 1300.0 ? -0.25 : 0.40, 0});
        goal.direction = away;
        goal.maxLoad = kEvadeLoad;
        goal.gain = 2.4;
        break;
    }
    case AiState::Evade: {
        const double toward = Dot(offset, right) >= 0.0 ? 1.0 : -1.0;
        if (maneuver_ == 0) {          // Hard turn into the attacker
            goal.direction = Normalize(right * toward + heading * 0.15 + Vec3d{0, 0.06, 0});
        } else if (maneuver_ == 1) {   // Rolling climb around the original course
            const double phase = stateTime_ * 1.9 * side_;
            goal.direction = Normalize(heading + right * (0.85 * std::sin(phase)) + Vec3d{0, 0.42 * std::cos(phase) + 0.12, 0});
        } else {                       // Reversing turns with a shallow dive
            const double swing = std::sin(stateTime_ * 2.6) >= 0.0 ? side_ : -side_;
            goal.direction = Normalize(right * swing + heading * 0.5 + Vec3d{0, position.y > 520.0 ? -0.32 : 0.05, 0});
        }
        goal.maxLoad = kEvadeLoad;
        goal.gain = 2.6;
        break;
    }
    case AiState::Extend: {
        Vec3d away = Horizontal(offset * -1.0);
        if (role_ == AiRole::Escort && context.leader >= 0 && context.aircraft[static_cast<size_t>(context.leader)].Alive()) {
            // Draw the player away from the strike aircraft.
            away = Horizontal(away + Horizontal(position - context.aircraft[static_cast<size_t>(context.leader)].Position()) * 0.8);
        }
        const Vec3d course = Horizontal(heading * 0.9 + away);
        goal.direction = Climbing(course, position.y < 1100.0 ? Radians(6.0) : Radians(-3.0));
        goal.maxLoad = 3.0;
        break;
    }
    case AiState::Regroup: {
        // Search around the last known position while regaining speed and height.
        orbitAngle_ += kTick * 0.22 * side_;
        const Vec3d anchor = known_.time >= 0.0 ? known_.position : FromEna(0.0, 3400.0, 700.0);
        const Vec3d point = anchor + Vec3d{std::cos(orbitAngle_) * 850.0, 0.0, std::sin(orbitAngle_) * 850.0};
        goal.direction = Normalize(Vec3d{point.x - position.x, Clamp(Clamp(anchor.y + 220.0, 450.0, 1300.0) - position.y, -160.0, 160.0), point.z - position.z});
        goal.maxLoad = 2.6;
        break;
    }
    default: break;
    }
    if (state_ == AiState::Approach || state_ == AiState::Extend || state_ == AiState::Regroup) {
        // Turns are flown level and with a load that keeps enough speed for the next pass.
        const double kmh = MsToKmh(self.flight.airspeed);
        goal.maxLoad = std::min(goal.maxLoad, Lerp(1.8, 3.8, Saturate((kmh - 220.0) / 130.0)));
        const double turning = SmoothStep(Radians(35.0), Radians(80.0), std::acos(Clamp(Dot(goal.direction, Normalize(velocity)), -1.0, 1.0)));
        const double steepest = Lerp(Lerp(0.02, 0.35, Saturate((kmh - 260.0) / 90.0)), 0.04, turning);
        if (goal.direction.y > steepest) goal.direction = Normalize(Vec3d{goal.direction.x, steepest, goal.direction.z});
    }
    // Unload when slow so the wing keeps flying.
    if (self.flight.airspeed < KmhToMs(210)) {
        goal.maxLoad = std::min(goal.maxLoad, 1.7);
        if (position.y > 350.0 && state_ != AiState::Attack) goal.direction = Normalize(Vec3d{goal.direction.x, std::min(goal.direction.y, -0.12), goal.direction.z});
    }
    return goal;
}

SteeringGoal AiPilot::StrikeGoal(const AiContext& context, const Aircraft& self) {
    const Vec3d position = self.Position();
    const Vec3d heading = Horizontal(self.Velocity());
    const Vec3d right{-heading.z, 0.0, heading.x};
    SteeringGoal goal;
    goal.speed = KmhToMs(285);
    goal.maxLoad = 1.9;
    goal.gain = 0.9;
    if (state_ == AiState::Evade) {
        const double toward = Dot(known_.position - position, right) >= 0.0 ? 1.0 : -1.0;
        const double pitch = position.y > 900.0 ? -0.10 : 0.06;
        goal.direction = Normalize(right * (maneuver_ == 1 ? toward : -toward) + heading * 0.55 + Vec3d{0, pitch, 0});
        goal.maxLoad = 2.6;
        goal.speed = KmhToMs(350);
        return goal;
    }
    // Southwest toward the harbor, then a wide circle offshore over the channel.
    const Vec3d center = FromEna(-180.0, 3620.0, 850.0);
    const Vec3d to = center - position;
    const double range = std::sqrt(to.x * to.x + to.z * to.z);
    constexpr double kOrbit = 980.0;
    const double climb = Clamp(to.y * 0.0022, -0.10, 0.10);
    if (range > kOrbit * 1.5 && passes_ == 0) {
        const Vec3d harbor = FromEna(-900.0, 3750.0, 950.0) - position;
        goal.direction = Normalize(Vec3d{harbor.x, 0.0, harbor.z});
        goal.direction = Normalize(goal.direction + Vec3d{0, climb, 0});
    } else {
        passes_ = 1;
        const Vec3d radial = Horizontal(to * -1.0);
        const Vec3d tangent{-radial.z, 0.0, radial.x};
        goal.direction = Normalize(tangent + radial * Clamp((kOrbit - range) / kOrbit * 1.6, -0.9, 0.9) + Vec3d{0, climb, 0});
    }
    (void)context;
    return goal;
}

FlightControls AiPilot::Update(const AiContext& context, Aircraft& self) {
    stateTime_ += kTick;
    sinceHit_ = self.hitFlash;
    sinceEvade_ = state_ == AiState::Evade ? 0.0 : sinceEvade_ + kTick;
    if (context.tick % 12 == static_cast<uint32_t>(id_) % 12) {
        threatTime_ = Threatened(self, context.aircraft[kPlayer]) ? threatTime_ + 12.0 * kTick : std::max(0.0, threatTime_ - 24.0 * kTick);
    }
    self.trigger = false;
    Observe(context, self);

    bool powered = false;
    for (int i = 0; i < self.spec->engines; ++i) powered |= self.flight.health.Of(i == 0 ? Part::EngineLeft : Part::EngineRight) > 0.0;
    if (!powered && state_ != AiState::Disabled) {
        if (context.coordination.attacker == id_) context.coordination.attacker = -1;
        Enter(AiState::Disabled);
    }

    if (state_ != AiState::Disabled && context.tick % 6 == static_cast<uint32_t>(id_) % 6) {
        const bool conflict = TerrainConflict(context, self);
        if (conflict && state_ != AiState::TerrainAvoidance) {
            resume_ = state_ == AiState::Attack ? AiState::Extend : state_;
            if (context.coordination.attacker == id_) context.coordination.attacker = -1;
            Enter(AiState::TerrainAvoidance);
        } else if (!conflict && state_ == AiState::TerrainAvoidance && stateTime_ > 0.7) {
            Enter(resume_);
        }
    }
    if (state_ != AiState::Disabled && state_ != AiState::TerrainAvoidance &&
        context.tick % kDecisionInterval == static_cast<uint32_t>(id_ * 7) % kDecisionInterval) {
        if (role_ == AiRole::Strike) {
            const bool danger = sinceHit_ < 0.5 || (threatTime_ > kNoticeTime && sinceEvade_ > kEvadeRest);
            if (danger && state_ == AiState::Patrol) Enter(AiState::Evade);
            else if (state_ == AiState::Evade && stateTime_ > stateLimit_ * 1.4) Enter(AiState::Patrol);
        } else {
            Decide(context, self);
        }
    }

    SteeringGoal goal;
    const Vec3d heading = Horizontal(self.Velocity());
    if (state_ == AiState::TerrainAvoidance) {
        goal.direction = Climbing(heading, Radians(role_ == AiRole::Strike ? 9.0 : 24.0));
        goal.maxLoad = role_ == AiRole::Strike ? 2.8 : 5.2;
        goal.gain = 2.6;
        goal.fixedThrottle = 1.0;
    } else if (state_ == AiState::Disabled) {
        // Without power the pilot trades height for speed and heads for open water.
        const Vec3d sea = Horizontal(FromEna(0.0, 3200.0, 0.0) - self.Position());
        goal.direction = Climbing(Distance(self.Position(), FromEna(0.0, 3200.0, 0.0)) > 700.0 ? sea : heading, Radians(-13.0));
        goal.maxLoad = 2.0;
        goal.fixedThrottle = 0.0;
    } else {
        goal = role_ == AiRole::Strike ? StrikeGoal(context, self) : FighterGoal(context, self);
        KeepInsideArea(self, goal);
        if (AvoidCollision(context, self, goal)) self.trigger = false;
    }
    return autopilot_.Steer(*self.spec, self.flight, goal);
}

}  // namespace bw
