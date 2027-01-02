#pragma once

// Everything goes at once (class task::cAllOut, Kanon.exe vtable 0x14049fec0, object 0x1416e38d0): the script's TASK command
// for it lets one colour cover the scene and the message, fades out all sounds and then empties the scene. The first of the
// tasks the games register themselves; every game has it.

#include <cstdint>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Context;
class Engine;

struct AllOutRules {
    // How many groups of pictures it empties; Kanon.exe and CARTAGRA.exe leave the faces (group 8).
    int groups = 8;
    // CARTAGRA.exe: when it is dark the effects and the voices that still sound end for good, and the records of the effects are emptied
    // (0x1403c4550).
    bool endsSoundsAfter = false;
    // planetarian_SnowGlobe.exe: even when it is dark already and nothing sounds.
    bool alwaysFades = false;
    // Where the exe keeps a text: in scripts whose names begin with it the music and the effects go on (planetarian_SnowGlobe.exe). 0: none.
    uint64_t soundsGoOnIn = 0;
};
AllOutRules allOutRulesFor(LucaGame game);

class AllOut : public Task {
public:
    explicit AllOut(Engine& engine);

    // The command's first operand. A script that gives another number gets white, too.
    enum Kind : int { kToBlack = 0, kToWhite = 1, kToWhiteAdded = 2 };

    // ---- slots
    // 38: operands: i16 kind, i16 milliseconds. Kanon.exe 0x1403569e0, CARTAGRA.exe 0x1403c4360, LUNARiA.exe 0x140354100,
    // AIR.exe 0x140356a40.
    void startFromScript(ScriptVm& script) override;
    // 78: Kanon.exe 0x140356aa0, CARTAGRA.exe 0x1403c4420, LUNARiA.exe 0x1403541c0, AIR.exe 0x140356b00
    void scriptCommand(ScriptVm& script) override;
    // 12: Kanon.exe 0x140356ec0, CARTAGRA.exe 0x1403c4550, LUNARiA.exe 0x1403545e0, AIR.exe 0x140356c30
    void main() override;
    void draw(DrawStep step) override;  // 18: Kanon.exe 0x140357290, CARTAGRA.exe 0x1403c49c0
    // 53: it ends when a state is put back. Kanon.exe 0x1401b2410, CARTAGRA.exe 0x140213530, LUNARiA.exe 0x1401af870,
    // AIR.exe 0x1401b69f0.
    bool rebuild() override;

private:
    friend struct AllOutProbe;  // tests

    void emptyScene(Context& context);
    bool allDarkAndStill();
    bool soundsGoOn();
    void fadeSounds();
    void endSounds();

    Engine& engine_;
    AllOutRules rules_;
    int kind_ = kToBlack;  // +0xdf8
    int frames_ = 0;       // +0xdfc
    Fader<int> alpha_;     // +0xe00
};

}  // namespace nyan::luca
