// Window icon drawn by code.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace bw {

/// White compass star in a navy circle, the emblem of the Kestrel. Returns null on failure, Windows then shows its own icon.
HICON CreateEmblemIcon(int size);

}  // namespace bw
