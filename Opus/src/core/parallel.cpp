#include "core/parallel.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace bw {

int WorkerCount() { return std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 32); }

void ParallelFor(int count, int grain, const std::function<void(int, int)>& body) {
    if (count <= 0) return;
    grain = std::max(grain, 1);
    const int workers = std::min(WorkerCount(), (count + grain - 1) / grain);
    if (workers <= 1) {
        body(0, count);
        return;
    }
    std::atomic<int> next{0};
    const auto run = [&] {
        for (int begin = next.fetch_add(grain); begin < count; begin = next.fetch_add(grain)) {
            body(begin, std::min(begin + grain, count));
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(workers - 1));
    for (int i = 1; i < workers; ++i) threads.emplace_back(run);
    run();
    for (auto& thread : threads) thread.join();
}

}  // namespace bw
