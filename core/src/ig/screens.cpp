// The shared helpers of screens.hpp (step 6). The other functions declared there live in their owners' files.

#include "nyan/ig/screens.hpp"

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"

namespace nyan::ig {

std::string systemSeName(const Game& game, SystemSe which) {
    // The names' strings in each Script.dll's .rdata (read in all four; the same order of names in each).
    struct Table {
        uint32_t ok, cancel, check, defaults, title;
    };
    Table t{0x1006dd44, 0x1006dd4c, 0x1006e908, 0x1006e914, 0x100703d0};  // Hiver
    switch (game.volume()) {
    case Volume::Printemps: t = {0x10062d4c, 0x10062d54, 0x100637f8, 0x10063804, 0x10064f4c}; break;
    case Volume::Ete: t = {0x10066d44, 0x10066d4c, 0x10067908, 0x10067914, 0x10068f5c}; break;
    case Volume::Automne: t = {0x10067d44, 0x10067d4c, 0x1006887c, 0x10068888, 0x10069ecc}; break;
    case Volume::Hiver: break;
    }
    switch (which) {
    case SystemSe::Ok: return game.dllString(t.ok);
    case SystemSe::Cancel: return game.dllString(t.cancel);
    case SystemSe::Check: return game.dllString(t.check);
    case SystemSe::Default: return game.dllString(t.defaults);
    case SystemSe::Title: return game.dllString(t.title);
    }
    return {};
}

uint8_t endingFlagByte(const Game& game, int index) {
    // Hiver 0x1007b104 + index (config + 0x14c), the older games config + 0x14b + index (ops 21 / 3b: MOVSX, no bound).
    // Every caller passes a small index (1..7, a hover or a loop of the screens), inside the block; one outside it
    // (before the block, a negative offset wrapped as the DLL's address arithmetic wraps) is configByte's to
    // classify.
    const std::ptrdiff_t at = static_cast<std::ptrdiff_t>(game.configOffset(0x14c, 0x14b)) + index;
    return game.configByte(static_cast<size_t>(at));
}

void setEndingFlagByte(Game& game, int index, uint8_t value) {
    const std::ptrdiff_t at = static_cast<std::ptrdiff_t>(game.configOffset(0x14c, 0x14b)) + index;
    game.setConfigByte(static_cast<size_t>(at), value);
}

}  // namespace nyan::ig
