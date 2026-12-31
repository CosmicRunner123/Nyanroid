#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vars.hpp"

namespace nyan::luca {

// What all saves of a game share: data000.dat. The system variables, what has been read, seen, heard and chosen, and the
// player's names. The engine keeps no play time there, and trophies are Steam's.
//
// The file is the same in all exes whose code can be read. SummerPocketsRB.exe's and LOOPERS.exe's can't be; the former's
// files have this form too.
struct SystemDataRules {
    // What the player's two names become when the file has none, as on the very first start: the game's default for string
    // variable 3 (both of them; CARTAGRA.exe 0x1417c1988), or nothing.
    bool defaultNames = false;
    // What the names are before a file is read (Kanon.exe 0x14015a540, CARTAGRA.exe 0x1401b7290): string variables 2 and 3, each by
    // language, as UTF-16 in the exe; 0 = empty. The exes' definitions (Kanon.exe 0x1402f5110, CARTAGRA.exe 0x140357c50, LUNARiA.exe
    // 0x1402e0e70, AIR.exe 0x1402f3f30) say which: only LUNARiA.exe has its third language's in the third place, the others write them
    // over the first one's.
    std::array<std::array<uint64_t, kMostLanguages>, 2> names{};
    // The oldest form, LITBUS_WIN32.exe's (writer 0x46f390, reader 0x46f9c0): the block at the start holds the settings, which count
    // until config.dat is read behind it (0x50f2d0); the choices are one array of 4 bits each; a name is two arrays of 10 bytes,
    // in one language, and really taken.
    bool earlyForm = false;

    static SystemDataRules littleBusters() { return {false, {{{0x79ac40, 0, 0}, {0x79ac48, 0, 0}}}, true}; }  // 0x513c40
    static SystemDataRules kanon() { return {false, {{{0x1404981d8, 0, 0}, {0x1404981d4, 0, 0}}}}; }
    static SystemDataRules cartagra() {
        return {true, {{{0x1405082ec, 0x1405082d8, 0}, {0x140508304, 0x1405082f8, 0}}}};
    }
    // 0x140157360; writers of the file: callers of 0x1401dfb10
    static SystemDataRules lunaria() {
        return {false, {{{0x140493af0, 0x140493b08, 0x140493af0}, {0x140493b1c, 0x140493b38, 0x140493b1c}}}};
    }
    // 0x14015cd80. Its title menu writes the file in one more place, at the end of its cStartEffect (0x14031f880).
    static SystemDataRules air() {
        return {false, {{{0x1404905e8, 0x1404905d8, 0}, {0x1404905e4, 0x1404905c8, 0}}}};
    }
    // Defined in HarmoniaFHD.exe 0x1402d6660, only in Japanese; the reader 0x1401583a0 and the reset 0x140156850 are Kanon.exe's.
    static SystemDataRules harmonia() {
        return {false, {{{ExeImage::kHere | 0x14047f9e8}, {ExeImage::kHere | 0x14047f9d8}}}};
    }
    // Defined in planetarian_SnowGlobe.exe 0x1402fc970 (the third language's stands for French there and is the Chinese one);
    // the reader 0x140164fe0 leaves the names empty as AIR.exe's does, five of each; the reset 0x1401632c0.
    static SystemDataRules snowGlobe() {
        return {false,
                {{{ExeImage::kHere | 0x1404a4c50, ExeImage::kHere | 0x1404a4c68, ExeImage::kHere | 0x1404a4c7c},
                  {ExeImage::kHere | 0x1404a4c48, ExeImage::kHere | 0x1404a4c58, ExeImage::kHere | 0x1404a4c78}}}};
    }
    // Defined in KOUSAI_TOSHI.exe 0x140333710; the reader 0x1401978b0 puts string variable 3's into both, as CARTAGRA.exe's.
    static SystemDataRules kousaiToshi() {
        return {true,
                {{{ExeImage::kHere | 0x1405048f8, ExeImage::kHere | 0x140504910}, {ExeImage::kHere | 0x140504920, ExeImage::kHere | 0x140504938}}}};
    }
    // Data: the names in its file are empty, though the exe counted the room for its defaults. guess: when it is written, as
    // Kanon.exe (not checked in SummerPocketsRB.exe). TODO: the names of these two are empty here, their code can't be read.
    static SystemDataRules summerPockets() { return {}; }
    // guess: as LUNARiA.exe, the nearest in age (not checked in LOOPERS.exe).
    static SystemDataRules loopers() { return {}; }
};
SystemDataRules systemDataRulesFor(LucaGame game);  // Kanon's for an unknown one
// SystemDataRules::names from the player's exe; empty for a build that isn't known.
std::array<std::array<std::u16string, kMostLanguages>, 2> systemDataNames(const ExeImage& exe, LucaGame game);

class SystemData {
public:
    // The parts that belong to other objects.
    struct Parts {
        VariableStore& variables;  // of the main context: its system variables
        ReadFlags& readFlags;
        const ScriptLibrary& scripts;  // for their names: a script's flags are kept under its name
        // String variables 2 and 3, each by language (ScriptStrings::names).
        std::array<std::vector<std::u16string>, 2>& names;
    };

    // `namesWithoutFile`, by language: the exe's default for string variable 3 if SystemDataRules::defaultNames, else empty.
    // A file always has names, but the exes skip them for a slip in the code: the count is compared where the language
    // should be. So from the second start on the names are the game's defaults.
    explicit SystemData(const VariableCounts& counts, std::vector<std::u16string> namesWithoutFile = {}, bool earlyForm = false,
                        size_t languages = 3);

    // Numbers count from 1; others are neither seen nor kept.
    bool pictureSeen(int cgNumber) const { return flag(pictures_, cgNumber, counts_.pictureFlags); }  // 0x14015a7c0
    void seePicture(int cgNumber) { setFlag(pictures_, cgNumber, counts_.pictureFlags); }             // 0x14015a810
    // From the first music file on (Kanon.exe 0x14009aad0, 0x14009ac60: whenever music starts).
    bool musicHeard(int number) const { return flag(music_, number, counts_.musicFlags); }
    void hearMusic(int number) { setFlag(music_, number, counts_.musicFlags); }
    // SETCGFLAG and SETBGMFLAG can take a flag away, too: Kanon.exe 0x14015a810, 0x14015aa20 with 0x14015d9a0.
    void setPictureSeen(int cgNumber, bool on) { on ? seePicture(cgNumber) : clearFlag(pictures_, cgNumber, counts_.pictureFlags); }
    void setMusicHeard(int number, bool on) { on ? hearMusic(number) : clearFlag(music_, number, counts_.musicFlags); }
    // Scripts that were played to their end (Kanon.exe in 0x1401f7c00, unless engine variable 26015 is set).
    bool scriptPlayed(int number) const { return flag(scripts_, number, counts_.scriptFlags); }
    void playScript(int number) { setFlag(scripts_, number, counts_.scriptFlags); }

    // Which item was chosen last at the choice with this number (from 0 on), -1 = never (Kanon.exe 0x14015aa50,
    // CARTAGRA.exe 0x1401b7810).
    int chosen(int choice) const { return item(choices_, choice); }
    void choose(int choice, int item) { setItem(choices_, choice, item); }
    // CARTAGRA.exe only: the item chosen last at this choice when the script came to its end. END and SCENE_REPLAY_END look
    // it up in the undo states (0x1401b7870), and in the list of endings a scene's choices are answered with it
    // (0x1401b7840). The other exes keep these bytes in the file and have no use for them.
    int chosenBeforeEnd(int choice) const { return item(endingChoices_, choice); }
    void chooseBeforeEnd(int choice, int item) { setItem(endingChoices_, choice, item); }

    // Kanon.exe 0x14015aa80, CARTAGRA.exe 0x1401b78d0, LUNARiA.exe 0x140155bf0, AIR.exe 0x14015b600. The file has the
    // "SAVEDATA" head before it and isn't packed.
    // front: the block at the start, empty but for SystemDataRules::earlyForm (the settings: writeOptions()).
    Bytes write(const Parts& parts, ByteSpan front = {});
    // Kanon.exe 0x14015c030, CARTAGRA.exe 0x1401b9050, LUNARiA.exe 0x140157360, AIR.exe 0x14015cd80. Flags are added to
    // those that are set. Everything else is only taken the first time, and only if nothing was written before: the engine
    // reads the file twice at the start, and forgets before the second time that there was a first (readAgain()). Without a file
    // `data` is empty.
    void read(ByteSpan data, const Parts& parts);
    bool known() const { return known_; }  // read or written before: only the first reading takes everything
    static ByteSpan front(ByteSpan data);  // the block at the start; empty if there is none
    void readAgain() { known_ = false; }  // Kanon.exe 0x1402d6c40, 0x14015a4a0: the mark 0x140b9d6a8 goes
    void reset();                         // what of 0x14015a540 is kept here: nothing seen, heard, played or chosen

    // Whether two such files say the same: the engine writes on the way back to the title only if not (Kanon.exe
    // 0x1401e5010).
    static bool same(ByteSpan a, ByteSpan b);

private:
    // The exe's arrays have a fixed size whatever `_varnum` says.
    static constexpr size_t kPictureBytes = 250, kMusicBytes = 125, kScriptBytes = 250, kChoices = 6000;
    static constexpr size_t kEarlyNameUnits = 5, kEarlyNameRoom = 10;  // of a name: in the file, in the exe

    static bool flag(const Bytes& flags, int number, int count);
    static void setFlag(Bytes& flags, int number, int count);
    static void clearFlag(Bytes& flags, int number, int count);
    int item(const Bytes& choices, int choice) const;
    void setItem(Bytes& choices, int choice, int item);

    size_t earlyChoiceBytes() const { return (static_cast<size_t>(counts_.choiceFlags) * 4 + 7) / 8; }

    VariableCounts counts_;
    bool earlyForm_ = false;
    size_t languages_ = 3;
    std::vector<std::u16string> namesWithoutFile_;
    Bytes pictures_, music_, scripts_;
    Bytes choices_, endingChoices_;  // item + 1
    bool known_ = false;             // read or written once (Kanon.exe 0x140b9d6a8)
};

}  // namespace nyan::luca
