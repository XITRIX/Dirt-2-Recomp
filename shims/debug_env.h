#pragma once

#include <cstdlib>

namespace shim {
// Keep development controls out of release hot paths, even if a launcher
// supplies environment variables itself.
#if defined(DIRT2_SWITCH_RELEASE)
inline constexpr const char* debug_env(const char*) { return nullptr; }
#else
inline const char* debug_env(const char* key) { return std::getenv(key); }
#endif
} // namespace shim
