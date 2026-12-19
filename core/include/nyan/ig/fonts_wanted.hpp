#pragma once

// The faces a Flowers game's text layers ask for that the game itself does not supply, and which of them the
// player's font folders lack: what the Android library warns about before a start (render::missingFonts). The
// ig session's loadFonts makes the same list and loads the files that hold its faces.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/common/file_source.hpp"
#include "nyan/ig/font.hpp"

namespace nyan::ig {

class Game;

struct WantedFont {
    std::string face;  // UTF-8, without a vertical '@'
    uint8_t charset = 0;
};

// The faces the text layers ask for (the five LOGFONTs the interpreter's constructor fills and the save screens'
// slot font, or Hiver's fan-patch spoof face when the patch is installed), once each, less those the game's own
// fonts (its font/ folder) hold. `seenOnly` leaves out a face no text of the shipped game is drawn in: Printemps'
// vertical ruby face (the localiser left it "@MS Mincho"; it draws only the ruby of a type-1 page, and Printemps'
// scripts have no ruby there: checked in step 6), which a player never sees, on the PC or here.
std::vector<WantedFont> wantedFonts(Game& game, bool seenOnly = false);

// Of `wanted`, those no font file (.ttf, .ttc, .otf) in `directories` holds.
std::vector<WantedFont> unmatchedFonts(std::vector<WantedFont> wanted, const std::vector<std::string>& directories);

// The library's check for the Flowers game in `folder`: the face names the player would see text in (seenOnly)
// that neither the game nor `directories` has. Without them that text is not drawn. Throws nyan::Error if the folder is not one of the four games.
std::vector<std::string> missingFonts(const GameFolder& folder, const std::vector<std::string>& directories);

}  // namespace nyan::ig
