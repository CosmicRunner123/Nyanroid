#pragma once

// LUNARiA.exe's choice of a chapter (class task::cChapterSelect, object 0x1416e4ee0, 0x1402f7ef0 to 0x1402fb600), opened from
// the title and from the system menu: ten pictures on two pages, and the script goes to the chapter that is chosen, from the
// title as a new game, from the scenario forward or back over the jump points at the chapters' beginnings.
//
// HarmoniaFHD.exe has the same page with its own pictures (0x1402e1e90 to 0x1402e3fd0); planetarian_SnowGlobe.exe and
// KOUSAI_TOSHI.exe go the same way to a chapter from pages of their own (chapter_select_newer.hpp). LOOPERS.exe has the name among
// its system menu's texts and is taken to work the same way (not checked in LOOPERS.exe); SummerPocketsRB.exe has none.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/extra_look.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

// What the games' pages have of their own.
struct ChapterSelectRules {
    int chapters = 10;
    int firstPicture = 64033;        // of the chapters, 0xfa21 on
    std::vector<int> files;          // slot 31, beyond those
    int background = 64043, arrows = 64044, digits = 64045, frames = 64046, plate = 64047;
    int seenFrom = 12002;            // variables, one for each chapter: the player has been there
    bool firstAlwaysOpen = false;
    std::array<float, 4> frame{0, 0, 535, 311}, light{0, 311, 535, 311}, glow{0, 311, 535, 311};
    std::array<float, 4> plateCut{};     // of `plate`; no width = all of it
    std::array<float, 4> digitCut{};     // of the ten digits in `digits`; no width = all of it
    int twoDigits = 0;               // the number has two digits, so far apart; 0 = one digit
    int pictureInset = 7;
    std::array<int, 2> first{141, 327}, step{556, 332};
    std::array<int, 2> plateAt{360, 173};
    int titleMiddle = 171;
    bool arrowsHaveLight = true;     // their picture has a second row
    bool ownNames = false;           // the scripts are found by their whole names, not by the digits in front
    uint32_t hintColour = 0xffd7462d;

    // HarmoniaFHD.exe's alone.
    int commonLook = -1;             // the page's number in the pages' common look, which it has below everything; -1 = none
    std::array<float, 4> cover{};    // laid over the picture of an open chapter
    bool lightGlows = false;         // both pieces under the cursor glow
    std::array<int, 2> digitAt{2, -2};
    std::array<int, 2> item{512, 288};
    int arrowsY = 0;                 // of the common look's arrows
    int titleSize = 52;
    std::array<int, 4> titleBox{};   // the title stands in its middle; no width = in that of the screen, by titleMiddle
    bool noneIsFirst = false;        // a script that no chapter begins with counts as the first one's
    bool countsSeen = true;          // unseen() is ever lowered
};
ChapterSelectRules chapterSelectRulesFor(LucaGame game);

class ChapterSelect : public ExtraBase {
public:
    explicit ChapterSelect(Engine& engine);

    void main() override;                      // 12, LUNARiA.exe 0x1402f8600
    void beforeFibers() override;              // 1, 0x1402f8580
    void onStart() override;                   // 14, 0x1402f84c0
    void draw(DrawStep step) override;         // 18, 0x1402fa0a0
    void listFiles(FileList& files) override;  // 31, 0x1402f8130
    int total(int) override { return look_.chapters; }   // 84, 0x1402faa00
    int unseen(int) override { return unseen_; }    // 85, 0x1402faa10
    // Not here: 26, 0x1402f8570. It clears a list at +0xb628 into which nothing in the exe puts anything.

    // The digits a script's name begins with; a chapter's scripts have the same ones as its first script.
    static std::string_view leadingDigits(std::string_view script);
    // In which chapter the scenario is, by the name of its script: the number the name begins with less 1; if that is below 0,
    // its place among `names`. Not found: what the number gave.
    static int chapterOf(std::string_view script, const std::vector<std::string>& names);
    // How many jump points back it is to the beginning of `chosen`. `pending`: how many are kept ready (Context::undoPending;
    // LUNARiA.exe takes one only if there is none). `endsSave`: "save now?" at the end of the scenario was open (ClearSave).
    static int stepsBack(int current, int chosen, int pending, bool endsSave);

protected:
    struct Chapter {
        std::string script;      // its first one
        LanguageStrings title;                // over the pictures
        std::array<std::string, kMostLanguages> question;  // the title as the question has it
    };

    // What the pages of planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe do in another way.
    virtual int currentChapter();                          // where the scenario is
    virtual ItemSelect& currentList() { return list_; }    // the one that the player chooses in
    virtual LanguageStrings questionFor(int chapter);
    virtual void fadeOut(int chapter);
    virtual std::string newGameScript() { return chapters_.back().script; }
    // The fade comes up to its full strength; back when it is there.
    void raise(Fader<int>& fade);
    // The number of a script, -1 if there is none of this name.
    int numberOf(const std::string& script);
    // `text` with the number for "%d" and the name for "%s".
    static std::u16string filledIn(std::string text, int number, const std::string& name);

    virtual void readChapters();
    void openPictures();
    void addItems();
    void addTurnButtons();                                               // 0x1402fa5c0
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);   // 0x1402fa320
    void drawTurnButton(ItemSelect::Item& item);                         // 0x14007d6e0
    void drawTitle();
    void showCurrentChapter();
    bool seen(int chapter);
    int chapterUnderCursor();
    bool closeAsked();
    void leave(bool slides);
    // The question, and then the way there. False: the player wants to stay.
    bool goTo(int chapter);
    void jumpForward(int chapters);
    virtual void startNewGame(int chapter);

    const ChapterSelectRules look_;
    Engine& engine_;
    std::vector<Chapter> chapters_;     // 0x1416f0af8, 0x1416f0b10: the ten, and the script a new game begins with
    ExtraLook common_;                  // its hints and, in HarmoniaFHD.exe, the rest of it
    ImageList pictures_;                // +0x8e50
    PicturePointer<Image> digits_;      // +0x90a8: 0 to 9 side by side
    PicturePointer<ImageRef> frame_;    // +0x9118: around each picture
    PicturePointer<ImageRef> light_;    // +0x9188: the same under the cursor
    PicturePointer<ImageRef> glow_;     // +0x91c0: over that
    PicturePointer<ImageRef> cover_;    // HarmoniaFHD.exe +0x8e68
    PicturePointer<Image> plate_;       // +0x91f8: behind the title
    ItemSelect list_;                   // +0x92a0
    GuideButtons &left_, &right_;       // +0xdf8, +0x1960 (the other two rows, +0x24c8 and +0x3030, stay empty)
    bool shown_ = false;                // +0xb620
    int unseen_ = 0;                    // +0xb624
    Text title_;                        // +0xb6b8
};

}  // namespace nyan::luca
