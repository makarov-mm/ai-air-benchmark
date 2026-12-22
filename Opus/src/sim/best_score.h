// Local record of the best completed mission.
#pragma once

#include <string>

namespace bw {

class BestScore {
public:
    /// Reads the stored value. A missing or damaged file counts as zero.
    void Load(const std::string& path);
    int Value() const { return value_; }
    /// Stores a completed score when it beats the record. Returns true for a new record.
    bool Submit(int score);

private:
    std::string path_;
    int value_{};
};

}  // namespace bw
