// The renderer: Vulkan 1.3, and only Vulkan (docs/roadmap-and-design-targets.md).
//
// Shared with GBTGhoulies--QilinRecomp, less depth and stencil: System 2 video
// is 2D (playfield, motion objects and alphanumerics over one palette).
// Frames are rendered into the renderer's own images, so a frame can be read
// back, saved or scaled whether or not there's a window; presenting to a
// window copies the finished frame to it. Nothing else in the runtime touches
// Vulkan.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "colours.hpp"

namespace qilin::gfx {

inline constexpr uint32_t kMaxImageDimension = 16384;

// How a frame fills the window: the largest whole multiple of its size that
// fits (pixel-exact; below 1x, the largest fit), the largest fit with its
// shape kept, or the whole window.
enum class Scaling : uint8_t { integer, fit, stretch };

// A shader the window's picture is drawn through, or none (a plain blit, the
// cheapest): pixel-art smoothing (edges between colours drawn as lines, not
// steps) or a CRT (scanlines and phosphor stripes).
enum class Effect : uint8_t { none, pixel_art, crt };

struct Config {
    uint32_t width = 512, height = 384;  // the frame buffers' size in pixels: System 2's visible area
    uint32_t back_buffers = 1;           // with the front buffer, one more image
    int gpu = -1;                        // index among the Vulkan devices; -1 picks the best one
    std::string gpu_name;                // or the device with this name (of two alike, the second is "<name> (2)"), if it's there (else the best one)
    bool validation = false;             // Vulkan validation layers, if installed (also QILIN_VK_VALIDATION=1)

    // A window to present to (optional). The windowing library gives the
    // instance extensions its surfaces need and makes the surface: called
    // with the VkInstance, it returns a VkSurfaceKHR, or 0 if it can't.
    std::vector<std::string> instance_extensions;
    std::function<uint64_t(void* instance)> create_surface;
    // Whether the window has got another surface to draw on since the last call (Android, back in front): the old
    // one isn't asked again. Asked before each picture shown.
    std::function<bool()> surface_replaced;
    uint32_t window_width = 0, window_height = 0;  // the window's size in pixels
    // vsync: no tearing. Then either the newest finished frame is shown at
    // each refresh (mailbox, where offered, else FIFO): the caller paces
    // itself and no queue builds up; or, locked to the display, every frame
    // is shown in turn with the shortest queue (FIFO, 2 images), so presenting
    // waits for the display and paces the caller. Without vsync: mailbox or
    // immediate where offered. (On Windows, mailbox's place is taken by a
    // FIFO swapchain of 2 images that never waits: the same picture, and
    // window capture sees it; see create_swapchain.)
    bool vsync = true;
    bool lock_to_display = false;
    Scaling scaling = Scaling::integer;
    bool smooth = true;                            // sharp bilinear when the scale isn't whole; else nearest pixel
    Effect effect = Effect::none;
    float scanlines = 0.75f;                       // CRT: how dark the gaps between scanlines are, 0..1
    float mask = 0.3f;                             // CRT: the phosphor stripes' strength, 0..1
    PlayerColours colours;                         // over any effect, and over none
    bool upright_tube = false;                     // CRT: the frame was shown on a monitor turned upright (scanlines run down it)
    // With vsync and locked to the display: the fewest images, at most one
    // frame waiting (off: one more). Variable refresh: with vsync and not
    // locked, every frame presented in turn (FIFO) rather than the newest at
    // each refresh, so a G-Sync/FreeSync display follows the game's 60.1 Hz.
    bool low_latency = true;
    bool variable_refresh = false;
    // With no window: present also draws the picture a window this size
    // would show (scaling, effect), for read_output. 0: not drawn.
    uint32_t output_width = 0, output_height = 0;
    // A renderer made in a lost one's place (Renderer::renew): only on the card of this label
    // (Renderer::device_label; empty: any), and none that draws on the processor.
    std::string only_card;
    bool no_software = false;
};

// What a UI drawn over the window (the settings menu) needs to draw with
// Vulkan, as plain handles so this header stays free of Vulkan's.
struct Overlay {
    void* instance = nullptr;         // VkInstance
    void* physical_device = nullptr;  // VkPhysicalDevice
    void* device = nullptr;           // VkDevice
    uint32_t queue_family = 0;
    void* queue = nullptr;            // VkQueue
    uint32_t format = 0;              // the window images' VkFormat
    uint32_t min_images = 2, images = 2;
};

struct Rect {
    int32_t x = 0, y = 0;
    uint32_t w = 0, h = 0;
};

struct Image {  // 8-bit RGBA, rows top to bottom
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// A Vulkan failure the renderer can't go on from (the device lost, a driver
// reset or a GPU removed, unless make_renewable's renderer catches it; one that hasn't finished a frame in half a minute; or the
// window's surface lost, and Config::create_surface asked for a new one in vain,
// for half a minute) ends the program. The
// handler, if set, runs first, on the thread that was presenting: to save what
// must be kept and tell the player why.
void set_fatal_handler(std::function<void(const std::string& message)> handler);
// Ends the program that way, for one that gives up on a lost device.
[[noreturn]] void stop_run(const std::string& message);

// The renderer's lines for the log (the devices, layers, a lost surface): to this, if set, else to stderr.
void set_log_handler(std::function<void(const std::string& line)> handler);

// Other programs' Vulkan overlays and recorders (Steam's, OBS's, RivaTuner's), which load into every
// Vulkan program: whether a layer's name is one's, and keeping them out of this program (before
// Renderer::create, while no other thread runs: it sets environment variables the Vulkan loader reads).
bool overlay_layer(const std::string& name);
void leave_out_overlays();
// The graphics driver loaded on a thread of its own from here on, while the window is made (driver_ahead.hpp): after
// the decision about other programs' layers. The renderer waits for it.
void load_driver_ahead();

class Renderer {
public:
    // Creates the renderer on a Vulkan 1.3 device, or returns null with the
    // reason in *error: no Vulkan library, no device, or a missing feature.
    static std::unique_ptr<Renderer> create(const Config& config, std::string* error);
    virtual ~Renderer() = default;

    virtual const std::string& device_name() const = 0;  // "NVIDIA GeForce …", "llvmpipe (LLVM …)"
    virtual const Config& config() const = 0;

    // Clears the back buffer: all of it (count 0) or the given rectangles.
    // rgba is 0..1 per channel.
    virtual void clear(const Rect* rects, uint32_t count, const float rgba[4]) = 0;

    // Replaces the whole back buffer with pixels from the CPU: width x height
    // words, rows top to bottom, each B, G, R, A in memory order.
    virtual void write_back_buffer(const uint32_t* bgra) = 0;

    // Ends the frame: the back buffer becomes the front buffer (a flip), and
    // the oldest buffer becomes the new back buffer. With a window, the frame
    // is also shown there, scaled to fit with its aspect ratio kept (by a
    // whole number where it fits), centred on black.
    // Returns true for a headless flip or when the window accepted the frame.
    virtual bool present() = 0;
    // The window's size in pixels changed, or its display did (the swapchain is rebuilt at the next present).
    virtual void resize_window(uint32_t width, uint32_t height) = 0;
    // How frames fill the window, from the next present.
    virtual void set_scaling(Scaling scaling, bool smooth) = 0;
    // The shader the picture is drawn through, from the next present (scanlines and mask: the CRT's, 0..1).
    virtual void set_effect(Effect effect, float scanlines, float mask) = 0;
    // The player's own colours, from the next present.
    virtual void set_colours(const PlayerColours& colours) = 0;
    // Waits for the display's refresh or not, and locked to it or not (Config::vsync; the swapchain is rebuilt at the next present).
    virtual void set_vsync(bool vsync) = 0;
    virtual void set_lock_to_display(bool lock) = 0;
    // Config::low_latency and Config::variable_refresh (the swapchain is rebuilt at the next present).
    virtual void set_present(bool low_latency, bool variable_refresh) = 0;
    // Returns whether the window accepted another display of the last frame.
    virtual bool present_again() = 0;
    // Whether the device can scale smoothly (sharp bilinear, in a shader: always).
    virtual bool smooth_supported() const = 0;
    // The device's name as devices() lists it ("<name> (2)" for the second of two alike), its
    // driver's name and version, and the devices that can't be used, each with why ("" if none).
    virtual const std::string& device_label() const = 0;
    virtual const std::string& driver() const = 0;
    virtual const std::string& refused_devices() const = 0;
    // Why the device asked for by name (Config::gpu_name) isn't the one in use; "" if it is, or none was asked for.
    virtual const std::string& not_chosen() const = 0;
    // The names of the Vulkan devices that can run the renderer, best first.
    virtual const std::vector<std::string>& devices() const = 0;
    virtual uint64_t frames_presented() const = 0;
    // Frames the window didn't take because no image was free (Windows'
    // stand-in for mailbox, which drops rather than waits; see
    // create_swapchain): about one in 550 at 60.1 Hz on a 60 Hz display.
    virtual uint64_t frames_dropped() const { return 0; }
    // The frame buffers are numbered 0 … back_buffers; these say which is which now.
    virtual uint32_t back_index() const = 0;
    virtual uint32_t front_index() const = 0;
    // Submits what's recorded and waits for the GPU to finish it.
    virtual void flush() = 0;

    // Reads a frame buffer back: the front buffer (the last frame presented)
    // or the back buffer as drawn so far.
    virtual Image read_front_buffer() = 0;
    virtual Image read_back_buffer() = 0;
    // With no window and Config::output_width/height: the picture the last
    // present drew, as a window would show it. Empty otherwise.
    virtual Image read_output() = 0;

    // A UI over the window: the handles it draws with (false without a
    // window), and the drawing, called with the VkCommandBuffer (as void*)
    // inside a dynamic-rendering pass on the window's image after the frame
    // is shown there, every present. An empty function stops it.
    virtual bool overlay(Overlay& out) const = 0;
    virtual void set_overlay(std::function<void(void* command_buffer)> draw) = 0;

    // Validation messages of error severity so far (0 without the layers).
    virtual uint32_t validation_errors() const = 0;

    // The graphics device was lost: from then on nothing is drawn, and what is read back is
    // black, until renew has made another renderer. Only make_renewable's; any other ends the run.
    [[nodiscard]] virtual bool lost() const { return false; }
    // What the run would have ended with.
    [[nodiscard]] virtual const std::string& lost_why() const {
        static const std::string none;
        return none;
    }
    // One try at it, on the card there was or on `any_card`: false, with the reason, where it
    // isn't there (yet). The settings and the counts stay; the pictures don't, and the overlay
    // has to be set again (whatever it had on the old device let go before).
    virtual bool renew(bool any_card, std::string* error) {
        (void)any_card, (void)error;
        return false;
    }
};

// `inner`, going on after its device is lost (renewable.cpp). `make` makes the next one; none given: Renderer::create.
using RendererMaker = std::function<std::unique_ptr<Renderer>(const Config& config, std::string* error)>;
std::unique_ptr<Renderer> make_renewable(std::unique_ptr<Renderer> inner, RendererMaker make = {});

// Writes an image as a PNG (uncompressed). False if the file can't be written.
bool write_png(const std::string& path, const Image& image);

}  // namespace qilin::gfx
