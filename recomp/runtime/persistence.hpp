#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace qilin::persist {
// A unique sibling temporary file, flushed to disk and atomically renamed.
// Failure before replacement leaves the previous destination intact.
bool replace(const std::string& path, std::span<const std::uint8_t> bytes, std::string* error = nullptr);
// A streaming writer uses the same checked publication without allocating the whole output.
bool replace_stream(const std::string& path, const std::function<bool(std::FILE*)>& write, std::string* error = nullptr);
inline bool replace(const std::string& path, std::string_view text, std::string* error = nullptr) {
    return replace(path, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}, error);
}

// Brings an older data folder's files into the current one: each file the
// current folder doesn't have is copied across, and only once every copy
// has succeeded are the copied originals removed (and the old folder, if that
// leaves it empty). Conflicting old files remain for recovery. Nothing is overwritten. False if a file couldn't be
// copied: then nothing has changed and the old folder is still complete.
// *moved gets how many files came across. The same folder by another name
// (a file system that ignores case) is left as it is.
bool adopt_folder(const std::string& from, const std::string& to, int* moved = nullptr, std::string* error = nullptr);

// The data folder held by this process to its end, through the lock file
// `name` in it: false while another process holds it, once wait_ms have
// passed (time for a copy that is closing to finish). Two copies of the game
// on one folder would write each other's high scores and settings over. A
// lock that can't be made at all (a read-only folder) doesn't stop the game:
// true, with *error saying why.
bool lock_folder(const std::string& folder, const char* name, unsigned wait_ms, std::string* error = nullptr);
// The temporaries a save left when the program writing it stopped before it
// was done (a crash, a power cut) in `folder` and the folders directly in it
// (captures, the EEPROM's history): any `.qilin.tmp.save.<pid>.<n>` not this
// process's. Only once the folder is locked (lock_folder): no other copy is
// writing there. How many were removed.
int remove_stale_temporaries(const std::string& folder);
// Lets go of the folders lock_folder took (for tests: the game holds its lock to its end).
// On Windows the lock file is deleted when let go, or when the process ends however it ends.
void unlock_folder();

// Jobs run in turn, in the order posted, on a thread of their own (started by the first), so a frame that
// saves a file (the settings changed by a key in play, an F9 capture) goes on while the disk is written.
// wait() returns once every job posted before it has run; the destructor runs what is left, then joins.
// A job reports its own failures; an exception leaving one is dropped, not the program.
class Worker {
public:
    Worker() = default;
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    ~Worker();
    void post(std::function<void()> job);
    void wait();
private:
    void run();
    std::mutex mutex_;
    std::condition_variable wake_, idle_;
    std::deque<std::function<void()>> jobs_;
    bool busy_ = false, stop_ = false;
    std::thread thread_;
};

class Eeprom {
public:
    using Bytes = std::array<std::uint8_t, 512>;
    // As if the system had no thread for the background writer (tests).
    static inline std::atomic<bool> refuse_thread{false};
    enum class Loaded { fresh, primary, backup, invalid, history };   // history: both damaged, the newest history copy put back
    explicit Eeprom(std::string path) : path_(std::move(path)) {}
    Eeprom(const Eeprom&) = delete;
    Eeprom& operator=(const Eeprom&) = delete;
    ~Eeprom();   // a write handed to the background is finished first
    Loaded load(Bytes& bytes);
    // At most one write attempt per five seconds, and only if changed.
    bool poll(const Bytes& bytes, std::uint64_t milliseconds);
    // poll for the game's frame: the write (a backup and the save, each synced to the disk, 10 to 150 ms on a hard
    // disk) is made on a thread of its own, so the frame doesn't wait for it. False once a write handed over has
    // failed (error() says why), until one succeeds.
    bool poll_in_background(const Bytes& bytes, std::uint64_t milliseconds);
    // Waits for a write handed to the background (save and the destructor do).
    void wait_written();
    bool save(const Bytes& bytes);   // at once (after any background write, so the newest bytes are the last written)
    [[nodiscard]] std::string error() const;
private:
    bool write(const Bytes& bytes);   // under io_
    void set_error(std::string why);
    void writer();
    bool take_in_newer();   // under io_: a primary held at the start, now in the history (false: not yet)

    std::string path_, error_;   // error_ under error_lock_ once the writer has started
    mutable std::mutex error_lock_;
    std::mutex io_;              // a write's files and the state below
    Bytes saved_{};
    bool have_saved_ = false;
    bool repair_ = false;
    bool unread_ = false;        // the primary was held by another program at load: read, and kept, before it is replaced
    bool writable_ = true;
    std::uint64_t last_attempt_ = 0;
    // The background writer (poll_in_background): the newest bytes asked for, under queue_.
    std::mutex queue_;
    std::condition_variable wake_, idle_;
    std::optional<Bytes> pending_;
    bool busy_ = false, stop_ = false;
    std::atomic<bool> background_ok_{true};
    std::thread thread_;
};

// The EEPROM's history: its five latest earlier states, in the folder
// <eeprom>.history beside it, each named by its time. Mario Kart: Double
// Dash!!'s save history, for a board whose one save is written every few
// seconds: a copy is kept of the EEPROM as each run found it (before that run
// writes anything), not of every write, and only when it differs from the
// newest copy. A copy chosen in the menu is put back at the next start,
// before the EEPROM is loaded: the request is one line, the copy's file
// name, in restore-save.txt beside the EEPROM.
struct EepromCopy {
    std::string file;    // its name in the history folder
    std::string label;   // its time, the computer's own: "2026-12-03 21:15:02"
};
bool keep_eeprom_copy(const std::string& eeprom_path, const Eeprom::Bytes& bytes, std::string* error = nullptr);
[[nodiscard]] std::vector<EepromCopy> eeprom_copies(const std::string& eeprom_path);   // newest first
bool request_eeprom_restore(const std::string& eeprom_path, const std::string& file, std::string* error = nullptr);
// A request made and not yet carried out: the copy's file name, or empty.
[[nodiscard]] std::string pending_eeprom_restore(const std::string& eeprom_path);
// Takes back a request made in the menu (a copy chosen by mistake): true if there's none now.
bool cancel_eeprom_restore(const std::string& eeprom_path, std::string* error = nullptr);
// none: no request. done: the copy is the EEPROM now, and what was there is
// in the history. failed: *error says why; the request is set aside as
// restore-save.failed.txt so the next start doesn't stop at it again, and the
// EEPROM is as it was.
enum class Restore { none, done, failed };
Restore apply_eeprom_restore(const std::string& eeprom_path, std::string* error = nullptr);
} // namespace qilin::persist
