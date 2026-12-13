#include "profile.hpp"
#include "persistence.hpp"
#include <algorithm>
#include <iomanip>
#include <locale>
#include <sstream>

namespace qilin::profile {
void Profiler::add(Stage stage, Clock::duration duration) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    if (ns < 0) return;
    std::lock_guard lock(mutex_);
    auto& stat = stats_[static_cast<std::size_t>(stage)];
    ++stat.count; stat.total += ns; stat.maximum = std::max<std::int64_t>(stat.maximum, ns);
    constexpr std::size_t capacity = 4096;
    if (stat.samples.size() < capacity) stat.samples.push_back(ns);
    else {
        // Bounded deterministic reservoir; never consumes the game's RNG.
        auto hash = stat.count * 0x9e3779b97f4a7c15ull;
        hash ^= hash >> 29;
        const auto index = hash % stat.count;
        if (index < capacity) stat.samples[static_cast<std::size_t>(index)] = ns;
    }
}
void Profiler::begin_frame(Clock::time_point now, std::uint64_t frame) {
    if (began_ != Clock::time_point{}) {
        const auto interval = now - began_;
        add(Stage::interval, interval);
        if (interval > std::chrono::milliseconds(25)) {
            std::lock_guard lock(mutex_);
            ++slow_intervals_;
            if (interval > std::chrono::milliseconds(50)) ++severe_intervals_;
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(interval).count();
            const auto simulation = returned_ == Clock::time_point{} ? 0 : std::chrono::duration_cast<std::chrono::nanoseconds>(now - returned_).count();
            stalls_.push_back({frame, ns, simulation});
            std::sort(stalls_.begin(), stalls_.end(), [](const Stall& a, const Stall& b) { return a.interval_ns > b.interval_ns; });
            if (stalls_.size() > 32) stalls_.resize(32);
        }
    }
    if (returned_ != Clock::time_point{}) add(Stage::simulation, now - returned_);
    began_ = now;
}
bool Profiler::save(const std::string& path, const std::string& context, std::string* error) const {
    decltype(stats_) stats;
    decltype(stalls_) stalls;
    std::uint64_t slow_intervals, severe_intervals;
    {
        const std::lock_guard lock(mutex_);
        stats = stats_;
        stalls = stalls_;
        slow_intervals = slow_intervals_;
        severe_intervals = severe_intervals_;
    }
    constexpr std::array<const char*, static_cast<std::size_t>(Stage::count)> names{
        "simulation_including_video", "video_cpu", "audio_worker", "audio_submit_and_wait", "controller_poll", "input_record_io", "color_conversion",
        "upload", "menu_ui", "present_and_wait", "pacing_sleep", "frame_interval"};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "APB performance report\nContext: " << context
        << "\nAll times in milliseconds. Mean/max cover all samples; median/p95 use a bounded reservoir (up to 4096)."
        << "\nSimulation includes video; do not sum nested stages. Present/pacing can include intentional waiting.\n"
        << "stage\tcount\ttotal_ms\tmean_ms\tmedian_ms\tp95_ms\tmax_ms\tsamples\n" << std::fixed << std::setprecision(4);
    for (std::size_t i = 0; i < stats.size(); ++i) {
        auto& stat = stats[i];
        if (!stat.count) continue;
        auto& sample = stat.samples;
        std::sort(sample.begin(), sample.end());
        const auto n = sample.size();
        const auto median = (static_cast<double>(sample[(n - 1) / 2]) + static_cast<double>(sample[n / 2])) / 2e6;
        out << names[i] << '\t' << stat.count << '\t' << static_cast<double>(stat.total / 1e6L) << '\t' << static_cast<double>(stat.total / stat.count / 1e6L)
            << '\t' << median << '\t' << sample[(n * 95 + 99) / 100 - 1] / 1e6
            << '\t' << stat.maximum / 1e6 << '\t' << n << '\n';
    }
    out << "\nFrame intervals above 25 / 50 ms: " << slow_intervals << " / " << severe_intervals
        << "\nLongest intervals above 25 ms (up to 32; frame is the callback ending the interval):\n"
        << "frame\tinterval_ms\tsimulation_ms\n";
    for (const auto& stall : stalls)
        out << stall.frame << '\t' << stall.interval_ns / 1e6 << '\t' << stall.simulation_ns / 1e6 << '\n';
    return persist::replace(path, out.str(), error);
}
} // namespace qilin::profile
