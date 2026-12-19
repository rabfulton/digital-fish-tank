#pragma once
#include <filesystem>
#include <vector>

namespace tank {
// Installed assets live alongside the executable on Windows and under share on Linux.
std::filesystem::path resourceDirectory();
std::vector<std::filesystem::path> dataDirectories();

// TANK_CONFIG_DIR and TANK_CACHE_DIR override AppData on Windows and XDG on Linux.
std::filesystem::path configDirectory();
std::filesystem::path cacheDirectory();
} // namespace tank
