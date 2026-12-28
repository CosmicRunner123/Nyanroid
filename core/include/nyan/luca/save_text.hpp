#pragma once

// What a save's .info says about the scene: the chapter's name and the text that was on show, one of each per language.
// Only these two functions; who calls them is tasks/save_data_man.cpp.

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "nyan/luca/text_layout.hpp"

namespace nyan::luca {

class Context;
class Text;
enum class LucaGame;

struct SaveTextRules {
    // The text ends with the one a jump has led to, if there is one (ShownBlock::jumpedTo), instead of the one on show.
    // CARTAGRA.exe 0x1403594b0 at its start; Kanon.exe, LUNARiA.exe and AIR.exe have no such field.
    bool endsAtJump = false;
    // In a block without a log of its own (variable 30009 isn't 0) the spaces and line ends in front of the first text that
    // has more than those are left out. CARTAGRA.exe 0x1403599d8 to 0x14035a672 only.
    bool trimsFront = false;
    // The texts are laid out in a box and kept as the characters that stand in it, without tags. LITBUS_WIN32.exe 0x514e30.
    bool early = false;
};
SaveTextRules saveTextRulesFor(LucaGame game);

// A line of a laid out text, as far as a save looks at it.
struct SaveTextLine {
    std::vector<TextGlyph> glyphs;
    int mainGlyphs = 0;  // so many of them without the ruby
    bool placed = true;  // false: it has a number of characters but no place for them (TextLine::placed)
    int8_t align = 0;
};
// In the order they lie in the box's ring, which the exe takes them in: another than from top to bottom once it has turned.
std::vector<SaveTextLine> saveTextLines(const TextLayout& box);

// A text for a box and how the box takes it (Text::setText(): 0 begins a line, -1 goes on).
struct SaveTextPiece {
    std::u16string text;
    int mode = -1;
};

// The items of a SELECT's text as LITBUS_WIN32.exe 0x4c5890 gives them to a box: each a line, with all its tags, without its
// "[condition,...]"; one whose condition is 0 is left out.
std::vector<SaveTextPiece> earlyChoicePieces(std::u16string_view text, const std::function<int32_t(std::u16string_view)>& evaluate);

// What the text needs of other tasks; an empty one gives nothing.
struct SaveTextSources {
    // The items of a SELECT's text: Kanon.exe 0x140216f80, CARTAGRA.exe 0x14027c390. Returns how many there are.
    std::function<int(std::array<std::u16string, 16>& items, const std::u16string& text)> choiceItems;
    // What the task of ShownBlock::kChoiceOfTask writes into an empty box (Task::writeLog, slot 81; LUNARiA.exe and AIR.exe
    // slot 82, CARTAGRA.exe 83); nothing if there is no such task.
    std::function<std::vector<SaveTextLine>(int32_t task, int language)> taskLines;
    // SaveTextRules::early: lays the pieces out in a box of 992 by 10 lines.
    std::function<std::vector<SaveTextLine>(const std::vector<SaveTextPiece>& pieces, int language)> laidOut;
};

// The text on show. language below 0: `current`. Tags stay in it, string variables and numbers are filled in.
// Kanon.exe 0x1402f6b50, CARTAGRA.exe 0x1403594b0, LUNARiA.exe 0x1402e2da0, AIR.exe 0x1402f55f0.
std::u16string savedSceneText(const SaveTextRules& rules, Context& context, int language, int current, const SaveTextSources& sources);

// The chapter: string variable 1 laid out in `box`, as much of it as fits into one line. The box is the caller's: made with
// the width of the save page's texts, one line. Kanon.exe 0x1402f8010, CARTAGRA.exe 0x14035b530, LUNARiA.exe 0x1402e4340,
// AIR.exe 0x1402f6a50 (CARTAGRA.exe and AIR.exe have the look-up of the string written out). LITBUS_WIN32.exe 0x515050 counts the
// variables from 0 on: it is the first one there, too.
std::u16string chapterLine(const std::vector<SaveTextLine>& lines);  // its end: the first line as plain characters
std::u16string savedChapter(const SaveTextRules& rules, Context& context, int language, Text& box);

}  // namespace nyan::luca
