// BREAKWATER - Harbor Patrol. A single-player air combat game for Windows, written in C++ on Vulkan.
// Entry point of the game executable.
#include "game/app.h"
#include "platform/platform.h"

int main() {
    bw::App app;
    return app.run(bw::platformCommandLine());
}
