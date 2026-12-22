#include "EnemyAI.h"
#include "Combat.h"
#include <cmath>
#include <algorithm>

namespace bw {

void EnemyAIController::Init(int acId, AIRole role_, uint64_t seed) {
    aircraftId = acId;
    role = role_;
    state = (role_ == AIRole::MantaStrike || role_ == AIRole::ViperEscort) ? AIState::Patrol : AIState::Approach;
    stateTimer = 0.0f;
    rng = Rng64(seed + static_cast<uint64_t>(acId * 7919ULL + 131ULL));
    // Stagger decision intervals so AI aircraft never maneuver in perfect synchrony
    decisionCooldown = rng.Range(0.15f, 0.55f);
    openingDelayTimer = (role_ == AIRole::ViperWingman) ? 5.2f : 0.0f;
    openingPassDone = false;
    hasVisual = false;
    timeSinceVisual = 0.0f;
    lastKnownTargetPos = World::ChannelWaypointPos();
    lastKnownTargetVel = {0.0f, 0.0f, -80.0f};
    aimOffsetLocal = {0.0f, 0.0f, 0.0f};
    aimErrorTimer = 0.0f;
    burstTimer = 0.0f;
    burstCooldown = rng.Range(0.4f, 1.1f);
    orbitAngleRad = 0.0f;
    breakSideSign = (acId % 2 == 0) ? 1.0f : -1.0f;
}

Vec3 EnemyAIController::ComputeLeadPoint(const Vec3& shooterPos, const Vec3& shooterVel,
                                         const Vec3& targetPos, const Vec3& targetVel,
                                         float muzzleSpeed) noexcept {
    Vec3 relPos = targetPos - shooterPos;
    Vec3 relVel = targetVel - shooterVel;
    float dist = relPos.Length();
    float t = Clamp(dist / muzzleSpeed, 0.02f, 2.2f);
    // Two Newton-style refinement iterations for moving target travel time
    for (int i = 0; i < 2; ++i) {
        Vec3 pred = relPos + relVel * t;
        t = Clamp(pred.Length() / muzzleSpeed, 0.02f, 2.2f);
    }
    Vec3 lead = targetPos + relVel * t;
    // Compensate bullet gravity drop
    lead.y += 0.5f * kGravity * t * t;
    return lead;
}

bool EnemyAIController::CheckVisualContact(const World& world, float simTimeSec,
                                           const Aircraft& self, const Aircraft& player) const noexcept {
    if (!player.active || !player.alive) return false;
    float dist = Distance(self.pos, player.pos);
    if (dist > 6500.0f) return false;

    // 1. Terrain line-of-sight check
    if (!world.HasTerrainLineOfSight(self.pos, player.pos)) return false;

    // 2. Volumetric cloud optical depth check (shared density field with renderer!)
    float trans = world.ComputeCloudTransmittance(self.pos, player.pos, simTimeSec, 14);
    if (trans < 0.24f) return false; // Lost sight inside dense cloud!

    return true;
}

bool EnemyAIController::HasFriendlyInLineOfFire(const Aircraft& self,
                                                const std::vector<Aircraft>& allAircraft,
                                                float range) const noexcept {
    Vec3 fwd = self.rot.Forward();
    for (const auto& other : allAircraft) {
        if (!other.active || !other.alive || other.isPlayer || other.id == self.id) continue;
        Vec3 toOther = other.pos - self.pos;
        float d = toOther.Length();
        if (d < 1.0f || d > range) continue;
        float cosAng = Dot(toOther / d, fwd);
        if (cosAng > 0.965f) return true; // Within ~15 deg firing cone
    }
    return false;
}

void EnemyAIController::SteerTowardPoint(const Aircraft& self, const Vec3& targetPt,
                                         float desiredSpeedMps, float maxBankDeg,
                                         FlightControls& outCtl) const noexcept {
    Vec3 toTargetWorld = targetPt - self.pos;
    float dist = toTargetWorld.Length();
    Vec3 desiredDir = (dist > 1.0f) ? (toTargetWorld / dist) : self.rot.Forward();

    // Transform desired direction into aircraft local frame (+X right, +Y up, -Z forward)
    Vec3 localDir = self.rot.InvRotate(desiredDir);

    // Current attitude metrics
    Vec3 rightW = self.rot.Right();
    Vec3 upW = self.rot.Up();
    Vec3 fwdW = self.rot.Forward();
    float currBankRad = std::atan2(-rightW.y, std::max(0.05f, upW.y)); // +bank = right wing down

    // Determine desired bank angle toward lateral error (bank-to-turn like a real aircraft!)
    float horizAzErr = std::atan2(localDir.x, std::max(0.15f, -localDir.z));
    float maxBankRad = maxBankDeg * kDegToRad;

    // If target is behind or sharply off-bore, bank decisively toward it
    float desiredBankRad = Clamp(horizAzErr * 2.1f, -maxBankRad, maxBankRad);
    if (localDir.z > 0.1f) {
        desiredBankRad = (localDir.x >= 0.0f) ? maxBankRad : -maxBankRad;
    }

    // Stall protection: reduce bank & pitch nose gently if airspeed is getting close to stall
    float minSafeSpeed = (self.type == AircraftType::Manta) ? 54.0f : 56.0f;
    float bankErr = WrapAnglePi(desiredBankRad - currBankRad);

    // Roll controller (P-D with angular velocity damping: body omega.z is roll-left, so rollRight = -omega.z)
    float rollRateRight = -self.omegaBody.z;
    float rollCmd = Clamp(bankErr * 2.2f - rollRateRight * 0.65f, -1.0f, 1.0f);

    // Pitch controller: pull nose toward localDir.y when aligned with bank, gently level if inverted/slow
    float elevErr = std::atan2(localDir.y, std::max(0.20f, -localDir.z));
    float pitchCmd = Clamp(elevErr * 2.5f - self.omegaBody.x * 0.72f, -0.95f, 0.95f);

    // Add gentle pull-up bias when banking hard to hold altitude in a turn
    float bankComp = (1.0f - std::cos(Clamp(currBankRad, -1.25f, 1.25f))) * 0.32f;
    if (std::fabs(elevErr) < 0.35f) pitchCmd += bankComp;

    // Anti-stall nose recovery
    if (self.indicatedAirspeed < minSafeSpeed || self.stalling) {
        pitchCmd = std::min(pitchCmd, -0.35f);
        rollCmd = Clamp(-currBankRad * 1.6f - rollRateRight * 0.5f, -0.6f, 0.6f);
    }

    // Limit extreme vertical pitch angles so AI never stalls straight up
    float currPitchRad = std::asin(Clamp(fwdW.y, -1.0f, 1.0f));
    if (currPitchRad > 38.0f * kDegToRad)  pitchCmd = std::min(pitchCmd, -0.25f);
    if (currPitchRad < -42.0f * kDegToRad) pitchCmd = std::max(pitchCmd,  0.45f);

    // Gentle coordinated rudder (damp sideslip + slight fine aim trim)
    float yawCmd = Clamp(-self.sideslipRad * 1.8f + localDir.x * 0.35f + self.omegaBody.y * 0.45f, -0.55f, 0.55f);

    // Throttle speed controller
    float speedErr = desiredSpeedMps - self.trueAirspeed;
    float thr = Clamp(0.68f + speedErr * 0.025f, 0.25f, 1.0f);
    if (self.indicatedAirspeed < minSafeSpeed + 8.0f) thr = 1.0f;

    outCtl.rollInput = rollCmd;
    outCtl.pitchInput = Clamp(pitchCmd, -1.0f, 1.0f);
    outCtl.yawInput = yawCmd;
    outCtl.throttle = thr;
    outCtl.gearDownCmd = false;
    outCtl.flapCmd = FlapSetting::Up;
    outCtl.wheelBrakes = false;
    outCtl.parkingBrake = false;
}

void EnemyAIController::Update(float dt, float simTimeSec, const World& world,
                               Aircraft& self, const Aircraft& player,
                               const std::vector<Aircraft>& allAircraft) {
    if (!self.active) return;

    FlightControls ctl{};
    ctl.gearDownCmd = false;
    ctl.flapCmd = FlapSetting::Up;

    // Check structural / disabled state
    if (!self.alive || self.HasStructuralFailure()) {
        state = AIState::Disabled;
        ctl.throttle = 0.0f;
        ctl.fireGuns = false;
        self.controls = ctl;
        return;
    }

    stateTimer += dt;
    decisionCooldown -= dt;
    burstCooldown = std::max(0.0f, burstCooldown - dt);
    if (openingDelayTimer > 0.0f) openingDelayTimer = std::max(0.0f, openingDelayTimer - dt);

    // Refresh bounded aim error smoothly every ~1.2 s so AI is challenging yet fair
    aimErrorTimer -= dt;
    if (aimErrorTimer <= 0.0f) {
        aimErrorTimer = rng.Range(0.9f, 1.6f);
        aimOffsetLocal = {
            rng.Range(-11.0f, 11.0f),
            rng.Range(-7.0f, 7.0f),
            rng.Range(-6.0f, 6.0f)
        };
    }

    // Visual contact update (respects terrain & volumetric cloud density!)
    bool sawPlayer = CheckVisualContact(world, simTimeSec, self, player);
    if (sawPlayer) {
        hasVisual = true;
        lastKnownTargetPos = player.pos;
        lastKnownTargetVel = player.vel;
        timeSinceVisual = 0.0f;
    } else {
        hasVisual = false;
        timeSinceVisual += dt;
    }

    // ------------------------------------------------------------------------
    // PRIORITY 1: Terrain & Sea-Level Avoidance + Patrol Boundary Containment
    // ------------------------------------------------------------------------
    Vec3 fwd = self.rot.Forward();
    float lookAheadDist = Clamp(self.trueAirspeed * 3.8f, 220.0f, 520.0f);
    Vec3 probe1 = self.pos + fwd * (lookAheadDist * 0.45f);
    Vec3 probe2 = self.pos + fwd * lookAheadDist;
    float hHere = world.GetSurfaceHeight(self.pos.x, self.pos.z);
    float hP1   = world.GetSurfaceHeight(probe1.x, probe1.z);
    float hP2   = world.GetSurfaceHeight(probe2.x, probe2.z);
    float minFloor = std::max({hHere + 145.0f, hP1 + 175.0f, hP2 + 195.0f, 165.0f});
    float predictedAlt = self.pos.y + std::min(0.0f, self.vel.y) * 2.5f;

    bool terrainDanger = (self.pos.y < minFloor) || (predictedAlt < minFloor - 25.0f);
    if (terrainDanger) {
        state = AIState::TerrainAvoidance;
        Vec3 climbPt = self.pos + NormalizeOr({fwd.x, 0.0f, fwd.z}, {0, 0, -1}) * 700.0f;
        climbPt.y = std::max(minFloor + 280.0f, self.pos.y + 240.0f);
        SteerTowardPoint(self, climbPt, (self.type == AircraftType::Manta) ? 96.0f : 118.0f, 30.0f, ctl);
        ctl.throttle = 1.0f;
        ctl.fireGuns = false;
        self.controls = ctl;
        return;
    } else if (state == AIState::TerrainAvoidance && self.pos.y > minFloor + 120.0f) {
        state = (role == AIRole::MantaStrike) ? AIState::Patrol : AIState::Regroup;
        stateTimer = 0.0f;
    }

    // Keep all enemies inside the 12 km patrol area (turn back smoothly past 9.8 km or > 3,300 m)
    if (world.DistanceFromPatrolCenter(self.pos) > 9800.0f || self.pos.y > 3300.0f) {
        Vec3 inward = FromENU(kPatrolCenterEast, kPatrolCenterNorth, Clamp(self.pos.y, 750.0f, 1600.0f));
        SteerTowardPoint(self, inward, (self.type == AircraftType::Manta) ? 88.0f : 112.0f, 52.0f, ctl);
        ctl.fireGuns = false;
        self.controls = ctl;
        return;
    }

    // ------------------------------------------------------------------------
    // MANTA M-2 BEHAVIOR (Strike Aircraft: transit to harbor -> orbit channel at 850 m -> bank under fire)
    // ------------------------------------------------------------------------
    if (role == AIRole::MantaStrike) {
        // Check if damaged / under fire
        if (self.underFireTimer > 0.2f && state != AIState::Evade) {
            state = AIState::Evade;
            stateTimer = 0.0f;
            breakSideSign = (rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
        }

        // Harbor offshore orbit center in channel just east of Harbor: (-750, 3150, 850)
        Vec3 harborOrbitCenter = FromENU(-750.0f, 3150.0f, 850.0f);
        float distOrbit = Distance({self.pos.x, 0.0f, self.pos.z}, {harborOrbitCenter.x, 0.0f, harborOrbitCenter.z});

        if (state == AIState::Evade) {
            // Bank away smoothly under fire for ~4.5 s, then resume harbor patrol orbit
            Vec3 away = NormalizeOr(self.pos - player.pos, self.rot.Forward());
            Vec3 side = Cross(away, Vec3{0.0f, 1.0f, 0.0f}) * breakSideSign;
            Vec3 evadePt = self.pos + NormalizeOr(away * 0.45f + side * 0.85f, self.rot.Forward()) * 900.0f;
            evadePt.y = Clamp(self.pos.y + rng.Range(-40.0f, 60.0f), 700.0f, 1150.0f);
            SteerTowardPoint(self, evadePt, 96.0f, 44.0f, ctl);
            ctl.throttle = 1.0f;
            if (stateTimer > 4.8f && self.underFireTimer <= 0.1f) {
                state = AIState::Patrol;
                stateTimer = 0.0f;
            }
        } else {
            // Transit southwest toward harbor, then orbit smoothly over channel at ~850 m
            state = (distOrbit > 1600.0f) ? AIState::Approach : AIState::Patrol;
            Vec3 targetPt;
            if (distOrbit > 1600.0f) {
                targetPt = harborOrbitCenter;
            } else {
                orbitAngleRad += dt * 0.075f; // Gentle wide ~1,250 m radius orbit
                float r = 1250.0f;
                targetPt = harborOrbitCenter + Vec3{std::cos(orbitAngleRad) * r, 0.0f, std::sin(orbitAngleRad) * r};
                targetPt.y = 850.0f;
            }
            // If running on 1 engine, accept slightly lower cruise speed
            float cruiseSpd = (self.IsEngineAlive(0) && self.IsEngineAlive(1)) ? 86.0f : 68.0f;
            SteerTowardPoint(self, targetPt, cruiseSpd, 32.0f, ctl);
        }

        ctl.fireGuns = false; // Manta has no turret and never fires
        self.controls = ctl;
        return;
    }

    // ------------------------------------------------------------------------
    // VIPER V-3 FIGHTER AI (Lead, Wingman, Escort)
    // ------------------------------------------------------------------------
    // Locate Manta if this Viper is the Phase 3 Escort
    const Aircraft* mantaPtr = nullptr;
    if (role == AIRole::ViperEscort) {
        for (const auto& a : allAircraft) {
            if (a.active && a.alive && a.type == AircraftType::Manta) {
                mantaPtr = &a;
                break;
            }
        }
    }

    float distToPlayer = Distance(self.pos, player.pos);
    Vec3 toPlayer = (distToPlayer > 1.0f) ? ((player.pos - self.pos) / distToPlayer) : self.rot.Forward();
    float noseToPlayerCos = Dot(self.rot.Forward(), toPlayer);
    float playerNoseToMeCos = Dot(player.rot.Forward(), -toPlayer);
    bool playerThreateningMe = (distToPlayer < 1100.0f && playerNoseToMeCos > 0.85f);
    bool playerThreateningManta = (mantaPtr != nullptr && Distance(player.pos, mantaPtr->pos) < 2400.0f);

    // State transition logic on staggered decision ticks
    if (decisionCooldown <= 0.0f) {
        decisionCooldown = rng.Range(0.28f, 0.55f);

        switch (state) {
            case AIState::Patrol: {
                if (role == AIRole::ViperEscort && mantaPtr) {
                    if (playerThreateningManta || distToPlayer < 2200.0f || self.underFireTimer > 0.1f) {
                        state = AIState::Approach;
                        stateTimer = 0.0f;
                    }
                } else if (hasVisual) {
                    state = AIState::Approach;
                    stateTimer = 0.0f;
                }
                break;
            }
            case AIState::Approach: {
                if (!hasVisual && timeSinceVisual > 5.0f) {
                    state = AIState::Regroup;
                    stateTimer = 0.0f;
                } else if (openingDelayTimer <= 0.0f && distToPlayer < 1650.0f && hasVisual) {
                    state = AIState::Attack;
                    stateTimer = 0.0f;
                } else if (self.underFireTimer > 0.5f && playerThreateningMe) {
                    state = AIState::Evade;
                    stateTimer = 0.0f;
                    breakSideSign = (rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
                }
                break;
            }
            case AIState::Attack: {
                // Break off to prevent head-on ramming, permanent tail chase, or overshoots
                bool tooCloseHeadOn = (distToPlayer < 310.0f && playerNoseToMeCos > 0.65f);
                bool overshoot = (distToPlayer < 190.0f) || (stateTimer > 9.5f && noseToPlayerCos < 0.35f);
                if (!hasVisual && timeSinceVisual > 2.2f) {
                    // Lost sight inside cloud -> search near last known position / regroup!
                    state = AIState::Regroup;
                    stateTimer = 0.0f;
                } else if (tooCloseHeadOn || overshoot || stateTimer > 13.0f) {
                    state = AIState::Break;
                    stateTimer = 0.0f;
                    openingPassDone = true;
                    breakSideSign = (rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
                } else if (self.underFireTimer > 0.25f && playerThreateningMe) {
                    state = AIState::Evade;
                    stateTimer = 0.0f;
                    breakSideSign = (rng.NextFloat01() < 0.5f) ? 1.0f : -1.0f;
                }
                break;
            }
            case AIState::Break: {
                if (stateTimer > 3.2f) {
                    state = AIState::Extend;
                    stateTimer = 0.0f;
                }
                break;
            }
            case AIState::Evade: {
                if (stateTimer > 4.2f && !playerThreateningMe) {
                    state = AIState::Extend;
                    stateTimer = 0.0f;
                } else if (stateTimer > 7.0f) {
                    state = AIState::Extend;
                    stateTimer = 0.0f;
                }
                break;
            }
            case AIState::Extend: {
                if (distToPlayer > 1150.0f || stateTimer > 5.8f) {
                    state = hasVisual ? AIState::Approach : AIState::Regroup;
                    stateTimer = 0.0f;
                }
                break;
            }
            case AIState::Regroup: {
                if (hasVisual && stateTimer > 1.8f) {
                    state = AIState::Approach;
                    stateTimer = 0.0f;
                } else if (role == AIRole::ViperEscort && mantaPtr && distToPlayer > 3400.0f && stateTimer > 5.0f) {
                    state = AIState::Patrol;
                    stateTimer = 0.0f;
                }
                break;
            }
            default: break;
        }
    }

    // Execute active state steering & weapon control
    Vec3 steerPt = lastKnownTargetPos;
    float desiredSpd = 116.0f;
    float maxBank = 62.0f;
    bool wantsFire = false;

    switch (state) {
        case AIState::Patrol: {
            if (role == AIRole::ViperEscort && mantaPtr) {
                // Fly escort formation offset above & starboard of Manta
                steerPt = mantaPtr->pos + mantaPtr->rot.Right() * 190.0f + Vec3{0.0f, 120.0f, 0.0f} - mantaPtr->rot.Forward() * 80.0f;
                desiredSpd = Clamp(mantaPtr->trueAirspeed + 8.0f, 78.0f, 110.0f);
                maxBank = 42.0f;
            } else {
                steerPt = World::ChannelWaypointPos() + Vec3{0.0f, 250.0f, 0.0f};
                desiredSpd = 98.0f;
                maxBank = 40.0f;
            }
            break;
        }
        case AIState::Approach: {
            if (role == AIRole::ViperWingman && openingDelayTimer > 0.0f) {
                // Wingman holds altitude offset & swings slightly laterally for delayed 5 s flanking pass
                steerPt = player.pos + player.rot.Right() * 480.0f + Vec3{0.0f, 220.0f, 0.0f} - player.rot.Forward() * 350.0f;
                desiredSpd = 112.0f;
                maxBank = 52.0f;
            } else if (role == AIRole::ViperWingman && !openingPassDone) {
                // Try to swing behind the player's tail
                steerPt = player.pos - player.rot.Forward() * 340.0f + Vec3{0.0f, 60.0f, 0.0f};
                desiredSpd = 126.0f;
                maxBank = 66.0f;
            } else {
                steerPt = hasVisual ? (player.pos + player.vel * 0.8f) : lastKnownTargetPos;
                desiredSpd = 122.0f;
                maxBank = 64.0f;
            }
            break;
        }
        case AIState::Attack: {
            // Aim at predicted lead point with bounded aim error
            Vec3 leadPt = ComputeLeadPoint(self.pos, self.vel, player.pos, player.vel, kGunMuzzleSpeed);
            Vec3 aimPt = leadPt + self.rot.Rotate(aimOffsetLocal);
            steerPt = aimPt;
            desiredSpd = 124.0f;
            maxBank = 68.0f;

            // Fire short controlled bursts ONLY when player is airborne, has visual, within range & firing arc, no friendly fire
            bool playerAirborne = player.hasTakenOff && !player.WeightOnWheels();
            Vec3 toAim = NormalizeOr(aimPt - self.pos, self.rot.Forward());
            float alignCos = Dot(self.rot.Forward(), toAim);
            bool inArc = (alignCos > 0.985f); // Within ~9.9 deg cone
            bool inRange = (distToPlayer > 140.0f && distToPlayer < 720.0f);
            bool hasAmmo = (self.TotalGunAmmo() > 0);

            if (playerAirborne && hasVisual && inArc && inRange && hasAmmo &&
                !HasFriendlyInLineOfFire(self, allAircraft, distToPlayer)) {
                if (burstTimer > 0.0f) {
                    wantsFire = true;
                    burstTimer -= dt;
                    if (burstTimer <= 0.0f) {
                        burstCooldown = rng.Range(0.75f, 1.45f);
                    }
                } else if (burstCooldown <= 0.0f) {
                    burstTimer = rng.Range(0.45f, 0.95f);
                    wantsFire = true;
                }
            }
            break;
        }
        case AIState::Break: {
            // Lead climbs away after crossing attack; others peel off laterally & climb
            Vec3 side = Cross(self.rot.Forward(), Vec3{0.0f, 1.0f, 0.0f});
            side = NormalizeOr(side, {1.0f, 0.0f, 0.0f}) * breakSideSign;
            float climbBias = (role == AIRole::ViperLead && !openingPassDone) ? 420.0f : 260.0f;
            steerPt = self.pos + self.rot.Forward() * 450.0f + side * 620.0f + Vec3{0.0f, climbBias, 0.0f};
            desiredSpd = 128.0f;
            maxBank = 68.0f;
            break;
        }
        case AIState::Evade: {
            // Defensive jink & slicing break turn to spoil player's gun solution
            Vec3 away = NormalizeOr(self.pos - player.pos, self.rot.Forward());
            Vec3 side = NormalizeOr(Cross(away, Vec3{0.0f, 1.0f, 0.0f}), {1.0f, 0.0f, 0.0f}) * breakSideSign;
            float wave = std::sin(stateTimer * 2.2f);
            steerPt = self.pos + side * 720.0f + away * 280.0f + Vec3{0.0f, 160.0f * wave, 0.0f};
            steerPt.y = std::max(steerPt.y, 420.0f);
            desiredSpd = 132.0f;
            maxBank = 72.0f;
            break;
        }
        case AIState::Extend: {
            // Gain separation & energy before turning back for another pass
            Vec3 away = NormalizeOr(self.pos - player.pos, self.rot.Forward());
            // Escort draws player away from Manta during extend
            if (role == AIRole::ViperEscort && mantaPtr) {
                away = NormalizeOr(self.pos - mantaPtr->pos, away);
            }
            steerPt = self.pos + away * 1200.0f + Vec3{0.0f, 220.0f, 0.0f};
            steerPt.y = Clamp(steerPt.y, 650.0f, 1500.0f);
            desiredSpd = 134.0f;
            maxBank = 50.0f;
            break;
        }
        case AIState::Regroup: {
            // Search near last known position when sight was lost in clouds!
            float searchAng = simTimeSec * 0.35f + static_cast<float>(self.id * 1.7f);
            steerPt = lastKnownTargetPos + Vec3{std::cos(searchAng) * 520.0f, 120.0f, std::sin(searchAng) * 520.0f};
            steerPt.y = Clamp(steerPt.y, 550.0f, 1650.0f);
            desiredSpd = 112.0f;
            maxBank = 48.0f;
            break;
        }
        default: break;
    }

    SteerTowardPoint(self, steerPt, desiredSpd, maxBank, ctl);
    ctl.fireGuns = wantsFire;
    self.controls = ctl;
}

} // namespace bw
