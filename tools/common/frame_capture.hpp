#pragma once
// --frame-out FRAME:FILE for the run tools: draws every frame with the CPU
// reference renderer, as MAME's screen would, and saves frame FRAME (counted
// from 0 at power-on, completed at the start of its vblank) as a PNG.
// --frame-hashes FILE writes a hash of every frame's colours, one line a
// frame, so a native run and a reference run can be compared frame by frame.
// --look EFFECT:WxH saves those frames as a W x H window would show them
// instead, through the Vulkan renderer: none, pixel_art or crt (scaled by
// whole multiples where they fit, else to fit; the monitor upright, as APB's).

#include "gfx.hpp"
#include "capture_options.hpp"
#include "tool_files.hpp"
#include "system2_video.hpp"

#include <charconv>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace qilin::tools {

class FrameCapture {
public:
    // Parses "FRAME:FILE"; false if malformed.
    bool add(std::string_view value) {
        const auto parsed = parse_frame_output(value);
        if (!parsed) return false;
        wanted_.push_back({parsed->frame, parsed->path});
        return true;
    }
    [[nodiscard]] bool empty() const noexcept { return wanted_.empty(); }
    // The --frame-out files, for checking them against a run's other files.
    [[nodiscard]] std::vector<std::string_view> frame_paths() const {
        std::vector<std::string_view> paths;
        for (const auto& w : wanted_) paths.emplace_back(w.path);
        return paths;
    }
    // Parses "EFFECT:WxH" for --look and starts the renderer; false (with a message) if it can't.
    bool look(std::string_view value) {
        const auto parsed = parse_capture_look(value);
        if (!parsed) {
            std::print(stderr, "{}\n", parsed.error());
            return false;
        }
        std::string error;
        look_ = gfx::Renderer::create(*parsed, &error);
        if (!look_) std::print(stderr, "--look: {}\n", error);
        return look_ != nullptr;
    }
    // Hashes every frame to this file (opened by attach).
    std::string hashes_path;
    // Draws every frame, as the game does (--draw: to measure what video costs).
    bool draw_all = false;
    profile::Profiler* profiler = nullptr;
    // --mame-pixels 1: save frame N as MAME's Lua screen:pixels() shows it
    // from its frame_done callback for frame N, which runs after the screen
    // has swapped buffers: frame N-1's picture, in the palette as it stands
    // at frame N's vblank (for comparing with standalone MAME).
    bool mame_pixels = false;
    bool attach(const rom::RomSet& set, sys2::Machine& machine) {
        if (machine_) return false;
        if (wanted_.empty() && !draw_all && hashes_path.empty()) return true;
        if (mame_pixels && (!hashes_path.empty() || look_)) {
            std::print(stderr, "--mame-pixels saves plain frames only (no --frame-hashes or --look)\n");
            return false;
        }
        if (mame_pixels && std::ranges::any_of(wanted_, [](const auto& w) { return w.frame == 0; })) {
            std::print(stderr, "--mame-pixels needs a frame after frame 0\n");
            return false;
        }
        if (!hashes_path.empty()) {
            hashes_.reset(open_tool_file(hashes_path, "w"));
            if (!hashes_) {
                std::print(stderr, "could not write {}\n", hashes_path);
                return false;
            }
        }
        auto graphics = std::make_unique<sys2::Graphics>(set);
        video_ = std::make_unique<sys2::Video>(*graphics);
        graphics_ = std::move(graphics);
        video_->profiler = profiler;
        std::vector<std::uint64_t> frames;
        for (const auto& w : wanted_) frames.push_back(mame_pixels ? w.frame - 1 : w.frame);
        if (!draw_all && hashes_path.empty()) video_->draw_only(std::move(frames));
        seen_ = 0;
        capture_ok_ = true;
        mame_sink_.previous.clear();
        mame_sink_.previous_frame = ~0ull;
        for (auto& wanted : wanted_) wanted.attempted = false;
        previous_sink_ = machine.video_sink;
        machine_ = &machine;
        machine.video_sink = video_.get();
        if (mame_pixels) {
            mame_sink_.capture = this;
            machine.video_sink = &mame_sink_;
        }
        if (hashes_) {
            hasher_.capture = this;
            machine.video_sink = &hasher_;
        }
        return true;
    }
    // Call when frames may have completed. False if a file couldn't be written.
    bool poll(const sys2::Machine& machine) {
        if (!machine_) return true;
        if (machine_ != &machine) return false;
        if (mame_pixels || video_->frames() == seen_) return capture_ok_;
        seen_ = video_->frames();
        const std::uint64_t frame = seen_ - 1;
        for (auto& w : wanted_) {
            if (w.frame != frame) continue;
            w.attempted = true;
            gfx::Image image{sys2::Frame::height, sys2::Frame::width, sys2::to_rgba(video_->frame(), machine.palette())};
            if (look_) {
                std::vector<std::uint32_t> bgra(std::size_t{sys2::Frame::width} * sys2::Frame::height);
                sys2::to_bgra(video_->frame(), machine.palette(), bgra.data());
                look_->write_back_buffer(bgra.data());
                look_->present();
                image = look_->read_output();
            }
            if (gfx::write_png(w.path, image)) {
                std::print("Frame {} saved to {}.\n", frame, w.path);
            } else {
                std::print(stderr, "could not write {}\n", w.path);
                capture_ok_ = false;
            }
        }
        return capture_ok_;
    }

    // The last completed frame may not have reached the next poll. Flush it and all buffered hashes.
    bool finish(sys2::Machine& machine) {
        if (!machine_) return true;
        if (machine_ != &machine) return false;
        bool captured = poll(machine);
        for (const auto& wanted : wanted_) {
            if (wanted.attempted) continue;
            std::print(stderr, "frame {} was not captured for {}\n", wanted.frame, wanted.path);
            captured = false;
        }
        if (machine.video_sink &&
            (machine.video_sink == video_.get() || machine.video_sink == &mame_sink_ || machine.video_sink == &hasher_))
            machine.video_sink = previous_sink_;
        machine_ = nullptr;
        previous_sink_ = nullptr;
        const bool written = !hashes_ || finish_tool_file(hashes_.release(), hashes_path);
        return captured && written;
    }

    [[nodiscard]] const sys2::Video* video() const noexcept { return video_.get(); }

private:
    // Passes the board's calls on to the renderer and hashes each frame it completes.
    struct Hasher final : sys2::Machine::VideoSink {
        FrameCapture* capture = nullptr;
        void draw_through(const sys2::Machine& machine, int scanline) override {
            capture->video_->draw_through(machine, scanline);
        }
        void vblank(const sys2::Machine& machine) override {
            capture->video_->vblank(machine);
            // FNV-1a over each pixel's colour, as shown.
            std::uint64_t h = 0xcbf29ce484222325ull;
            const auto& palette = machine.palette();
            for (const auto pen : capture->video_->frame().pens) {
                const auto c = palette.color(static_cast<std::uint8_t>(pen));
                for (const std::uint8_t byte : {c.red, c.green, c.blue}) h = (h ^ byte) * 0x100000001b3ull;
            }
            if (std::fprintf(capture->hashes_.get(), "%" PRIu64 " %016" PRIx64 "\n",
                             std::uint64_t(capture->video_->frames() - 1), h) < 0)
                capture->capture_ok_ = false;
        }
    };
    // --mame-pixels: keeps the pens of each frame before a wanted one, and
    // writes them at the wanted frame's vblank in the palette then.
    struct MamePixels final : sys2::Machine::VideoSink {
        FrameCapture* capture = nullptr;
        std::vector<std::uint16_t> previous;
        std::uint64_t previous_frame = ~0ull;
        void draw_through(const sys2::Machine& machine, int scanline) override {
            capture->video_->draw_through(machine, scanline);
        }
        void vblank(const sys2::Machine& machine) override {
            auto& video = *capture->video_;
            video.vblank(machine);
            const std::uint64_t completed = video.frames() - 1;
            for (auto& w : capture->wanted_) {
                if (w.frame != completed || previous_frame + 1 != completed) continue;
                w.attempted = true;
                const auto shown = std::make_unique<sys2::Frame>();
                std::copy(previous.begin(), previous.end(), shown->pens.begin());
                const gfx::Image image{sys2::Frame::height, sys2::Frame::width, sys2::to_rgba(*shown, machine.palette())};
                if (gfx::write_png(w.path, image)) {
                    std::print("Frame {} (MAME's pixels: frame {}'s picture) saved to {}.\n", completed, previous_frame, w.path);
                } else {
                    std::print(stderr, "could not write {}\n", w.path);
                    capture->capture_ok_ = false;
                }
            }
            for (const auto& w : capture->wanted_) {
                if (w.frame == completed + 1) {
                    const auto& pens = video.frame().pens;
                    previous.assign(pens.begin(), pens.end());
                    previous_frame = completed;
                }
            }
        }
    };
    MamePixels mame_sink_;
    bool capture_ok_ = true;
    struct CloseFile {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };
    std::unique_ptr<std::FILE, CloseFile> hashes_;
    Hasher hasher_;
    struct Wanted {
        std::uint64_t frame;
        std::string path;
        bool attempted = false;
    };
    std::vector<Wanted> wanted_;
    std::unique_ptr<sys2::Graphics> graphics_;
    std::unique_ptr<sys2::Video> video_;
    std::unique_ptr<gfx::Renderer> look_;
    sys2::Machine* machine_ = nullptr;
    sys2::Machine::VideoSink* previous_sink_ = nullptr;
    std::uint64_t seen_ = 0;
};

} // namespace qilin::tools
