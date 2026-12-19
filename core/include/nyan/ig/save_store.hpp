#pragma once

// Where the games' own files go: save/config.dat and save/savedataNN.dat, named as Script.dll names them
// (L"save/config.dat" sh 0x1006e9dc, sp 0x10063890, se 0x1006797c, sa 0x100688f0; L"save/savedata%02d.dat" sh
// 0x1006ecac, sp 0x10063b08, se 0x10067c4c, sa 0x10068bc0). On the PC they are files under the game folder,
// opened through Himorogi's OpenStream (mode 1 read, mode 2 write; private notes innocentgrey-trace/save-format.md
// 2). Nyanroid keeps them in a store the front end chooses: memory for nyan-cli and the tests, a folder for the
// app.

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"

namespace nyan::ig {

// The store's interface. Names are the DLL's relative ones ("save/config.dat").
class SaveStore {
public:
    virtual ~SaveStore() = default;
    // The whole file (OpenStream mode 1, Size, Read); nullopt when there is none.
    virtual std::optional<Bytes> read(const std::string& name) const = 0;
    // Replaces the file with `data` (OpenStream mode 2, Write, CloseStream). False when it could not be written
    // (the DLL's callers go on as if it had been: e.g. the save screen's YES, sh 10018cb7).
    virtual bool write(const std::string& name, const Bytes& data) = 0;
    // The file is there (OpenStream mode 1 opens it).
    virtual bool exists(const std::string& name) const = 0;
    // Deletes the file (Nyanroid's own files only: no DLL deletes a save; the session's resume file). False when
    // there was none or it could not be deleted.
    virtual bool remove(const std::string& name) = 0;
};

// Files kept in memory for as long as the store lives (nyan-cli boot / playall, the tests).
class MemorySaveStore final : public SaveStore {
public:
    std::optional<Bytes> read(const std::string& name) const override;
    bool write(const std::string& name, const Bytes& data) override;
    bool exists(const std::string& name) const override;
    bool remove(const std::string& name) override;
    // Everything written so far, by name.
    const std::map<std::string, Bytes>& files() const { return files_; }

private:
    std::map<std::string, Bytes> files_;
};

// Files in one folder, flat: "save/config.dat" is <dir>/config.dat. A name outside "save/" or with another folder
// in it is refused (read nullopt, write false). The folder is made on the first write; a write goes to a
// temporary file first and is renamed over the old one, so a failed write leaves the old file whole.
class DirectorySaveStore final : public SaveStore {
public:
    explicit DirectorySaveStore(std::filesystem::path dir);
    std::optional<Bytes> read(const std::string& name) const override;
    bool write(const std::string& name, const Bytes& data) override;
    bool exists(const std::string& name) const override;
    bool remove(const std::string& name) override;
    const std::filesystem::path& directory() const { return dir_; }

private:
    // <dir>/<name without "save/">; empty for a name the store does not take.
    std::filesystem::path pathOf(const std::string& name) const;
    std::filesystem::path dir_;
};

// GetLocalTime's fields the save writers keep (blob + size - 0xc: year, month, day, hour, minute, second as u16;
// wDayOfWeek and wMilliseconds dropped; sh 10018c31.., screen-save-load.md 4.7).
struct SaveDate {
    uint16_t year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
};
// The host's local time now, as GetLocalTime gives it.
SaveDate hostLocalTime();

}  // namespace nyan::ig
