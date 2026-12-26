#pragma once

// One line near the lower edge, one after the other: 36 texts
// (class task::cMojiPrologue, CARTAGRA.exe vtable 0x140514af8, the game's own task number 6). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class MojiPrologue final : public MojiText {
public:
    explicit MojiPrologue(Engine& engine);

    // Slot 16 is 0x1403ce4d0, slot 38 0x1403ce160, its inner function 0x1403ce1d0; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403cd6d0
};

}  // namespace nyan::luca
