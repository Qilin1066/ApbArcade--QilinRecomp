#pragma once
#include "path.hpp"
#include <cstdio>
#include <fstream>
#include <print>
#include <string>
#include <string_view>

namespace qilin::tools {
// Paths exchanged by the diagnostic tools are UTF-8, including on Windows.
inline std::FILE* open_tool_file(std::string_view path, const char* mode) {
#ifdef _WIN32
    const std::wstring wide_mode(mode, mode + std::char_traits<char>::length(mode));
    return _wfopen(native_path(path).c_str(), wide_mode.c_str());
#else
    return std::fopen(std::string(path).c_str(), mode);
#endif
}
inline bool finish_tool_file(std::FILE* file, std::string_view path) {
    const bool written = std::fflush(file) == 0 && std::ferror(file) == 0;
    const bool closed = std::fclose(file) == 0;
    if (written && closed) return true;
    std::print(stderr, "cannot complete diagnostic file {}\n", path);   // (std::print: a UTF-8 name shows as written on a Windows console)
    return false;
}
inline bool finish_tool_output(std::ofstream& file, std::string_view path) {
    file.close();
    if (file) return true;
    std::print(stderr, "cannot complete diagnostic file {}\n", path);   // (std::print: a UTF-8 name shows as written on a Windows console)
    return false;
}
} // namespace qilin::tools
