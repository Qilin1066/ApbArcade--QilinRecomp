// The Vulkan 1.3 renderer (gfx.hpp). The Vulkan library is loaded at run time
// through volk, so there's nothing to link against and a machine without
// Vulkan gets a message.
//
// Shared with GBTGhoulies--QilinRecomp, less depth and stencil.
//
// One command buffer records a frame. A render pass (dynamic rendering) on
// the back buffer is begun when the first thing needs it and ended before
// anything else uses the image. A clear of the whole buffer that arrives
// before the pass begins becomes the pass's load operation, which is what
// tile-based GPUs (Raspberry Pi, Apple) want; a clear inside a pass, or of a
// rectangle, is a vkCmdClearAttachments.
//
// A window, when there is one, gets each presented frame by a blit from the
// frame buffer into the acquired swapchain image: no shaders, and the blit
// converts to whatever format the window has. The blit scales by a whole
// number, to fit, or to fill (Config::scaling). With an effect
// (Config::effect), or smooth at a scale that isn't whole (sharp bilinear),
// the picture is drawn instead by a fragment shader sampling the frame, in a
// dynamic-rendering pass on the window's image (shaders/, compiled to SPIR-V
// kept beside them).

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <span>
#include <thread>
#include <utility>

#include "card_choice.hpp"
#include "device_fault.hpp"
#include "device_lost.hpp"
#include "gfx.hpp"
#include "show_watch.hpp"
#include "surface_tries.hpp"
#include "volk.h"
#include "driver_ahead.hpp"

// Vulkan structures are zero-initialised by naming only their sType
// (VkFoo f{VK_STRUCTURE_TYPE_FOO}), which -Wextra would flag in GCC and Clang.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

namespace qilin::gfx {
#if defined(QILIN_IOS)
// iPadOS and iOS: MoltenVK's own vkGetInstanceProcAddr (moltenvk.cpp).
PFN_vkGetInstanceProcAddr moltenvk_loader();
#endif
namespace {

// The effects' shaders (shaders/*.glsl, compiled by shaders/compile.sh).
const uint32_t present_vert[] = {
#include "shaders/present.vert.spv.inc"
};
const uint32_t pixel_art_frag[] = {
#include "shaders/pixel_art.frag.spv.inc"
};
const uint32_t crt_frag[] = {
#include "shaders/crt.frag.spv.inc"
};
const uint32_t sharp_bilinear_frag[] = {
#include "shaders/sharp_bilinear.frag.spv.inc"
};
const uint32_t plain_frag[] = {
#include "shaders/plain.frag.spv.inc"
};

// The push constants of shaders/common.glsl.
struct PresentPush {
    float source_w, source_h, output_w, output_h;
    float scanlines, mask;
    uint32_t flags;
    float unused;
    float colours[3][4];
    float gamma;
};
static_assert(sizeof(PresentPush) == 84);

std::function<void(const std::string&)>& fatal_handler() {
    static std::function<void(const std::string&)> handler;
    return handler;
}

std::function<void(const std::string&)>& log_handler() {
    static std::function<void(const std::string&)> handler;
    return handler;
}
// A line for the log: the program's (set_log_handler), else stderr.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
void say(const char* format, ...) {
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    const int n = std::vsnprintf(nullptr, 0, format, args);
    va_end(args);
    std::string text(size_t(std::max(n, 0)), '\0');
    std::vsnprintf(text.data(), text.size() + 1, format, again);
    va_end(again);
    if (log_handler()) log_handler()(text);
    else std::fprintf(stderr, "%s\n", text.c_str());
}

// Other programs' implicit layers: overlays, recorders and shader caches that load into every
// Vulkan program (by their names' starts, any case), and the switches their makers give to keep
// them out of one (older loaders don't know VK_LOADER_LAYERS_DISABLE).
constexpr const char* kOverlayLayers[] = {
    "VK_LAYER_VALVE_steam_overlay", "VK_LAYER_VALVE_steam_fossilize", "VK_LAYER_OBS_HOOK",        "VK_LAYER_RTSS",
    "VK_LAYER_OW_OVERLAY",          "VK_LAYER_OW_OBS_HOOK",           "VK_LAYER_bandicam_helper", "VK_LAYER_reshade",
    "VK_LAYER_EOS_Overlay",         "VK_LAYER_MANGOHUD_overlay",
};
constexpr const char* kOverlaySwitches[] = {
    "DISABLE_VK_LAYER_VALVE_steam_overlay_1", "DISABLE_VK_LAYER_VALVE_steam_fossilize_1", "DISABLE_VULKAN_OBS_CAPTURE",
    "DISABLE_RTSS_LAYER", "DISABLE_MANGOHUD",
};
void set_environment(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);   // (the C library's copy and the process's, which the loader reads)
#else
    setenv(name, value, 1);
#endif
}

// A result by its name, for the log (Mario Kart: Double Dash!!'s list).
const char* result_name(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
    case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    case VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT: return "VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT";
    default: return "an unknown result";
    }
}

// Ends the program: the handler first (what must be kept, and the player told why).
[[noreturn]] void stop_with(const std::string& message) {
    if (t_catches == Catches::any_failure) throw DeviceLost{message};
    static bool ending = false;   // the handler's own Vulkan failure doesn't run it again
    if (!ending && fatal_handler()) {
        ending = true;
        fatal_handler()(message);
    }
    std::exit(3);
}
// The renderer's device and a fence on it that is never submitted, only asked for its status: most
// calls have no way to say that the device is lost (vkAllocateMemory, vkCreate... fail on one with
// another word), so it is asked. The device last made: a program draws with one at a time.
VkDevice g_device = VK_NULL_HANDLE;
VkFence g_ask_fence = VK_NULL_HANDLE;
bool on_lost_device() { return g_device && g_ask_fence && vkGetFenceStatus(g_device, g_ask_fence) == VK_ERROR_DEVICE_LOST; }

[[noreturn]] void fatal(const char* what, VkResult r) {
    const bool lost = r == VK_ERROR_DEVICE_LOST || on_lost_device();
    if (lost)
        if (const std::string why = device_fault::report(); !why.empty()) say("qilin: Vulkan: the device was lost (%s): %s", what, why.c_str());
    if (t_catches == Catches::any_failure || (lost && t_catches == Catches::loss))
        throw DeviceLost{std::string(lost ? "The graphics driver stopped responding (the device was lost)." : "A graphics call failed.") + " (" + what +
                         ": " + result_name(r) + ", VkResult " + std::to_string(int(r)) + ")"};
    std::fflush(stdout);
    std::fprintf(stderr, "qilin: Vulkan: %s failed with %s (VkResult %d)\n", what, result_name(r), int(r));
    {
        const char* why = lost ? "The graphics driver stopped responding (the device was lost)."
                          : r == VK_ERROR_SURFACE_LOST_KHR ? "The window's graphics surface was lost."
                          : r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY ? "The graphics driver ran out of memory."
                                                                                                    : "A graphics call failed.";
        stop_with(std::string(why) + " (" + what + ": " + result_name(r) + ", VkResult " + std::to_string(int(r)) + ")");
    }
}
void check(VkResult r, const char* what) {
    if (r != VK_SUCCESS) fatal(what, r);
}

// Waits for the GPU in one-second waits, counted (not the clock: a PC asleep part way through isn't
// the GPU's time). A driver that never answers held the game for good, with no word of why.
void wait_fence(VkDevice device, VkFence fence) {
    constexpr unsigned kSaid = 5, kGiveUp = 30;
    for (unsigned waited = 0;; ++waited) {
        const VkResult r = vkWaitForFences(device, 1, &fence, VK_TRUE, 1'000'000'000);
        if (r == VK_SUCCESS) {
            if (waited >= kSaid) say("qilin: Vulkan: the GPU finished the frame after %u s", waited);
            return;
        }
        if (r != VK_TIMEOUT) check(r, "vkWaitForFences");
        if (waited + 1 == kSaid) say("qilin: Vulkan: the GPU hasn't finished a frame in %u s (still waiting)", kSaid);
        if (waited + 1 == kGiveUp) {
            std::fprintf(stderr, "qilin: Vulkan: the GPU hasn't finished a frame in %u s\n", kGiveUp);
            stop_with("The graphics card hasn't finished a picture in " + std::to_string(kGiveUp) +
                      " seconds: its driver has hung, or another program's overlay or recorder (Steam's, OBS's, RivaTuner's: "
                      "the log lists them) holds it. If it happens again, close those programs, or start the game with "
                      "QILIN_VULKAN_LAYERS=off.");
        }
    }
}

// Whether memory was refused by a device that is still there.
bool ran_out(VkResult r);
// Memory asked for again for a second when there is none: another program starting takes it for a moment.
template <class Allocate>
VkResult when_memory_is_short(const Allocate& allocate) {
    VkResult r = allocate();
    for (int k = 0; k < 20 && ran_out(r); ++k) {
        if (k == 0) say("qilin: Vulkan: the graphics card has no memory left just now: asked again for a second");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        r = allocate();
    }
    return r;
}
bool ran_out(VkResult r) { return (r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY) && !on_lost_device(); }

// QILIN_LOSE_DEVICE=FRAME[,FRAME...]: a lost device pretended as these frames are presented, counted
// over the whole run (for trying what follows one: a real loss can't be made to order).
bool pretend_loss() {
    static const std::vector<uint64_t> at = [] {
        std::vector<uint64_t> frames;
        const char* e = std::getenv("QILIN_LOSE_DEVICE");
        while (e && *e) {
            char* end = nullptr;
            const uint64_t n = std::strtoull(e, &end, 10);
            if (end == e) break;
            frames.push_back(n);
            e = *end == ',' ? end + 1 : end;
        }
        return frames;
    }();
    static uint64_t presented = 0;
    return !at.empty() && std::ranges::find(at, ++presented) != at.end();
}

struct Target {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageAspectFlags aspect = 0;
};

// The pipeline stages and accesses that go with an image layout, for barriers.
void layout_use(VkImageLayout layout, VkPipelineStageFlags2& stage, VkAccessFlags2& access) {
    switch (layout) {
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            access = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            access = VK_ACCESS_2_TRANSFER_READ_BIT;
            break;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:  // sampled by a presentation shader
            stage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            break;
        case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:  // the presentation engine waits on a semaphore, not a stage
            stage = VK_PIPELINE_STAGE_2_NONE;
            access = VK_ACCESS_2_NONE;
            break;
        default:  // undefined: nothing to wait for
            stage = VK_PIPELINE_STAGE_2_NONE;
            access = VK_ACCESS_2_NONE;
            break;
    }
}

VKAPI_ATTR VkBool32 VKAPI_CALL on_debug_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                                                const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++*static_cast<uint32_t*>(user);
    std::fprintf(stderr, "qilin: Vulkan validation: %s\n", data && data->pMessage ? data->pMessage : "(no message)");
    return VK_FALSE;
}

bool has(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::ranges::any_of(list, [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
}

class VulkanRenderer final : public Renderer {
public:
    ~VulkanRenderer() override { destroy(); }
    bool init(const Config& config, std::string* error);

    const std::string& device_name() const override { return device_name_; }
    const Config& config() const override { return config_; }
    void clear(const Rect* rects, uint32_t count, const float rgba[4]) override;
    bool present() override;
    uint64_t frames_presented() const override { return frames_; }
    uint64_t frames_dropped() const override { return dropped_; }
    uint32_t back_index() const override { return back_; }
    uint32_t front_index() const override { return front_; }
    void flush() override {
        end_pass();
        submit();
    }
    void write_back_buffer(const uint32_t* bgra) override;
    void resize_window(uint32_t width, uint32_t height) override {
        config_.window_width = width;
        config_.window_height = height;
        swapchain_stale_ = true;
        suboptimal_rebuilds_ = 0;
    }
    void set_scaling(Scaling scaling, bool smooth) override {
        config_.scaling = scaling;
        config_.smooth = smooth;
    }
    void set_vsync(bool vsync) override {
        if (config_.vsync == vsync) return;
        config_.vsync = vsync;
        swapchain_stale_ = true;
    }
    void set_lock_to_display(bool lock) override {
        if (config_.lock_to_display == lock) return;
        config_.lock_to_display = lock;
        swapchain_stale_ = config_.vsync;   // it only changes anything with vsync
    }
    bool present_again() override {
        end_pass();
        const bool shown = windowed_ && frames_ && show(color_[front_]);
        submit();
        return shown;
    }
    bool smooth_supported() const override { return true; }   // (sharp bilinear filters in its shader)
    void set_present(bool low_latency, bool variable_refresh) override {
        if (config_.low_latency == low_latency && config_.variable_refresh == variable_refresh) return;
        config_.low_latency = low_latency;
        config_.variable_refresh = variable_refresh;
        swapchain_stale_ = config_.vsync;   // they only change anything with vsync
    }
    void set_effect(Effect effect, float scanlines, float mask) override {
        config_.effect = effect;
        config_.scanlines = std::clamp(scanlines, 0.0f, 1.0f);
        config_.mask = std::clamp(mask, 0.0f, 1.0f);
    }
    void set_colours(const PlayerColours& colours) override { config_.colours = colours; }
    const std::vector<std::string>& devices() const override { return devices_; }
    const std::string& device_label() const override { return device_label_; }
    const std::string& driver() const override { return driver_; }
    const std::string& refused_devices() const override { return refused_; }
    const std::string& not_chosen() const override { return not_chosen_; }
    Image read_front_buffer() override { return read(color_[front_]); }
    Image read_back_buffer() override { return read(color_[back_]); }
    Image read_output() override { return output_.image ? read(output_, config_.output_width, config_.output_height) : Image{}; }
    uint32_t validation_errors() const override { return validation_errors_; }
    bool overlay(Overlay& out) const override {
        if (!surface_ || !swapchain_) return false;
        out.instance = instance_;
        out.physical_device = gpu_;
        out.device = device_;
        out.queue_family = queue_family_;
        out.queue = queue_;
        out.format = uint32_t(swapchain_format_);
        out.images = uint32_t(swapchain_images_.size());
        out.min_images = std::max<uint32_t>(2, out.images - 1);
        return true;
    }
    void set_overlay(std::function<void(void*)> draw) override { overlay_ = std::move(draw); }

private:
    bool create_instance(std::string* error);
    bool pick_device(std::span<const VkPhysicalDevice> broken, std::string* error);
    VkResult create_device();                        // not VK_SUCCESS: this card's driver doesn't start
    Target create_target(VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, uint32_t width = 0, uint32_t height = 0);
    uint32_t memory_type(uint32_t allowed, VkMemoryPropertyFlags wanted) const;
    void destroy();

    void record();                                   // makes sure the frame's command buffer is recording
    void transition(Target& t, VkImageLayout to);
    void begin_pass();                               // makes sure the render pass is open, applying pending clears
    void end_pass();
    // Ends the command buffer, submits it and waits for it; optionally waiting
    // on one semaphore at the transfer stage and signalling another.
    void submit(VkSemaphore wait = VK_NULL_HANDLE, VkSemaphore signal = VK_NULL_HANDLE);
    Image read(Target& t, uint32_t width = 0, uint32_t height = 0);
    VkBuffer host_buffer(VkBufferUsageFlags usage, VkDeviceSize bytes, VkDeviceMemory* memory);
    void create_swapchain();
    void destroy_swapchain();
    // The window's surface was lost, or refused a swapchain (`as`): a new one, and a swapchain, at a later present.
    void lose_surface(VkResult as = VK_ERROR_SURFACE_LOST_KHR);
    void last_shown();                               // waits until the frame before is on the display (present_paced_)
    bool make_surface();                             // false: none to be had yet
    void not_shown(const std::string& why);          // a frame that didn't get to the window (show_watch.hpp)
    bool show(Target& frame);                        // draws a frame into the window and presents it
    // Draws a frame as the window's picture into an image of that size
    // (scaled, through the effect if any), leaving it in final_layout.
    void draw_picture(Target& frame, VkImage image, VkImageView view, VkExtent2D extent, VkImageLayout final_layout);
    void create_effects();                           // the sampler and descriptors the effects' shaders read the frames with
    void create_pipelines();                         // the effects' pipelines, for the window's format
    void destroy_pipelines();

    Config config_;
    std::string device_name_;
    std::string device_label_;           // device_name_, numbered where two are alike (card_choice.hpp)
    std::string driver_;                 // the driver's name and version, for the log
    std::string refused_;                // devices that can't be used, and why
    std::string not_chosen_;             // why the one asked for by name isn't in use
    std::vector<std::string> devices_;   // usable devices' labels, best first
    uint32_t validation_errors_ = 0;

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice gpu_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory_{};
    bool portability_subset_ = false;
    uint32_t queue_family_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkFence ask_fence_ = VK_NULL_HANDLE;   // g_ask_fence

    std::vector<Target> color_;  // the flip chain: back_ is drawn to, front_ was presented last
    uint32_t back_ = 0, front_ = 0;
    VkBuffer readback_ = VK_NULL_HANDLE;
    VkDeviceMemory readback_memory_ = VK_NULL_HANDLE;
    VkDeviceSize readback_bytes_ = 0;
    VkBuffer upload_ = VK_NULL_HANDLE;
    VkDeviceMemory upload_memory_ = VK_NULL_HANDLE;
    void* upload_mapped_ = nullptr;

    // The window, if any (windowed_: its surface can be gone for a while).
    bool windowed_ = false;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    bool device_fault_ = false;   // the device offers VK_EXT_device_fault
    VkFormat swapchain_format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent_{};
    std::vector<VkImage> swapchain_images_;
    std::vector<VkImageView> swapchain_views_;   // for drawing the overlay
    std::function<void(void*)> overlay_;
    std::vector<VkSemaphore> rendered_;   // one per swapchain image: the blit is done, present it
    VkSemaphore acquired_ = VK_NULL_HANDLE;
    bool swapchain_stale_ = false;
    // Mailbox's stand-in on Windows (create_swapchain): FIFO, acquired
    // without waiting, a frame dropped when no image is free.
    bool never_wait_ = false;
    uint64_t dropped_ = 0;   // frames the window didn't take for that
    // Rebuilds for a suboptimal swapchain since the window last changed: a
    // few, then it is used as it is (a surface that stays suboptimal would
    // otherwise cost a rebuild, with a wait for the GPU, every frame).
    unsigned suboptimal_rebuilds_ = 0;
    SurfaceTries surface_tries_;     // the window's surface lost, and asked for again
    ShowWatch show_watch_;           // frames that don't reach the window, for the log
    // Presents with ids, waited for (VK_KHR_present_wait), where the card has it: with vsync, low
    // latency on and more images than two, at most one frame waits for the display (last_shown).
    bool present_wait_ = false;      // the device has it
    bool present_ids_ = false;       // this swapchain's presents carry ids
    bool present_paced_ = false;     // and are waited for (not while the window isn't shown)
    uint64_t present_id_ = 0;        // the last one given to a present of this swapchain
    unsigned present_misses_ = 0;    // waits in a row that ran out
    bool acquire_stuck_ = false;     // the last acquire got no image in time: the next doesn't wait

    // The effects (Config::effect): one pipeline each, drawing a triangle over the picture's rectangle.
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> frame_sets_;   // one per frame buffer, reading it
    VkPipeline pixel_art_ = VK_NULL_HANDLE, crt_ = VK_NULL_HANDLE, sharp_bilinear_ = VK_NULL_HANDLE, plain_ = VK_NULL_HANDLE;
    VkFormat pipeline_format_ = VK_FORMAT_UNDEFINED;
    VkFormat output_format_ = VK_FORMAT_UNDEFINED;   // what the picture is drawn into: the window's format, or output_'s
    Target output_;                                  // no window: the picture a window would show (Config::output_width)

    bool recording_ = false, pass_open_ = false;
    struct PendingClear {  // a whole-buffer clear waiting to become the pass's load operation
        bool color = false;
        VkClearColorValue color_value{};
    } pending_;
    uint64_t frames_ = 0;
};

bool VulkanRenderer::create_instance(std::string* error) {
    qilin::driver_ahead::wait();
#if defined(QILIN_IOS)
    volkInitializeCustom(moltenvk_loader());   // MoltenVK, linked in: nothing to look for
#else
    if (volkInitialize() != VK_SUCCESS) {
        *error = "no Vulkan library found: install a graphics driver with Vulkan 1.3 (on macOS, MoltenVK)";
        return false;
    }
#endif
    if (volkGetInstanceVersion() < VK_API_VERSION_1_3) {
        *error = "the Vulkan library is older than Vulkan 1.3: update the graphics driver";
        return false;
    }
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> available(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, available.data());
    available.resize(n);
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    layers.resize(n);
    // The layers the loader offers, for the log: another program's implicit layer comes into the
    // game unasked, and one that misbehaves can stop it starting with nothing said.
    if (static std::atomic<bool> told{false}; config_.create_surface && !told.exchange(true)) {
        std::string list;
        for (const VkLayerProperties& l : layers)
            list += (list.empty() ? "" : "; ") + std::string(l.layerName) + (overlay_layer(l.layerName) ? " (another program's overlay or recorder)" : "");
        say("qilin: Vulkan layers: %s", list.empty() ? "none" : list.c_str());
    }

    std::vector<const char*> extensions, enabled_layers;
    for (const std::string& e : config_.instance_extensions) {
        if (!has(available, e.c_str())) {
            *error = "the Vulkan library has no " + e + ", which the window needs";
            return false;
        }
        extensions.push_back(e.c_str());
    }
    VkInstanceCreateFlags flags = 0;
    // MoltenVK is a "portability" implementation, which the loader hides unless asked.
    if (has(available, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    const char* env = std::getenv("QILIN_VK_VALIDATION");
    bool validate = config_.validation || (env && *env && *env != '0');
    static constexpr char kValidation[] = "VK_LAYER_KHRONOS_validation";
    validate = validate && has(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) &&
               std::ranges::any_of(layers, [](const VkLayerProperties& l) { return std::strcmp(l.layerName, kValidation) == 0; });
    if (validate) {
        enabled_layers.push_back(kValidation);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "qilin";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.flags = flags;
    info.pApplicationInfo = &app;
    info.enabledLayerCount = uint32_t(enabled_layers.size());
    info.ppEnabledLayerNames = enabled_layers.data();
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (const VkResult r = vkCreateInstance(&info, nullptr, &instance_); r != VK_SUCCESS) {
        *error = "can't create a Vulkan instance (VkResult " + std::to_string(int(r)) + ")";
        return false;
    }
    volkLoadInstance(instance_);
    if (config_.create_surface) {
        windowed_ = true;
        surface_ = reinterpret_cast<VkSurfaceKHR>(config_.create_surface(instance_));
        if (surface_ == VK_NULL_HANDLE) {
            *error = "can't make a Vulkan surface for the window";
            return false;
        }
    }
    if (validate) {
        VkDebugUtilsMessengerCreateInfoEXT m{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        m.pfnUserCallback = on_debug_message;
        m.pUserData = &validation_errors_;
        check(vkCreateDebugUtilsMessengerEXT(instance_, &m, nullptr, &messenger_), "vkCreateDebugUtilsMessengerEXT");
    }
    return true;
}

// The best device that has what the renderer needs: Vulkan 1.3 with dynamic
// rendering and synchronization2 (both required by 1.3) and a graphics queue.
// A discrete GPU beats an integrated one, which beats a software renderer.
bool VulkanRenderer::pick_device(std::span<const VkPhysicalDevice> broken, std::string* error) {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance_, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance_, &n, devices.data());
    devices.resize(n);
    if (devices.empty()) {
        *error = "Vulkan found no graphics device";
        return false;
    }
    std::string rejected;
    std::vector<Card> cards(devices.size());
    std::vector<uint32_t> families(devices.size(), UINT32_MAX);
    std::vector<std::string> drivers(devices.size()), whys(devices.size());
    std::vector<bool> software(devices.size());
    // Every device by its index (what --gpu takes), its kind and Vulkan
    // version, and why it can't be used: said once on stderr, so a log
    // shows what there was to choose from (from GBTGhoulies--QilinRecomp).
    std::string listing;
    bool old_driver = false;
    for (uint32_t i = 0; i < devices.size(); ++i) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(devices[i], &props);
        const char* kind = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? "discrete"
                           : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? "integrated"
                           : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU    ? "virtual"
                           : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU            ? "software"
                                                                                        : "other";
        cards[i].name = props.deviceName;
        software[i] = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        // Whose driver, and which: "update the driver" says nothing without it. (Vulkan 1.2's structures.)
        if (props.apiVersion >= VK_API_VERSION_1_2) {
            VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
            VkPhysicalDeviceDriverProperties dp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
            dp.pNext = &id;
            VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            p2.pNext = &dp;
            vkGetPhysicalDeviceProperties2(devices[i], &p2);
            std::copy_n(id.deviceUUID, cards[i].id.size(), cards[i].id.begin());
            drivers[i] = dp.driverName;
            if (dp.driverInfo[0]) drivers[i] += (drivers[i].empty() ? "" : " ") + std::string(dp.driverInfo);
        }
        listing += (listing.empty() ? "" : "; ") + std::to_string(i) + " " + props.deviceName + " (" + kind + ", Vulkan " +
                   std::to_string(VK_API_VERSION_MAJOR(props.apiVersion)) + "." + std::to_string(VK_API_VERSION_MINOR(props.apiVersion)) +
                   "." + std::to_string(VK_API_VERSION_PATCH(props.apiVersion)) + (drivers[i].empty() ? "" : ", driver " + drivers[i]) + ")";
        std::string why;
        uint32_t family = UINT32_MAX;
        if (std::ranges::find(broken, devices[i]) != broken.end()) {
            why = "its driver didn't start";
        } else if (props.apiVersion < VK_API_VERSION_1_3) {
            old_driver = true;
            why = "its driver has Vulkan " + std::to_string(VK_API_VERSION_MAJOR(props.apiVersion)) + "." +
                  std::to_string(VK_API_VERSION_MINOR(props.apiVersion)) + ", not 1.3";
        } else {
            VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            f2.pNext = &f13;
            vkGetPhysicalDeviceFeatures2(devices[i], &f2);
            if (!f13.dynamicRendering) why = "no dynamic rendering";
            else if (!f13.synchronization2) why = "no synchronization2";
            uint32_t q = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &q, nullptr);
            std::vector<VkQueueFamilyProperties> queues(q);
            vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &q, queues.data());
            for (uint32_t k = 0; k < q && family == UINT32_MAX; ++k) {
                VkBool32 presents = VK_TRUE;
                if (surface_) vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], k, surface_, &presents);
                if ((queues[k].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presents) family = k;
            }
            if (why.empty() && family == UINT32_MAX) why = surface_ ? "no graphics queue that can present to the window" : "no graphics queue";
            if (why.empty() && surface_) {
                uint32_t e = 0;
                vkEnumerateDeviceExtensionProperties(devices[i], nullptr, &e, nullptr);
                std::vector<VkExtensionProperties> exts(e);
                vkEnumerateDeviceExtensionProperties(devices[i], nullptr, &e, exts.data());
                exts.resize(e);
                if (!has(exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) why = "no swapchains";
            }
        }
        if (!why.empty()) {
            rejected += std::string(rejected.empty() ? "" : "; ") + props.deviceName + ": " + why;
            listing += " can't be used: " + why;
            whys[i] = why;
            continue;
        }
        families[i] = family;
        // (A software renderer can be chosen here, last: a machine with nothing else plays this 2D board well enough.)
        cards[i].score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 4
                         : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3
                         : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU    ? 2
                                                                                      : 1;
    }
    refused_ = rejected;
    label_cards(cards);   // (by name, as their order changes with a driver or a dock: two alike are "X" and "X (2)")
    std::vector<Card> best_first;
    for (const Card& c : cards)
        if (c.score > 0 && std::ranges::none_of(best_first, [&](const Card& b) { return b.label == c.label; })) best_first.push_back(c);
    std::ranges::stable_sort(best_first, [](const Card& x, const Card& y) { return x.score > y.score; });
    devices_.clear();
    for (Card& c : best_first) devices_.push_back(std::move(c.label));
    if (config_.gpu >= 0)   // --gpu N: that one, or none
        for (size_t i = 0; i < cards.size(); ++i)
            if (i != size_t(config_.gpu)) cards[i].score = 0;
    for (size_t i = 0; i < cards.size(); ++i)   // (in a lost renderer's place)
        if ((!config_.only_card.empty() && cards[i].label != config_.only_card) || (config_.no_software && software[i])) cards[i].score = 0;
    const int picked = choose_card(cards, config_.gpu >= 0 ? std::string() : config_.gpu_name);
    if (picked < 0) {
        *error = !config_.only_card.empty() ? "the graphics card there was, " + config_.only_card + ", isn't there or can't be used (there are: " + listing + ")"
                 : config_.gpu >= 0 && uint32_t(config_.gpu) >= devices.size()
                     ? "there is no Vulkan device number " + std::to_string(config_.gpu) + " (there are: " + listing + ")"
                     : "no graphics device can run the renderer (" + rejected + ")" +
                           (old_driver ? ": update the graphics driver to one with Vulkan 1.3" : "");
        return false;
    }
    const auto chosen = size_t(picked);
    gpu_ = devices[chosen];
    queue_family_ = families[chosen];
    device_name_ = cards[chosen].name;
    device_label_ = cards[chosen].label;
    driver_ = drivers[chosen];
    static std::atomic<bool> listed{false};
    if (!listed.exchange(true))
        say("qilin: Vulkan devices: %s; drawing with %d%s", listing.c_str(), picked,
            devices.size() > 1 && config_.gpu < 0 ? " (--gpu N picks another)" : "");
    not_chosen_.clear();
    if (!config_.gpu_name.empty() && config_.gpu_name != device_label_) {
        not_chosen_ = "it isn't there";
        for (size_t i = 0; i < cards.size(); ++i)
            if (cards[i].label == config_.gpu_name) not_chosen_ = whys[i].empty() ? "another was picked for this run" : whys[i];
    }
    if (config_.gpu < 0 && !not_chosen_.empty())
        say("The graphics device \"%s\" isn't there or can't be used%s%s; using %s.", config_.gpu_name.c_str(), rejected.empty() ? "" : ": ",
            rejected.c_str(), device_label_.c_str());
    vkGetPhysicalDeviceMemoryProperties(gpu_, &memory_);
    uint32_t e = 0;
    vkEnumerateDeviceExtensionProperties(gpu_, nullptr, &e, nullptr);
    std::vector<VkExtensionProperties> extensions(e);
    vkEnumerateDeviceExtensionProperties(gpu_, nullptr, &e, extensions.data());
    extensions.resize(e);
    portability_subset_ = has(extensions, "VK_KHR_portability_subset");  // must be enabled where it's offered (MoltenVK)
    device_fault_ = has(extensions, VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
    const char* no_wait = std::getenv("QILIN_NO_PRESENT_WAIT");
    present_wait_ = surface_ && !(no_wait && *no_wait == '1') && has(extensions, VK_KHR_PRESENT_ID_EXTENSION_NAME) &&
                    has(extensions, VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    if (present_wait_) {
        VkPhysicalDevicePresentIdFeaturesKHR ids{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
        VkPhysicalDevicePresentWaitFeaturesKHR waits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
        waits.pNext = &ids;
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        f2.pNext = &waits;
        vkGetPhysicalDeviceFeatures2(gpu_, &f2);
        present_wait_ = ids.presentId && waits.presentWait;
    }
    return true;
}

VkResult VulkanRenderer::create_device() {
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = queue_family_;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = VK_TRUE;
    f13.synchronization2 = VK_TRUE;
    std::vector<const char*> extensions;
    if (portability_subset_) extensions.push_back("VK_KHR_portability_subset");
    if (surface_) extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    VkPhysicalDevicePresentIdFeaturesKHR ids{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDevicePresentWaitFeaturesKHR waits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
    if (present_wait_) {
        extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
        ids.presentId = waits.presentWait = VK_TRUE;
        waits.pNext = &ids;
        f13.pNext = &waits;
    }
    // Optional: the driver's reason for a lost device, for the log (device_fault.hpp).
    VkPhysicalDeviceFaultFeaturesEXT faults{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
    const bool tells_faults = device_fault_ && device_fault::offered(gpu_, faults);
    if (tells_faults) {
        extensions.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
        faults.pNext = f13.pNext;
        f13.pNext = &faults;
    }
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.pNext = &f13;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &q;
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (const VkResult made = vkCreateDevice(gpu_, &info, nullptr, &device_); made != VK_SUCCESS) {
        device_ = VK_NULL_HANDLE;
        return made;
    }
    volkLoadDevice(device_);
    if (tells_faults) device_fault::watch(device_);
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = queue_family_;
    check(vkCreateCommandPool(device_, &pool, nullptr, &pool_), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = pool_;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(device_, &alloc, &cmd_), "vkAllocateCommandBuffers");
    const VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(vkCreateFence(device_, &fence, nullptr, &fence_), "vkCreateFence");
    check(vkCreateFence(device_, &fence, nullptr, &ask_fence_), "vkCreateFence");
    g_device = device_, g_ask_fence = ask_fence_;
    return VK_SUCCESS;
}

uint32_t VulkanRenderer::memory_type(uint32_t allowed, VkMemoryPropertyFlags wanted) const {
    for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i)
        if ((allowed & (1u << i)) && (memory_.memoryTypes[i].propertyFlags & wanted) == wanted) return i;
    fatal("finding a memory type", VK_ERROR_FEATURE_NOT_PRESENT);
}

Target VulkanRenderer::create_target(VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, uint32_t width, uint32_t height) {
    Target t;
    t.aspect = aspect;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {width ? width : config_.width, height ? height : config_.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_, &info, nullptr, &t.image), "vkCreateImage");
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, t.image, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(when_memory_is_short([&] { return vkAllocateMemory(device_, &alloc, nullptr, &t.memory); }), "vkAllocateMemory");
    check(vkBindImageMemory(device_, t.image, t.memory, 0), "vkBindImageMemory");
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = t.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {aspect, 0, 1, 0, 1};
    check(vkCreateImageView(device_, &view, nullptr, &t.view), "vkCreateImageView");
    return t;
}

bool VulkanRenderer::init(const Config& config, std::string* error) {
    config_ = config;
    if (config_.width == 0 || config_.height == 0 || config_.width > kMaxImageDimension || config_.height > kMaxImageDimension || config_.back_buffers == 0 ||
        config_.back_buffers > 3) {
        *error = "bad frame buffer size or count";
        return false;
    }
    if (!create_instance(error)) return false;
    // The best device whose driver starts: with a broken driver for one GPU (often after an update,
    // or a laptop's sleeping one), the game ended though another could draw it.
    std::vector<VkPhysicalDevice> broken;
    std::string failures;
    for (;;) {
        std::string none;
        if (!pick_device(broken, &none)) {
            *error = failures.empty() ? none : "the graphics driver didn't start (" + failures + "): update or reinstall it";
            return false;
        }
        const VkResult made = create_device();
        if (made == VK_SUCCESS) break;
        failures += (failures.empty() ? "" : "; ") + device_name_ + ": vkCreateDevice: " + result_name(made);
        say("qilin: %s can't be used: vkCreateDevice failed with %s (VkResult %d)", device_name_.c_str(), result_name(made), int(made));
        broken.push_back(gpu_);
    }

    // B8G8R8A8: the swapchain format every target offers.
    const VkImageUsageFlags color_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                          VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    for (uint32_t i = 0; i < config_.back_buffers + 1; ++i)
        color_.push_back(create_target(VK_FORMAT_B8G8R8A8_UNORM, color_usage, VK_IMAGE_ASPECT_COLOR_BIT));
    back_ = 0;
    front_ = uint32_t(color_.size()) - 1;

    // Every buffer starts as zeros, so a frame never shows what the GPU's memory held before.
    record();
    const VkClearColorValue zero_color{};
    for (Target& t : color_) {
        transition(t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkImageSubresourceRange range{t.aspect, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd_, t.image, t.layout, &zero_color, 1, &range);
    }
    submit();
    if (surface_) {
        const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(device_, &info, nullptr, &acquired_), "vkCreateSemaphore");
        create_effects();
        create_swapchain();
        // (The menu needs a swapchain to start on: a surface lost just now is waited for here.)
        for (int tries = 0; tries < 50 && surface_tries_.losing() && !swapchain_; ++tries) {
            std::this_thread::sleep_for(SurfaceTries::kPause);
            if (make_surface()) create_swapchain();
        }
    } else if (config_.output_width && config_.output_height) {
        if (config_.output_width > kMaxImageDimension || config_.output_height > kMaxImageDimension) {
            *error = "bad output size";
            return false;
        }
        output_ = create_target(VK_FORMAT_B8G8R8A8_UNORM,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, config_.output_width, config_.output_height);
        output_format_ = VK_FORMAT_B8G8R8A8_UNORM;
        create_effects();
        create_pipelines();
    }
    return true;
}

void VulkanRenderer::create_swapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    const VkResult asked = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_, surface_, &caps);
    if (asked == VK_ERROR_SURFACE_LOST_KHR) return lose_surface();   // (a later present asks again)
    check(asked, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    // Nothing offered for a window that was drawn in before: its display was unplugged, or the driver is being
    // changed. Asked again as for a lost surface, for half a minute; it ended the game.
    const bool shown_before = swapchain_format_ != VK_FORMAT_UNDEFINED;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        if (shown_before) return lose_surface(VK_ERROR_FEATURE_NOT_PRESENT);
        fatal("a window that can be blitted to", VK_ERROR_FEATURE_NOT_PRESENT);
    }
    // Colour attachment is always supported by a swapchain (the Vulkan spec requires it).
    uint32_t n = 0;
    VkResult listed = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, nullptr);
    if (listed == VK_ERROR_SURFACE_LOST_KHR) return lose_surface();
    check(listed, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    std::vector<VkSurfaceFormatKHR> formats(n);
    listed = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, formats.data());
    if (listed == VK_ERROR_SURFACE_LOST_KHR) return lose_surface();
    if (listed != VK_INCOMPLETE) check(listed, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    formats.resize(n);
    // The frame's own format where offered (a straight copy of its values),
    // else the first format a blit can write.
    // An sRGB format encodes what is written to it again: the frame's colours, already the
    // display's, came out washed out. Taken only where the surface offers nothing else.
    const auto srgb = [](VkFormat f) {
        return f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_R8G8B8A8_SRGB || f == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    };
    VkSurfaceFormatKHR chosen{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (const auto& f : formats) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(gpu_, f.format, &props);
        if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) || f.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
        if (chosen.format == VK_FORMAT_UNDEFINED || (srgb(chosen.format) && !srgb(f.format)) ||
            f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) chosen = f;
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM) break;
    }
    if (chosen.format == VK_FORMAT_UNDEFINED && shown_before) return lose_surface(VK_ERROR_FORMAT_NOT_SUPPORTED);
    if (chosen.format == VK_FORMAT_UNDEFINED) fatal("finding a window format a blit can write", VK_ERROR_FORMAT_NOT_SUPPORTED);

    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, modes.data());
    modes.resize(n);
    const auto offered = [&](VkPresentModeKHR m) { return std::ranges::find(modes, m) != modes.end(); };
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;  // always offered
    const bool locked = config_.vsync && config_.lock_to_display;
    if (!config_.vsync) {
        if (offered(VK_PRESENT_MODE_MAILBOX_KHR)) mode = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (offered(VK_PRESENT_MODE_IMMEDIATE_KHR)) mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    } else if (config_.variable_refresh && !locked) {
        // A variable-refresh display: every frame presented in turn as the
        // game makes it (FIFO), so the display refreshes at the game's own
        // 60.1 Hz instead of skipping one now and then.
    } else if (!locked && offered(VK_PRESENT_MODE_MAILBOX_KHR)) {
        mode = VK_PRESENT_MODE_MAILBOX_KHR;   // the newest frame at each refresh: no queue of old ones
    }

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {  // the window takes the swapchain's size
        extent.width = std::clamp(config_.window_width ? config_.window_width : config_.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(config_.window_height ? config_.window_height : config_.height, caps.minImageExtent.height,
                                   caps.maxImageExtent.height);
    }
    // Windows: mailbox's newest-frame-at-each-refresh, made with FIFO. The
    // NVIDIA driver shows a windowed mailbox swapchain past the desktop
    // compositor's copy of the window, so window capture (PrintWindow,
    // OBS's window capture, screenshot tools) got a black window, while FIFO
    // goes through it. Two images, acquired without waiting: one on the
    // display, at most one waiting for the next refresh, and a frame that
    // finds neither free (the game's 60.1 Hz a frame ahead of a 60 Hz
    // display, every nine seconds or so) is dropped, where mailbox would
    // have dropped the one before it. The lag stays mailbox's: under a
    // refresh. Only where two images are enough (minImageCount 2): with
    // more, a queue would build up, and mailbox is kept.
    never_wait_ = false;
    acquire_stuck_ = false;
#if defined(_WIN32)
    if (mode == VK_PRESENT_MODE_MAILBOX_KHR && caps.minImageCount <= 2) {
        mode = VK_PRESENT_MODE_FIFO_KHR;
        never_wait_ = true;
    }
#endif
    // Minimised (or not yet shown): nothing to show until it's back; the next present asks again.
    swapchain_stale_ = extent.width == 0 || extent.height == 0;
    if (swapchain_stale_) return;

    // Locked to the display, or FIFO because no mailbox is offered, the
    // shortest queue: one frame waiting at most (a longer FIFO queue fills
    // up as the game's 60.1 Hz outruns a 60 Hz display: frames of lag).
    // Low latency off (Config::low_latency): one image more, a frame of lag
    // for steadier pacing on a busy PC.
    const bool short_queue = locked || mode == VK_PRESENT_MODE_FIFO_KHR;
    uint32_t images = never_wait_   ? 2u
                      : short_queue ? std::max(caps.minImageCount, 2u) + (config_.low_latency ? 0u : 1u)
                                    : caps.minImageCount + 1;
    if (caps.maxImageCount && images > caps.maxImageCount) images = caps.maxImageCount;
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface_;
    info.minImageCount = images;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;   // a blit, then the overlay
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                          : caps.currentTransform;
    // A pre-transform other than the surface's own makes Android answer every present with
    // VK_SUBOPTIMAL_KHR: it is what is wanted, so that answer asks for no rebuild.
    if (info.preTransform != caps.currentTransform) suboptimal_rebuilds_ = 3;
    // Android can give a turned surface's size as the screen's own (a phone's portrait) way round:
    // drawn unturned, the images are the window's way round, or the picture was squeezed. Which way
    // the window is decides, so a system that already gives it turned is left as it is.
    constexpr VkSurfaceTransformFlagsKHR kTurned = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR |
                                                   VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_90_BIT_KHR |
                                                   VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_270_BIT_KHR;
    if (info.preTransform == VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR && (caps.currentTransform & kTurned) && config_.window_width &&
        config_.window_height && (config_.window_width > config_.window_height) != (extent.width > extent.height) &&
        extent.height <= caps.maxImageExtent.width && extent.width <= caps.maxImageExtent.height) {
        std::swap(extent.width, extent.height);
        info.imageExtent = extent;
    }
    // Opaque where offered, else the first mode the surface supports (one always is).
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
        for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
            if (caps.supportedCompositeAlpha & a) { info.compositeAlpha = a; break; }
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = swapchain_;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    const VkResult made = vkCreateSwapchainKHR(device_, &info, nullptr, &created);
    // (In use: Android still has the window's old surface, on the way back from another app.
    // INITIALIZATION_FAILED: what drivers say when the window or the screen's mode changed between
    // its capabilities and here. No memory: the old swapchain's images are given back first that
    // way. All are over in a moment as a rule, and ended the game; asked again for half a minute.)
    if (made == VK_ERROR_SURFACE_LOST_KHR || made == VK_ERROR_NATIVE_WINDOW_IN_USE_KHR ||
        (made == VK_ERROR_INITIALIZATION_FAILED && !on_lost_device()) || ran_out(made))
        return lose_surface(made);
    check(made, "vkCreateSwapchainKHR");
    destroy_swapchain();
    swapchain_ = created;
    swapchain_format_ = chosen.format;
    swapchain_extent_ = extent;
    output_format_ = swapchain_format_;
    if (pipeline_format_ != output_format_) create_pipelines();
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr);
    swapchain_images_.resize(n);
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, swapchain_images_.data());
    present_id_ = 0, present_misses_ = 0;
    present_paced_ = present_ids_ = present_wait_ && mode == VK_PRESENT_MODE_FIFO_KHR && config_.low_latency && !never_wait_ && n > 2;
    for (VkImage image : swapchain_images_) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = swapchain_format_;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView created_view = VK_NULL_HANDLE;
        check(vkCreateImageView(device_, &view, nullptr, &created_view), "vkCreateImageView");
        swapchain_views_.push_back(created_view);
    }
    const VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    rendered_.resize(n);
    for (VkSemaphore& s : rendered_) check(vkCreateSemaphore(device_, &sem, nullptr, &s), "vkCreateSemaphore");
}

void VulkanRenderer::destroy_swapchain() {
    if (!device_) return;
    vkDeviceWaitIdle(device_);
    for (VkSemaphore s : rendered_) vkDestroySemaphore(device_, s, nullptr);
    rendered_.clear();
    for (VkImageView v : swapchain_views_) vkDestroyImageView(device_, v, nullptr);
    swapchain_views_.clear();
    swapchain_images_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

// The window's surface is gone (the display driver restarted, the window
// moved to a display another adapter drives, an Android app gone to the
// background): a new one from the windowing library, and a swapchain on it,
// at a later present. The game goes on meanwhile, its frames not shown, for
// half a minute of tries (surface_tries.hpp): it ended after five in a row,
// which a restarting driver uses up in a tenth of a second.
void VulkanRenderer::lose_surface(VkResult as) {
    if (!surface_tries_.losing()) say("qilin: Vulkan: the window's surface was lost (%s): making it again", result_name(as));
    if (!surface_tries_.lost(std::chrono::steady_clock::now()) || !config_.create_surface)
        fatal("keeping the window's surface (lost again and again for half a minute)", as);
    destroy_swapchain();   // waits for the device first
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
    swapchain_stale_ = true;
}

bool VulkanRenderer::make_surface() {
    const auto now = std::chrono::steady_clock::now();
    if (surface_) return true;
    if (!surface_tries_.due(now)) return false;
    surface_ = reinterpret_cast<VkSurfaceKHR>(config_.create_surface(instance_));
    VkBool32 presents = VK_FALSE;
    if (surface_) vkGetPhysicalDeviceSurfaceSupportKHR(gpu_, queue_family_, surface_, &presents);
    if (!surface_ || !presents) {
        lose_surface();
        return false;
    }
    swapchain_stale_ = true;
    return true;
}

void VulkanRenderer::not_shown(const std::string& why) {
    if (const std::string said = show_watch_.missed(std::chrono::steady_clock::now(), why); !said.empty()) say("qilin: window: %s", said.c_str());
}

void VulkanRenderer::draw_picture(Target& frame, VkImage image, VkImageView view, VkExtent2D extent, VkImageLayout final_layout) {
    // What uses the image after: the presentation engine (it waits on a semaphore), or a copy.
    VkPipelineStageFlags2 after_stage{};
    VkAccessFlags2 after_access{};
    layout_use(final_layout, after_stage, after_access);
    auto barrier = [&](VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                       VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = src_stage;
        b.srcAccessMask = src_access;
        b.dstStageMask = dst_stage;
        b.dstAccessMask = dst_access;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd_, &dep);
    };
    // Where the frame goes (Scaling in gfx.hpp), centred.
    const int32_t window_w = int32_t(extent.width), window_h = int32_t(extent.height);
    const double sx = double(window_w) / config_.width, sy = double(window_h) / config_.height;
    double scale_x = std::min(sx, sy), scale_y = scale_x;
    if (config_.scaling == Scaling::integer && scale_x >= 1.0) scale_x = scale_y = std::floor(scale_x);
    if (config_.scaling == Scaling::stretch) {
        scale_x = sx;
        scale_y = sy;
    }
    const auto w = std::clamp<int32_t>(int32_t(std::lround(config_.width * scale_x)), 1, window_w);
    const auto h = std::clamp<int32_t>(int32_t(std::lround(config_.height * scale_y)), 1, window_h);
    const int32_t x = (window_w - w) / 2, y = (window_h - h) / 2;
    // Whole multiples are pixel-exact (a plain blit); other scales, if smooth, go through sharp bilinear.
    const bool exact = w % int32_t(config_.width) == 0 && h % int32_t(config_.height) == 0;
    const Colours colours = colours_of(config_.colours);
    const VkPipeline effect = config_.effect == Effect::pixel_art ? pixel_art_
                              : config_.effect == Effect::crt     ? crt_
                              : !exact && config_.smooth          ? sharp_bilinear_
                              : colours.own                       ? plain_
                                                                  : VK_NULL_HANDLE;
    if (effect) {
        // The effect's shader draws the picture into its rectangle, black
        // around it, in a pass the overlay shares. The acquire semaphore is
        // waited on at the colour-output stage, so the layout change chains after it.
        transition(frame, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};   // opaque black borders
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea = {{0, 0}, extent};
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &color;
        vkCmdBeginRendering(cmd_, &info);
        const VkViewport viewport{float(x), float(y), float(w), float(h), 0.0f, 1.0f};
        const VkRect2D scissor{{x, y}, {uint32_t(w), uint32_t(h)}};
        vkCmdSetViewport(cmd_, 0, 1, &viewport);
        vkCmdSetScissor(cmd_, 0, 1, &scissor);
        vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, effect);
        const auto which = uint32_t(&frame - color_.data());
        vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 1, &frame_sets_[which], 0, nullptr);
        PresentPush push{float(config_.width), float(config_.height), float(w), float(h), config_.scanlines, config_.mask,
                         (config_.upright_tube ? 1u : 0u) | (colours.own ? 2u : 0u), 0, {}, colours.power};
        std::memcpy(push.colours, colours.rows, sizeof push.colours);
        vkCmdPushConstants(cmd_, pipeline_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, &push);
        vkCmdDraw(cmd_, 3, 1, 0, 0);
        if (overlay_) overlay_(cmd_);   // sets its own viewport and scissor
        vkCmdEndRendering(cmd_);
        barrier(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, final_layout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, after_stage, after_access);
    } else {
        transition(frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        // The acquire semaphore is waited on at the transfer stage, so the
        // layout change chains after it.
        barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_NONE,
                VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        if (w < window_w || h < window_h) {   // black borders
            const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};   // opaque
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cmd_, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
            barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {int32_t(config_.width), int32_t(config_.height), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[0] = {x, y, 0};
        blit.dstOffsets[1] = {x + w, y + h, 1};
        vkCmdBlitImage(cmd_, frame.image, frame.layout, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
        if (overlay_) {
            // The overlay draws over the picture, in a pass of its own on the window's image.
            barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            color.imageView = view;
            color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
            info.renderArea = {{0, 0}, extent};
            info.layerCount = 1;
            info.colorAttachmentCount = 1;
            info.pColorAttachments = &color;
            vkCmdBeginRendering(cmd_, &info);
            overlay_(cmd_);
            vkCmdEndRendering(cmd_);
            barrier(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, final_layout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, after_stage, after_access);
        } else {
            barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, final_layout, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, after_stage, after_access);
        }
    }
}

// Before the next frame is drawn, the one before is on the display: one waiting at most, whatever
// the driver's queue holds (a surface that wants three images or more had two frames waiting).
void VulkanRenderer::last_shown() {
    if (!present_paced_ || !present_id_) return;
    const VkResult got = vkWaitForPresentKHR(device_, swapchain_, present_id_, 100'000'000);
    if (got == VK_ERROR_DEVICE_LOST) check(got, "vkWaitForPresentKHR");
    if (got != VK_TIMEOUT) {   // shown, or the swapchain is out of date (the acquire says so)
        present_misses_ = 0;
        return;
    }
    // A window that isn't shown (covered, on another desktop) may never answer: after three waits
    // that ran out it goes unpaced, until its frames are shown again (show).
    if (++present_misses_ >= 3) present_paced_ = false;
}

bool VulkanRenderer::show(Target& frame) {
    if (config_.surface_replaced && config_.surface_replaced() && surface_) {
        say("qilin: Vulkan: the window has a new surface");
        destroy_swapchain();   // waits for the device first
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    if (!surface_ && !make_surface()) {
        not_shown("its surface was lost");
        return false;
    }
    if (swapchain_stale_) create_swapchain();
    if (!swapchain_) {
        if (surface_) show_watch_.idle();   // minimised: nothing to show
        else not_shown("its surface was lost");
        return false;
    }
    last_shown();
    uint32_t index = 0;
    // Bounded: a compositor that stops releasing images (a covered window on
    // some Wayland ones, a display asleep) drops this picture instead of
    // stopping the game and the window's events with it.
    // (Mailbox's stand-in doesn't wait at all: no free image drops the frame.)
    // (Once one wait was in vain, the next frames don't wait: each cost the game a quarter of a
    // second for as long as the window was covered.)
    const uint64_t acquire_wait_ns = never_wait_ || acquire_stuck_ ? 0 : 250'000'000;
    VkResult r = vkAcquireNextImageKHR(device_, swapchain_, acquire_wait_ns, acquired_, VK_NULL_HANDLE, &index);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        create_swapchain();
        if (!swapchain_) return false;
        r = vkAcquireNextImageKHR(device_, swapchain_, acquire_wait_ns, acquired_, VK_NULL_HANDLE, &index);
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {   // still changing: try again next frame
        not_shown("asked for an image, the display answered VK_ERROR_OUT_OF_DATE_KHR");
        return false;
    }
    if (r == VK_ERROR_SURFACE_LOST_KHR) {
        lose_surface();
        return false;
    }
    acquire_stuck_ = r == VK_TIMEOUT || r == VK_NOT_READY;
    if (acquire_stuck_) {   // (the semaphore wasn't signalled: nothing to undo)
        ++dropped_;
        not_shown("the display hands no image back");
        if (show_watch_.remake(std::chrono::steady_clock::now())) swapchain_stale_ = true;   // (images made again can be what it takes)
        return false;
    }
    if (r != VK_SUBOPTIMAL_KHR) check(r, "vkAcquireNextImageKHR");

    record();
    draw_picture(frame, swapchain_images_[index], swapchain_views_[index], swapchain_extent_, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    submit(acquired_, rendered_[index]);

    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &rendered_[index];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &index;
    const uint64_t id = present_id_ + 1;
    VkPresentIdKHR ids{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
    ids.swapchainCount = 1;
    ids.pPresentIds = &id;
    if (present_ids_) present.pNext = &ids;
    r = vkQueuePresentKHR(queue_, &present);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) present_id_ = id;
    // Unpaced since a time it wasn't shown: looked at now and then, without waiting, and paced again once its frames are.
    if (present_ids_ && !present_paced_ && present_id_ % 32 == 0 && vkWaitForPresentKHR(device_, swapchain_, present_id_ - 8, 0) == VK_SUCCESS)
        present_paced_ = true, present_misses_ = 0;
    if (r == VK_ERROR_OUT_OF_DATE_KHR) swapchain_stale_ = true;
    else if (r == VK_SUBOPTIMAL_KHR) {   // (see suboptimal_rebuilds_)
        if (suboptimal_rebuilds_ < 3) {
            ++suboptimal_rebuilds_;
            swapchain_stale_ = true;
        }
    } else if (r == VK_ERROR_SURFACE_LOST_KHR) lose_surface();
    else check(r, "vkQueuePresentKHR");
    const bool shown = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
    if (shown) {
        surface_tries_.shown();
        if (const std::string said = show_watch_.shown(std::chrono::steady_clock::now()); !said.empty()) say("qilin: window: %s", said.c_str());
    } else {
        not_shown(std::string("a present was answered ") + result_name(r));
    }
    return shown;
}

VkBuffer VulkanRenderer::host_buffer(VkBufferUsageFlags usage, VkDeviceSize bytes, VkDeviceMemory* memory) {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = bytes;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    check(vkCreateBuffer(device_, &info, nullptr, &buffer), "vkCreateBuffer");
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_, buffer, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(when_memory_is_short([&] { return vkAllocateMemory(device_, &alloc, nullptr, memory); }), "vkAllocateMemory");
    check(vkBindBufferMemory(device_, buffer, *memory, 0), "vkBindBufferMemory");
    return buffer;
}

void VulkanRenderer::write_back_buffer(const uint32_t* bgra) {
    const VkDeviceSize bytes = VkDeviceSize(config_.width) * config_.height * 4;
    if (!upload_) {
        upload_ = host_buffer(VK_BUFFER_USAGE_TRANSFER_SRC_BIT, bytes, &upload_memory_);
        check(vkMapMemory(device_, upload_memory_, 0, bytes, 0, &upload_mapped_), "vkMapMemory");
    }
    // Everything before is overwritten: a pending clear is dropped, an open pass ended.
    pending_ = {};
    end_pass();
    std::memcpy(upload_mapped_, bgra, size_t(bytes));  // the previous copy has finished: every submit waits
    record();
    Target& back = color_[back_];
    transition(back, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {config_.width, config_.height, 1};
    vkCmdCopyBufferToImage(cmd_, upload_, back.image, back.layout, 1, &region);
}

void VulkanRenderer::create_effects() {
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;   // the shaders fetch whole pixels
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    check(vkCreateSampler(device_, &sampler, nullptr, &sampler_), "vkCreateSampler");
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set_layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set_layout.bindingCount = 1;
    set_layout.pBindings = &binding;
    check(vkCreateDescriptorSetLayout(device_, &set_layout, nullptr, &set_layout_), "vkCreateDescriptorSetLayout");
    const VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PresentPush)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &range;
    check(vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_layout_), "vkCreatePipelineLayout");

    const auto count = uint32_t(color_.size());
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = count;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    check(vkCreateDescriptorPool(device_, &pool, nullptr, &descriptor_pool_), "vkCreateDescriptorPool");
    const std::vector<VkDescriptorSetLayout> layouts(count, set_layout_);
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = descriptor_pool_;
    alloc.descriptorSetCount = count;
    alloc.pSetLayouts = layouts.data();
    frame_sets_.resize(count);
    check(vkAllocateDescriptorSets(device_, &alloc, frame_sets_.data()), "vkAllocateDescriptorSets");
    for (uint32_t i = 0; i < count; ++i) {
        const VkDescriptorImageInfo image{sampler_, color_[i].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = frame_sets_[i];
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
}

void VulkanRenderer::create_pipelines() {
    destroy_pipelines();
    auto module = [&](const uint32_t* code, size_t bytes) {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes;
        info.pCode = code;
        VkShaderModule m = VK_NULL_HANDLE;
        check(vkCreateShaderModule(device_, &info, nullptr, &m), "vkCreateShaderModule");
        return m;
    };
    const VkShaderModule vert = module(present_vert, sizeof present_vert);
    auto build = [&](const uint32_t* code, size_t bytes) {
        const VkShaderModule frag = module(code, bytes);
        VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                  {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vert;
        stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = frag;
        stages[1].pName = "main";
        const VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &attachment;
        const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamic_states;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &output_format_;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.pNext = &rendering;
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = pipeline_layout_;
        VkPipeline pipeline = VK_NULL_HANDLE;
        check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline), "vkCreateGraphicsPipelines");
        vkDestroyShaderModule(device_, frag, nullptr);
        return pipeline;
    };
    pixel_art_ = build(pixel_art_frag, sizeof pixel_art_frag);
    crt_ = build(crt_frag, sizeof crt_frag);
    sharp_bilinear_ = build(sharp_bilinear_frag, sizeof sharp_bilinear_frag);
    plain_ = build(plain_frag, sizeof plain_frag);
    vkDestroyShaderModule(device_, vert, nullptr);
    pipeline_format_ = output_format_;
}

void VulkanRenderer::destroy_pipelines() {
    if (pixel_art_) vkDestroyPipeline(device_, pixel_art_, nullptr);
    if (crt_) vkDestroyPipeline(device_, crt_, nullptr);
    if (sharp_bilinear_) vkDestroyPipeline(device_, sharp_bilinear_, nullptr);
    if (plain_) vkDestroyPipeline(device_, plain_, nullptr);
    pixel_art_ = crt_ = sharp_bilinear_ = plain_ = VK_NULL_HANDLE;
    pipeline_format_ = VK_FORMAT_UNDEFINED;
}

void VulkanRenderer::destroy() {
    const Catching none(Catches::none);   // (nothing is thrown out of here)
    if (g_device == device_) g_device = VK_NULL_HANDLE, g_ask_fence = VK_NULL_HANDLE;
    // NVIDIA's Windows driver starts threads of its own for some seconds after a device is made,
    // still while the device is destroyed; one then calls a null pointer, and a game closed within
    // seconds of its start ended as a crash. The device and its instance are left to the process's
    // end there (as the sister recomps do): a renderer goes only as the run ends, or its device is lost.
    bool keep_device = false;
#if defined(_WIN32)
    if (device_) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu_, &props);
        keep_device = props.vendorID == 0x10DE;
    }
#endif
    if (device_) {
        vkDeviceWaitIdle(device_);
        auto drop = [&](Target& t) {
            if (t.view) vkDestroyImageView(device_, t.view, nullptr);
            if (t.image) vkDestroyImage(device_, t.image, nullptr);
            if (t.memory) vkFreeMemory(device_, t.memory, nullptr);
        };
        destroy_swapchain();
        destroy_pipelines();
        if (descriptor_pool_) vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
        if (pipeline_layout_) vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
        if (set_layout_) vkDestroyDescriptorSetLayout(device_, set_layout_, nullptr);
        if (sampler_) vkDestroySampler(device_, sampler_, nullptr);
        if (acquired_) vkDestroySemaphore(device_, acquired_, nullptr);
        for (Target& t : color_) drop(t);
        drop(output_);
        if (upload_) vkDestroyBuffer(device_, upload_, nullptr);
        if (upload_memory_) vkFreeMemory(device_, upload_memory_, nullptr);
        if (readback_) vkDestroyBuffer(device_, readback_, nullptr);
        if (readback_memory_) vkFreeMemory(device_, readback_memory_, nullptr);
        if (fence_) vkDestroyFence(device_, fence_, nullptr);
        if (ask_fence_) vkDestroyFence(device_, ask_fence_, nullptr);
        if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
        if (!keep_device) device_fault::forget(device_), vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
    if (messenger_) vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
    if (instance_ && !keep_device) vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
}

void VulkanRenderer::record() {
    if (recording_) return;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd_, &begin), "vkBeginCommandBuffer");
    recording_ = true;
}

void VulkanRenderer::transition(Target& t, VkImageLayout to) {
    if (t.layout == to) return;
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    layout_use(t.layout, b.srcStageMask, b.srcAccessMask);
    layout_use(to, b.dstStageMask, b.dstAccessMask);
    b.oldLayout = t.layout;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t.image;
    b.subresourceRange = {t.aspect, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd_, &dep);
    t.layout = to;
}

void VulkanRenderer::begin_pass() {
    if (pass_open_) return;
    record();
    Target& back = color_[back_];
    transition(back, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = back.view;
    color.imageLayout = back.layout;
    color.loadOp = pending_.color ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = pending_.color_value;
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {config_.width, config_.height}};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    vkCmdBeginRendering(cmd_, &info);
    pass_open_ = true;
    pending_ = {};
}

void VulkanRenderer::end_pass() {
    if (pending_.color) begin_pass();  // a clear nothing drew after still happens
    if (!pass_open_) return;
    vkCmdEndRendering(cmd_);
    pass_open_ = false;
}

void VulkanRenderer::clear(const Rect* rects, uint32_t count, const float rgba[4]) {
    // Clip the rectangles to the buffer; no rectangles means all of it.
    std::vector<VkClearRect> clipped;
    bool whole = count == 0;
    for (uint32_t i = 0; i < count; ++i) {
        const int64_t x0 = std::max<int64_t>(rects[i].x, 0), y0 = std::max<int64_t>(rects[i].y, 0);
        const int64_t x1 = std::min<int64_t>(int64_t(rects[i].x) + rects[i].w, config_.width);
        const int64_t y1 = std::min<int64_t>(int64_t(rects[i].y) + rects[i].h, config_.height);
        if (x1 <= x0 || y1 <= y0) continue;
        whole = whole || (x0 == 0 && y0 == 0 && x1 == config_.width && y1 == config_.height);
        clipped.push_back({{{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}}, 0, 1});
    }
    if (!whole && clipped.empty()) return;
    VkClearColorValue color{};
    for (int k = 0; k < 4; ++k) color.float32[k] = rgba[k];

    if (whole && !pass_open_) {  // becomes the load operation of the pass that follows
        pending_.color = true;
        pending_.color_value = color;
        return;
    }
    begin_pass();
    if (whole) clipped.assign(1, {{{0, 0}, {config_.width, config_.height}}, 0, 1});
    VkClearAttachment attachment{};
    attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    attachment.colorAttachment = 0;
    attachment.clearValue.color = color;
    vkCmdClearAttachments(cmd_, 1, &attachment, uint32_t(clipped.size()), clipped.data());
}

void VulkanRenderer::submit(VkSemaphore wait, VkSemaphore signal) {
    if (!recording_) return;
    check(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");
    recording_ = false;
    VkCommandBufferSubmitInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cb.commandBuffer = cmd_;
    VkSemaphoreSubmitInfo waits{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, signals{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    waits.semaphore = wait;
    waits.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;   // a blit or an effect's pass
    signals.semaphore = signal;
    signals.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 info{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    info.waitSemaphoreInfoCount = wait ? 1 : 0;
    info.pWaitSemaphoreInfos = &waits;
    info.signalSemaphoreInfoCount = signal ? 1 : 0;
    info.pSignalSemaphoreInfos = &signals;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &cb;
    // On Windows a submission is where a card another program has filled says so: nothing of it has
    // run then, and it may go through in a moment. Tried again for three seconds.
    VkResult r = vkQueueSubmit2(queue_, 1, &info, fence_);
    for (int k = 0; k < 60 && ran_out(r); ++k) {
        if (static bool told = false; !std::exchange(told, true))
            say("qilin: %s has no memory for a frame's work just now: trying again for 3 seconds", device_name_.c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        r = vkQueueSubmit2(queue_, 1, &info, fence_);
    }
    check(r, "vkQueueSubmit2");
    wait_fence(device_, fence_);
    check(vkResetFences(device_, 1, &fence_), "vkResetFences");
}

bool VulkanRenderer::present() {
    if (pretend_loss()) fatal("QILIN_LOSE_DEVICE", VK_ERROR_DEVICE_LOST);
    end_pass();
    bool shown = true;
    if (windowed_) {
        shown = show(color_[back_]);
    } else if (output_.image) {
        record();
        draw_picture(color_[back_], output_.image, output_.view, {config_.output_width, config_.output_height},
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        output_.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    submit();
    front_ = back_;
    back_ = (back_ + 1) % uint32_t(color_.size());
    ++frames_;
    return shown;
}

Image VulkanRenderer::read(Target& t, uint32_t width, uint32_t height) {
    if (!width) width = config_.width;
    if (!height) height = config_.height;
    const VkDeviceSize bytes = VkDeviceSize(width) * height * 4;
    if (bytes > readback_bytes_) {   // the frame's size, or the output's if that's bigger
        if (readback_) vkDestroyBuffer(device_, readback_, nullptr);
        if (readback_memory_) vkFreeMemory(device_, readback_memory_, nullptr);
        readback_ = host_buffer(VK_BUFFER_USAGE_TRANSFER_DST_BIT, bytes, &readback_memory_);
        readback_bytes_ = bytes;
    }
    end_pass();
    record();
    transition(t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {width, height, 1};
    vkCmdCopyImageToBuffer(cmd_, t.image, t.layout, readback_, 1, &region);
    submit();

    Image out;
    out.width = width;
    out.height = height;
    out.rgba.resize(size_t(bytes));
    void* mapped = nullptr;
    check(vkMapMemory(device_, readback_memory_, 0, bytes, 0, &mapped), "vkMapMemory");
    const uint8_t* bgra = static_cast<const uint8_t*>(mapped);
    for (size_t i = 0; i < size_t(bytes); i += 4) {
        out.rgba[i] = bgra[i + 2];
        out.rgba[i + 1] = bgra[i + 1];
        out.rgba[i + 2] = bgra[i];
        out.rgba[i + 3] = bgra[i + 3];
    }
    vkUnmapMemory(device_, readback_memory_);
    return out;
}

}  // namespace

void set_log_handler(std::function<void(const std::string& line)> handler) { log_handler() = std::move(handler); }

bool overlay_layer(const std::string& name) {
    return std::ranges::any_of(kOverlayLayers, [&](const char* start) {
        const size_t n = std::strlen(start);
        return name.size() >= n && std::equal(start, start + n, name.begin(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
    });
}

void leave_out_overlays() {
    // The loader's filter (1.3.234 and later): each name's start with a star after it, added to what is set already.
    std::string filter;
    if (const char* set = std::getenv("VK_LOADER_LAYERS_DISABLE"); set && *set) filter = set;
    for (const char* start : kOverlayLayers) filter += (filter.empty() ? "" : ",") + std::string(start) + "*";
    set_environment("VK_LOADER_LAYERS_DISABLE", filter.c_str());
    for (const char* name : kOverlaySwitches) set_environment(name, "1");
}

void set_fatal_handler(std::function<void(const std::string& message)> handler) { fatal_handler() = std::move(handler); }

void stop_run(const std::string& message) { stop_with(message); }

void overlay_failed(int result) {
    if (t_catches == Catches::loss && (result == VK_ERROR_DEVICE_LOST || on_lost_device())) fatal("a call of the settings menu's", VkResult(result));
}

std::unique_ptr<Renderer> Renderer::create(const Config& config, std::string* error) {
    std::string local;
    auto r = std::make_unique<VulkanRenderer>();
    if (!r->init(config, error ? error : &local)) return nullptr;
    return r;
}

void load_driver_ahead() { qilin::driver_ahead::begin(); }

}  // namespace qilin::gfx
