#pragma once
#include <array>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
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

class Eeprom {
public:
    using Bytes = std::array<std::uint8_t, 512>;
    enum class Loaded { fresh, primary, backup, invalid, history };   // history: both damaged, the newest history copy put back
    explicit Eeprom(std::string path) : path_(std::move(path)) {}
    Loaded load(Bytes& bytes);
    // At most one write attempt per five seconds, and only if changed.
    bool poll(const Bytes& bytes, std::uint64_t milliseconds);
    bool save(const Bytes& bytes);
    [[nodiscard]] const std::string& error() const { return error_; }
private:
    std::string path_, error_;
    Bytes saved_{};
    bool have_saved_ = false;
    bool repair_ = false;
    bool writable_ = true;
    std::uint64_t last_attempt_ = 0;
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
