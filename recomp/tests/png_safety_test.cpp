// Oversized executable files must be rejected before an unbounded read allocates their contents.
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <new>
#include <vector>
#include <barrier>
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
    std::barrier start(8);
    std::atomic<unsigned> errors{0};
    std::array<std::thread,8> threads;
    for (unsigned i=0;i<threads.size();++i) threads[i]=std::thread([&,i] {
        qilin::gfx::Image image{2,2,std::vector<uint8_t>(16,uint8_t(i+1))};
        start.arrive_and_wait();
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
