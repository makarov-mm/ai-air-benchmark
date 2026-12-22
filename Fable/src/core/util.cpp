// BREAKWATER - shared utilities implementation.
#include "core/util.h"

#include <chrono>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

namespace bw {

static std::mutex g_logMutex;
static FILE* g_logFile = nullptr;

// Paths are UTF-8 strings everywhere in the project; the file system is reached through wide paths on Windows.
static std::filesystem::path toFsPath(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

void logOpenFile(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile) std::fclose(g_logFile);
#ifdef _WIN32
    g_logFile = _wfopen(toFsPath(path).c_str(), L"w");
#else
    g_logFile = std::fopen(path.c_str(), "w");
#endif
}

void logCloseFile() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile) std::fclose(g_logFile);
    g_logFile = nullptr;
}

// Formats into a string of the exact size needed.
static std::string formatArgs(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int needed = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    if (needed <= 0) return std::string();
    std::string out(static_cast<size_t>(needed) + 1, '\0');
    std::vsnprintf(out.data(), out.size(), fmt, args);
    out.resize(static_cast<size_t>(needed));
    return out;
}

static void logWrite(const char* prefix, const char* fmt, va_list args) {
    std::string text = formatArgs(fmt, args);
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::fprintf(stdout, "%s%s\n", prefix, text.c_str());
    std::fflush(stdout);
    if (g_logFile) {
        std::fprintf(g_logFile, "%s%s\n", prefix, text.c_str());
        std::fflush(g_logFile);
    }
}

void logInfo(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logWrite("", fmt, args);
    va_end(args);
}

void logWarn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logWrite("WARNING: ", fmt, args);
    va_end(args);
}

void logError(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logWrite("ERROR: ", fmt, args);
    va_end(args);
}

int hardwareThreadCount() {
    unsigned n = std::thread::hardware_concurrency();
    if (n == 0) n = 2;
    if (n > 16) n = 16;
    return static_cast<int>(n);
}

void parallelFor(int count, const std::function<void(int, int)>& fn) {
    if (count <= 0) return;
    int threads = hardwareThreadCount();
    if (threads > count) threads = count;
    if (threads <= 1) {
        fn(0, count);
        return;
    }
    std::vector<std::thread> workers;
    workers.reserve(static_cast<size_t>(threads));
    int chunk = (count + threads - 1) / threads;
    for (int t = 0; t < threads; ++t) {
        int begin = t * chunk;
        int end = begin + chunk < count ? begin + chunk : count;
        if (begin >= end) break;
        workers.emplace_back([&fn, begin, end]() { fn(begin, end); });
    }
    for (std::thread& w : workers) w.join();
}

double nowSeconds() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

bool readFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(toFsPath(path), std::ios::binary | std::ios::ate);
    if (!f) return false;
    std::streamsize size = f.tellg();
    if (size < 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    if (size > 0) f.read(reinterpret_cast<char*>(out.data()), size);
    return static_cast<bool>(f) || size == 0;
}

bool readFileText(const std::string& path, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!readFileBytes(path, bytes)) return false;
    out.assign(bytes.begin(), bytes.end());
    return true;
}

bool writeFileBytes(const std::string& path, const void* data, size_t size) {
    std::ofstream f(toFsPath(path), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return static_cast<bool>(f);
}

bool writeFileText(const std::string& path, const std::string& text) {
    return writeFileBytes(path, text.data(), text.size());
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(toFsPath(path), ec);
}

bool makeDirectories(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(toFsPath(path), ec);
    return std::filesystem::is_directory(toFsPath(path), ec);
}

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    char last = a.back();
    if (last == '/' || last == '\\') return a + b;
    return a + "/" + b;
}

std::string formatString(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::string out = formatArgs(fmt, args);
    va_end(args);
    return out;
}

#define BW_STRINGIZE_INNER(x) #x
#define BW_STRINGIZE(x) BW_STRINGIZE_INNER(x)

std::string buildInfoText() {
    std::string text;
#if defined(_MSC_FULL_VER)
    text = formatString("MSVC %d.%02d.%05d.%d", _MSC_FULL_VER / 10000000, (_MSC_FULL_VER / 100000) % 100, _MSC_FULL_VER % 100000, _MSC_BUILD);
    long language = static_cast<long>(_MSVC_LANG);
#elif defined(__clang__)
    text = formatString("Clang %d.%d.%d (development cross-check, not the delivered MSVC build)", __clang_major__, __clang_minor__, __clang_patchlevel__);
    long language = static_cast<long>(__cplusplus);
#elif defined(__GNUC__)
    text = formatString("GCC %d.%d.%d (development cross-check, not the delivered MSVC build)", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    long language = static_cast<long>(__cplusplus);
#else
    text = "unknown compiler";
    long language = static_cast<long>(__cplusplus);
#endif
#ifdef BW_VCTOOLS_VERSION
    {
        std::string v = BW_STRINGIZE(BW_VCTOOLS_VERSION);
        if (!v.empty()) text += ", MSVC toolset " + v;
    }
#endif
#ifdef BW_PLATFORM_TOOLSET
    {
        std::string v = BW_STRINGIZE(BW_PLATFORM_TOOLSET);
        if (!v.empty()) text += " (" + v + ")";
    }
#endif
#ifdef BW_WINSDK_VERSION
    {
        std::string v = BW_STRINGIZE(BW_WINSDK_VERSION);
        if (!v.empty()) text += ", Windows SDK " + v;
    }
#endif
    text += formatString(", C++ language level %ld", language);
#if defined(_DEBUG)
    text += ", Debug configuration";
#else
    text += ", Release configuration";
#endif
    return text;
}

} // namespace bw
