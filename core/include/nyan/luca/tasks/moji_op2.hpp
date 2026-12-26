#pragma once

// One line in the middle of the screen: six texts, the first the same in all languages
// (class task::cMojiOp2, CARTAGRA.exe vtable 0x140513390, the game's own task number 8). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class MojiOp2 final : public MojiText {
public:
    explicit MojiOp2(Engine& engine);

    // Slot 16 is 0x1403ce040, slot 38 0x1403cdb80, its inner function 0x1403cdbf0; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403ce080
};

}  // namespace nyan::luca
