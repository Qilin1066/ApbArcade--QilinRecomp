#pragma once
// UTF-8/native filesystem conversion, with no platform API headers (Toy
// Commander's). Every path the programs take or show is UTF-8 text; a narrow
// std::filesystem::path or std::string path on Windows means the ANSI code page.
#include <filesystem>
#include <string>
#include <string_view>

namespace qilin {
[[nodiscard]] inline std::filesystem::path native_path(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
// The path without "." and "..", also in Windows' form without the length limit (\\?\C:\...), as the launcher names a
// folder very deep in others. (libc++, which the downloads are built with, takes that beginning off, and "C:folder" is
// another place.)
[[nodiscard]] inline std::filesystem::path normal_path(const std::filesystem::path& path) {
#if defined(_WIN32)
    if (path.native().starts_with(L"\\\\?\\"))
        return std::filesystem::path(L"\\\\?\\" +
                                     std::filesystem::path(path.native().substr(4)).lexically_normal().make_preferred().native());
#endif
    return path.lexically_normal();
}
[[nodiscard]] inline std::string utf8_path(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

} // namespace qilin
