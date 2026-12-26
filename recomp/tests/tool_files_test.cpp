#include "tool_files.hpp"
#include "wav.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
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
    const auto read_audio = [&] {
        std::ifstream in(audio, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const auto prior = read_audio();
    if (prior.size() != 52 || prior.substr(44) != std::string("\0\0\0\0\x7b\0\x85\xff", 8)) return 1;
    const auto audio_name = qilin::utf8_path(audio);
    if (qilin::persist::replace_stream(audio_name, [](FILE* output) {
            std::fputs("partial", output);
            return false;
        }) || read_audio() != prior) return 1;
    try {
        qilin::persist::replace_stream(audio_name, [](FILE*) -> bool { throw std::runtime_error("interrupted writer"); });
        return 1;
    } catch (const std::runtime_error&) {
        if (read_audio() != prior) return 1;
    }
    if (qilin::tools::write_wav(qilin::utf8_path(root), {0,0}, 32000)) return 1;
    for (const auto& entry : fs::directory_iterator(root))
        if (entry.path() != audio && entry.path() != log) return 1;
    std::ofstream blocked(root / "absent-parent" / "log.txt");
    if (qilin::tools::finish_tool_output(blocked,"unwritable output")) return 1;
    FILE* readonly = qilin::tools::open_tool_file(qilin::utf8_path(log), "rb");
    if (!readonly) return 1;
    (void)std::fputs("cannot write", readonly);
    if (qilin::tools::finish_tool_file(readonly,"read-only output")) return 1;
#ifdef _WIN32
    // Half a UTF-16 pair in a name (Windows allows it): shown with U+FFFD, not an exception.
    if (qilin::utf8_path(fs::path(L"odd\xD83D.zip")) != "odd\xEF\xBF\xBD.zip" || qilin::utf8_path(fs::path(L"\xD83D\xDE00")) != "\xF0\x9F\x98\x80") return 1;
#endif
#ifndef _WIN32
    if (fs::exists("/dev/full") && qilin::tools::write_wav("/dev/full", {},32000)) return 1;
#endif
    return 0;
}
