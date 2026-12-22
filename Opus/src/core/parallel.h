// Minimal data-parallel loop for the asset generators.
#pragma once

#include <functional>

namespace bw {

/// Number of worker threads used by ParallelFor.
int WorkerCount();

/// Splits [0, count) into chunks and runs body(begin, end) on all hardware threads. Blocks until done.
void ParallelFor(int count, int grain, const std::function<void(int, int)>& body);

}  // namespace bw
