// Minimal reporting for the automated tests. Every check prints its own line.
#pragma once

#include <format>
#include <string>
#include <string_view>

#include "world/world.h"

namespace bw {

/// Fixtures place aircraft directly into a situation. Gameplay tests fly with ordinary control inputs from the runway.
enum class TestKind { Fixture, Gameplay };

class TestReport {
public:
    void Section(std::string_view title);
    void Check(std::string_view name, bool passed, std::string_view detail = {}, TestKind kind = TestKind::Fixture);
    /// Prints a measured value with its accepted range and fails outside of it.
    void Measure(std::string_view name, double value, double low, double high, std::string_view unit, TestKind kind = TestKind::Fixture);
    void Note(std::string_view text);
    int Failures() const { return failures_; }
    int Count() const { return count_; }

private:
    int count_{}, failures_{};
};

void TestWorld(TestReport& report, const World& world);
void TestFlight(TestReport& report, const World& world);
void TestWeapons(TestReport& report, const World& world);
void TestMission(TestReport& report, const World& world, const std::string& temporaryDirectory);
void TestReplay(TestReport& report, const World& world, const std::string& temporaryDirectory);

}  // namespace bw
