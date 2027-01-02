#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/save_info.hpp"

namespace nyan::luca {

// A save is three files named by its number: data001.dat (the content), data001.info (what the menu shows, see
// save_info.hpp) and data001.thm (the picture for the menu, a PNG).
namespace save_number {
constexpr int kSystem = 0;       // what all saves share (system_data.hpp); has no picture
constexpr int kFirstSlot = 1;
// The next three are 120, 121 and 122 in LUNARiA.exe: SaveDataMan::lastSlot(), quick(), emergency().
constexpr int kLastSlot = 200;
constexpr int kQuick = 201;
constexpr int kEmergency = 202;  // made just before the exe gives up because the graphics card is gone
// For a collection of voices. Nothing in the exes gets to write or read it, but it is looked for (SaveRules).
constexpr int kVoiceCollection = 255;
}  // namespace save_number

// What the check value of a content file is.
enum class SaveCheck {
    Xxh64,  // saveHash()
    Md5,    // LITBUS_WIN32.exe, the engine's oldest version; its saves' pictures are called .png as well
};

std::string saveContentName(int number);  // "data001.dat"
std::string saveInfoName(int number);     // "data001.info"
// "data001.thm", with SaveCheck::Md5 "data001.png"
std::string savePictureName(int number, SaveCheck check = SaveCheck::Xxh64);

// The content's container: "SAVEDATA", 0, check value of the rest (u64, or 16 bytes), the rest. Slots are packed (an LZW container,
// lzw.hpp), the system data is written as it is. LITBUS_WIN32.exe: 0x4f29c0 and 0x4f31f0.
Bytes packSaveFile(ByteSpan content, bool compress, SaveCheck check = SaveCheck::Xxh64);
// Nothing if this is not such a file or the check value does not fit (Kanon.exe 0x14028b430, CARTAGRA.exe 0x1402ee7a0,
// LUNARiA.exe 0x14027adb0, AIR.exe 0x14028b710).
std::optional<Bytes> unpackSaveFile(ByteSpan file, SaveCheck check = SaveCheck::Xxh64);

// What the exes differ in inside a slot. The lengths are those of the script machine's states (writer Kanon.exe
// 0x140181a90, CARTAGRA.exe 0x1401e21f0, LUNARiA.exe 0x14017db40, AIR.exe 0x140183290; reader 0x140186480, 0x1401e6aa0,
// 0x140182610, 0x140187c50), whose other parts are the same everywhere. A reader takes records of any length and drops
// what it has no room for, so these are what each exe writes and how much of a record it keeps.
struct SlotFormat {
    // The game's version ("1.0.0.0") and a 0: at the start of the slot, and in every state behind its length. Only
    // Kanon.exe has neither.
    bool version = true;
    // i16 per string variable: the numbers of its constant strings.
    int stringNumbers = 2;
    // Bytes of a record of a picture layer (32 of them, up to 8 are saved) and of a picture.
    int layerSize = 0x60;
    int pictureSize = 0x88;
    int pictureGroups = 9;  // of 10 pictures each
    // Bits per task: running (or to be started again), and three flags; CARTAGRA.exe has one more.
    int taskBits = 4;
    // How many states are kept, the rings' sizes. Undo: Kanon.exe 0x140204150, CARTAGRA.exe 0x140269920, LUNARiA.exe
    // 0x1402014c0, AIR.exe 0x140209f10. History: 0x140203460, 0x140268bf0, 0x1402007d0, 0x140209210.
    int undoStates = 30;
    int historyStates = 500;
    // The length a state begins with counts from the start of the buffer it is written into, not from its own start.
    // Only Kanon.exe (0x140181a90 at its end), whose states all begin a buffer or get their length from the caller.
    bool lengthFromBufferStart = false;
    // A state that is only measured (SavedState::Tasks::Measure) is filled up to so many pictures. LUNARiA.exe 30, the
    // others 14 (run in the interpreter: private/tests/luca/context_save_exe.cpp).
    int measuredPictures = 14;
    // A line of the voice collection (SavedState::writeLine) has the script's file value before its last byte. Only
    // CARTAGRA.exe writes it (0x1401e61f0 at 0x1401e6a52); every reader asks for it.
    bool lineFileValue = false;

    // The oldest form of a state: context_save_early.cpp (LITBUS_WIN32.exe 0x4861a0, 0x487620).
    bool earlyForm = false;
    // The title menu keeps its open page behind the states (slot 51). In LITBUS_WIN32.exe only the tasks of the battles have
    // something there (slot 42).
    bool titlePage = true;

    // How many languages a state counts and has its strings in; planetarian_SnowGlobe.exe 0x14018cbb0: five.
    int languages = 3;

    static SlotFormat littleBusters() { return {false, 2, 0x48, 0x34, 5, 0, 20, 500, false, 14, false, true, false}; }
    static SlotFormat kanon() { return {false, 3, 0x60, 0x88, 9, 4, 30, 500, true}; }
    static SlotFormat cartagra() { return {true, 2, 0x60, 0x98, 9, 5, 100, 500, false, 14, true}; }
    static SlotFormat lunaria() { return {true, 2, 0x68, 0xa8, 10, 4, 30, 500, false, 30}; }
    static SlotFormat air() { return {true, 2, 0x60, 0x88, 10, 4, 100, 500}; }
    // Data: version, numbers, the sizes and the bits, from its files. guess: the groups and the rings are CARTAGRA.exe's, whose
    // bits per task it shares (not checked in SummerPocketsRB.exe).
    // guess: a line's file value as CARTAGRA.exe too (no file holds a line; not checked in SummerPocketsRB.exe).
    static SlotFormat summerPockets() { return {true, 2, 0x60, 0x9c, 9, 5, 100, 500, false, 14, true}; }
    // guess: all of it as LUNARiA.exe, the nearest in age (not checked in LOOPERS.exe, no save of it at hand).
    static SlotFormat loopers() { return lunaria(); }
    // HarmoniaFHD.exe 0x14017d9a0, 0x1401fd320.
    static SlotFormat harmonia() {
        SlotFormat format = kanon();
        format.pictureSize = 0x8c;
        return format;
    }
    // planetarian_SnowGlobe.exe 0x14018cbb0, a line of the collection 0x140190dc0, the rings 0x140211490 and 0x140210780.
    static SlotFormat snowGlobe() {
        SlotFormat format{true, 2, 0x60, 0x8c, 9, 5, 30, 750};
        format.languages = 5;
        return format;
    }
    // KOUSAI_TOSHI.exe 0x1401c3200, 0x1401c7000, 0x1402401d0, 0x14023f540.
    static SlotFormat kousaiToshi() {
        SlotFormat format = cartagra();
        format.layerSize = 0x80;
        format.pictureSize = 0xb8;
        return format;
    }
};
SlotFormat slotFormatFor(LucaGame game);  // Kanon's for an unknown one

// What is in a slot, in the order of the file. The parts themselves are the business of those who write them with
// SaveWriter: the script machine a state, the tasks theirs.
struct SlotContent {
    std::string version;         // of the game ("1.0.0.0"), if SlotFormat has it; nothing compares it
    Bytes state;                 // where the game is: scripts, variables, screen, sound, tasks
    std::vector<Bytes> undo;     // states the player can go back to, the newest first
    std::vector<Bytes> history;  // states of the messages in the log, the newest first
    // What tasks add. Of all of them only the title menu does: a string, empty as long as no page of it is remembered,
    // else the page's name, followed by its row and column as u8.
    Bytes tasks = {0};
};
// Kanon.exe in 0x1401e32f0 (0x140204150 the undo states, 0x140203460 the history), CARTAGRA.exe 0x140248200, LUNARiA.exe
// 0x1401e0900, AIR.exe 0x1401e8d00.
// Every state must begin with its length as u16, which counts itself.
Bytes writeSlotContent(const SlotContent& content, bool withVersion);
// Kanon.exe 0x1401e1fb0 (0x1402043d0, 0x140203680), CARTAGRA.exe 0x140246de0, LUNARiA.exe 0x1401df520, AIR.exe 0x1401e78e0.
// States that don't fit are left out.
SlotContent readSlotContent(ByteSpan content, bool withVersion);

// Where the files are. The games keep them, and config.dat, under their bare names in Steam's remote storage
// (Kanon.exe calls it through 0x140bd16c8, CARTAGRA.exe 0x140c148f0, LUNARiA.exe 0x140bd6d18, AIR.exe 0x140bdc0d0);
// config2.dat alone is a file in the user's own folder. The exes have a second way, with local files, that Kanon never
// takes and Cartagra only on its developers' machines.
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
    // Whether number 255 needs no picture, as the system data doesn't. Only CARTAGRA.exe has dropped it.
    bool voiceCollection = false;
    SaveCheck check = SaveCheck::Xxh64;
    // The system data has a picture's file, too, and counts as broken without it (LITBUS_WIN32.exe 0x4f1ef0: every number).
    bool systemHasPicture = false;

    static SaveRules littleBusters(std::string title) {
        return {std::move(title), SaveInfoFormat::littleBusters(), false, SaveCheck::Md5, true};
    }
    static SaveRules kanon(std::string title) { return {std::move(title), SaveInfoFormat::kanon(), true}; }
    static SaveRules cartagra(std::string title) { return {std::move(title), SaveInfoFormat::cartagra(), false}; }
    static SaveRules lunaria(std::string title) { return {std::move(title), SaveInfoFormat::lunaria(), true}; }
    static SaveRules snowGlobe(std::string title) { return {std::move(title), SaveInfoFormat::snowGlobe(), true}; }  // 0x140291970
    static SaveRules air(std::string title) { return {std::move(title), SaveInfoFormat::air(), true}; }
    // guess: 255 as in Kanon.exe, a month older, and as in LUNARiA.exe (not checked in SummerPocketsRB.exe, LOOPERS.exe).
    static SaveRules summerPockets(std::string title) { return {std::move(title), SaveInfoFormat::summerPockets(), true}; }
    static SaveRules loopers(std::string title) { return {std::move(title), SaveInfoFormat::loopers(), true}; }
};
SaveRules saveRulesFor(LucaGame game, std::string title);  // Kanon's for an unknown one

// One save and what is known of it (class cSaveData: vtable Kanon.exe 0x1404941f0, CARTAGRA.exe 0x1405041d8, LUNARiA.exe
// 0x140490068, AIR.exe 0x14048c5a8).
class SaveFile {
public:
    explicit SaveFile(int number = save_number::kSystem) : number_(number) {}

    int number() const { return number_; }
    SaveState state() const { return state_; }
    const SaveInfo& info() const { return info_; }
    // As if it had never been read. What the exe's record held stays (SaveInfoFormat::plainRecord).
    void forget() {
        state_ = SaveState::Unread;
        info_ = {};
    }

    // Reads the .info and looks whether the other files are there (Kanon.exe 0x1402884e0, CARTAGRA.exe 0x1402eb610,
    // LUNARiA.exe 0x140278080, AIR.exe 0x140288d00). The oldest form of a content file, "data001" without an ending,
    // gets its new name here.
    SaveState readInfo(SaveStorage& storage, const SaveRules& rules, int thisYear);

    // Writes the content, the picture if there is one, and last the .info with the pages given here (Kanon.exe
    // 0x140289ce0, CARTAGRA.exe 0x1402ed120, LUNARiA.exe 0x1402799c0, AIR.exe 0x14028a470). `picture` is a PNG, for a
    // slot the one writeThumbnail() makes (the exe turns its bitmap into one here). The exe counts the save as valid
    // whatever became of the writes; the result tells.
    bool write(SaveStorage& storage, const SaveRules& rules, const std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages,
               ByteSpan content, ByteSpan picture, bool compress, const SaveDate& now = SaveDate::now());

    // The content of a valid save. A content file that is damaged makes it a broken one (Kanon.exe 0x14028b430,
    // CARTAGRA.exe 0x1402ee7a0, LUNARiA.exe 0x14027adb0, AIR.exe 0x14028b710).
    std::optional<Bytes> load(const SaveStorage& storage, const SaveRules& rules);

    // CARTAGRA.exe 0x1402ef6a0: the player's note on the save. Only the .info is written again, with the date it had.
    bool setComment(SaveStorage& storage, const SaveRules& rules, std::u16string_view comment);

    // Kanon.exe 0x14028baa0, CARTAGRA.exe 0x1402eedd0, LUNARiA.exe 0x14027b3e0, AIR.exe 0x14028bd40.
    void remove(SaveStorage& storage, const SaveRules& rules);
    // The save page couldn't open the picture of a valid save (in Kanon.exe 0x1401cc290: the record's +0x30 = 2).
    void markBroken() { state_ = SaveState::Broken; }

private:
    int number_;
    SaveState state_ = SaveState::Unread;
    SaveInfo info_;
    Bytes record_;  // SaveInfoFormat::plainRecord: the bytes of the .info as the exe has them in memory
};

// The number of the latest valid save of those up to `last`, or -1 (Kanon.exe 0x1401e4e20, CARTAGRA.exe
// 0x140249c60, LUNARiA.exe 0x1401e2330, AIR.exe 0x1401ea6e0).
// Which of several from the same moment (a copied save has its original's) is up to the exe's sort; up to 32 saves it is
// the last in the list, which goes by number.
int newestSave(const std::vector<SaveFile>& saves, int last);

}  // namespace nyan::luca
