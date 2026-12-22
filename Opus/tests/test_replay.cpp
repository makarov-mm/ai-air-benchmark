// A complete mission flown with keyboard inputs, then the same inputs replayed at different frame rates.
#include <cstdio>
#include <fstream>
#include <memory>

#include "sim/frame_clock.h"
#include "test_pilot.h"
#include "test_support.h"

namespace bw {
namespace {

struct Observation {
    std::vector<std::pair<uint32_t, MissionPhase>> phases;
    int hostileFireOnGround{};
    int destroyed{};
    int lostSight{}, foundSight{};
    std::array<bool, 9> states{};
    double highestLoad{};
    bool finite{true};
};

struct Outcome {
    uint64_t digest{};
    uint32_t ticks{};
    Vec3d position;
    double speed{};
    Quatd attitude;
    int rounds{}, rockets{}, score{};
    std::array<double, kPartCount> integrity{};
    MissionPhase phase{};
    std::vector<std::pair<uint32_t, MissionPhase>> phases;
};

Outcome OutcomeOf(const Simulation& s, std::vector<std::pair<uint32_t, MissionPhase>> phases) {
    const Aircraft& p = s.Player();
    return {s.Digest(), s.Tick(), p.Position(), Length(p.Velocity()), p.flight.pose.orientation, p.RoundsLeft(), p.RocketsLeft(), s.MissionState().Score(), p.integrity, s.MissionState().Phase(), std::move(phases)};
}

void Watch(const Simulation& s, Observation& o, MissionPhase& last, std::array<bool, kAircraftCount>& sees) {
    const MissionPhase phase = s.MissionState().Phase();
    if (phase != last) o.phases.emplace_back(s.Tick(), phase);
    last = phase;
    o.finite &= s.Player().flight.IsFinite();
    o.highestLoad = std::max(o.highestLoad, s.Player().flight.loadFactor);
    for (const SimEvent& e : s.Weapons().events) {
        if (e.type == EventType::Muzzle && e.aircraft != kPlayer && s.Player().flight.onGround) ++o.hostileFireOnGround;
        if (e.type == EventType::Destroyed) ++o.destroyed;
    }
    for (int id = 1; id < kAircraftCount; ++id) {
        const auto i = static_cast<size_t>(id);
        if (!s.AllAircraft()[i].Alive()) continue;
        o.states[static_cast<size_t>(s.Pilot(id).State())] = true;
        const bool now = s.Pilot(id).SeesTarget();
        if (sees[i] && !now) ++o.lostSight;
        if (!sees[i] && now) ++o.foundSight;
        sees[i] = now;
    }
}

/// Feeds recorded inputs through the frame clock of the game at a constant frame rate.
Outcome Replay(const World& world, InputRecording recording, uint32_t ticks, double framesPerSecond, double pauseAt = -1.0, double hitchAt = -1.0, uint64_t* dropped = nullptr) {
    Simulation s(world);
    FrameClock clock;
    recording.Rewind();
    std::vector<std::pair<uint32_t, MissionPhase>> phases;
    MissionPhase last = MissionPhase::Ready;
    double pause = 5.0;
    bool hitch = hitchAt >= 0.0;
    while (s.Tick() < ticks) {
        double frame = 1.0 / framesPerSecond;
        if (pauseAt >= 0.0 && s.Time() >= pauseAt && pause > 0.0) {
            pause -= frame;         // The game does not advance its clock while the menu is open.
            continue;
        }
        if (hitch && s.Time() >= hitchAt) {
            frame = 2.0;
            hitch = false;
        }
        const FrameClock::Slice slice = clock.Advance(frame);
        for (int i = 0; i < slice.steps && s.Tick() < ticks; ++i) {
            s.Step(recording.At(s.Tick()));
            s.Weapons().events.clear();
            if (s.MissionState().Phase() != last) phases.emplace_back(s.Tick(), s.MissionState().Phase());
            last = s.MissionState().Phase();
        }
    }
    if (dropped) *dropped = clock.DroppedSteps();
    return OutcomeOf(s, std::move(phases));
}

std::string Compare(const Outcome& a, const Outcome& b, bool& same) {
    const double angle = Length((a.attitude.Conjugate() * b.attitude).ToRotationVector());
    double damage = 0.0;
    for (size_t i = 0; i < a.integrity.size(); ++i) damage = std::max(damage, std::abs(a.integrity[i] - b.integrity[i]));
    // Accepted differences: 1 cm, 1 cm/s, 0.001 rad, no difference in ammunition, damage, score or events
    same = Distance(a.position, b.position) <= 0.01 && std::abs(a.speed - b.speed) <= 0.01 && angle <= 0.001 && a.rounds == b.rounds && a.rockets == b.rockets && damage < 1e-9 && a.score == b.score &&
           a.phase == b.phase && a.phases == b.phases;
    return std::format("position {:.1e} m, speed {:.1e} m/s, attitude {:.1e} rad, digest {}", Distance(a.position, b.position), std::abs(a.speed - b.speed), angle, a.digest == b.digest ? "identical" : "different");
}

}  // namespace

void TestReplay(TestReport& r, const World& world, const std::string& temporaryDirectory) {
    r.Section("Complete mission flown with keyboard inputs");
    InputRecording recording;
    Outcome original;
    Observation seen;
    bool complete = false;
    const Mission* mission = nullptr;
    std::unique_ptr<Simulation> s;
    // The scripted pilot has no guaranteed success. The first completed attempt is used for all following comparisons.
    for (uint32_t attempt = 1; attempt <= 8 && !complete; ++attempt) {
        s = std::make_unique<Simulation>(world);
        TestPilotOptions options;
        options.seed = attempt;
        options.startDelay = 2.0 + 0.25 * attempt;   // A different moment of the start changes the whole fight
        TestPilot pilot(options);
        recording = {};
        seen = {};
        MissionPhase last = MissionPhase::Ready;
        std::array<bool, kAircraftCount> sees{};
        double released = -1.0, contact = -1.0;
        while (s->Time() < 1300.0 && !s->MissionState().Finished()) {
            const PilotKeys keys = pilot.Update(*s);
            recording.Record(s->Tick(), keys);
            s->Step(keys);
            if (released < 0.0 && s->MissionState().Running()) released = s->Time();
            Watch(*s, seen, last, sees);
            for (const SimEvent& e : s->Weapons().events) {
                if (contact < 0.0 && e.type == EventType::Muzzle) contact = s->Time() - released;
            }
            s->Weapons().events.clear();
        }
        mission = &s->MissionState();
        complete = mission->Phase() == MissionPhase::Complete;
        const MissionResult& result = mission->Result();
        r.Note(std::format("attempt {}: {} after {:.0f} s, score {}, first shots {:.1f} s after brake release, accuracy {:.1f} percent, damage taken {:.0f}", attempt, complete ? "mission complete" : FailureText(mission->Failure()), mission->Time(),
                           mission->Score(), contact, result.Accuracy() * 100.0, result.damageTaken));
    }
    original = OutcomeOf(*s, seen.phases);
    r.Check("Take-off, four kills, return and landing with ordinary key presses", complete && seen.finite, std::format("{:.0f} s, score {}", mission->Time(), mission->Score()), TestKind::Gameplay);
    std::string sequence;
    for (const auto& [tick, phase] : seen.phases) sequence += std::format("{}{} {:.0f} s", sequence.empty() ? "" : ", ", MissionPhaseName(phase), tick * kTick);
    r.Note(sequence);
    r.Check("Mission phases follow the script in order", seen.phases.size() == 5 && seen.phases[0].second == MissionPhase::TakeOff && seen.phases[1].second == MissionPhase::ClearChannel && seen.phases[2].second == MissionPhase::Intercept &&
                seen.phases[3].second == MissionPhase::ReturnToBase && seen.phases[4].second == MissionPhase::Complete, {}, TestKind::Gameplay);
    r.Check("Exactly four opponents were destroyed, each reported once", seen.destroyed == 4 && mission->Destroyed() == 4, {}, TestKind::Gameplay);
    r.Check("Opponents hold their fire until the player is airborne", seen.hostileFireOnGround == 0, {}, TestKind::Gameplay);
    r.Check("Opponents lost and regained sight during the fight", seen.lostSight > 0 && seen.foundSight > 1, std::format("lost {} times, found {} times", seen.lostSight, seen.foundSight), TestKind::Gameplay);
    std::string states;
    int used = 0;
    for (size_t i = 0; i < seen.states.size(); ++i) {
        if (!seen.states[i]) continue;
        ++used;
        states += std::format("{}{}", states.empty() ? "" : ", ", AiStateName(static_cast<AiState>(i)));
    }
    r.Check("Opponents used most of their behavior states", used >= 6, states, TestKind::Gameplay);
    r.Note(std::format("highest load factor of the player {:.1f} g", seen.highestLoad));

    r.Section("Input replay at different frame rates");
    const std::string path = temporaryDirectory + "/breakwater_test_inputs.txt";
    InputRecording loaded;
    const bool stored = recording.Save(path) && loaded.Load(path);
    r.Check("Input file round trip", stored && loaded.LastTick() == recording.LastTick(), std::format("last change at tick {}", loaded.LastTick()));
    bool inputsOnly = true;
    int lines = 0;
    {
        std::ifstream file(path);
        std::string line;
        std::getline(file, line);
        while (std::getline(file, line)) {
            if (line.empty() || line[0] == '#') continue;
            ++lines;
            inputsOnly &= line.find_first_not_of("0123456789abcdef ") == std::string::npos;
        }
    }
    r.Check("The file holds key changes by tick and nothing else", inputsOnly && lines > 20, std::format("{} changes", lines));
    std::remove(path.c_str());
    for (const double rate : {30.0, 60.0, 144.0}) {
        bool same = false;
        const std::string detail = Compare(original, Replay(world, loaded, original.ticks, rate), same);
        r.Check(std::format("Whole mission at {:.0f} frames per second", rate), same, detail, TestKind::Gameplay);
    }
    const auto part = static_cast<uint32_t>(90 * kTicksPerSecond);
    const Outcome reference = Replay(world, loaded, part, 60.0);
    bool same = false;
    std::string detail = Compare(reference, Replay(world, loaded, part, 60.0, 40.0), same);
    r.Check("A pause of 5 s changes nothing", same, detail, TestKind::Gameplay);
    uint64_t dropped = 0;
    detail = Compare(reference, Replay(world, loaded, part, 60.0, -1.0, 50.0, &dropped), same);
    r.Check("A frame of 2 s is bounded to 30 ticks and the rest is reported as dropped", same && dropped == 240 - FrameClock::kMaxSteps, std::format("{} dropped ticks, {}", dropped, detail), TestKind::Gameplay);
}

}  // namespace bw
