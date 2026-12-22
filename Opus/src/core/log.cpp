#include "core/log.h"

#include <cstdio>
#include <fstream>
#include <mutex>

namespace bw {
namespace {
std::mutex gLogMutex;
std::ofstream gLogFile;
}  // namespace

void OpenLog(const std::string& path) {
    const std::scoped_lock lock(gLogMutex);
    gLogFile.close();
    if (!path.empty()) gLogFile.open(path, std::ios::trunc);
}

void WriteLog(LogLevel level, std::string_view message) {
    static constexpr const char* kPrefix[] = {"INFO  ", "WARN  ", "ERROR "};
    const std::scoped_lock lock(gLogMutex);
    const char* prefix = kPrefix[static_cast<int>(level)];
    std::fprintf(stdout, "%s%.*s\n", prefix, static_cast<int>(message.size()), message.data());
    std::fflush(stdout);
    if (gLogFile) gLogFile << prefix << message << std::endl;
}

}  // namespace bw
