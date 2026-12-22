// BREAKWATER - small shared utilities: logging, parallel loops, timing, file helpers.
#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace bw {

// Logging. Messages go to stdout and, once a log file has been opened, to that file as well.
void logOpenFile(const std::string& path);
void logCloseFile();
void logInfo(const char* fmt, ...);
void logWarn(const char* fmt, ...);
void logError(const char* fmt, ...);

// Runs fn(begin, end) over [0, count) split across worker threads (blocking).
void parallelFor(int count, const std::function<void(int, int)>& fn);
int hardwareThreadCount();

// Monotonic time in seconds since the first call.
double nowSeconds();

bool readFileBytes(const std::string& path, std::vector<uint8_t>& out);
bool readFileText(const std::string& path, std::string& out);
bool writeFileBytes(const std::string& path, const void* data, size_t size);
bool writeFileText(const std::string& path, const std::string& text);
bool fileExists(const std::string& path);
// Creates a directory and its parents. Returns true when the directory exists afterwards.
bool makeDirectories(const std::string& path);
std::string joinPath(const std::string& a, const std::string& b);

std::string formatString(const char* fmt, ...);

// Compiler, toolset and SDK versions this binary was built with (for logs and reports).
std::string buildInfoText();

} // namespace bw
