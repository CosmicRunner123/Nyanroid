#pragma once

// The end of a scenario that counts as played through (class task::cClearSave, Kanon.exe vtable 0x14048da60, object
// 0x1410b5be0, 0xe10 bytes; CARTAGRA.exe 0x1404fd890 and 0x1411baae0, LUNARiA.exe 0x14048aa80, AIR.exe 0x140485d90): the script
// starts it, it writes the system data and tells the player so with Dialog2, a box with one choice over the last picture.
// While that is open the message window's keys go on working: system menu, log, quick load, the manual, and one message
// back, which takes the player out of the end again.
//
// It has no pictures and no fields of its own but one; the exe's constructor (the object's initialiser, Kanon.exe
// 0x14001a120) is cTask's alone.

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
enum class FixedText;  // tasks/dialog.hpp

struct ClearSaveRules {
    // The function that writes the system data ends the notice of Dialog itself (CARTAGRA.exe 0x1402474d0); in the others
    // this task does it (Kanon.exe 0x1401b197d).
    bool writerEndsNotice = false;
    // The key for the fastest rewinding, pressed when the way back begins, starts the window's clock for it anew
    // (CARTAGRA.exe 0x140213210 to 0x14021324e).
    bool fastestRewindClock = false;
    // LITBUS_WIN32.exe 0x4995c0: false. No message is added to the way back, the voice is not stopped, the ways of running go
    // on, and no variable is changed.
    bool endsScenario = true;
    // Its keys (0x4998d2 to 0x499aa5): the system menu, the log and one message back. It has no manual, the keys for the quick
    // save do nothing, and the log always opens the same way.
    bool fewKeys = false;
};
ClearSaveRules clearSaveRulesFor(LucaGame game);

class ClearSave : public Task {
public:
    explicit ClearSave(Engine& engine);

    // This task or its box gets the input: the message window behind them asks before it uses a key. Kanon.exe 0x1401b23a0,
    // CARTAGRA.exe 0x1402134c0, LUNARiA.exe 0x1401af800, AIR.exe 0x1401b6980.
    bool hasInput();

    // +0xe08 (CARTAGRA.exe +0xd80): an undo step was kept ready when it opened, and has been pushed for it. Script::goBack()
    // and goBackFromLog() drop that step again while this is open.
    bool dropsUndo = false;

    // ---- slots
    // 12: Kanon.exe 0x1401b1760, CARTAGRA.exe 0x140212890, LUNARiA.exe 0x1401aebb0, AIR.exe 0x1401b5ca0.
    void main() override;
    // 14: Kanon.exe 0x1401b1740, CARTAGRA.exe 0x140212860, LUNARiA.exe 0x1401aeb90, AIR.exe 0x1401b5c80.
    void onStart() override;
    // 25: Kanon.exe 0x1401b2300, CARTAGRA.exe 0x140213420, LUNARiA.exe 0x1401af760, AIR.exe 0x1401b68e0.
    void onEnd() override;
    // 53: it ends when a state is put back; the scenario starts it again if it is to be there. Kanon.exe 0x1401b2410, CARTAGRA.exe
    // 0x140213530, LUNARiA.exe 0x1401af870, AIR.exe 0x1401b69f0.
    bool rebuild() override {
        end();
        return false;
    }

private:
    enum class Turn { GoOn, Leave };

    bool answered();
    Turn keys(int32_t historySinceUndo);
    void refuse(FixedText text);
    void playMenuSound();
    void askRewind(bool fastest);

    Engine& engine_;
    ClearSaveRules rules_;
};

}  // namespace nyan::luca
