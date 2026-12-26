
#pragma once

#include "path.hpp"

#include <filesystem>
#include <functional>
#include <system_error>

namespace qilin::rom {

// A split clone is selected by its own folder. The extracted parent set can contain the clone or lie beside it.
template<typename Native = std::identity>
std::filesystem::path split_parent(const std::filesystem::path& input, Native native = {}) {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto chosen = qilin::normal_path(fs::absolute(input, ec));
    if (ec) return {};
    if (!chosen.has_filename()) chosen = chosen.parent_path();
    const auto directory = chosen.parent_path();
    auto name = qilin::utf8_path(directory.filename());
    for (char& c : name)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    if (name == "apb" && fs::is_directory(native(directory), ec)) return directory;
    const auto parent = directory / "apb";
    if (!fs::is_directory(native(parent), ec) || fs::equivalent(native(chosen), native(parent), ec) || ec) return {};
    return parent;
}

}  // namespace qilin::rom
