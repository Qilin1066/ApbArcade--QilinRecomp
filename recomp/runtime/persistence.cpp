#include "persistence.hpp"
#include "held_save.hpp"
#include "path.hpp"
#include "writes_under_way.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <process.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <unistd.h>
#endif

namespace qilin::persist {
namespace {
enum class Publication { failed, written, exists };

#if defined(_WIN32)
std::filesystem::path storage_path(const std::filesystem::path& file) {
    const auto& name = file.native();
    if (name.starts_with(L"\\\\?\\") || name.starts_with(L"\\\\.\\")) return file;
    std::error_code ec;
    auto absolute = std::filesystem::absolute(file, ec).lexically_normal().make_preferred();
    if (ec || absolute.native().size() < 248) return file;
    const auto& full = absolute.native();
    if (full.starts_with(L"\\\\")) return L"\\\\?\\UNC\\" + full.substr(2);
    return L"\\\\?\\" + full;
}

#endif

bool valid_path(std::string_view path) {
    return !path.empty() && path.find('\0') == std::string_view::npos;
}

Publication publish_file(const std::filesystem::path& requested, const std::function<bool(std::FILE*)>& write,
                         bool overwrite, std::string* error);

#ifndef _WIN32
// fsync, again if a signal interrupted it (EINTR is no failure of the
// file). macOS's fsync leaves the data in the drive's cache, where a power
// cut loses it after the rename: F_FULLFSYNC flushes it (fsync where the
// file system can't), as the captures are synced (capture.cpp).
bool sync_descriptor(int fd, bool full) {
    int result;
#if defined(__APPLE__) && defined(F_FULLFSYNC)
    if (full) {
        do {
            result = fcntl(fd, F_FULLFSYNC);
        } while (result == -1 && errno == EINTR);
        if (result == 0) return true;
    }
#else
    (void)full;
#endif
    do {
        result = fsync(fd);
    } while (result == -1 && errno == EINTR);
    return result == 0;
}

bool publish_new(const std::filesystem::path& source, const std::filesystem::path& destination) {
#if defined(__linux__) && defined(SYS_renameat2)
    constexpr unsigned rename_noreplace = 1;
    if (syscall(SYS_renameat2, AT_FDCWD, source.c_str(), AT_FDCWD, destination.c_str(), rename_noreplace) == 0) return true;
    if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return false;
#elif defined(__APPLE__) && defined(RENAME_EXCL)
    if (renamex_np(source.c_str(), destination.c_str(), RENAME_EXCL) == 0) return true;
    if (errno != EINVAL && errno != EOPNOTSUPP && errno != ENOTSUP) return false;
#endif
    if (link(source.c_str(), destination.c_str()) != 0) return false;
    (void)unlink(source.c_str());
    return true;
}
#endif

bool read_eeprom(const std::string& path, Eeprom::Bytes& bytes) {
    if (!valid_path(path)) return false;
    std::ifstream in(native_path(path), std::ios::binary | std::ios::ate);
    if (!in || in.tellg() != static_cast<std::streamoff>(bytes.size())) return false;
    in.seekg(0);
    Eeprom::Bytes candidate;
    if (!in.read(reinterpret_cast<char*>(candidate.data()), static_cast<std::streamsize>(candidate.size()))) return false;
    bytes = candidate;   // never partially overwrite the board's factory state
    return true;
}

// As read_eeprom, but a file another program holds (a virus scanner, a cloud folder's sync) isn't
// a damaged one: waited for if asked (held_save.hpp), else, or if it stays held, said so.
enum class ReadResult { whole, damaged, held };
ReadResult read_held_eeprom(const std::string& path, Eeprom::Bytes& bytes, bool wait) {
    if (!valid_path(path)) return ReadResult::damaged;
    const auto file = native_path(path);
    if (read_eeprom(path, bytes)) return ReadResult::whole;
    if (!saves::held_by_another(file)) return read_eeprom(path, bytes) ? ReadResult::whole : ReadResult::damaged;
    if (!wait) return ReadResult::held;
    bool held = false;
    const bool opened = saves::open_waiting(file, false, &held, [&] { return !saves::held_by_another(file); });
    if (!opened) return ReadResult::held;
    return read_eeprom(path, bytes) ? ReadResult::whole : saves::held_by_another(file) ? ReadResult::held : ReadResult::damaged;
}
}

bool adopt_folder(const std::string& from, const std::string& to, int* moved, std::string* error) {
    namespace fs = std::filesystem;
    if (moved) *moved = 0;
    if (error) error->clear();
    if (!valid_path(from) || !valid_path(to)) {
        if (error) *error = "Invalid data folder path";
        return false;
    }
    const fs::path old = native_path(from), current = native_path(to);
    std::error_code ec;
    const bool old_directory = fs::is_directory(old, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        if (error) *error = "Could not inspect " + from + ": " + ec.message();
        return false;
    }
    if (!old_directory) return true;
    ec.clear();
    fs::create_directories(current, ec);
    if (ec) {
        if (error) *error = "Could not create " + to + ": " + ec.message();
        return false;
    }
    if (fs::equivalent(old, current, ec)) return true;
    ec.clear();
    std::vector<fs::path> files, copied, originals;
    for (fs::directory_iterator it(old, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(it->path());
    if (ec) {
        if (error) *error = "Could not read " + from + ": " + ec.message();
        return false;
    }
    for (const auto& file : files) {
        const fs::path target = current / file.filename();
        const auto target_status = fs::symlink_status(target, ec);
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        if (!ec && fs::exists(target_status)) continue;   // the current folder's own wins
        // Copied as saves are written (flushed, then renamed into place), so a
        // power cut can't leave a whole-size empty eeprom.bin with the original
        // already gone: the original is removed only after every copy is complete.
        std::string why;
        Publication result = Publication::failed;
        if (ec) why = "could not inspect the destination: " + ec.message();
        else {
            std::ifstream in(file, std::ios::binary | std::ios::ate);
            const auto size = in.tellg();
            if (size < 0 || !in.seekg(0)) why = "could not open the original";
            else {
                result = publish_file(target, [&](std::FILE* staged) {
                    std::array<char, 65536> block;
                    for (auto left = static_cast<std::streamoff>(size); left > 0;) {
                        const auto count = std::min<std::streamoff>(left, block.size());
                        if (!in.read(block.data(), static_cast<std::streamsize>(count)) ||
                            std::fwrite(block.data(), 1, static_cast<std::size_t>(count), staged) != static_cast<std::size_t>(count))
                            return false;
                        left -= count;
                    }
                    return in.peek() == std::char_traits<char>::eof() && in.eof() && !in.bad();
                }, false, &why);
            }
        }
        if (result == Publication::exists) continue;
        if (result == Publication::failed) {
            if (error) *error = "Could not copy " + from + " to " + to + ": " + (why.empty() ? "could not write it" : why);
            for (const auto& made : copied) fs::remove(made, ec);
            return false;
        }
        copied.push_back(target);
        originals.push_back(file);
    }
    // Remove only originals copied by this migration. A name collision may
    // contain different scores/settings and must remain available for recovery.
    for (const auto& file : originals) fs::remove(file, ec);
    ec.clear();
    if (fs::is_empty(old, ec) && !ec) {
        fs::remove(old, ec);
        ec.clear();
        if (old.has_parent_path() && fs::is_empty(old.parent_path(), ec) && !ec) fs::remove(old.parent_path(), ec);
    }
    if (moved) *moved = static_cast<int>(copied.size());
    return true;
}

bool replace(const std::string& path, std::span<const std::uint8_t> bytes, std::string* error) {
    return replace_stream(path, [&](std::FILE* file) {
        return bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    }, error);
}

bool replace_stream(const std::string& path, const std::function<bool(std::FILE*)>& write, std::string* error) {
    if (error) error->clear();
    if (!valid_path(path)) {
        if (error) *error = "Invalid output path";
        return false;
    }
    return publish_file(native_path(path), write, true, error) == Publication::written;
}

namespace {
Publication publish_file(const std::filesystem::path& requested, const std::function<bool(std::FILE*)>& write,
                         bool overwrite, std::string* error) {
    static std::atomic<unsigned> serial{0};
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    std::error_code status_error;
    auto destination = std::filesystem::absolute(requested, status_error);
    if (status_error) {
        if (error) *error = "Cannot resolve output path: " + status_error.message();
        return Publication::failed;
    }
#if defined(_WIN32)
    destination = storage_path(destination);
#endif
    // A save over a symbolic link (apb.ini linked from a dotfiles folder, say) replaces what the link
    // points at, as an editor saves it: the rename put a plain file in the link's place, and the
    // linked file stopped changing.
    if (overwrite) {
        std::error_code link_error;
        if (std::filesystem::is_symlink(std::filesystem::symlink_status(destination, link_error))) {
            const auto target = std::filesystem::weakly_canonical(destination, link_error);
            if (link_error) {
                if (error) *error = "Cannot follow the link " + utf8_path(destination) + ": " + link_error.message();
                return Publication::failed;
            }
            destination = target;
        }
    }
    const auto status = overwrite ? std::filesystem::status(destination, status_error) : std::filesystem::symlink_status(destination, status_error);
    if (!overwrite && !status_error && std::filesystem::exists(status)) return Publication::exists;
    if ((status_error && status_error != std::errc::no_such_file_or_directory) ||
        (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))) {
        if (error) *error = "Not a regular output file: " + utf8_path(destination);
        return Publication::failed;
    }
    std::filesystem::path temporary;
    std::FILE* file = nullptr;
    for (int attempt = 0; attempt < 32 && !file; ++attempt) {
        temporary = destination.parent_path() /
                    (".qilin.tmp.save." + std::to_string(pid) + "." + std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
#ifdef _WIN32
        file = _wfopen(temporary.c_str(), L"wbx");
#else
        file = std::fopen(temporary.c_str(), "wbx");
#endif
        if (!file && errno != EEXIST) break;
    }
    if (!file) {
        if (error) *error = "Cannot create save file: " + std::string(std::strerror(errno));
        return Publication::failed;
    }
    bool ok = false;
    errno = 0;   // (what a failed write leaves here says why: a full drive, say)
    try {
        ok = write(file) && std::fflush(file) == 0 && std::ferror(file) == 0;
    } catch (...) {
        std::fclose(file);
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(file)) == 0;
#else
    if (ok) ok = sync_descriptor(fileno(file), true);
#endif
    if (std::fclose(file) != 0) ok = false;
    bool exists = false;
    std::string why = ok ? std::string() : "the data couldn't be written (" + std::string(std::strerror(errno ? errno : EIO)) + ")";
    if (ok) {
#ifdef _WIN32
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0);
        // A virus scanner, a search indexer or a sync client (OneDrive) briefly holding the
        // file it replaces makes the move fail with a sharing violation or access denied:
        // tried again for up to half a second before the save is given up.
        // A read-only file in the way (a save or settings file copied from a disc, an archive or
        // another PC keeps the attribute) is replaced as elsewhere, where a rename doesn't ask the
        // file it replaces: here it was refused for good, and every later save with it. The
        // attribute is put back if the file still can't be replaced.
        DWORD failure = 0, cleared = 0;
        for (int attempt = 0; attempt < 10; ++attempt) {
            ok = MoveFileExW(temporary.c_str(), destination.c_str(), flags) != 0;
            if (ok) break;
            failure = GetLastError();
            if (failure != ERROR_SHARING_VIOLATION && failure != ERROR_ACCESS_DENIED && failure != ERROR_LOCK_VIOLATION) break;
            if (failure == ERROR_ACCESS_DENIED) {   // (a file that stays read-only, or a folder: no wait will help)
                const DWORD attributes = GetFileAttributesW(destination.c_str());
                if (overwrite && !cleared && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) &&
                    !(attributes & FILE_ATTRIBUTE_DIRECTORY) && SetFileAttributesW(destination.c_str(), attributes & ~DWORD{FILE_ATTRIBUTE_READONLY})) {
                    cleared = attributes;
                    continue;
                }
                if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY))) break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!ok && cleared) (void)SetFileAttributesW(destination.c_str(), cleared);
        if (!ok) why = std::system_category().message(static_cast<int>(failure));
        if (!ok && !overwrite) {
            exists = failure == ERROR_FILE_EXISTS || failure == ERROR_ALREADY_EXISTS ||
                     GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES;
        }
#else
        ok = overwrite ? rename(temporary.c_str(), destination.c_str()) == 0 : publish_new(temporary, destination);
        if (!ok) why = std::strerror(errno);
        exists = !ok && !overwrite && errno == EEXIST;
        if (ok) {
            const auto parent = destination.has_parent_path() ? destination.parent_path() : std::filesystem::path(".");
            const int directory = open(parent.c_str(), O_RDONLY | O_DIRECTORY);
            if (directory >= 0) { (void)sync_descriptor(directory, false); close(directory); }
        }
#endif
    }
    if (!ok) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (!exists && error) *error = "Could not save " + utf8_path(destination) + (why.empty() ? std::string() : ": " + why);
    }
    return ok ? Publication::written : exists ? Publication::exists : Publication::failed;
}
} // namespace

static bool keep_eeprom_copy_impl(const std::string& eeprom_path, const Eeprom::Bytes& bytes, std::string* error, bool prune);
namespace {
std::vector<std::string> copy_names(const std::string& eeprom_path);
std::string history_folder(const std::string& eeprom_path);
std::string join(const std::string& folder, const std::string& name);

// Moves a damaged save aside as <file>.damaged (the one before it replaced): kept for recovery,
// out of the way of the saves to come. True if it isn't there any more.
bool set_aside(const std::string& path) {
    std::error_code ec;
    const auto file = native_path(path);
    if (!std::filesystem::exists(std::filesystem::symlink_status(file, ec))) return !ec;
    const auto aside = native_path(path + ".damaged");
    std::filesystem::remove(aside, ec);
    ec.clear();
    std::filesystem::rename(file, aside, ec);
    return !ec;
}
}  // namespace

Eeprom::Loaded Eeprom::load(Bytes& bytes) {
    wait_written();
    const std::lock_guard io(io_);   // (error_ too: the writer sets it only under io_)
    error_.clear();
    have_saved_ = repair_ = unread_ = false;
    writable_ = true;
    last_attempt_ = 0;
    Loaded result = Loaded::primary;
    if (const auto primary_read = read_held_eeprom(path_, bytes, true); primary_read != ReadResult::whole) {
        const auto backup_read = read_held_eeprom(path_ + ".bak", bytes, true);
        if (backup_read == ReadResult::whole) {
            result = Loaded::backup;
            // Held, the primary is whole and newer than the backup: it was taken for damaged, and
            // the next saves wrote over it, the last high scores with it.
            if (primary_read == ReadResult::held) {
                unread_ = true;
                error_ = "eeprom.bin is being used by another program (a virus scanner, a cloud folder or a backup, say): this is the save "
                         "before it. Close that program and start APB again for the newest high scores; they are kept";
            } else {
                repair_ = true;
            }
        } else if (primary_read == ReadResult::held || backup_read == ReadResult::held) {
            writable_ = false;
            error_ = "The high scores are being used by another program (a virus scanner, a cloud folder or a backup, say) and can't be read: "
                     "they are kept as they are and nothing is saved. Close that program and start APB again";
            return Loaded::invalid;
        } else {
            std::error_code ec;
            const bool primary = std::filesystem::exists(native_path(path_), ec);
            const bool primary_error = static_cast<bool>(ec);
            ec.clear();
            const bool backup = std::filesystem::exists(native_path(path_ + ".bak"), ec);
            const bool exists = primary || backup || primary_error || static_cast<bool>(ec);
            // Both damaged, but the history keeps the EEPROM as earlier starts found it: the newest
            // whole copy comes back, and the damaged files go aside (.damaged), where saving stopped
            // for good until the player repaired them by hand.
            if (exists && !primary_error && !ec) {
                const auto names = copy_names(path_);
                for (auto name = names.rbegin(); name != names.rend(); ++name) {
                    Bytes copy{};
                    if (!read_eeprom(join(history_folder(path_), *name), copy)) continue;
                    if (!set_aside(path_) || !set_aside(path_ + ".bak")) break;
                    bytes = copy;
                    saved_ = copy;
                    have_saved_ = true;
                    repair_ = true;
                    error_ = "The EEPROM and its backup were damaged: the high scores of the last good start were put back "
                             "(the damaged files are kept as eeprom.bin.damaged)";
                    return Loaded::history;
                }
            }
            writable_ = !exists;
            unread_ = !exists;   // (one that turns up later, its drive away at the start, joins the history before it is replaced)
            if (exists) error_ = "EEPROM files are incomplete or unreadable; saves disabled to preserve them. Repair or move them aside, then restart";
            return exists ? Loaded::invalid : Loaded::fresh;
        }
    }
    saved_ = bytes;
    have_saved_ = true;
    return result;
}

bool Eeprom::poll(const Bytes& bytes, std::uint64_t milliseconds) {
    if (milliseconds - last_attempt_ < 5000) return true;
    last_attempt_ = milliseconds;
    return save(bytes);
}

bool Eeprom::save(const Bytes& bytes) {
    wait_written();
    write_posted();
    const WriteRunning running;
    return write(bytes);
}

// The primary that couldn't be read at the start goes into the history before anything replaces it.
bool Eeprom::take_in_newer() {
    Bytes newer{};
    std::string why;
    switch (read_held_eeprom(path_, newer, false)) {
    case ReadResult::held:
        set_error("The high scores aren't saved yet: eeprom.bin is still being used by another program. Close that program");
        return false;
    case ReadResult::whole:
        if (!keep_eeprom_copy_impl(path_, newer, &why, true)) {
            set_error(std::move(why));
            return false;
        }
        break;
    case ReadResult::damaged: repair_ = true; break;
    }
    unread_ = false;
    return true;
}

bool Eeprom::write(const Bytes& bytes) {
    const std::lock_guard io(io_);
    if (!writable_) return false;
    if (have_saved_ && bytes == saved_ && !repair_) return true;
    if (unread_ && !take_in_newer()) return false;
    // Back up only a complete primary. A damaged primary must never
    // overwrite the backup we just recovered from.
    Bytes previous;
    std::string why;
    auto primary = read_held_eeprom(path_, previous, false);
    if (primary == ReadResult::held && have_saved_) previous = saved_, primary = ReadResult::whole;   // (what is in it)
    if (primary == ReadResult::whole && !replace(path_ + ".bak", previous, &why)) {
        set_error(std::move(why));
        return false;
    }
    if (!replace(path_, bytes, &why)) {
        set_error(std::move(why));
        return false;
    }
    saved_ = bytes;
    have_saved_ = true;
    repair_ = false;
    return true;
}

void Eeprom::set_error(std::string why) {
    const std::lock_guard hold(error_lock_);
    error_ = std::move(why);
}

std::string Eeprom::error() const {
    const std::lock_guard hold(error_lock_);
    return error_;
}

// The game's frame used to make poll's write itself: two files each synced to the disk (and on Windows written
// through, retried for up to half a second while a scanner holds one), every five seconds while the board's EEPROM
// changes, which is in play (its audits and high scores). The frame now hands the bytes over and goes on.
bool Eeprom::poll_in_background(const Bytes& bytes, std::uint64_t milliseconds) {
    if (milliseconds - last_attempt_ < 5000) return background_ok_.load();
    last_attempt_ = milliseconds;
    // The answer to give is the writes' before these bytes: a quick failure of this one was answered
    // here or by the next poll, by chance (and failed the test of it in CI now and then).
    const bool ok = background_ok_.load();
    bool here = false;
    {
        const std::lock_guard queue(queue_);
        if (!thread_.joinable()) {
            try {
                if (refuse_thread.load()) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
                thread_ = std::thread([this] { writer(); });
            } catch (const std::system_error&) {   // no thread to be had: written here, as before there was one
                here = true;
            }
        }
        if (!here && !pending_) write_posted();   // (a crash waits for it: settle_writes)
        if (!here) pending_ = bytes;   // (newer bytes replace ones not yet taken: only the latest state matters)
    }
    if (here) {
        background_ok_.store(write(bytes));
        return background_ok_.load();
    }
    wake_.notify_one();
    return ok;
}

void Eeprom::writer() {
    for (;;) {
        Bytes bytes;
        {
            std::unique_lock queue(queue_);
            wake_.wait(queue, [this] { return pending_.has_value() || stop_; });
            if (!pending_) return;   // stopping, with nothing left to write
            bytes = *pending_;
            pending_.reset();
            busy_ = true;
        }
        {
            const WriteRunning running;
            background_ok_.store(write(bytes));
        }
        {
            const std::lock_guard queue(queue_);
            busy_ = false;
        }
        idle_.notify_all();
    }
}

void Eeprom::wait_written() {
    std::unique_lock queue(queue_);
    idle_.wait(queue, [this] { return !pending_ && !busy_; });
}

Eeprom::~Eeprom() {
    {
        const std::lock_guard queue(queue_);
        stop_ = true;
    }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void Worker::post(std::function<void()> job) {
    if (!job) return;
    {
        const std::lock_guard hold(mutex_);
        if (!thread_.joinable()) {
            try {
                thread_ = std::thread([this] { run(); });
            } catch (const std::system_error&) {
                thread_ = std::thread();   // (no thread to be had: the job runs here, as it did before there was one)
            }
        }
        if (thread_.joinable()) {
            write_posted();
            jobs_.push_back(std::move(job));
            job = nullptr;
        }
    }
    if (!job) {
        wake_.notify_one();
        return;
    }
    try {
        job();
    } catch (...) {
    }
}

void Worker::run() {
    std::unique_lock hold(mutex_);
    for (;;) {
        wake_.wait(hold, [this] { return !jobs_.empty() || stop_; });
        if (jobs_.empty()) return;   // stopping, with nothing left to run
        std::function<void()> job = std::move(jobs_.front());
        jobs_.pop_front();
        busy_ = true;
        hold.unlock();
        {
            const WriteRunning running;
            try {
                job();
            } catch (...) {
            }
        }
        job = nullptr;   // (what it holds let go of off the lock too)
        hold.lock();
        busy_ = false;
        if (jobs_.empty()) idle_.notify_all();
    }
}

void Worker::wait() {
    std::unique_lock hold(mutex_);
    idle_.wait(hold, [this] { return jobs_.empty() && !busy_; });
}

Worker::~Worker() {
    {
        const std::lock_guard hold(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
}

// ---- The EEPROM's history ----------------------------------------------------
namespace {
constexpr std::size_t history_kept = 5;
constexpr std::size_t stamp_digits = 20;   // microseconds since 1970, zero-filled: names sort by time

std::string history_folder(const std::string& eeprom_path) { return eeprom_path + ".history"; }
std::string beside(const std::string& eeprom_path, const char* name) {
    const auto folder = native_path(eeprom_path).parent_path() / name;
    const auto text = folder.u8string();
    return std::string(text.begin(), text.end());
}
// A copy's name and nothing else: twenty digits and ".bin" (so a request
// can't name a file anywhere else).
std::optional<uint64_t> copy_time(std::string_view name) {
    if (name.size() != stamp_digits + 4 || name.substr(stamp_digits) != ".bin") return std::nullopt;
    const auto end = name.data() + stamp_digits;
    uint64_t ticks = 0;
    const auto result = std::from_chars(name.data(), end, ticks);
    return result.ec == std::errc{} && result.ptr == end ? std::optional{ticks} : std::nullopt;
}
std::string join(const std::string& folder, const std::string& name) {
#ifdef _WIN32
    return folder + '\\' + name;
#else
    return folder + '/' + name;
#endif
}
// The complete copies' names, oldest first.
std::vector<std::string> copy_names(const std::string& eeprom_path) {
    std::vector<std::string> names;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(native_path(history_folder(eeprom_path)), ec), end; !ec && it != end; it.increment(ec)) {
        std::string text = utf8_path(it->path().filename());
        std::error_code inspect;
        if (copy_time(text) && it->is_regular_file(inspect) && it->file_size(inspect) == std::tuple_size_v<Eeprom::Bytes> && !inspect)
            names.push_back(std::move(text));
    }
    std::ranges::sort(names);
    return names;
}
}  // namespace

static void trim_history(const std::string& eeprom_path, const std::vector<std::string>& names) {
    const std::string folder = history_folder(eeprom_path);
    std::error_code ec;
    for (std::size_t i = 0; i + history_kept < names.size(); ++i) std::filesystem::remove(native_path(join(folder, names[i])), ec);
}

static bool keep_eeprom_copy_impl(const std::string& eeprom_path, const Eeprom::Bytes& bytes, std::string* error, bool prune) {
    if (error) error->clear();
    const std::string folder = history_folder(eeprom_path);
    auto names = copy_names(eeprom_path);
    Eeprom::Bytes newest{};
    if (!names.empty() && read_eeprom(join(folder, names.back()), newest) && newest == bytes) return true;   // nothing new to keep
    std::error_code ec;
    std::filesystem::create_directories(native_path(folder), ec);
    if (ec) {
        if (error) *error = "Could not create the high scores' history folder: " + ec.message();
        return false;
    }
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    uint64_t ticks = static_cast<uint64_t>(std::max<int64_t>(now, 0));
    if (!names.empty()) {
        const auto newest_tick = *copy_time(names.back());
        if (newest_tick == std::numeric_limits<uint64_t>::max()) {
            if (error) *error = "The high scores' history has no later timestamp";
            return false;
        }
        ticks = std::max(ticks, newest_tick + 1);
    }
    char stamp[stamp_digits + 1];
    std::snprintf(stamp, sizeof stamp, "%020llu", static_cast<unsigned long long>(ticks));
    const std::string name = std::string(stamp) + ".bin";
    if (!replace(join(folder, name), bytes, error)) return false;
    names.push_back(name);
    if (prune) trim_history(eeprom_path, names);
    return true;
}

bool keep_eeprom_copy(const std::string& eeprom_path, const Eeprom::Bytes& bytes, std::string* error) {
    return keep_eeprom_copy_impl(eeprom_path, bytes, error, true);
}

std::vector<EepromCopy> eeprom_copies(const std::string& eeprom_path) {
    std::vector<EepromCopy> out;
    const auto names = copy_names(eeprom_path);
    for (auto it = names.rbegin(); it != names.rend(); ++it) {
        const auto seconds = static_cast<std::time_t>(*copy_time(*it) / 1000000);
        std::tm calendar{};
        // (The computer's own time, as the player knows it.)
#ifdef _WIN32
        const bool valid = localtime_s(&calendar, &seconds) == 0;
#else
        const bool valid = localtime_r(&seconds, &calendar) != nullptr;
#endif
        char label[64]{};
        if (valid) std::strftime(label, sizeof label, "%Y-%m-%d %H:%M:%S", &calendar);
        out.push_back({*it, label[0] ? label : "Unknown date"});
    }
    return out;
}

bool request_eeprom_restore(const std::string& eeprom_path, const std::string& file, std::string* error) {
    Eeprom::Bytes bytes{};
    if (!copy_time(file) || !read_eeprom(join(history_folder(eeprom_path), file), bytes)) {
        if (error) *error = "That copy of the high scores is missing or incomplete";
        return false;
    }
    return replace(beside(eeprom_path, "restore-save.txt"), file + "\n", error);
}

std::string pending_eeprom_restore(const std::string& eeprom_path) {
    std::ifstream in(native_path(beside(eeprom_path, "restore-save.txt")), std::ios::binary);
    std::string name;
    if (!in || !std::getline(in, name)) return {};
    if (name.starts_with("\xEF\xBB\xBF")) name.erase(0, 3);
    if (name.ends_with('\r')) name.pop_back();
    return copy_time(name) ? name : std::string();
}

bool cancel_eeprom_restore(const std::string& eeprom_path, std::string* error) {
    if (error) error->clear();
    std::error_code ec;
    std::filesystem::remove(native_path(beside(eeprom_path, "restore-save.txt")), ec);
    if (ec && error) *error = "The request to put the high scores back couldn't be removed: " + ec.message();
    return !ec;
}

Restore apply_eeprom_restore(const std::string& eeprom_path, std::string* error) {
    if (error) error->clear();
    const auto request = native_path(beside(eeprom_path, "restore-save.txt"));
    std::error_code ec;
    const bool requested = std::filesystem::exists(request, ec);
    if (ec) {
        if (error) *error = "Could not inspect the high scores' restore request: " + ec.message();
        return Restore::failed;
    }
    if (!requested) return Restore::none;
    std::string why;
    {
        // Closed before the request is removed: Windows won't delete an open
        // file. One line; a Windows editor may have put a UTF-8 byte-order
        // mark before it and CR LF after.
        std::string name;
        {
            std::ifstream in(request, std::ios::binary);
            name.resize(64);
            in.read(name.data(), static_cast<std::streamsize>(name.size()));
            name.resize(static_cast<std::size_t>(in.gcount()));
            if (in.bad() || !in.eof()) name.clear();
        }
        if (name.starts_with("\xEF\xBB\xBF")) name.erase(0, 3);
        if (name.ends_with('\n')) name.pop_back();
        if (name.ends_with('\r')) name.pop_back();
        Eeprom::Bytes chosen{}, present{};
        if (!copy_time(name)) why = "the request doesn't name a copy";
        else if (!read_eeprom(join(history_folder(eeprom_path), name), chosen)) why = "the copy " + name + " is missing or incomplete";
        // Keep the current scores before replacement. Prune only after success.
        else if (const auto now = read_held_eeprom(eeprom_path, present, true); now == ReadResult::held)
            why = "eeprom.bin is being used by another program; close it and choose the copy again";
        else if (now == ReadResult::whole && !keep_eeprom_copy_impl(eeprom_path, present, &why, false)) { if (why.empty()) why = "the present high scores couldn't be kept"; }
        else if (!replace(eeprom_path, chosen, &why)) { if (why.empty()) why = "the EEPROM couldn't be written"; }
    }
    if (why.empty()) {
        trim_history(eeprom_path, copy_names(eeprom_path));
        // The request must go: left there (a sync client or a scanner holding it), the next start
        // would put the same copy back again, over the high scores made since.
        if (!std::filesystem::remove(request, ec) && ec) {
            std::error_code renamed;
            std::filesystem::rename(request, native_path(beside(eeprom_path, "restore-save.done.txt")), renamed);
            if (renamed && !replace(utf8_path(request), std::string_view{}, nullptr) && error)
                *error = "The earlier high scores were put back, but the request " + utf8_path(request) +
                         " couldn't be removed: delete it, or the next start puts them back again";
        }
        return Restore::done;
    }
    // Set aside, so the next start plays what is there instead of failing here again.
    const auto failed = native_path(beside(eeprom_path, "restore-save.failed.txt"));
    std::filesystem::remove(failed, ec);
    std::filesystem::rename(request, failed, ec);
    if (ec) std::filesystem::remove(request, ec);
    if (error) *error = "The earlier high scores couldn't be put back: " + why;
    return Restore::failed;
}
namespace {
// The lock files this process holds (one, in a game): kept so unlock_folder can let them go.
std::mutex g_held_mutex;
#ifdef _WIN32
std::vector<HANDLE> g_held;
#else
std::vector<int> g_held;
#endif
}  // namespace

int remove_stale_temporaries(const std::string& folder) {
    if (!valid_path(folder)) return 0;
#ifdef _WIN32
    const std::string mine = ".qilin.tmp.save." + std::to_string(_getpid()) + ".";
#else
    const std::string mine = ".qilin.tmp.save." + std::to_string(static_cast<int>(getpid())) + ".";
#endif
    // ".qilin.tmp.save.<digits>.<digits>", as replace names them, and nothing else.
    const auto temporary = [&](const std::string& name) {
        constexpr std::string_view prefix = ".qilin.tmp.save.";
        if (!name.starts_with(prefix) || name.starts_with(mine)) return false;
        const auto rest = std::string_view(name).substr(prefix.size());
        const auto dot = rest.find('.');
        const auto digits = [](std::string_view text) {
            return !text.empty() && text.find_first_not_of("0123456789") == std::string_view::npos;
        };
        return dot != std::string_view::npos && digits(rest.substr(0, dot)) && digits(rest.substr(dot + 1));
    };
    // An F9 capture's own staging file (capture.cpp: ".qilin-capture-<tick>-<n>.part" in captures),
    // megabytes each, was never matched: one cut short by a crash stayed for good.
    const auto capture_part = [](const std::string& name) {
        constexpr std::string_view prefix = ".qilin-capture-", suffix = ".part";
        if (!name.starts_with(prefix) || !name.ends_with(suffix) || name.size() <= prefix.size() + suffix.size()) return false;
        const auto rest = std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - suffix.size());
        const auto dash = rest.find('-');
        return dash != std::string_view::npos && dash > 0 && dash + 1 < rest.size() &&
               rest.substr(0, dash).find_first_not_of("0123456789") == std::string_view::npos &&
               rest.substr(dash + 1).find_first_not_of("0123456789") == std::string_view::npos;
    };
    int removed = 0;
    std::vector<std::filesystem::path> folders{native_path(folder)};
    for (std::size_t i = 0; i < folders.size(); ++i) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folders[i], ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code type_error;
            const auto type = it->symlink_status(type_error).type();
            if (type_error) continue;
            if (type == std::filesystem::file_type::directory && i == 0) {
                folders.push_back(it->path());   // (one level down: captures, the history)
            } else if (type == std::filesystem::file_type::regular &&
                       (temporary(utf8_path(it->path().filename())) || capture_part(utf8_path(it->path().filename())))) {
                std::error_code removing;
                if (std::filesystem::remove(it->path(), removing)) ++removed;
            }
        }
    }
    return removed;
}

bool lock_folder(const std::string& folder, const char* name, unsigned wait_ms, std::string* error) {
    if (!valid_path(folder)) return true;   // (no data folder: nothing to share)
    const std::filesystem::path path = native_path(folder) / name;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    for (;;) {
#ifdef _WIN32
        // No sharing: a second open fails with a sharing violation while this handle lives (to unlock_folder or the process's end).
        // Deleted when the handle closes (on unlock, or by Windows when the process ends, however it ends), so
        // no .lock is left in the folder after the game for a player to take as a sign it didn't close properly.
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            const std::lock_guard lock(g_held_mutex);
            g_held.push_back(h);
            return true;
        }
        const DWORD code = GetLastError();
        // (Access denied or delete pending is also the last copy's lock still being deleted, held a
        // moment by a virus scanner or the indexer as that copy closed: tried again within the wait,
        // not taken at once for a folder that can't be locked, the game then running unlocked.
        // From BillyHatcher--QilinRecomp.)
        const bool deleting = (code == ERROR_ACCESS_DENIED || code == ERROR_DELETE_PENDING) && std::chrono::steady_clock::now() < until;
        if (code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION && !deleting) {
            if (error) *error = utf8_path(path) + " can't be opened (error " + std::to_string(code) + "): another copy of the game won't be noticed";
            return true;
        }
#else
        const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd < 0) {
            if (error) *error = utf8_path(path) + " can't be opened (" + std::strerror(errno) + "): another copy of the game won't be noticed";
            return true;
        }
        if (flock(fd, LOCK_EX | LOCK_NB) == 0) {   // (the descriptor stays open, and locked, to unlock_folder or the process's end)
            const std::lock_guard lock(g_held_mutex);
            g_held.push_back(fd);
            return true;
        }
        const int code = errno;
        close(fd);
        if (code != EWOULDBLOCK) {
            if (error) *error = utf8_path(path) + " can't be locked (" + std::strerror(code) + "): another copy of the game won't be noticed";
            return true;
        }
#endif
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

void unlock_folder() {
    const std::lock_guard lock(g_held_mutex);
#ifdef _WIN32
    for (const HANDLE h : g_held) CloseHandle(h);   // (each lock file goes with its handle: delete on close)
#else
    for (const int fd : g_held) close(fd);
#endif
    g_held.clear();
}
} // namespace qilin::persist
