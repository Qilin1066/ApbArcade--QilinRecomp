// Renderer tests: clears and presents on whatever Vulkan device there is,
// checked by reading the frames back. Exits 77 (skipped) without Vulkan.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "device_lost.hpp"
#include "gfx.hpp"
#include "volk.h"

using namespace qilin;

namespace {
int failures = 0;
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

bool pixel_is(const gfx::Image& im, uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const uint8_t* p = &im.rgba[(size_t(y) * im.width + x) * 4];
    return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

// A renderer whose device goes when told to, for what follows a loss (renewable.cpp) without a card.
struct Card final : gfx::Renderer {
    static inline int alive = 0;
    static inline bool losing = false;
    explicit Card(const gfx::Config& c) : config_(c), label_(c.only_card.empty() && c.no_software ? "Another" : "First") { ++alive; }
    ~Card() override { --alive; }
    void use() {
        if (!losing) return;
        if (gfx::t_catches == gfx::Catches::none) ++failures;   // (it would end the run)
        else throw gfx::DeviceLost{"gone"};
    }
    const std::string& device_name() const override { return label_; }
    const std::string& device_label() const override { return label_; }
    const std::string& driver() const override { return none_; }
    const std::string& refused_devices() const override { return none_; }
    const std::string& not_chosen() const override { return none_; }
    const std::vector<std::string>& devices() const override { return devices_; }
    const gfx::Config& config() const override { return config_; }
    void clear(const gfx::Rect*, uint32_t, const float*) override { use(); }
    void write_back_buffer(const uint32_t*) override { use(); }
    bool present() override { return use(), ++frames_, true; }
    bool present_again() override { return use(), true; }
    void flush() override { use(); }
    void resize_window(uint32_t w, uint32_t h) override { use(), config_.window_width = w, config_.window_height = h; }
    void set_scaling(gfx::Scaling s, bool smooth) override { config_.scaling = s, config_.smooth = smooth; }
    void set_effect(gfx::Effect e, float s, float m) override { config_.effect = e, config_.scanlines = s, config_.mask = m; }
    void set_colours(const gfx::PlayerColours& c) override { config_.colours = c; }
    void set_vsync(bool v) override { config_.vsync = v; }
    void set_lock_to_display(bool l) override { config_.lock_to_display = l; }
    void set_present(bool l, bool v) override { config_.low_latency = l, config_.variable_refresh = v; }
    bool smooth_supported() const override { return true; }
    uint64_t frames_presented() const override { return frames_; }
    uint64_t frames_dropped() const override { return 0; }
    uint32_t back_index() const override { return 0; }
    uint32_t front_index() const override { return 1; }
    gfx::Image read_front_buffer() override { return use(), gfx::Image{1, 1, {9, 9, 9, 9}}; }
    gfx::Image read_back_buffer() override { return read_front_buffer(); }
    gfx::Image read_output() override { return {}; }
    bool overlay(gfx::Overlay&) const override { return true; }
    void set_overlay(std::function<void(void*)>) override {}
    uint32_t validation_errors() const override { return 0; }

    gfx::Config config_;
    std::string label_, none_;
    std::vector<std::string> devices_{"First", "Another"};
    uint64_t frames_ = 0;
};

void lost_without_a_card() {
    gfx::Config c;
    c.width = 4, c.height = 3;
    int refusals = 0;
    auto r = gfx::make_renewable(std::make_unique<Card>(c), [&](const gfx::Config& want, std::string* why) -> std::unique_ptr<gfx::Renderer> {
        CHECK(Card::alive == 0);   // (a window has one surface at a time)
        const int left = refusals;
        refusals = std::max(0, left - 1);
        if (left == 2) throw gfx::DeviceLost{"not yet"};
        if (left == 1) return *why = "no card", nullptr;
        return std::make_unique<Card>(want);
    });
    std::string why;
    gfx::Overlay o;
    CHECK(r->present() && r->present() && !r->lost() && r->overlay(o) && r->renew(false, &why));
    Card::losing = true;
    CHECK(!r->present() && r->lost() && r->lost_why() == "gone" && r->frames_presented() == 2 && !r->overlay(o));
    // Nothing reaches the lost one: what is read is black, and settings are kept for the next.
    r->write_back_buffer(nullptr), r->flush(), r->clear(nullptr, 0, nullptr);
    CHECK(!r->present_again());
    const gfx::Image black = r->read_front_buffer();
    CHECK(black.width == 4 && black.height == 3 && black.rgba == std::vector<uint8_t>(48));
    r->set_scaling(gfx::Scaling::fit, false), r->set_vsync(false), r->set_effect(gfx::Effect::crt, 2.0f, 0.5f), r->resize_window(70, 50);
    CHECK(Card::alive == 1);   // (until renew: the menu's things on its device go first)
    Card::losing = false;
    refusals = 2;
    CHECK(!r->renew(false, &why) && why == "not yet" && r->lost() && Card::alive == 0);
    CHECK(!r->renew(false, &why) && why == "no card" && r->device_label() == "First");
    CHECK(r->renew(false, &why) && !r->lost() && r->device_label() == "First" && r->config().only_card == "First");
    const gfx::Config& now = r->config();
    CHECK(now.scaling == gfx::Scaling::fit && !now.smooth && !now.vsync && now.effect == gfx::Effect::crt && now.scanlines == 1.0f && now.window_width == 70);
    CHECK(r->present() && r->frames_presented() == 3 && r->read_front_buffer().rgba.size() == 4);
    Card::losing = true;
    r->flush();
    Card::losing = false;
    CHECK(r->lost() && r->renew(true, &why) && r->device_label() == "Another" && r->frames_presented() == 3);
    r.reset();
    CHECK(Card::alive == 0);

    // The third loss in ten minutes ends the run.
    using std::chrono::minutes;
    const auto t = gfx::LossWatch::Time{} + std::chrono::hours(5);
    gfx::LossWatch watch;
    CHECK(watch.goes_on(t) && watch.goes_on(t + minutes(1)) && !watch.goes_on(t + minutes(2)));
    CHECK(watch.goes_on(t + minutes(11)) && watch.goes_on(t + minutes(30)));
}

// A real card's, its driver made to say that the device is lost: the calls are volk's pointers,
// loaded anew with the next device.
void lost_on_a_card(const gfx::Config& c) {
    std::string why;
    auto r = gfx::make_renewable(gfx::Renderer::create(c, &why));
    CHECK(r != nullptr);
    if (!r) return;
    std::vector<uint32_t> pixels(size_t(c.width) * c.height, 0xff102030u);
    r->write_back_buffer(pixels.data());
    CHECK(r->present());
    const std::string card = r->device_label();
    vkQueueSubmit2 = [](VkQueue, uint32_t, const VkSubmitInfo2*, VkFence) -> VkResult { return VK_ERROR_DEVICE_LOST; };
    r->write_back_buffer(pixels.data());
    CHECK(!r->present() && r->lost() && r->lost_why().find("DEVICE_LOST") != std::string::npos);
    CHECK(r->renew(false, &why) && !r->lost() && r->device_label() == card);
    if (r->lost()) return;
    r->write_back_buffer(pixels.data());
    CHECK(r->present() && r->frames_presented() == 2);
    CHECK(pixel_is(r->read_front_buffer(), 3, 3, 0x10, 0x20, 0x30, 255));
    CHECK(r->validation_errors() == 0);
}
}  // namespace

int main(int argc, char** argv) {
    // Other programs' overlays are told from the driver's and the developer's layers, with or without a device.
    CHECK(gfx::overlay_layer("VK_LAYER_RTSS") && gfx::overlay_layer("VK_LAYER_VALVE_steam_overlay_64") && gfx::overlay_layer("VK_LAYER_OBS_HOOK"));
    CHECK(!gfx::overlay_layer("VK_LAYER_KHRONOS_validation") && !gfx::overlay_layer("VK_LAYER_NV_optimus") && !gfx::overlay_layer(""));
    lost_without_a_card();
    if (failures) return 1;
    gfx::Config cfg;
    cfg.width = 64;
    cfg.height = 48;
    cfg.validation = true;  // if the layers are installed
    std::string error;
    auto r = gfx::Renderer::create(cfg, &error);
    if (!r) {
        std::printf("renderer tests skipped: %s\n", error.c_str());
        const char* required = std::getenv("QILIN_REQUIRE_VULKAN");
        return required && std::string(required) == "1" ? 1 : 77;
    }
    std::printf("device: %s\n", r->device_name().c_str());

    // Buffers start black.
    CHECK(pixel_is(r->read_back_buffer(), 0, 0, 0, 0, 0, 0));

    // A whole-buffer clear, then a rectangle (clipped at the edge) over it.
    const float blue[4] = {0, 0, 1, 1}, red[4] = {1, 0, 0, 1};
    r->clear(nullptr, 0, blue);
    const gfx::Rect rect{48, 40, 100, 100};
    r->clear(&rect, 1, red);
    gfx::Image back = r->read_back_buffer();
    CHECK(pixel_is(back, 0, 0, 0, 0, 255, 255));
    CHECK(pixel_is(back, 47, 39, 0, 0, 255, 255));
    CHECK(pixel_is(back, 48, 40, 255, 0, 0, 255));
    CHECK(pixel_is(back, 63, 47, 255, 0, 0, 255));

    // Present flips: the frame becomes the front buffer; the next back buffer is the other one.
    CHECK(r->back_index() == 0 && r->front_index() == 1);
    CHECK(r->present());
    CHECK(!r->present_again());  // no window can accept a repeated presentation
    CHECK(r->frames_presented() == 1 && r->back_index() == 1 && r->front_index() == 0);
    gfx::Image front = r->read_front_buffer();
    CHECK(pixel_is(front, 0, 0, 0, 0, 255, 255) && pixel_is(front, 50, 45, 255, 0, 0, 255));
    CHECK(pixel_is(r->read_back_buffer(), 0, 0, 0, 0, 0, 0));
    const float grey[4] = {0.5f, 0.5f, 0.5f, 1};
    r->clear(nullptr, 0, grey);
    r->present();
    front = r->read_front_buffer();
    CHECK(pixel_is(front, 10, 10, 128, 128, 128, 255) || pixel_is(front, 10, 10, 127, 127, 127, 255));

    // CPU pixels into the back buffer (B, G, R, A in memory), then a clear of part of it.
    std::vector<uint32_t> pixels(64 * 48);
    for (uint32_t i = 0; i < pixels.size(); ++i) pixels[i] = 0xff000000u | (i % 64) << 16 | (i / 64) << 8 | 0x33;
    r->write_back_buffer(pixels.data());
    const gfx::Rect corner{0, 0, 2, 2};
    r->clear(&corner, 1, red);
    back = r->read_back_buffer();
    CHECK(pixel_is(back, 10, 20, 10, 20, 0x33, 255) && pixel_is(back, 63, 47, 63, 47, 0x33, 255));
    CHECK(pixel_is(back, 1, 1, 255, 0, 0, 255) && pixel_is(back, 2, 2, 2, 2, 0x33, 255));
    r->present();
    CHECK(pixel_is(r->read_front_buffer(), 5, 6, 5, 6, 0x33, 255));

    if (argc > 1) CHECK(gfx::write_png(argv[1], front));
    CHECK(r->validation_errors() == 0);
    CHECK(r->read_output().rgba.empty());   // no window and no output size: nothing drawn

    // The window's picture without a window (Config::output_width): a 16 x 12
    // frame shown 4 times its size, centred in 80 x 56 with black borders,
    // plain and through each effect. Its left half is a staircase of dark
    // blue under light grey (an edge at 45 degrees, in steps of one pixel),
    // its right half flat mid grey.
    std::vector<uint32_t> art(16 * 12);
    for (uint32_t y = 0; y < 12; ++y)
        for (uint32_t x = 0; x < 16; ++x) art[y * 16 + x] = x >= 8 ? 0xff808080u : (x + y < 10 ? 0xffd0d0d0u : 0xff200040u);
    auto look = [&](gfx::Effect effect, bool fit = false, bool smooth = true, const gfx::PlayerColours& colours = {}) {
        gfx::Config c;
        c.width = 16;
        c.height = 12;
        c.validation = true;
        c.output_width = 80;
        c.output_height = 56;
        c.effect = effect;
        c.upright_tube = true;
        if (fit) c.scaling = gfx::Scaling::fit;   // 4.67 times: not whole, so sharp bilinear (smooth) or nearest
        c.smooth = smooth;
        c.colours = colours;
        std::string why;
        auto renderer = gfx::Renderer::create(c, &why);
        CHECK(renderer != nullptr);
        if (!renderer) return gfx::Image{};
        renderer->write_back_buffer(art.data());
        renderer->present();
        gfx::Image out = renderer->read_output();
        CHECK(renderer->validation_errors() == 0);
        return out;
    };
    auto at = [](const gfx::Image& im, uint32_t x, uint32_t y, int channel) { return int(im.rgba[(size_t(y) * im.width + x) * 4 + channel]); };
    const gfx::Image plain = look(gfx::Effect::none);
    CHECK(plain.width == 80 && plain.height == 56);
    if (plain.width == 80) {
        CHECK(pixel_is(plain, 0, 0, 0, 0, 0, 255) && pixel_is(plain, 79, 55, 0, 0, 0, 255));   // borders (x 8..71, y 4..51 is the frame)
        CHECK(pixel_is(plain, 8, 4, 0xd0, 0xd0, 0xd0, 255) && pixel_is(plain, 71, 51, 0x80, 0x80, 0x80, 255));
        CHECK(pixel_is(plain, 8 + 4 * 5 + 3, 4 + 4 * 4 + 3, 0xd0, 0xd0, 0xd0, 255));   // source (5,4): x+y 9, light; whole pixels, sharp
        CHECK(pixel_is(plain, 8 + 4 * 6, 4 + 4 * 4, 0x20, 0x00, 0x40, 255));          // source (6,4): dark
    }
    const gfx::Image smooth = look(gfx::Effect::pixel_art);
    if (smooth.width == 80) {
        // Flat areas are exact; the staircase's corners are cut along the 45-degree line.
        CHECK(pixel_is(smooth, 60, 30, 0x80, 0x80, 0x80, 255) && pixel_is(smooth, 9, 5, 0xd0, 0xd0, 0xd0, 255));
        CHECK(pixel_is(smooth, 8 + 4 * 6 + 1, 4 + 4 * 8 + 1, 0x20, 0x00, 0x40, 255)); // deep in the dark side: (6,8)
        // The light pixel (5,4)'s bottom-right corner now takes the dark colour, and the dark pixel (6,4)'s top-left the light.
        CHECK(at(smooth, 8 + 4 * 5 + 3, 4 + 4 * 4 + 3, 0) < 0x60);
        CHECK(at(smooth, 8 + 4 * 6, 4 + 4 * 4, 0) > 0x90);
    }
    const gfx::Image crt = look(gfx::Effect::crt);
    if (crt.width == 80) {
        CHECK(pixel_is(crt, 0, 0, 0, 0, 0, 255));
        // On the flat grey: lines (running down the frame) with darker gaps
        // between them, every 4 pixels across, and about the same brightness overall.
        int lo = 255, hi = 0, sum = 0;
        for (uint32_t x = 48; x < 72; ++x) {
            int column = 0;
            for (uint32_t y = 12; y < 48; ++y) column += at(crt, x, y, 0) + at(crt, x, y, 1) + at(crt, x, y, 2);
            column /= 36 * 3;
            lo = std::min(lo, column);
            hi = std::max(hi, column);
            sum += column;
        }
        CHECK(hi - lo > 20);
        CHECK(std::abs(sum / 24 - 0x80) < 40);
    }

    // Fit: 75 x 56 at x 2..76, 4.67 window pixels a source pixel. Row 1's
    // light/grey edge falls between source pixels 7 and 8, at x 39.33.
    const gfx::Image sharp = look(gfx::Effect::none, true);
    if (sharp.width == 80) {
        // Sharp bilinear: black borders; pixels flat and exact up to their
        // last window pixel; only the one column across the edge blends.
        CHECK(pixel_is(sharp, 0, 0, 0, 0, 0, 255) && pixel_is(sharp, 79, 55, 0, 0, 0, 255));
        CHECK(pixel_is(sharp, 38, 7, 0xd0, 0xd0, 0xd0, 255) && pixel_is(sharp, 40, 7, 0x80, 0x80, 0x80, 255));
        CHECK(at(sharp, 39, 7, 0) > 0x88 && at(sharp, 39, 7, 0) < 0xc8);
        CHECK(pixel_is(sharp, 60, 30, 0x80, 0x80, 0x80, 255));
    }
    const gfx::Image nearest = look(gfx::Effect::none, true, false);
    if (nearest.width == 80) {
        // Smooth off: nearest pixel, no blend anywhere.
        CHECK(pixel_is(nearest, 39, 7, 0xd0, 0xd0, 0xd0, 255) || pixel_is(nearest, 39, 7, 0x80, 0x80, 0x80, 255));
    }

    // The player's own colours. At their defaults nothing is done; brighter by a tenth, each pixel is, the borders
    // stay black, whatever draws the picture; without saturation nothing has a colour, and greys stay as they are.
    CHECK(!gfx::colours_of({}).own);
    const gfx::Image brighter = look(gfx::Effect::none, false, true, {.brightness = 0.1f});
    if (brighter.width == 80) {
        CHECK(pixel_is(brighter, 0, 0, 0, 0, 0, 255));
        for (int c = 0; c < 3; ++c) {
            CHECK(std::abs(at(brighter, 8, 4, c) - (0xd0 + 26)) <= 1 && std::abs(at(brighter, 71, 51, c) - (0x80 + 26)) <= 1);
            CHECK(std::abs(at(brighter, 8 + 4 * 6, 4 + 4 * 4, c) - (at(plain, 8 + 4 * 6, 4 + 4 * 4, c) + 26)) <= 1);
        }
    }
    for (const auto effect : {gfx::Effect::none, gfx::Effect::pixel_art, gfx::Effect::crt}) {
        const gfx::Image dull = look(effect, effect == gfx::Effect::none, true, {.saturation = 0});
        // (The CRT's stripes are its own colours: taken too.)
        for (uint32_t x = 0; x < dull.width; ++x) CHECK(std::abs(at(dull, x, 20, 0) - at(dull, x, 20, 1)) <= 1 && std::abs(at(dull, x, 20, 1) - at(dull, x, 20, 2)) <= 1);
    }
    for (const auto aid : {gfx::ColourAid::red, gfx::ColourAid::green, gfx::ColourAid::blue}) {
        const gfx::Image aided = look(gfx::Effect::none, false, true, {.colour_aid = aid});
        if (aided.width != 80) continue;
        CHECK(std::abs(at(aided, 60, 30, 0) - 0x80) <= 1 && std::abs(at(aided, 60, 30, 1) - 0x80) <= 1 && std::abs(at(aided, 60, 30, 2) - 0x80) <= 1);
    }

    lost_on_a_card(cfg);
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    else std::printf("all renderer tests passed\n");
    return failures != 0;
}
