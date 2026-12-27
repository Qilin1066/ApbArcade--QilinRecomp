// PNG size checks, bounded encoding memory, and chunk integrity.
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <new>
#include <vector>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <array>
#include <atomic>
#include "gfx.hpp"

namespace { bool limited = false; }
void* operator new(std::size_t size) {
    if (limited && size > (1u << 20)) throw std::bad_alloc();
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

uint32_t crc(const uint8_t* bytes, size_t n) {
    uint32_t value = 0xffffffffu;
    for (size_t i=0;i<n;++i) {
        value ^= bytes[i];
        for (unsigned bit=0;bit<8;++bit) value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0);
    }
    return value ^ 0xffffffffu;
}
uint32_t be32(const uint8_t* p) { return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3]; }

bool check_streaming_png(const std::filesystem::path& path) {
    qilin::gfx::Image image{600, 500, std::vector<uint8_t>(600 * 500 * 4)};
    for (size_t i = 0; i < image.rgba.size(); ++i) image.rgba[i] = uint8_t(i % 251);
    const std::string filename = path.string();
    bool written = false;
    limited = true;
    try { written = qilin::gfx::write_png(filename, image); }
    catch (const std::bad_alloc&) {}
    limited = false;
    if (!written) return false;

    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> png{std::istreambuf_iterator<char>(file), {}};
    std::vector<uint8_t> stream;
    unsigned blocks = 0;
    size_t at = 8;
    while (at + 12 <= png.size()) {
        const size_t length = be32(png.data() + at);
        if (length > png.size() - at - 12) return false;
        if (crc(png.data() + at + 4, length + 4) != be32(png.data() + at + 8 + length)) return false;
        if (std::memcmp(png.data() + at + 4, "IDAT", 4) == 0) {
            ++blocks;
            stream.insert(stream.end(), png.data() + at + 8, png.data() + at + 8 + length);
        }
        at += length + 12;
    }
    if (at != png.size() || blocks < 2 || stream.size() < 11 || stream[0] != 0x78 || stream[1] != 0x01) return false;

    const size_t stride = size_t(image.width) * 4 + 1;
    size_t raw = 0, pixel = 0;
    uint32_t a = 1, b = 0;
    at = 2;
    for (;;) {
        if (stream.size() - at < 9) return false;
        const unsigned flag = stream[at];
        const unsigned len = stream[at + 1] | (unsigned(stream[at + 2]) << 8);
        const unsigned inverse = stream[at + 3] | (unsigned(stream[at + 4]) << 8);
        at += 5;
        if (flag > 1 || (len ^ inverse) != 0xffff || len > stream.size() - at - 4) return false;
        for (unsigned i = 0; i < len; ++i, ++raw) {
            const auto byte = stream[at++];
            if (raw % stride == 0) {
                if (byte != 0) return false;
            } else if (pixel == image.rgba.size() || byte != image.rgba[pixel++]) {
                return false;
            }
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
        }
        if (flag == 1) break;
    }
    return raw == stride * image.height && pixel == image.rgba.size() && stream.size() - at == 4 &&
           be32(stream.data() + at) == ((b << 16) | a);
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc != 2) return 2;
    const auto root = fs::absolute(argv[1]).lexically_normal();
    if (root.parent_path() != fs::current_path() || !root.filename().string().starts_with("png-safety-")) return 2;
    fs::create_directories(root);
    struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root,ec); } } cleanup{root};
    qilin::gfx::Image oversized{0x80000000u,0x80000000u,{}};
    bool failed = false; limited = true;
    try { if (qilin::gfx::write_png((root/"invalid.png").string(),oversized)) failed=true; }
    catch (const std::bad_alloc&) { failed=true; }
    limited = false;
    if (failed) std::fprintf(stderr,"overflowing image dimensions were accepted or allocated\n");
    if (!check_streaming_png(root / "streamed.png")) {
        std::fprintf(stderr, "multi-block PNG failed the memory or format check\n");
        failed = true;
    }
#if defined(_WIN32)
    {
        const auto deep = root / std::wstring(180, L'a') / std::wstring(180, L'b');
        auto native_dir = deep;
        native_dir.make_preferred();
        const fs::path extended(L"\\\\?\\" + native_dir.native());
        const auto image = deep / fs::path("long.png");
        std::error_code setup;
        fs::create_directories(extended, setup);
        const qilin::gfx::Image sample{1, 1, {17, 34, 51, 127}};
        const bool wrote = !setup && qilin::gfx::write_png(image.string(), sample);
        const auto bytes = fs::file_size(extended / image.filename(), setup);
        if (!wrote || setup || bytes == 0) {
            std::fprintf(stderr, "long PNG destination was not written\n");
            failed = true;
        }
        fs::remove_all(extended.parent_path(), setup);
    }
#endif
    // (A mutex and a condition variable: std::barrier waits through the system's atomic wait, which needs macOS 11, and this is built for older.)
    std::mutex gate;
    std::condition_variable all_there;
    unsigned missing = 8;
    std::atomic<unsigned> errors{0};
    std::array<std::thread,8> threads;
    for (unsigned i=0;i<threads.size();++i) threads[i]=std::thread([&,i] {
        qilin::gfx::Image image{2,2,std::vector<uint8_t>(16,uint8_t(i+1))};
        {
            std::unique_lock lock(gate);
            if (--missing == 0) all_there.notify_all();
            else all_there.wait(lock, [&] { return missing == 0; });
        }
        const auto path = root/(std::to_string(i)+".png");
        if (!qilin::gfx::write_png(path.string(),image)) { ++errors; return; }
        std::ifstream file(path,std::ios::binary);
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};
        if (bytes.size()<8 || bytes[0]!=0x89) { ++errors; return; }
        size_t at=8; unsigned chunks=0;
        while (at+12<=bytes.size()) {
            const size_t length=be32(bytes.data()+at);
            if (length>bytes.size()-at-12) { ++errors; return; }
            if (crc(bytes.data()+at+4,length+4)!=be32(bytes.data()+at+8+length)) ++errors;
            at+=length+12; ++chunks;
        }
        if (at!=bytes.size() || chunks!=3) ++errors;
    });
    for (auto& thread:threads) thread.join();
    return failed || errors ? 1 : 0;
}
