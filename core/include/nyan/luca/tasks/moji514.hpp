#pragma once

// Eight pieces of one picture, each in its place; one fades over into the next (class cMoji514, Kanon.exe vtable 0x1404a1c40, made by
// 0x14001e080; only Kanon.exe has it). The TASK command's operands: i16 piece from 1 on, 0 = away with the next picture; a second one
// that is read and not used.

#include "nyan/luca/tasks/moji.hpp"

namespace nyan::luca {

// Slot 12 is 0x140365c20, 31 0x140365c10; the others are the same functions as Moji415's.
class Moji514 : public MojiPieces {
public:
    explicit Moji514(Engine& engine);  // 0x14001e080

    void startFromScript(ScriptVm& script) override;  // 38: 0x140365770

protected:
    Place place(int index) const override;  // a table on the stack of 0x140365c20
};

}  // namespace nyan::luca
