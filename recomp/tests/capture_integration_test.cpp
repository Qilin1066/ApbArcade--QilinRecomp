#include "frame_capture.hpp"
#include <cstdio>
namespace { unsigned created = 0; qilin::gfx::Config requested; }
namespace qilin::gfx {
std::unique_ptr<Renderer> Renderer::create(const Config& config, std::string*) {
    ++created; requested = config; return {};
}
}
int main() {
    qilin::tools::FrameCapture capture;
    for (const char* value : {"crt:640junkx480","crt:640x480junk","none:0x480","none:640x0"})
        if (capture.look(value) || created) return 1;
    if (capture.add("1junk:frame.png") || capture.add("1:") || !capture.empty()) return 1;
    if (!capture.add("1:frame.png") || capture.empty()) return 1;
    if (capture.look("crt:1080x1920") || created != 1 || requested.output_width != 1080 || requested.output_height != 1920) return 1;
    namespace fs = std::filesystem;
    const auto root = fs::current_path() / "capture-integration-fixture";
    fs::create_directories(root);
    struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root,ec); } } cleanup{root};
    std::array<std::vector<uint8_t>,qilin::rom::region_count> data;
    for (size_t i=0;i<data.size();++i) data[i].resize(qilin::rom::region_info(static_cast<qilin::rom::Region>(i)).size);
    const auto set = qilin::rom::RomSet::from_regions(std::move(data),{});
    qilin::sys2::Machine machine(set.region(qilin::rom::Region::main_cpu),set.region(qilin::rom::Region::sound_cpu));
    {
        qilin::tools::FrameCapture final;
        const auto image = root / "final.png";
        if (!final.add("0:"+qilin::utf8_path(image)) || !final.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (!final.finish(machine) || !fs::is_regular_file(image) || fs::file_size(image)<44) return 1;
    }
    {
        qilin::tools::FrameCapture bad;
        if (!bad.add("0:"+qilin::utf8_path(root/"absent-parent"/"failed.png")) || !bad.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (bad.finish(machine)) return 1;
    }
    {
        qilin::tools::FrameCapture hashes;
        const auto file = root/"hashes.txt";
        hashes.hashes_path = qilin::utf8_path(file);
        if (!hashes.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (!hashes.finish(machine) || fs::file_size(file)==0) return 1;
    }
    machine.video_sink = nullptr;
    return 0;
}
