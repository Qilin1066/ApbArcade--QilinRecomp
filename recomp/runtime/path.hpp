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
    // By hand on Windows, which takes any 16-bit words for a name: u8string() throws at half a UTF-16
    // pair, and one file so named in a folder of the player's ended the program. It has U+FFFD in its
    // place here, and no file is found by that. (Ghoulies' form.)
#if defined(_WIN32)
    std::string text;
    const std::wstring& name = path.native();
    text.reserve(name.size());
    for (size_t i = 0; i < name.size(); ++i) {
        char32_t c = char32_t(name[i]) & 0xFFFF;
        const bool pair = c >= 0xD800 && c < 0xDC00 && i + 1 < name.size() && (name[i + 1] & 0xFC00) == 0xDC00;
        if (pair) c = 0x10000 + ((c & 0x3FF) << 10) + (char32_t(name[++i]) & 0x3FF);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        if (c < 0x80) {
            text += char(c);
            continue;
        }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        text += char((0xFF00u >> (more + 1) & 0xFFu) | c >> (6 * more));
        for (int k = more - 1; k >= 0; --k) text += char(0x80u | (c >> (6 * k) & 0x3Fu));
    }
    return text;
#else
    const auto text = path.u8string();
    return {text.begin(), text.end()};
#endif
}

// A whole path to a folder of files, once its own name is long, in Windows' form without the limit of 260 characters
// (\\?\ before it): the names in it (the high scores' history, captures) add up to a hundred, and what was written there
// couldn't be read again. Shorter paths, and other systems', stay as they are.
[[nodiscard]] inline std::filesystem::path long_folder(const std::filesystem::path& folder) {
#if defined(_WIN32)
    if (!folder.is_absolute() || folder.native().starts_with(L"\\\\?\\") || folder.native().starts_with(L"\\\\.\\")) return folder;
    const std::wstring text = folder.lexically_normal().make_preferred().native();
    if (text.size() < 150) return folder;
    return std::filesystem::path(text.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + text.substr(2) : L"\\\\?\\" + text);
#else
    return folder;
#endif
}
// The same place by its usual name, for the player and the file manager, which don't know that form.
[[nodiscard]] inline std::filesystem::path usual_name(const std::filesystem::path& path) {
#if defined(_WIN32)
    const std::wstring& text = path.native();
    if (text.starts_with(L"\\\\?\\UNC\\")) return std::filesystem::path(L"\\\\" + text.substr(8));
    if (text.starts_with(L"\\\\?\\") && text.size() >= 6 && text[5] == L':') return std::filesystem::path(text.substr(4));
#endif
    return path;
}

} // namespace qilin
