#pragma once

// The trophies (class task::cTrophy, Kanon.exe vtable 0x140497058, object 0x14163c6d0): the script's TROPHY command gives one by
// its number. The exes keep nothing of them: they pass the name on to Steam and ask it which are there, and without Steam
// nothing happens at all: no file has them and no page of a game shows them. Nyanroid keeps them in a file of its own beside the
// saves (keepIn()), which the exes don't look at.

#include <functional>
#include <vector>

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class SaveStorage;

struct TrophyRules {
    // How many there are; 0 comes by itself with the last of the others. INIT: Kanon.exe 0x1402d4940, CARTAGRA.exe 0x140337d90,
    // LUNARiA.exe 0x1402b6190, AIR.exe 0x1402d3c70. 0 = not known: any number is taken, and none comes by itself.
    int count = 0;
    bool lastGivesFirst = true;  // not so in LITBUS_WIN32.exe (0x60b610, 0x60b870), whose numbers begin with 1
};
TrophyRules trophyRulesFor(LucaGame game);

class Trophy : public Task {
public:
    explicit Trophy(Engine& engine);

    // 7: gives a trophy; a number that doesn't exist only looks whether the first one is due. Kanon.exe 0x1402d4cf0, CARTAGRA.exe
    // 0x1403380d0, LUNARiA.exe 0x1402b6530, AIR.exe 0x1402d4010. (The task itself never starts.)
    void startWithMode(int trophy) override { give(trophy); }
    void give(int trophy);

    bool given(int trophy) const {
        return trophy >= 0 && static_cast<size_t>(trophy) < given_.size() && given_[static_cast<size_t>(trophy)];
    }
    int count() const { return rules_.count; }
    // What an earlier run of the program has given, before the first command.
    void restore(int trophy) { mark(trophy); }
    // Puts back what the file in the saves folder has, and writes it anew with every new one.
    void keepIn(SaveStorage& saves);
    // The file: four marks, then a byte per trophy, 1 = given. Anything else is taken for an empty one.
    static constexpr const char* kFile = "trophies.dat";
    static std::vector<bool> readFile(ByteSpan data);
    static Bytes writeFile(const std::vector<bool>& given);
    // Hears about every trophy once, when it is new.
    std::function<void(int trophy)> onNew;

private:
    bool mark(int trophy);  // true: it is new
    void tell(int trophy);

    TrophyRules rules_;
    SaveStorage* saves_ = nullptr;
    std::vector<bool> given_;  // +0xe10: 0x138 bytes each, with the name Steam has for it and its title
};

}  // namespace nyan::luca
