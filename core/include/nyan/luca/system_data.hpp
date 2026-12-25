#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vars.hpp"

namespace nyan::luca {

// What all saves of a game share: data000.dat. The system variables, what has been read, seen, heard and chosen, and the
// player's names. The engine keeps no play time there, and trophies are Steam's.
//
// SummerPocketsRB.exe's code can't be read; its files have this form too.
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

    // `namesWithoutFile`, by language: what both names become when the file has none, as on the very first start.
    // Kanon.exe and, by its files, SummerPocketsRB.exe: nothing. CARTAGRA.exe: the default of string variable 3 (from the
    // exe). A file always has names, but both exes skip them for a slip in the code: the count is compared where the
    // language should be. So from the second start on the names are the game's defaults.
    explicit SystemData(const VariableCounts& counts, std::vector<std::u16string> namesWithoutFile = {});

    // Numbers count from 1; others are neither seen nor kept.
    bool pictureSeen(int cgNumber) const { return flag(pictures_, cgNumber, counts_.pictureFlags); }  // 0x14015a7c0
    void seePicture(int cgNumber) { setFlag(pictures_, cgNumber, counts_.pictureFlags); }             // 0x14015a810
    // From the first music file on (Kanon.exe 0x14009aad0, 0x14009ac60: whenever music starts).
    bool musicHeard(int number) const { return flag(music_, number, counts_.musicFlags); }
    void hearMusic(int number) { setFlag(music_, number, counts_.musicFlags); }
    // Scripts that were played to their end (Kanon.exe in 0x1401f7c00, unless engine variable 26015 is set).
    bool scriptPlayed(int number) const { return flag(scripts_, number, counts_.scriptFlags); }
    void playScript(int number) { setFlag(scripts_, number, counts_.scriptFlags); }

    // Which item was chosen last at the choice with this number (from 0 on), -1 = never (Kanon.exe 0x14015aa50,
    // CARTAGRA.exe 0x1401b7810).
    int chosen(int choice) const { return item(choices_, choice); }
    void choose(int choice, int item) { setItem(choices_, choice, item); }
    // CARTAGRA.exe only: the item chosen last at this choice when the script came to its end. END and SCENE_REPLAY_END look
    // it up in the undo states (0x1401b7870), and in the list of endings a scene's choices are answered with it
    // (0x1401b7840). Kanon.exe keeps these bytes in the file and has no use for them.
    int chosenBeforeEnd(int choice) const { return item(endingChoices_, choice); }
    void chooseBeforeEnd(int choice, int item) { setItem(endingChoices_, choice, item); }

    // Kanon.exe 0x14015aa80, CARTAGRA.exe 0x1401b78d0. The file has the "SAVEDATA" head before it and isn't packed.
    Bytes write(const Parts& parts);
    // Kanon.exe 0x14015c030, CARTAGRA.exe 0x1401b9050. Flags are added to those that are set. Everything else is only
    // taken the first time, and only if nothing was written before: the engine reads the file twice at the start.
    // Without a file `data` is empty.
    void read(ByteSpan data, const Parts& parts);

    // Whether two such files say the same: the engine writes on the way back to the title only if not (Kanon.exe
    // 0x1401e5010).
    static bool same(ByteSpan a, ByteSpan b);

private:
    // The exe's arrays have a fixed size whatever `_varnum` says.
    static constexpr size_t kPictureBytes = 250, kMusicBytes = 125, kScriptBytes = 250, kChoices = 6000;
    static constexpr size_t kLanguages = 3;

    static bool flag(const Bytes& flags, int number, int count);
    static void setFlag(Bytes& flags, int number, int count);
    int item(const Bytes& choices, int choice) const;
    void setItem(Bytes& choices, int choice, int item);

    VariableCounts counts_;
    std::vector<std::u16string> namesWithoutFile_;
    Bytes pictures_, music_, scripts_;
    Bytes choices_, endingChoices_;  // item + 1
    bool known_ = false;             // read or written once (Kanon.exe 0x140b9d6a8)
};

}  // namespace nyan::luca
