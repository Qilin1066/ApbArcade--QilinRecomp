// A renderer that outlives its graphics device (gfx.hpp, make_renewable). A
// driver updated or reset under the game, or a card pulled out, ended it. The
// board's picture is made from its own memory every frame, so nothing on the
// card is worth keeping: another renderer, with the settings of the first,
// draws the next frame. After GBTGhoulies--QilinRecomp's.

#include "device_lost.hpp"
#include "gfx.hpp"

#include <algorithm>
#include <utility>

namespace qilin::gfx {
namespace {

class RenewableRenderer final : public Renderer {
public:
    RenewableRenderer(std::unique_ptr<Renderer> inner, RendererMaker make) : r_(std::move(inner)), make_(std::move(make)) { mirror(); }

    const std::string& device_name() const override { return name_; }
    const std::string& device_label() const override { return label_; }
    const std::string& driver() const override { return driver_; }
    const std::string& refused_devices() const override { return refused_; }
    const std::string& not_chosen() const override { return not_chosen_; }
    const std::vector<std::string>& devices() const override { return devices_; }
    const Config& config() const override { return lost_ ? config_ : r_->config(); }

    void clear(const Rect* rects, uint32_t count, const float rgba[4]) override {
        run([&] { r_->clear(rects, count, rgba); });
    }
    void write_back_buffer(const uint32_t* bgra) override {
        run([&] { r_->write_back_buffer(bgra); });
    }
    bool present() override {
        bool shown = false;
        run([&] { shown = r_->present(); });
        return shown;
    }
    bool present_again() override {
        bool shown = false;
        run([&] { shown = r_->present_again(); });
        return shown;
    }
    void flush() override {
        run([&] { r_->flush(); });
    }
    // While there is no device, a setting is the next renderer's.
    void resize_window(uint32_t width, uint32_t height) override {
        if (lost_) config_.window_width = width, config_.window_height = height;
        else run([&] { r_->resize_window(width, height); });
    }
    void set_scaling(Scaling scaling, bool smooth) override {
        if (lost_) config_.scaling = scaling, config_.smooth = smooth;
        else run([&] { r_->set_scaling(scaling, smooth); });
    }
    void set_effect(Effect effect, float scanlines, float mask) override {
        if (lost_) {
            config_.effect = effect;
            config_.scanlines = std::clamp(scanlines, 0.0f, 1.0f);
            config_.mask = std::clamp(mask, 0.0f, 1.0f);
        } else {
            run([&] { r_->set_effect(effect, scanlines, mask); });
        }
    }
    void set_colours(const PlayerColours& colours) override {
        if (lost_) config_.colours = colours;
        else run([&] { r_->set_colours(colours); });
    }
    void set_vsync(bool vsync) override {
        if (lost_) config_.vsync = vsync;
        else run([&] { r_->set_vsync(vsync); });
    }
    void set_lock_to_display(bool lock) override {
        if (lost_) config_.lock_to_display = lock;
        else run([&] { r_->set_lock_to_display(lock); });
    }
    void set_present(bool low_latency, bool variable_refresh) override {
        if (lost_) config_.low_latency = low_latency, config_.variable_refresh = variable_refresh;
        else run([&] { r_->set_present(low_latency, variable_refresh); });
    }
    bool smooth_supported() const override { return lost_ || r_->smooth_supported(); }
    uint64_t frames_presented() const override { return frames_ + (lost_ ? 0 : r_->frames_presented()); }
    uint64_t frames_dropped() const override { return dropped_ + (lost_ ? 0 : r_->frames_dropped()); }
    uint32_t validation_errors() const override { return errors_ + (lost_ ? 0 : r_->validation_errors()); }
    uint32_t back_index() const override { return lost_ ? 0 : r_->back_index(); }
    uint32_t front_index() const override { return lost_ ? 0 : r_->front_index(); }
    Image read_front_buffer() override {
        return sized([&] { return r_->read_front_buffer(); });
    }
    Image read_back_buffer() override {
        return sized([&] { return r_->read_back_buffer(); });
    }
    Image read_output() override {
        Image out;
        run([&] { out = r_->read_output(); });
        return out;
    }
    bool overlay(Overlay& out) const override { return !lost_ && r_->overlay(out); }
    void set_overlay(std::function<void(void*)> draw) override {
        if (!lost_) r_->set_overlay(std::move(draw));   // (a lost one's draws no more)
    }

    bool lost() const override { return lost_; }
    const std::string& lost_why() const override { return lost_why_; }
    bool renew(bool any_card, std::string* error) override {
        if (!lost_) return true;
        r_.reset();   // first: a window has one surface at a time
        Config want = config_;
        want.gpu = -1;   // (the cards' order may be another now: by name)
        want.only_card = any_card ? std::string() : label_;
        want.no_software = any_card;
        std::string why;
        const Catching with(Catches::any_failure);
        try {
            r_ = make_(want, &why);
        } catch (const DeviceLost& l) {
            why = l.text;
        }
        if (!r_) {
            if (error) *error = why;
            return false;
        }
        lost_ = false;
        mirror();
        return true;
    }

private:
    template <class F>
    void run(F&& f) {
        if (lost_) return;
        const Catching with(Catches::loss);
        try {
            f();
        } catch (const DeviceLost& l) {
            // The renderer is called no more, but kept until renew: the menu's own things on its device go first.
            config_ = r_->config();
            frames_ += r_->frames_presented(), dropped_ += r_->frames_dropped(), errors_ += r_->validation_errors();
            lost_why_ = l.text;
            lost_ = true;
        }
    }
    // A frame read back; from a lost device a black one of its size (callers count on that).
    template <class F>
    Image sized(F&& f) {
        Image out;
        run([&] { out = f(); });
        if (lost_) out = {config_.width, config_.height, std::vector<uint8_t>(size_t(config_.width) * config_.height * 4)};
        return out;
    }
    void mirror() {
        name_ = r_->device_name(), label_ = r_->device_label(), driver_ = r_->driver();
        refused_ = r_->refused_devices(), not_chosen_ = r_->not_chosen(), devices_ = r_->devices();
    }

    std::unique_ptr<Renderer> r_;
    RendererMaker make_;
    Config config_;   // a lost renderer's, for the next
    bool lost_ = false;
    std::string lost_why_, name_, label_, driver_, refused_, not_chosen_;
    std::vector<std::string> devices_;
    uint64_t frames_ = 0, dropped_ = 0;   // of the renderers before
    uint32_t errors_ = 0;
};

}  // namespace

std::unique_ptr<Renderer> make_renewable(std::unique_ptr<Renderer> inner, RendererMaker make) {
    if (!inner) return inner;
    return std::make_unique<RenewableRenderer>(std::move(inner), make ? std::move(make) : RendererMaker(&Renderer::create));
}

}  // namespace qilin::gfx
