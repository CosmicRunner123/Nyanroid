#pragma once

// A title from a game's tables (a piece of music, a chapter) as a list or a notice shows it: without the marks that are
// meant for another place. Kanon.exe 0x1402fdf80, CARTAGRA.exe 0x14035faf0.

#include <string>
#include <string_view>

namespace nyan::luca {

enum class TitleUse : int {
    Marked = 0,  // the square brackets go, and what stands in braces with them
    Plain = 1,   // "$d" is a space; "$C(...)", "$A(...)" and what stands in square brackets go, and the braces alone
    Small = 2,   // the same, and "$S(...)" goes too
};

// `use`: a TitleUse; any other number gives the text as it is. The text is the one of the wanted language already
// (LanguageTexts, Kanon.exe 0x14017d190).
std::u16string shownTitle(std::u16string_view text, int use);

}  // namespace nyan::luca
