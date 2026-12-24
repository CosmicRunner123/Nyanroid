#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/file_source.hpp"
#include "nyan/ig/iga_archive.hpp"
#include "nyan/ig/pe_image.hpp"

namespace nyan::ig {

// The four Flowers games, each told by its plugin/Script.dll (the game logic, which differs in every
// volume; the other plugins are the same files in all four).
enum class Volume {
    Printemps,  // Flowers - Le Volume Sur Printemps (2014)
    Ete,        // Flowers - Le Volume Sur Ete (2015)
    Automne,    // Flowers - Le Volume Sur Automne (2016)
    Hiver,      // Flowers - Le Volume Sur Hiver (2017)
};

const char* volumeName(Volume volume);

// Which volume a Script.dll is, by its PE timestamp: the GOG English releases' builds (Printemps
// 2014-03-29, Ete 2015-03-25, Automne 2016-05-02, Hiver 2017-08-24). nullopt for any other build.
std::optional<Volume> identifyScriptDll(const PeImage& script);

// True if the folder holds a Flowers game: script.iga, an IGA0 archive, beside plugin/Script.dll.
bool isGameFolder(const GameFolder& folder, const std::vector<std::string>& names);

// What GameFiles::open gives for an entry read ahead: its bytes in memory, shared.
class HeldFile final : public RandomAccessFile {
public:
    HeldFile(std::shared_ptr<const Bytes> bytes, std::shared_ptr<const void> facts)
        : bytes_(std::move(bytes)), facts_(std::move(facts)) {}
    uint64_t size() const override { return bytes_->size(); }
    // The same bounds test as an entry's own file (iga_archive.cpp).
    void readAt(uint64_t offset, void* dst, size_t length) const override;
    const std::shared_ptr<const Bytes>& bytes() const { return bytes_; }
    const std::shared_ptr<const void>& facts() const { return facts_; }  // null: prefetch() was given no `inspect`

private:
    std::shared_ptr<const Bytes> bytes_;
    std::shared_ptr<const void> facts_;
};

// A sound file's facts for Sound.dll's open (ops_sound.cpp), as GameFiles::prefetch's `inspect`.
std::shared_ptr<const void> inspectOgg(const Bytes& data);

// A Flowers game folder: its archives and its Script.dll.
class GameFiles {
public:
    // Opens every .iga in the folder. Throws nyan::Error if one is not an IGA archive.
    explicit GameFiles(std::unique_ptr<GameFolder> folder);
    ~GameFiles();  // waits for a read-ahead in progress
    GameFiles(const GameFiles&) = delete;
    GameFiles& operator=(const GameFiles&) = delete;

    const GameFolder& folder() const { return *folder_; }
    const std::vector<std::unique_ptr<IgaArchive>>& archives() const { return archives_; }
    // The archive mounted under this folder name: Himorogi.dll's InitializeStream (0x1000a580) lists
    // the game folder, takes every file whose extension is ".iga" (any case) and mounts it at
    // "/data/<name before the extension>/"; mount names compare with case (0x1000cc00). A trailing
    // ".iga" in `name` is also accepted. nullptr if none.
    const IgaArchive* archive(std::string_view name) const;
    // plugin/Script.dll, read whole; nullopt if it is missing or not a PE32 file.
    const std::optional<PeImage>& scriptDll() const { return scriptDll_; }
    std::optional<Volume> volume() const { return volume_; }

    struct Found {
        const IgaArchive* archive = nullptr;
        const IgaEntry* entry = nullptr;
    };
    // A path as Script.dll names files ("system/<name>.bmp"), in the archives: OpenStream
    // (0x1000add0) reads "/data/" + path, the longest mount ("/data/<archive>/") takes the folder
    // and the archive looks the rest up comparing with _wcsicmp, which folds only A..Z (0x1001b3c0).
    // nullopt if no archive holds it.
    std::optional<Found> locate(std::string_view path) const;

    // Opens a file for reading as OpenStream's mode 1 does: the archives first, then the file on
    // disk under the game folder ("/boot/" + path). nullptr if neither has it. Safe to call from any thread for a
    // path the archives hold.
    std::shared_ptr<RandomAccessFile> open(std::string_view path) const;

    // Nyanroid's read-ahead (the PC has none; nothing it changes is seen but the time a read takes): the archive
    // entry `path` names is read whole on a background thread and kept in memory, so that a later open() of it
    // reads no storage. The bytes are the entry's, unscrambled, so whoever opens it reads exactly what the archive
    // gives. A path no archive holds, or an entry larger than a quarter of the budget, is not read ahead. An
    // open() of an entry being read waits for that read; one still queued is taken off the queue and read as usual.
    // Entries are let go, least recently opened first, beyond `budgetBytes` (prefetchBudget).
    // `inspect` looks the bytes over on that thread too, and what it gives is kept beside them (HeldFile::facts).
    using Inspect = std::shared_ptr<const void> (*)(const Bytes&);
    void prefetch(std::string_view path, Inspect inspect = nullptr) const;
    void setPrefetchBudget(size_t budgetBytes);
    // What the read-ahead holds now (bytes of entries read) and how many open() calls it served.
    size_t prefetchedBytes() const;
    uint64_t prefetchHits() const;

private:
    struct ReadAhead;
    ReadAhead& readAhead() const;

    std::unique_ptr<GameFolder> folder_;
    std::vector<std::unique_ptr<IgaArchive>> archives_;
    std::optional<PeImage> scriptDll_;
    std::optional<Volume> volume_;
    mutable std::unique_ptr<ReadAhead> readAhead_;  // made by the first prefetch(), under readAheadMake_
    // readAhead_'s object for open(), which the picture decode threads call: published once it is built.
    mutable std::atomic<ReadAhead*> readAheadShown_{nullptr};
    mutable std::mutex readAheadMake_;
    size_t prefetchBudget_ = size_t{64} << 20;
};

}  // namespace nyan::ig
