#include "sim/best_score.h"

#include <fstream>

#include "core/log.h"
#include "sim/mission.h"

namespace bw {

void BestScore::Load(const std::string& path) {
    path_ = path;
    value_ = 0;
    std::ifstream file(path);
    std::string label;
    int value{};
    if (file >> label >> value && label == "best_score" && value > 0 && value <= Mission::kMaximumScore) value_ = value;
}

bool BestScore::Submit(int score) {
    if (score <= value_) return false;
    value_ = score;
    std::ofstream file(path_, std::ios::trunc);
    file << "best_score " << score << "\n";
    if (!file) LogWarning("The best score could not be written to {}", path_);
    return true;
}

}  // namespace bw
