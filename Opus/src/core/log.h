// Plain text logging in English to a file, the debugger and an attached console.
#pragma once

#include <format>
#include <string>
#include <string_view>

namespace bw {

enum class LogLevel { Info, Warning, Error };

/// Opens the log file. An empty path logs to the console only.
void OpenLog(const std::string& path);
void WriteLog(LogLevel level, std::string_view message);

template <class... Args> void LogInfo(std::format_string<Args...> fmt, Args&&... args) {
    WriteLog(LogLevel::Info, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args> void LogWarning(std::format_string<Args...> fmt, Args&&... args) {
    WriteLog(LogLevel::Warning, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args> void LogError(std::format_string<Args...> fmt, Args&&... args) {
    WriteLog(LogLevel::Error, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace bw
