#include "paths.hpp"
#include <cstdlib>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace tank {
#ifdef _WIN32
std::filesystem::path resourceDirectory() {
    std::wstring path(32768, L'\0');
    DWORD size = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (!size || size == path.size())
        throw std::runtime_error("Cannot locate the Digital Fish Tank executable");
    path.resize(size);
    return std::filesystem::path(path).parent_path();
}
std::filesystem::path configDirectory() {
    if (auto dir = _wgetenv(L"TANK_CONFIG_DIR"); dir && *dir)
        return dir;
    if (auto dir = _wgetenv(L"APPDATA"); dir && *dir)
        return std::filesystem::path(dir) / "digital-fish-tank";
    return std::filesystem::current_path() / ".digital-fish-tank";
}
std::filesystem::path cacheDirectory() {
    if (auto dir = _wgetenv(L"TANK_CACHE_DIR"); dir && *dir)
        return dir;
    if (auto dir = _wgetenv(L"LOCALAPPDATA"); dir && *dir)
        return std::filesystem::path(dir) / "digital-fish-tank" / "cache";
    return configDirectory() / "cache";
}
#else
std::filesystem::path resourceDirectory() {
    std::error_code ec;
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec)
        return {};
    return exe.parent_path().parent_path() / "share/digital-fish-tank";
}
std::filesystem::path configDirectory() {
    if (const char *overrideDir = std::getenv("TANK_CONFIG_DIR"); overrideDir && *overrideDir)
        return std::filesystem::path(overrideDir);
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg == '/')
        return std::filesystem::path(xdg) / "digital-fish-tank";
    if (const char *home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".config" / "digital-fish-tank";
    return std::filesystem::current_path() / ".digital-fish-tank";
}
std::filesystem::path cacheDirectory() {
    if (const char *overrideDir = std::getenv("TANK_CACHE_DIR"); overrideDir && *overrideDir)
        return std::filesystem::path(overrideDir);
    if (const char *xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg == '/')
        return std::filesystem::path(xdg) / "digital-fish-tank";
    if (const char *home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".cache" / "digital-fish-tank";
    return configDirectory() / "cache";
}
#endif

std::vector<std::filesystem::path> dataDirectories() {
    namespace fs = std::filesystem;
    const char *overrideDir = std::getenv("TANK_DATA_DIR");
    std::vector<fs::path> dirs;
    if (overrideDir)
        dirs.emplace_back(overrideDir);
    else {
        if (auto root = resourceDirectory(); !root.empty())
            dirs.push_back(root / "data");
#ifndef _WIN32
        dirs.insert(dirs.end(), {TANK_DATA_DIR, TANK_INSTALL_DATA_DIR, "data"});
#endif
    }
    return dirs;
}
} // namespace tank
