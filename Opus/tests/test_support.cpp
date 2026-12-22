#include "test_support.h"

#include <cmath>
#include <cstdio>

namespace bw {
namespace {
const char* KindName(TestKind kind) { return kind == TestKind::Gameplay ? "gameplay" : "fixture "; }
}  // namespace

void TestReport::Section(std::string_view title) { std::printf("\n== %.*s ==\n", static_cast<int>(title.size()), title.data()); }

void TestReport::Check(std::string_view name, bool passed, std::string_view detail, TestKind kind) {
    ++count_;
    if (!passed) ++failures_;
    std::printf("[%s] %s  %-58.*s %.*s\n", passed ? "PASS" : "FAIL", KindName(kind), static_cast<int>(name.size()), name.data(), static_cast<int>(detail.size()), detail.data());
    std::fflush(stdout);
}

void TestReport::Measure(std::string_view name, double value, double low, double high, std::string_view unit, TestKind kind) {
    Check(name, std::isfinite(value) && value >= low && value <= high, std::format("{:.2f} {}  (accepted {:g} to {:g})", value, unit, low, high), kind);
}

void TestReport::Note(std::string_view text) {
    std::printf("                 %.*s\n", static_cast<int>(text.size()), text.data());
    std::fflush(stdout);
}

}  // namespace bw
