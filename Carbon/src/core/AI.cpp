#include "core/AI.h"
#include "core/Combat.h"

namespace bw {

const char* AIStateToString(AIState s) {
    switch (s) {
        case AIState::Patrol:           return "PATROL";
        case AIState::Approach:         return "APPROACH";
        case AIState::Attack:           return "ATTACK";
        case AIState::Break:            return "BREAK";
        case AIState::Evade:            return "EVADE";
        case AIState::Extend:           return "EXTEND";
        case AIState::Regroup:          return "REGROUP";
        case AIState::TerrainAvoidance: return "TERRAIN AVOID";
        case AIState::Disabled:         return "DISABLED";
    }
    return "UNKNOWN";
}

AISystem::AISystem()
    : m_rng(kFixedWorldSeed, 303u) {}

void AISystem::Reset() {
    m_rng.Seed(kFixedWorldSeed, 303u);
    m_controllers.clear();
}

void AISystem::RegisterController(int aircraftId, AIRole role, const AircraftState& initialAc) {
    AIController c{};
    c.aircraftId = aircraftId;
    c.role = role;
    c.state = AIState::Patrol;
    c.prevNonAvoidState = AIState::Patrol;
    // Stagger decision intervals & initial timers so wingmen never snap in unison!
    int idx = static_cast<int>(role);
    c.decisionIntervalSec = 0.20f + 0.07f * static_cast<float>(idx);
    c.decisionTimerSec = 0.05f * static_cast<float>(idx);
    c.wingmanDelayRemainingSec = (role == AIRole::Wave1WingmanViper) ? 5.0f : 0.0f;
    c.breakTurnDir = (idx % 2 == 0) ? 1.0f : -1.0f;
    c.orbitAngleRad = 0.65f;
    c.lastRecordedHealth = initialAc.fuselageIntegrity + initialAc.leftWingIntegrity +
                           initialAc.rightWingIntegrity + initialAc.tailIntegrity +
                           initialAc.engines[0].integrity + initialAc.engines[1].integrity;
    c.smoothedAimTargetPos = GeoToWorld(0.0f, 1500.0f, 500.0f);
    m_controllers.push_back(c);
}

const AIController* AISystem::FindController(int aircraftId) const {
    for (const auto& c : m_controllers) {
        if (c.aircraftId == aircraftId) return &c;
    }
    return nullptr;
}

void AISystem::SteerAircraftTowardPoint(
    AircraftState& me,
    const Vec3& targetPointWorld,
    float desiredThrottle,
    float maxBankDeg,
    float dt) {
    Vec3 toTarget = targetPointWorld - me.position;
    float dist = toTarget.Length();
    Vec3 desiredDir = dist > 1.0f ? (toTarget / dist) : me.orientation.Forward();

    // Transform desired direction into current aircraft body frame (+X right, +Y up, -Z forward)
    Vec3 localDir = me.orientation.InverseRotate(desiredDir);
    float yawErr = std::atan2(localDir.x, std::max(-localDir.z, 0.1f));
    float pitchErr = std::atan2(localDir.y, std::sqrt(localDir.x * localDir.x + localDir.z * localDir.z));

    // Stall protection: if approaching stall AoA or low airspeed, unload elevator and push throttle!
    const AircraftTuning& tuning = GetAircraftTuning(me.type);
    if (me.stallAmount > 0.15f || me.indicatedAirspeedMps < 44.0f) {
        me.controls.pitchInput = -0.45f;
        me.controls.rollInput = Clamp(-me.orientation.Right().y * 1.6f, -0.7f, 0.7f);
        me.controls.yawInput = 0.0f;
        me.controls.throttle = 1.0f;
        return;
    }

    // Desired bank angle to turn toward target smoothly
    Vec3 fwd = me.orientation.Forward();
    Vec3 horizDesired = Vec3{desiredDir.x, 0.0f, desiredDir.z}.Normalized(fwd);
    Vec3 horizFwd = Vec3{fwd.x, 0.0f, fwd.z}.Normalized(fwd);
    float headingCrossY = horizFwd.Cross(horizDesired).y; // > 0 means target is to the LEFT, < 0 means target is to the RIGHT
    float headingDot = Clamp(horizFwd.Dot(horizDesired), -1.0f, 1.0f);
    float horizHeadingErr = std::atan2(-headingCrossY, headingDot); // Positive = turn right

    float targetBankRad = Clamp(horizHeadingErr * 1.85f, -maxBankDeg * kDegToRad, maxBankDeg * kDegToRad);
    // If pitching steeply straight up toward high point, reduce bank
    if (desiredDir.y > 0.55f) targetBankRad *= 0.45f;

    // Measure current bank angle
    Vec3 rightW = me.orientation.Right();
    Vec3 upW = me.orientation.Up();
    float currentBankRad = std::atan2(-rightW.y, std::max(upW.y, -0.99f));

    float bankErr = WrapAngleRad(targetBankRad - currentBankRad);
    // Note: angularVelocityBody.z < 0 is right roll!
    float currentRollRateRight = -me.angularVelocityBody.z;
    float rollCmd = Clamp(bankErr * 2.1f - currentRollRateRight * 0.35f, -1.0f, 1.0f);

    // Pitch pull once wings are roughly aligned toward turn plane, plus altitude pull
    float pitchCmd = Clamp(pitchErr * 2.4f - me.angularVelocityBody.x * 0.42f, -0.85f, 0.95f);
    float rudderCmd = Clamp(yawErr * 0.65f, -0.55f, 0.55f);

    // Twin-engine asymmetric thrust rudder compensation for Manta when one engine fails!
    if (tuning.numEngines == 2) {
        float thrustDiff = me.engines[0].currentThrustN - me.engines[1].currentThrustN;
        if (std::fabs(thrustDiff) > 500.0f) {
            rudderCmd = Clamp(rudderCmd - (thrustDiff / 9000.0f) * 0.65f, -1.0f, 1.0f);
        }
    }

    me.controls.rollInput = rollCmd;
    me.controls.pitchInput = pitchCmd;
    me.controls.yawInput = rudderCmd;
    me.controls.throttle = Lerp(me.controls.throttle, Clamp(desiredThrottle, 0.25f, 1.0f), Saturate(2.5f * dt));
    me.controls.brakes = false;
}

void AISystem::Step(
    std::vector<AircraftState>& aircraft,
    const World& world,
    float simTimeSec,
    bool playerHasTakenOff,
    float dt) {
    if (aircraft.empty()) return;
    const AircraftState& player = aircraft[0];

    for (auto& ctrl : m_controllers) {
        AircraftState* mePtr = nullptr;
        for (auto& ac : aircraft) {
            if (ac.id == ctrl.aircraftId) {
                mePtr = &ac;
                break;
            }
        }
        if (!mePtr || !mePtr->active) continue;
        StepSingleAI(ctrl, *mePtr, player, aircraft, world, simTimeSec, playerHasTakenOff, dt);
    }
}

void AISystem::StepSingleAI(
    AIController& ctrl,
    AircraftState& me,
    const AircraftState& player,
    const std::vector<AircraftState>& allAircraft,
    const World& world,
    float simTimeSec,
    bool playerHasTakenOff,
    float dt) {
    ctrl.stateTimerSec += dt;
    ctrl.decisionTimerSec -= dt;
    if (ctrl.burstCooldownSec > 0.0f) ctrl.burstCooldownSec -= dt;
    if (ctrl.burstTimerSec > 0.0f) ctrl.burstTimerSec -= dt;

    // 1. Check Disabled / Structural Failure condition
    bool structurallyFailed = me.catastrophicallyDestroyed || me.crashedOnSurface ||
                              me.leftWingDetached || me.rightWingDetached || me.tailDetached;
    if (structurallyFailed) {
        ctrl.state = AIState::Disabled;
        me.controls.fireGuns = false;
        me.controls.throttle = 0.0f;
        return;
    }

    // Detect fresh damage -> trigger Evade / Break reaction
    float currentHealth = me.fuselageIntegrity + me.leftWingIntegrity +
                          me.rightWingIntegrity + me.tailIntegrity +
                          me.engines[0].integrity + me.engines[1].integrity;
    bool tookRecentHit = (currentHealth < ctrl.lastRecordedHealth - 0.5f);
    ctrl.lastRecordedHealth = currentHealth;

    // 2. Evaluate Visual Line-of-Sight through Terrain & 3D Clouds!
    bool playerAlive = player.active && !player.catastrophicallyDestroyed && !player.crashedOnSurface;
    bool hasLos = false;
    if (playerAlive) {
        float distToPlayer = (player.position - me.position).Length();
        if (distToPlayer < 7500.0f && world.HasTerrainLineOfSight(me.position, player.position)) {
            float cloudTrans = world.ComputeCloudTransmittance(me.position, player.position, simTimeSec, 12);
            float myCloud = world.SampleCloudDensity(me.position, simTimeSec);
            hasLos = (cloudTrans > 0.24f) && (myCloud < 0.55f || distToPlayer < 160.0f);
        }
    }

    ctrl.hasVisualOnPlayer = hasLos;
    if (hasLos) {
        ctrl.lastKnownPlayerPos = player.position;
        ctrl.lastKnownPlayerVel = player.velocity;
        ctrl.timeSinceSeenSec = 0.0f;
    } else {
        ctrl.timeSinceSeenSec += dt;
    }

    // Limited reaction speed on aim target tracking
    Vec3 rawLeadPos = ctrl.lastKnownPlayerPos + ctrl.lastKnownPlayerVel * std::min(ctrl.timeSinceSeenSec, 2.5f);
    if (hasLos) {
        Vec3 computedLead{};
        if (CombatSystem::ComputeAdvisoryLeadWorldPoint(me, player, computedLead)) {
            rawLeadPos = computedLead;
        } else {
            rawLeadPos = player.position;
        }
    }
    ctrl.smoothedAimTargetPos = Lerp(ctrl.smoothedAimTargetPos, rawLeadPos + ctrl.aimErrorOffset, Saturate(4.8f * dt));

    // 3. Mandatory Terrain & Playable Boundary Avoidance Check
    Vec3 lookAheadPos = me.position + me.velocity * 2.9f;
    float surfAhead = std::max(
        world.GetSurfaceHeightWorld(me.position.x, me.position.z),
        world.GetSurfaceHeightWorld(lookAheadPos.x, lookAheadPos.z));
    float minSafeClearance = (me.type == AircraftType::MantaM2) ? 180.0f : 125.0f;

    GeoPos myGeo = WorldToGeo(me.position);
    float distFromPatrolCenter = (Vec2{myGeo.east - World::kPatrolCenterEast, myGeo.north - World::kPatrolCenterNorth}).Length();
    bool nearBoundary = (distFromPatrolCenter > World::kPatrolRadius - 1800.0f) || (me.position.y > World::kCeilingAltitude - 450.0f);

    if (me.position.y < surfAhead + minSafeClearance || lookAheadPos.y < surfAhead + minSafeClearance) {
        if (ctrl.state != AIState::TerrainAvoidance) {
            ctrl.prevNonAvoidState = ctrl.state;
            ctrl.state = AIState::TerrainAvoidance;
            ctrl.stateTimerSec = 0.0f;
        }
    } else if (ctrl.state == AIState::TerrainAvoidance &&
               me.position.y > surfAhead + minSafeClearance + 75.0f &&
               ctrl.stateTimerSec > 1.2f) {
        ctrl.state = ctrl.prevNonAvoidState;
        ctrl.stateTimerSec = 0.0f;
    }

    // 4. Periodic Tactical State Transitions
    float distToPlayer = (player.position - me.position).Length();
    if (ctrl.decisionTimerSec <= 0.0f && ctrl.state != AIState::TerrainAvoidance) {
        ctrl.decisionTimerSec = ctrl.decisionIntervalSec;
        // Refresh bounded aim error (~6-14 m at range so player has time to recognize & react)
        ctrl.aimErrorOffset = m_rng.UnitVector() * m_rng.Range(4.5f, 12.5f);

        if (ctrl.role == AIRole::Wave2MantaStrike) {
            // Manta strike aircraft: Approaches harbor, patrols in offshore orbit at ~850 m, evades when hit!
            GeoPos harborCenter{-750.0f, 3050.0f, 850.0f};
            float distHarbor = (Vec2{myGeo.east - harborCenter.east, myGeo.north - harborCenter.north}).Length();
            if (tookRecentHit) {
                ctrl.state = AIState::Evade;
                ctrl.stateTimerSec = 0.0f;
                ctrl.breakTurnDir = -ctrl.breakTurnDir;
            } else if (ctrl.state == AIState::Evade && ctrl.stateTimerSec > 4.5f) {
                ctrl.state = (distHarbor < 1650.0f) ? AIState::Patrol : AIState::Approach;
                ctrl.stateTimerSec = 0.0f;
            } else if (ctrl.state == AIState::Patrol && distHarbor > 1800.0f && !ctrl.madeContact) {
                ctrl.state = AIState::Approach;
                ctrl.stateTimerSec = 0.0f;
            } else if (ctrl.state == AIState::Approach && distHarbor < 1350.0f) {
                ctrl.madeContact = true;
                ctrl.state = AIState::Patrol; // Offshore channel orbit at 850 m!
                ctrl.stateTimerSec = 0.0f;
            }
        } else {
            // Fighter AI (Wave 1 Lead, Wave 1 Wingman, Wave 2 Escort)
            if (nearBoundary) {
                ctrl.state = AIState::Regroup;
                ctrl.stateTimerSec = 0.0f;
            } else if (tookRecentHit && ctrl.state != AIState::Break && ctrl.state != AIState::Evade) {
                ctrl.state = AIState::Evade;
                ctrl.stateTimerSec = 0.0f;
                ctrl.breakTurnDir = (m_rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
            } else {
                switch (ctrl.state) {
                    case AIState::Patrol: {
                        if (ctrl.role == AIRole::Wave2EscortViper) {
                            // Stay near Manta until threatened!
                            bool mantaDamaged = false;
                            for (const auto& ac : allAircraft) {
                                if (ac.active && ac.type == AircraftType::MantaM2) {
                                    const auto& mt = GetAircraftTuning(AircraftType::MantaM2);
                                    if (ac.fuselageIntegrity < mt.maxFuselageHp - 1.0f ||
                                        ac.leftWingIntegrity < mt.maxWingHp - 1.0f ||
                                        ac.rightWingIntegrity < mt.maxWingHp - 1.0f) {
                                        mantaDamaged = true;
                                    }
                                }
                            }
                            if ((hasLos && distToPlayer < 2350.0f) || mantaDamaged) {
                                ctrl.madeContact = true;
                                ctrl.state = AIState::Approach;
                                ctrl.stateTimerSec = 0.0f;
                            }
                        } else {
                            // Wave 1 Vipers: Maintain formation until contact
                            if (distToPlayer < 2850.0f && playerHasTakenOff) {
                                ctrl.madeContact = true;
                                ctrl.state = AIState::Approach;
                                ctrl.stateTimerSec = 0.0f;
                            }
                        }
                        break;
                    }

                    case AIState::Approach: {
                        if (ctrl.wingmanDelayRemainingSec > 0.0f) {
                            // Wingman holds flanking offset during 5s delay
                            break;
                        }
                        if (hasLos && distToPlayer < 980.0f) {
                            ctrl.state = AIState::Attack;
                            ctrl.stateTimerSec = 0.0f;
                        } else if (!hasLos && ctrl.timeSinceSeenSec > 7.5f) {
                            ctrl.state = AIState::Regroup;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;
                    }

                    case AIState::Attack: {
                        // Prevent endless head-on ramming & permanent tail chases!
                        Vec3 toPlayerDir = (player.position - me.position).Normalized();
                        bool headOn = (me.orientation.Forward().Dot(toPlayerDir) > 0.80f) &&
                                      (player.orientation.Forward().Dot(-toPlayerDir) > 0.75f);
                        if ((headOn && distToPlayer < 290.0f) || distToPlayer < 145.0f) {
                            if (!ctrl.completedOpeningPass && ctrl.role == AIRole::Wave1LeadViper) {
                                // Lead Viper opening pass: crossing attack and climbs away!
                                ctrl.completedOpeningPass = true;
                                ctrl.state = AIState::Extend;
                            } else {
                                ctrl.completedOpeningPass = true;
                                ctrl.state = AIState::Break;
                            }
                            ctrl.stateTimerSec = 0.0f;
                            ctrl.breakTurnDir = (m_rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
                        } else if (!hasLos && ctrl.timeSinceSeenSec > 2.2f) {
                            // Lost sight inside cloud -> search near last known position!
                            ctrl.state = AIState::Approach;
                            ctrl.stateTimerSec = 0.0f;
                        } else if (ctrl.stateTimerSec > 7.5f) {
                            // Periodic overshoot / extend to keep dogfight dynamic
                            ctrl.state = AIState::Extend;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;
                    }

                    case AIState::Break:
                        if (ctrl.stateTimerSec > 3.2f) {
                            ctrl.state = AIState::Extend;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;

                    case AIState::Evade:
                        if (ctrl.stateTimerSec > 3.6f) {
                            ctrl.state = hasLos ? AIState::Approach : AIState::Regroup;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;

                    case AIState::Extend:
                        if (ctrl.stateTimerSec > 4.2f || distToPlayer > 1150.0f) {
                            ctrl.state = AIState::Approach;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;

                    case AIState::Regroup:
                        if (!nearBoundary && ctrl.stateTimerSec > 2.8f) {
                            ctrl.state = AIState::Approach;
                            ctrl.stateTimerSec = 0.0f;
                        }
                        break;

                    case AIState::TerrainAvoidance:
                    case AIState::Disabled:
                        break;
                }
            }
        }
    }

    if (ctrl.madeContact && ctrl.wingmanDelayRemainingSec > 0.0f) {
        ctrl.wingmanDelayRemainingSec = std::max(0.0f, ctrl.wingmanDelayRemainingSec - dt);
    }

    // 5. Compute State Guidance Target & Weapon Trigger
    Vec3 steerTarget = me.position + me.orientation.Forward() * 400.0f;
    float desiredThrottle = 0.78f;
    float maxBankDeg = 62.0f;
    bool wantFireGuns = false;

    if (ctrl.role == AIRole::Wave2MantaStrike) {
        maxBankDeg = 38.0f; // Heavier twin-engine bomber turns gently
        Vec3 orbitCenter = GeoToWorld(-750.0f, 3050.0f, 850.0f);

        switch (ctrl.state) {
            case AIState::TerrainAvoidance:
                steerTarget = me.position + Vec3{me.orientation.Forward().x, 0.55f, me.orientation.Forward().z} * 500.0f;
                desiredThrottle = 1.0f;
                break;
            case AIState::Approach:
                steerTarget = orbitCenter + Vec3{950.0f, 0.0f, -350.0f};
                desiredThrottle = 0.80f;
                break;
            case AIState::Evade: {
                // Bank away under fire with altitude weave
                Vec3 right = me.orientation.Right() * ctrl.breakTurnDir;
                steerTarget = me.position + (me.orientation.Forward() * 1.4f + right * 1.1f).Normalized() * 600.0f;
                steerTarget.y = Clamp(me.position.y - 35.0f, 680.0f, 1150.0f);
                desiredThrottle = 0.96f;
                maxBankDeg = 48.0f;
                break;
            }
            default: {
                // Circle offshore over the channel at ~850 m!
                Vec3 radial = me.position - orbitCenter;
                radial.y = 0.0f;
                float angle = std::atan2(radial.z, radial.x) + 0.42f;
                const float orbitRadius = 1150.0f;
                steerTarget = {
                    orbitCenter.x + std::cos(angle) * orbitRadius,
                    850.0f,
                    orbitCenter.z + std::sin(angle) * orbitRadius
                };
                desiredThrottle = (me.engines[0].failed || me.engines[1].failed) ? 1.0f : 0.78f;
                break;
            }
        }
    } else {
        // Viper Fighter guidance
        switch (ctrl.state) {
            case AIState::TerrainAvoidance: {
                Vec3 awayHoriz = Vec3{me.orientation.Forward().x, 0.0f, me.orientation.Forward().z}.Normalized({0.0f, 0.0f, 1.0f});
                steerTarget = me.position + awayHoriz * 380.0f + Vec3{0.0f, 260.0f, 0.0f};
                desiredThrottle = 1.0f;
                maxBankDeg = 45.0f;
                break;
            }

            case AIState::Patrol: {
                if (ctrl.role == AIRole::Wave2EscortViper) {
                    // Fly escort formation beside & above the Manta
                    const AircraftState* manta = nullptr;
                    for (const auto& ac : allAircraft) {
                        if (ac.active && !ac.catastrophicallyDestroyed && ac.type == AircraftType::MantaM2) {
                            manta = &ac;
                            break;
                        }
                    }
                    if (manta) {
                        Vec3 escortSlot = manta->position + manta->orientation.Right() * 180.0f +
                                          Vec3{0.0f, 120.0f, 0.0f} - manta->orientation.Forward() * 90.0f;
                        steerTarget = escortSlot + manta->velocity * 2.0f;
                        desiredThrottle = Clamp(0.72f + ((escortSlot - me.position).Dot(me.orientation.Forward())) * 0.002f, 0.50f, 0.95f);
                    } else {
                        ctrl.state = AIState::Approach;
                    }
                } else {
                    // Wave 1 southbound formation toward channel at ~320 km/h
                    float laneEast = (ctrl.role == AIRole::Wave1LeadViper) ? -320.0f : 260.0f;
                    float laneAlt  = (ctrl.role == AIRole::Wave1LeadViper) ? 720.0f : 860.0f;
                    steerTarget = GeoToWorld(laneEast, WorldToGeo(me.position).north - 800.0f, laneAlt);
                    desiredThrottle = 0.72f;
                }
                break;
            }

            case AIState::Approach: {
                if (ctrl.role == AIRole::Wave1WingmanViper && ctrl.wingmanDelayRemainingSec > 0.0f) {
                    // Wingman curves wide & high during 5s delay to get behind player!
                    Vec3 behindPlayer = player.position - player.orientation.Forward() * 520.0f +
                                        player.orientation.Right() * 480.0f + Vec3{0.0f, 180.0f, 0.0f};
                    steerTarget = behindPlayer;
                    desiredThrottle = 0.88f;
                } else if (hasLos) {
                    // Aim slightly toward player's rear quarter ("try to get behind") unless already on crossing pass
                    Vec3 sternPoint = (ctrl.role == AIRole::Wave1LeadViper && !ctrl.completedOpeningPass)
                        ? (ctrl.smoothedAimTargetPos + player.orientation.Right() * 45.0f) // Crossing attack!
                        : (player.position - player.orientation.Forward() * 180.0f + Vec3{0.0f, 35.0f, 0.0f});
                    steerTarget = (distToPlayer < 1100.0f) ? ctrl.smoothedAimTargetPos : sternPoint;
                    desiredThrottle = 0.92f;
                } else {
                    // Lost sight in cloud/behind ridge: search orbit near last known position!
                    float searchAngle = simTimeSec * 0.55f + static_cast<float>(ctrl.aircraftId);
                    steerTarget = ctrl.lastKnownPlayerPos + Vec3{
                        std::cos(searchAngle) * 320.0f,
                        60.0f,
                        std::sin(searchAngle) * 320.0f
                    };
                    steerTarget.y = std::max(steerTarget.y, world.GetSurfaceHeightWorld(steerTarget.x, steerTarget.z) + 220.0f);
                    desiredThrottle = 0.82f;
                }
                break;
            }

            case AIState::Attack: {
                steerTarget = ctrl.smoothedAimTargetPos;
                desiredThrottle = (distToPlayer < 350.0f) ? 0.65f : 0.95f;
                maxBankDeg = 72.0f;

                // Evaluate firing arc, range, line-of-sight, player airborne rule & friendly-fire safety!
                if (playerHasTakenOff && hasLos && me.gunAmmoRemaining > 0 &&
                    distToPlayer > 135.0f && distToPlayer < 780.0f) {
                    Vec3 toAimDir = (ctrl.smoothedAimTargetPos - me.position).Normalized();
                    float cosCone = me.orientation.Forward().Dot(toAimDir);
                    if (cosCone > std::cos(9.5f * kDegToRad)) {
                        // Friendly fire check against all other hostile aircraft
                        bool friendlyInLine = false;
                        for (const auto& ally : allAircraft) {
                            if (!ally.active || ally.isPlayer || ally.id == me.id) continue;
                            Vec3 toAlly = ally.position - me.position;
                            float dAlly = toAlly.Length();
                            if (dAlly < distToPlayer + 60.0f && dAlly > 5.0f) {
                                if ((toAlly / dAlly).Dot(me.orientation.Forward()) > std::cos(7.5f * kDegToRad)) {
                                    friendlyInLine = true;
                                    break;
                                }
                            }
                        }

                        if (!friendlyInLine) {
                            if (ctrl.burstTimerSec > 0.0f) {
                                wantFireGuns = true;
                            } else if (ctrl.burstCooldownSec <= 0.0f) {
                                ctrl.burstTimerSec = m_rng.Range(0.45f, 0.90f);
                                ctrl.burstCooldownSec = ctrl.burstTimerSec + m_rng.Range(0.80f, 1.55f);
                                wantFireGuns = true;
                            }
                        }
                    }
                }
                break;
            }

            case AIState::Break: {
                Vec3 breakVec = me.orientation.Forward() * 0.8f +
                                me.orientation.Right() * (1.35f * ctrl.breakTurnDir) +
                                Vec3{0.0f, 0.45f, 0.0f};
                steerTarget = me.position + breakVec.Normalized() * 500.0f;
                desiredThrottle = 1.0f;
                maxBankDeg = 76.0f;
                break;
            }

            case AIState::Evade: {
                float jink = std::sin(ctrl.stateTimerSec * 2.6f);
                Vec3 evadeVec = me.orientation.Forward() * 1.1f +
                                me.orientation.Right() * (1.2f * ctrl.breakTurnDir * (jink >= 0.0f ? 1.0f : -0.5f)) +
                                Vec3{0.0f, 0.25f * jink, 0.0f};
                steerTarget = me.position + evadeVec.Normalized() * 520.0f;
                steerTarget.y = std::max(steerTarget.y, surfAhead + 220.0f);
                desiredThrottle = 1.0f;
                maxBankDeg = 75.0f;
                break;
            }

            case AIState::Extend: {
                // Climb away cleanly after attack pass to build separation & altitude energy
                Vec3 away = (me.position - player.position);
                away.y = 0.0f;
                away = away.Normalized(me.orientation.Forward());
                steerTarget = me.position + away * 750.0f + Vec3{0.0f, 210.0f, 0.0f};
                desiredThrottle = 1.0f;
                maxBankDeg = 50.0f;
                break;
            }

            case AIState::Regroup: {
                steerTarget = GeoToWorld(0.0f, 3800.0f, 880.0f);
                desiredThrottle = 0.88f;
                break;
            }

            case AIState::Disabled:
                break;
        }
    }

    me.controls.fireGuns = wantFireGuns;
    SteerAircraftTowardPoint(me, steerTarget, desiredThrottle, maxBankDeg, dt);
}

} // namespace bw
