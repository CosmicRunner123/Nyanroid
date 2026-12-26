#pragma once

// Eight pieces of lettering, placed for each language (class cMoji415, Kanon.exe vtable 0x1404a0f20, object 0x1416edd00, made by
// 0x14001db40; only Kanon.exe has it). The TASK command's operands: i16 piece from 1 on, 0 = away with the next picture; a second
// one that is read and not used.

#include "nyan/luca/tasks/moji.hpp"

namespace nyan::luca {

class Moji415 : public MojiPieces {
public:
    explicit Moji415(Engine& engine);  // 0x14001db40

    void startFromScript(ScriptVm& script) override;  // 38: 0x140360ad0

protected:
    Place place(int index) const override;  // a table on the stack of 0x140360fb0
};

}  // namespace nyan::luca
