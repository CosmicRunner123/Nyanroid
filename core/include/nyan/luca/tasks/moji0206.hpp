#pragma once

// Five texts at places of their own, as opaque as the picture they stand for
// (class task::cMoji0206, CARTAGRA.exe vtable 0x140511870, the game's own task number 10). See moji_text.hpp.

#include "nyan/luca/tasks/moji_text.hpp"

namespace nyan::luca {

class Moji0206 final : public MojiText {
public:
    explicit Moji0206(Engine& engine);

    // Slot 16 is 0x1403cbf60, slot 38 0x1403cbb50, its inner function 0x1403cbbc0; all in MojiText.
    void draw(DrawStep step) override;  // 18: 0x1403cbfa0
};

}  // namespace nyan::luca
