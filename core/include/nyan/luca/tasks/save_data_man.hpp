#pragma once

// Who writes and reads the saves (class task::cSaveDataMan, Kanon.exe vtable 0x14048f460, object 0x141159750, functions
// 0x1401e1b60 to 0x1401e6f60; CARTAGRA.exe vtable 0x1404ff3b8, object 0x141298d20; LUNARiA.exe 0x14048c4c0; AIR.exe
// 0x1404877e0): the records of all places, what the menu shows of each, the picture kept for the next save, the save itself,
// the load, the system data. Started with a mode it makes one save and closes again.
//
// The exe reads the places' .info files on a thread of its own (cGetInfoThread, vtable 0x14048f448) and lets worker threads
// write the files. Here both are done by the task itself: the queues are worked off in beforeFibers(), a save's files are
// written where the exe hands them to the worker. What the page shows meanwhile is the same; only the time it takes isn't.
//
// private/docs/luca-trace/saves.md 3, 4, 6.7; tasks-saves.md. Offsets are Kanon.exe's object.

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/thumbnail.hpp"

namespace nyan::luca {

class Context;

// Where a game's exe keeps what its saves name: the title every .info carries (copied into the definitions by Kanon.exe
// 0x1402f5110, CARTAGRA.exe 0x140357c50, LUNARiA.exe 0x1402e0e70, AIR.exe 0x1402f3f30), the name the system data and
// number 255 have in the first language (in 0x1401e32f0), and the names of the pictures of the game's that these two get
// (0x1401e5360, 0x1401e54f0). 0 = not known: no title, the English name, no picture. CARTAGRA.exe has no number 255.
struct SaveDataManRules {
    uint64_t title = 0;
    uint64_t systemName = 0;
    uint64_t voiceName = 0;
    uint64_t systemPicture = 0;
    uint64_t voicePicture = 0;
    // While a scene is replayed from the list of endings there is no quick save, as with variable 26005. CARTAGRA.exe 0x140246cc0.
    bool noQuickSaveInEndings = false;
    // Whether nothing of the picture fades behind a save's end: Script::openingFade stays. LITBUS_WIN32.exe 0x4aff80 never sets it.
    bool keepsOpeningFade = false;
    // Writing the system data alone says so, and takes half a second at least. LITBUS_WIN32.exe 0x4afc20, 0x4afda0.
    bool tellsSystemData = false;
};
SaveDataManRules saveDataManRulesFor(LucaGame game);

class SaveDataMan : public Task {
public:
    explicit SaveDataMan(Engine& engine);

    // What START is given (+0xc48).
    enum : int {
        kSavePlace = 0,        // into `chosen`
        kQuickSave = 2,        // into place 201
        kVoiceCollection = 5,  // number 255; nothing in the exes gets a file out of it (saves.md 4)
    };

    void init() override;          // 11. Kanon.exe 0x1401e1ba0, CARTAGRA.exe 0x140246930
    void main() override;          // 12. Kanon.exe 0x1401e28c0, CARTAGRA.exe 0x1402478b0
    void onStart() override;       // 14. Kanon.exe 0x1400799a0, CARTAGRA.exe 0x1400d0480, LUNARiA.exe 0x140078ea0, AIR.exe 0x140079e80
    void resetFields() override;   // 26. Kanon.exe 0x1401e32a0, CARTAGRA.exe 0x1402481b0
    void beforeFibers() override;  // not in the exe: the info thread's turn (0x1401e45e0), see above

    // ---- the places
    // The record of a place: 0 to 202. +0xdf8 + n * 0xfa8. Its state() is what 0x14028c0c0 gives.
    SaveFile& save(int number);
    // The info of a place is wanted: now (the first queue; and if it has been read, its picture's file is asked for) or when
    // there is time (the second queue). One that waits already isn't put in twice. Kanon.exe 0x1401e4130, 0x1401e4080.
    bool askInfo(int number, bool now);
    void forgetAsked() { first_.clear(); }  // in 0x1401c86d0: +0xc97d8 is emptied
    void readInfo(int number);              // again and at once. Kanon.exe 0x1401e4310
    void setComment(int number, std::u16string_view comment);  // CARTAGRA.exe 0x1402ef6a0
    int newest(int last);                   // Kanon.exe 0x1401e4e20
    // What newest() gave for the quick save's number and for the last place, at INIT and after each save. +0xc99c8, cc
    std::array<int, 2> newestFound = {-1, -1};
    // The info thread takes no new work while a menu is open, and goes on. Kanon.exe 0x1401e3f10, 0x1401e3fd0.
    void holdJobs();
    void releaseJobs();
    bool jobsRun() const { return jobsRun_; }
    // The last place of the save page, the quick save's behind it and the emergency save's: 200, 201 and 202, in LUNARiA.exe
    // 120, 121 and 122 (0x1401df110, 0x1401df490, 0x1401e0900).
    int lastSlot() const { return lastSlot_; }
    int quick() const { return lastSlot_ + 1; }
    int emergency() const { return lastSlot_ + 2; }
    // What the quick load would find: 0 nothing, 1 a save, 2 a broken one; -1 before INIT. The state of place quick()
    // (0x14121f060).
    int quickLoad() { return static_cast<int>(save(quick()).state()); }

    // ---- saving
    // The frame for a save's picture is there (+0xc9838, the mark 0x141222f88; its number +0x38: 1 kept, -1 kept and made
    // small already, 0 none).
    bool screenKept() const { return screenCount_ != 0; }
    // It is there and not made small yet: nothing may take its place (Kanon.exe 0x1401fdb0 on the mark, > 0).
    bool screenWaits() const { return screenCount_ > 0; }
    // The language it was taken in. CARTAGRA.exe +0xd9940 (0x141372660)
    Language screenLanguage() const { return screenLanguage_; }
    // Keeps it: false = the frame on show, true = the scene drawn anew without the menus. Waits frame by frame until that
    // works. Kanon.exe 0x1401e43d0.
    bool keepScreen(bool redraw);
    void forgetScreen();  // in 0x14031ac00
    // Saves into a place (mode kSavePlace) or the quick save; the task is started until it is done.
    void startSave(int number, int mode);
    // The quick save, or the notice that the script forbids it. Kanon.exe 0x1401e1f20, CARTAGRA.exe 0x140246cc0.
    void quickSave(bool tells = true);  // tells: a message says so when it is forbidden
    // For the caller's fiber: waits until the task is free, then starts it with kVoiceCollection. Kanon.exe 0x1401e2550.
    void saveVoiceCollection();
    // For the caller's fiber: the system data is written, without a save. waitFirst: a frame passes before. Kanon.exe
    // 0x1401e2450, CARTAGRA.exe 0x1402473d0.
    // clearInfo: at the end of a scenario; only the words differ, in the game that says it (SaveDataManRules::tellsSystemData).
    void writeSystemData(bool waitFirst, bool clearInfo = false);
    // One step of a save; true = call again in the next frame. number -1: the system data alone. Kanon.exe 0x1401e32f0,
    // CARTAGRA.exe 0x140248200, LUNARiA.exe 0x1401e0900, AIR.exe 0x1401e8d00.
    bool saveStep(int number, bool newPicture);
    // The save into place emergency(), with a black picture, when the graphics card is lost in the middle of the scenario. Kanon.exe
    // 0x1401e25c0; its one caller, 0x1402719a0, belongs to Direct3D and is not ported: nothing here loses a card.
    void emergencySave();

    // ---- loading
    // The content of a valid save is read, checked and kept; false: it is damaged, and the save counts as broken. Kanon.exe
    // 0x14028b430.
    bool readContent(int number);
    const Bytes& content(int number);
    void dropContent(int number);
    // The scenario goes on from the content that readContent() has kept. Kanon.exe 0x1401e1fb0, CARTAGRA.exe 0x140246de0,
    // LUNARiA.exe 0x1401df520, AIR.exe 0x1401e78e0.
    bool load(int number);
    // Kanon.exe 0x14028ba00: SaveFile::remove(); false: it is still there.
    bool deleteSave(int number);
    // ---- wanted by others (SaveLoad, Kanon.exe 0x1401cc290): the picture of a valid save can't be opened, so the save counts as
    // Broken from now on (its record's +0x30 = 2).
    void setBroken(int number);

    // ---- the system data
    // Keeps what the system data is now, to tell later whether it has changed. Kanon.exe 0x1401e4fa0.
    void keepSystemData();
    bool systemDataChanged();  // Kanon.exe 0x1401e5010
    // The record of number 0 (0x141220f80), read anew with its content: nothing if it isn't there or is broken. For App.
    // Kanon.exe 0x140289c30, then 0x14028b430.
    std::optional<Bytes> readSystemSave();
    SaveState systemState() const { return systemSave_.state(); }

    // The game's version as its saves have it ("1.0.0.0"), and the rules with its title: from the player's exe.
    const std::string& version() const { return version_; }
    const SaveRules& rules() const { return rules_; }

    int chosen = 0;  // +0xc9960: the place to save into

private:
    static constexpr int kPlaces = 203;  // 0 to 202, in every exe
    int lastSlot_ = save_number::kLastSlot;

    void workOffQueues();
    void workOff(int number);
    void makePicture();  // Kanon.exe 0x1401e4a50
    void setPictureFile(int number);
    Bytes slotContent(std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages);
    // What a page of the .info says of a context. Kanon.exe 0x1402f6b50, 0x1402f8010: save_text.hpp with this engine's parts.
    std::string sceneText(Context& context, int language);
    std::string chapter(Context& context, int language);
    Bytes gamePicture(uint64_t name) const;
    std::string nameOf(uint64_t address, const char* english, size_t language) const;

    Engine& engine_;
    SaveRules rules_;
    bool keepsOpeningFade_ = false, tellsSystemData_ = false;
    bool noQuickSaveInEndings_ = false;
    std::string version_;
    std::vector<SaveFile> saves_;       // +0xdf8, 0xfa8 each
    std::vector<Bytes> contents_;       // the records' +8: what readContent() has read
    SaveFile systemSave_;               // +0xc7830: number 0
    SaveFile voiceSave_{save_number::kVoiceCollection};  // +0xc87d8
    std::deque<int> second_;            // +0xc97b8: infos wanted when there is time
    std::deque<int> first_;             // +0xc97d8: infos wanted now
    bool jobsRun_ = false;              // +0xc97fc
    bool initDone_ = false;
    ThumbnailImage frame_;              // +0xc9880: the frame a save's picture is made from
    int screenCount_ = 0;               // +0xc9870
    Language screenLanguage_ = Language::Japanese;
    bool keptForSave_ = false;          // +0xc9878: kept by the quick save itself, let go when the task closes
    ThumbnailImage picture_;            // +0xc9930: the small picture, scaled from the frame
    Bytes systemCopy_;                  // +0xc9998: the system data as it was written last
    double quickSaveBegan_ = 0.0;       // +0xc9968: the notice of a quick save stays for 300 ms
};

}  // namespace nyan::luca
