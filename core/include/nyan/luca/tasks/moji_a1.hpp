#pragma once

// Up to four centred lines in the lower part of the screen: nine texts
// (class task::cMojiA1, CARTAGRA.exe vtable 0x140512878, the game's own task number 9). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class MojiA1 final : public MojiText {
public:
    explicit MojiA1(Engine& engine);

    // Slot 16 is 0x1403cd280, slot 38 0x1403cced0, its inner function 0x1403ccf40; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403cd2c0
};

}  // namespace nyan::luca
