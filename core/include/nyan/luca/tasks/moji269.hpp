#pragma once

// Three pieces of lettering (class cMoji269, Kanon.exe vtable 0x1404a09e0, object 0x1416ebbd0, made by 0x14001d930; only Kanon.exe
// has it). The TASK command's operands: i16 piece from 1 on, 0 = away with the next picture, below 0 = wait until the piece has
// stood for the second one or the player goes on; i16 milliseconds.

#include "nyan/luca/tasks/moji.hpp"

namespace nyan::luca {

class Moji269 : public MojiPieces {
public:
    explicit Moji269(Engine& engine);  // 0x14001d930

    void startFromScript(ScriptVm& script) override;  // 38: 0x14035e8f0

protected:
    Place place(int index) const override;  // a table on the stack of 0x14035f0c0
    bool hurriesOpening() const override { return true; }
};

}  // namespace nyan::luca
