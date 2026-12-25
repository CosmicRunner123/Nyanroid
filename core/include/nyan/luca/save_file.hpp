#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/save_info.hpp"

namespace nyan::luca {

// A save is three files named by its number: data001.dat (the content), data001.info (what the menu shows, see
// save_info.hpp) and data001.thm (the picture for the menu, a PNG).
namespace save_number {
constexpr int kSystem = 0;       // what all saves share (system_data.hpp); has no picture
constexpr int kFirstSlot = 1;
constexpr int kLastSlot = 200;
constexpr int kQuick = 201;
constexpr int kEmergency = 202;  // made just before the exe gives up because the graphics card is gone
// Kanon.exe also has a 255 for a collection of voices, which it never gets to write.
}  // namespace save_number

std::string saveContentName(int number);  // "data001.dat"
std::string saveInfoName(int number);     // "data001.info"
std::string savePictureName(int number);  // "data001.thm"

// The content's container: "SAVEDATA", 0, u64 check value of the rest, the rest. Slots are packed (an LZW container,
// lzw.hpp), the system data is written as it is.
Bytes packSaveFile(ByteSpan content, bool compress);
// Nothing if this is not such a file or the check value does not fit (Kanon.exe 0x14028b430, CARTAGRA.exe 0x1402ee7a0).
std::optional<Bytes> unpackSaveFile(ByteSpan file);

// What is in a slot, in the order of the file. The parts themselves are the business of those who write them with
// SaveWriter: the script machine a state, the tasks theirs.
struct SlotContent {
    std::string version;         // of the game ("1.0.0.0"). Kanon.exe has none; nothing compares it
    Bytes state;                 // where the game is: scripts, variables, screen, sound, tasks
    std::vector<Bytes> undo;     // states the player can go back to, the newest first (Kanon.exe up to 30, CARTAGRA.exe 100)
    std::vector<Bytes> history;  // states of the messages in the log, the newest first (up to 500)
    // What tasks add. Of all of them only the title menu does: a string, empty as long as no page of it is remembered,
    // else the page's name, followed by its row and column as u8.
    Bytes tasks = {0};
};
// Kanon.exe in 0x1401e32f0 (0x140204150 the undo states, 0x140203460 the history), CARTAGRA.exe 0x140248200.
// Every state must begin with its length as u16, which counts itself.
Bytes writeSlotContent(const SlotContent& content, bool withVersion);
// Kanon.exe 0x1401e1fb0 (0x1402043d0, 0x140203680), CARTAGRA.exe 0x140246de0. States that don't fit are left out.
SlotContent readSlotContent(ByteSpan content, bool withVersion);

// Where the files are. The games keep them, and config.dat, under their bare names in Steam's remote storage
// (Kanon.exe calls it through 0x140bd16c8, CARTAGRA.exe through 0x140c148f0); config2.dat alone is a file in the
// user's own folder. The exes have a second way, with local files, that Kanon never takes and Cartagra only on its
// developers' machines.
class SaveStorage {
public:
    virtual ~SaveStorage() = default;
    virtual Bytes read(const std::string& name) const = 0;  // empty if there is no such file
    virtual bool write(const std::string& name, ByteSpan data) = 0;
    virtual bool exists(const std::string& name) const = 0;
    virtual bool remove(const std::string& name) = 0;
};

// One folder. A file is written beside the old one and takes its place when it is whole, so a failed write leaves the
// old one as it was. Names with a folder in them are refused.
class FolderSaveStorage final : public SaveStorage {
public:
    explicit FolderSaveStorage(std::filesystem::path folder) : folder_(std::move(folder)) {}

    Bytes read(const std::string& name) const override;
    bool write(const std::string& name, ByteSpan data) override;  // makes the folder if it is not there
    bool exists(const std::string& name) const override;
    bool remove(const std::string& name) override;

private:
    std::filesystem::path pathOf(const std::string& name) const;  // empty for a name that is refused

    std::filesystem::path folder_;
};

enum class SaveState {
    Unread = -1,
    Missing = 0,
    Valid = 1,
    Broken = 2,
};

struct SaveRules {
    std::string title;  // the game's own, as the exe names it: a save with another one counts as broken
    SaveInfoFormat info;
};

// One save and what is known of it (class cSaveData: vtable Kanon.exe 0x1404941f0, CARTAGRA.exe 0x1405041d8).
class SaveFile {
public:
    explicit SaveFile(int number = save_number::kSystem) : number_(number) {}

    int number() const { return number_; }
    SaveState state() const { return state_; }
    const SaveInfo& info() const { return info_; }

    // Reads the .info and looks whether the other files are there (Kanon.exe 0x1402884e0, CARTAGRA.exe 0x1402eb610).
    // The oldest form of a content file, "data001" without an ending, gets its new name here.
    SaveState readInfo(SaveStorage& storage, const SaveRules& rules, int thisYear);

    // Writes the content, the picture if there is one, and last the .info with the pages given here (Kanon.exe
    // 0x140289ce0, CARTAGRA.exe 0x1402ed120). `picture` is a PNG; the exe turns its bitmap into one here. The exe
    // counts the save as valid whatever became of the writes; the result tells.
    bool write(SaveStorage& storage, const SaveRules& rules, const std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages,
               ByteSpan content, ByteSpan picture, bool compress, const SaveDate& now = SaveDate::now());

    // The content of a valid save. A content file that is damaged makes it a broken one (Kanon.exe 0x14028b430,
    // CARTAGRA.exe 0x1402ee7a0).
    std::optional<Bytes> load(const SaveStorage& storage);

    // Kanon.exe 0x14028baa0, CARTAGRA.exe 0x1402eedd0.
    void remove(SaveStorage& storage);

private:
    int number_;
    SaveState state_ = SaveState::Unread;
    SaveInfo info_;
};

// The number of the latest valid save of those up to `last`, or -1 (Kanon.exe 0x1401e4e20, CARTAGRA.exe 0x140249c60).
// Of two from the same moment it is the later one in the list, which goes by number.
int newestSave(const std::vector<SaveFile>& saves, int last);

}  // namespace nyan::luca
