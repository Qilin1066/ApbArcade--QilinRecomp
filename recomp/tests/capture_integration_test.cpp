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
    for (const char* value : {"crt:640junkx480","crt:640x480junk","none:0x480","none:640x0","none:16385x480","none:640x16385"})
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
    struct ExistingSink final : qilin::sys2::Machine::VideoSink {
        void draw_through(const qilin::sys2::Machine&, int) override {}
        void vblank(const qilin::sys2::Machine&) override {}
    } existing;
    machine.video_sink = &existing;
    {
        qilin::tools::FrameCapture invalid;
        invalid.hashes_path = qilin::utf8_path(root / "absent-parent" / "hashes.txt");
        if (invalid.attach(set, machine) || machine.video_sink != &existing) return 1;
    }
    {
        qilin::tools::FrameCapture previous;
        previous.mame_pixels = true;
        if (!previous.add("0:" + qilin::utf8_path(root / "frame-zero.png"))) return 1;
        if (previous.attach(set, machine) || machine.video_sink != &existing) return 1;
    }
    {
        qilin::tools::FrameCapture final;
        const auto image = root / "final.png";
        if (!final.add("0:"+qilin::utf8_path(image)) || !final.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (!final.finish(machine) || machine.video_sink != &existing || !fs::is_regular_file(image) || fs::file_size(image)<44) return 1;
    }
    {
        qilin::tools::FrameCapture bad;
        if (!bad.add("0:"+qilin::utf8_path(root/"absent-parent"/"failed.png")) || !bad.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (bad.finish(machine) || machine.video_sink != &existing) return 1;
    }
    {
        qilin::tools::FrameCapture missed;
        const auto absent = root / "later.png";
        if (!missed.add("7:" + qilin::utf8_path(absent)) || !missed.attach(set, machine)) return 1;
        auto* const attached = machine.video_sink;
        if (missed.attach(set, machine) || machine.video_sink != attached) return 1;
        machine.video_sink->vblank(machine);
        if (missed.finish(machine) || machine.video_sink != &existing || fs::exists(absent)) return 1;
    }
    {
        qilin::tools::FrameCapture reused;
        const auto shot = root / "again.png";
        if (!reused.add("0:" + qilin::utf8_path(shot))) return 1;
        for (int round = 0; round < 2; ++round) {
            if (!reused.attach(set, machine)) return 1;
            machine.video_sink->vblank(machine);
            if (!reused.finish(machine) || machine.video_sink != &existing || !fs::is_regular_file(shot)) return 1;
            fs::remove(shot);
        }
    }
    {
        qilin::tools::FrameCapture hashes;
        const auto file = root/"hashes.txt";
        hashes.hashes_path = qilin::utf8_path(file);
        if (!hashes.attach(set,machine)) return 1;
        machine.video_sink->vblank(machine);
        if (!hashes.finish(machine) || machine.video_sink != &existing || fs::file_size(file)==0) return 1;
    }
    machine.video_sink = nullptr;
    return 0;
}
