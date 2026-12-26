#pragma once

// One line near the lower edge: one text
// (class task::cMojiA2, CARTAGRA.exe vtable 0x140512b88, the game's own task number 11). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class MojiA2 final : public MojiText {
public:
    explicit MojiA2(Engine& engine);

    // Slot 16 is 0x1403cd690, slot 38 0x1403cd340, its inner function 0x1403cd3b0; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403cd6d0, the same function as MojiPrologue's
};

}  // namespace nyan::luca
