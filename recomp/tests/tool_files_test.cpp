#include "tool_files.hpp"
#include "wav.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc != 2) return 2;
    const auto root = fs::absolute(argv[1]).lexically_normal();
    if (root.parent_path() != fs::current_path() || !root.filename().string().starts_with("tool-files-")) return 2;
    fs::create_directories(root);
    struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root,ec); } } cleanup{root};
    const auto log = root / u8"\u8a3a\u65ad-\u00e9.log";
    FILE* file = qilin::tools::open_tool_file(qilin::utf8_path(log), "wb");
    if (!file) return 1;
    const bool wrote = std::fputs("diagnostic",file) >= 0;
    if (std::fclose(file) || !wrote || !fs::is_regular_file(log)) return 1;
    std::ifstream input(log,std::ios::binary); std::string text; input >> text;
    if (text != "diagnostic") return 1;
    const auto audio = root / u8"\u97f3\u58f0-\u00e9.wav";
    if (!qilin::tools::write_wav(qilin::utf8_path(audio), {0,0,123,-123},32000) || fs::file_size(audio) != 52) return 1;
    std::ofstream blocked(root / "absent-parent" / "log.txt");
    if (qilin::tools::finish_tool_output(blocked,"unwritable output")) return 1;
    FILE* readonly = qilin::tools::open_tool_file(qilin::utf8_path(log), "rb");
    if (!readonly) return 1;
    (void)std::fputs("cannot write", readonly);
    if (qilin::tools::finish_tool_file(readonly,"read-only output")) return 1;
#ifndef _WIN32
    if (fs::exists("/dev/full") && qilin::tools::write_wav("/dev/full", {},32000)) return 1;
#endif
    return 0;
}
