// The page to save and load: how it looks. Each game has functions of its own for this, outside of the class's own code.
//
// TODO: NOTHING OF THIS FILE IS PORTED YET. The functions below are named so that the task compiles and its logic can run; a
// page drawn with them shows the saves' pictures and the hints but no background, no head, no frame under the cursor, no
// marks and no arrows. What is to be read:
//
//                     Kanon.exe      CARTAGRA.exe   LUNARiA.exe    AIR.exe
//   openLook          0x1403102a0    0x140377c40    0x14030f220    0x14030fa70   (CARTAGRA.exe's START calls 0x140374570)
//   drawInfo          0x140310ae0
//   drawHead          0x140311d10
//   drawFrame         0x140311e60
//   addTurnButtons    0x140312020    0x140376fe0    0x140311170    0x140311b90
//   drawMarks         0x140312400    0x140377830
//   drawTurnButton    0x14007dc70
//
// The addresses of the other exes are the earlier agent's pairing and have not been looked at.

#include "nyan/luca/tasks/save_load.hpp"

namespace nyan::luca {

// TODO Kanon.exe 0x1403102a0 (2099 bytes): the page's own pictures (background_, background2_, empty_, cellFrame_, frame_,
// lookA_, lookB_), the two rows of hints (leftHints_, rightHints_: "delete" is 0 and "the newest" is 1 in both, "close" 2 in the
// right one), the colours of the marks, cuts_.
void SaveLoad::openLook() {}

// TODO Kanon.exe 0x140312020 (981 bytes): the two buttons that turn the pages, from turns_, at the height `y`; they go into
// the list (ItemSelect::setTurnButtons) and into turnButtons_, and are drawn by drawTurnButton().
void SaveLoad::addTurnButtons(int /*y*/) {}

// TODO Kanon.exe 0x140312400 (870 bytes): the row of marks for the pages, with numbers_ on them.
void SaveLoad::drawMarks(int /*current*/, int /*count*/, int /*x*/, int /*y*/, int /*w*/, int /*h*/, float /*at*/, int /*markWidth*/) {}

// TODO Kanon.exe 0x14007dc70.
void SaveLoad::drawTurnButton(ItemSelect::Item& /*item*/, ItemSelect::Cursor& /*cursor*/) {}

// TODO Kanon.exe 0x140311d10 (335 bytes): the head's background, from `x` on.
void SaveLoad::drawHead(int /*x*/) {}

// TODO Kanon.exe 0x140310ae0 (4648 bytes): what is known of a place, in the head: its number, the date, the chapter and the
// words of the save (words_, wordsOf_, wordsLanguage_). `known` false: while it is being written.
void SaveLoad::drawInfo(int /*number*/, bool /*known*/) {}

// TODO Kanon.exe 0x140311e60 (444 bytes): the frame around the place under the cursor (frame_), so bright.
void SaveLoad::drawFrame(int /*x*/, int /*y*/, int /*alpha*/) {}

}  // namespace nyan::luca
