#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace flowime {

// Convert a UTF-8 std::string/string_view into std::filesystem::path so
// Windows MSVC treats non-ASCII paths as UTF-8 instead of system ANSI codepage.
inline std::filesystem::path utf8_to_fs_path(std::string_view utf8) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

inline std::string fs_path_to_utf8(const std::filesystem::path& path) {
    auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

} // namespace flowime
