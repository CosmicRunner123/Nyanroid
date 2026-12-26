#pragma once

// One line in the middle of the screen: two texts
// (class task::cMojiOp1, CARTAGRA.exe vtable 0x140512ee8, the game's own task number 7). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class MojiOp1 final : public MojiText {
public:
    explicit MojiOp1(Engine& engine);

    // Slot 16 is 0x1403cdac0, slot 38 0x1403cd740, its inner function 0x1403cd7b0; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403cdb00
};

}  // namespace nyan::luca
