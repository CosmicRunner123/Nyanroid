#pragma once

// What the pages behind the title of LITBUS_WIN32.exe have in common (class cExtraBase there, vtable 0x795714, constructor
// 0x4a1050): the gallery, the music, the choice of a music. It is not the later games' class (extra_base.hpp): the pages lie side
// by side and slide, each has a cursor of its own in a grid of cells, and at the foot is a strip with the pages' numbers, along
// which one can be dragged.

#include <array>
#include <cstdint>
#include <functional>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class EarlyExtra : public Task {
public:
    explicit EarlyExtra(Engine& engine);

    void beforeFibers() override;  // 1, 0x49dba0 in the gallery and the music page: the key for the language

    // Slot 62: is there something to choose at this place? 0x4d4e20 (always).
    virtual bool hasItem(int page, int column, int row);
    // Slot 64: a page comes into sight, 65: it is the one on show. Both do nothing in the base.
    virtual void onPageComing(int page);
    virtual void onPageShown(int page);
    // How much there is on all pages, and how much of it hasn't been seen (slots 63 and 64 of the pages that show a percentage).
    virtual int total() { return 1; }
    virtual int unseen() { return 0; }

    // The percentage shown, 0x52eb90: more than nothing is never 0.
    int percentSeen();

protected:
    static constexpr int kMostPages = 32;
    static constexpr uint64_t kClose = bits(Key::Cancel, Key::Escape, Key::X);         // 0x4000, 0x40008
    static constexpr uint64_t kDecide = bits(Key::Decide, Key::Space);                 // 0x2000, 2
    static constexpr uint64_t kForward = bits(Key::PadR1, Key::PageDown, Key::C);      // 0x800, 0x80020
    static constexpr uint64_t kBackward = bits(Key::PadL1, Key::PageUp, Key::Z);       // 0x400, 0x20010
    static constexpr int kCloseSound = 2, kMoveSound = 3, kDecideSound = 4, kNoSound = 5, kPageSound = 6;
    static constexpr int kPreviousArrow = 0x10, kNextArrow = 0x11;                     // areas in arrows_
    static constexpr int kFirstMark = 10000;                                           // ... and in marks_

    void sound(int number) const;
    Point offset() const { return {x(), y()}; }
    // The mover stands still: 0x1078 is neither 1 nor 3, nor 2 on its way.
    bool pagesRest() { return !mover_.busy(); }
    float scrolled() { return mover_.value(); }
    void setPageCount(int pages) { pages_ = pages; }
    // 0x52e530: the parts every page has, behind the page's own pictures.
    void openBase(ImageList& pictures);
    // 0x52f0c0: where the strip of page numbers can be touched, once the hints are there.
    void addMarks();
    // A turning arrow's picture (0x52e530 cuts it, 0x529a70 makes it touchable 40 around).
    void setArrows(Image* left, Image* right);

    // The page before or behind; it slides there in 16 frames and comes back then. False: there is none. `sound` 0: silent.
    // `edge`: the cursor goes to the far column. 0x4a1ce0, 0x4a1a20.
    bool previousPage(int sound, bool edge);
    bool nextPage(int sound, bool edge);
    // The direction keys. True: they were used. 0x4a14c0.
    bool moveCell();
    // The cell under the mouse or the finger, -1 = none, and the cursor goes there. `byRow`: the areas count along the rows, else
    // down the columns. `tapSounds`: a sound even for the tap that chooses. 0x4a1180.
    int hover(TouchAreas& areas, bool byRow, bool tapSounds);
    // The strip at the foot, and the digits. True: something was done. `moves`: the cursor comes along. 0x4a2070.
    bool dragStrip(bool moves);
    // What the pages ask one after the other: an arrow, a key, the wheel or a flick. 1 forward, -1 back, 0 nothing. Written out in
    // 0x533a30 and the others.
    int turnAsked();

    // How bright the cursor is now, 0 while something else has the input. 0x4a1fa0.
    int cursorLight();
    // The light starts again with the cursor's movement.
    void lightCursor();

    void drawPercent(Image* digits);                                  // 0x52eb90
    static void drawDigit(Image* digits, int x, int y, int height, int digit);  // 0x52ec70
    void drawArrows(int y, int page, int pages, bool round);          // 0x52ef40
    void drawGlowingArrows(int y);                                    // 0x52ed50: at the edges, coming and going
    // 0x52f270. `bottom`: the page's lower edge; `colour`: of the mark and the numbers. `label`: draws what stands in a mark instead
    // of the number: x, y, the width, the page and the one on show.
    using Label = std::function<void(int x, int y, int step, int page, int now)>;
    void drawStrip(int bottom, uint32_t colour, const Label& label = {});
    void drawHints();                                                 // the two rows of the page itself

    Engine& engine_;
    SlideScreen slide_;                       // +0xff8
    std::array<GuideButtons, 4> hints_;       // +0xa58, +0xbc0; +0xd28, +0xe90 one screen lower, for what slides in
    int columns_ = 1, rows_ = 1;              // +0x1048, +0x104c
    int pages_ = 1;                           // +0x1050
    int page_ = 0;                            // +0x1054
    int coming_ = -1;                         // +0x1058: the page it slides to
    TaskOffsets::Fade mover_;                 // +0x105c
    std::array<int, kMostPages> column_{};    // +0x10c4
    std::array<int, kMostPages> row_{};       // +0x1144
    bool staysOnPage_ = false;                // +0x11c4: the direction keys go round on the page
    bool goesRound_ = false;                  // +0x11c5: from the last page to the first, but not with the direction keys
    double lightSince_ = 0.0;                 // +0x11c8
    double arrowsSince_ = 0.0;                // +0x11d8
    int blink_ = 0;                           // +0x11e0
    TouchAreas arrows_;                       // where 0x529a70 puts them
    TouchAreas marks_;                        // +0x130c
    PicturePointer<Image> leftArrow_, rightArrow_;  // +0x120c, +0x1210
    PicturePointer<Image> numbers_;           // +0x1308

private:
    bool turn(int by, int sound, bool edge);
    void waitForPage();   // it comes to rest at coming_, which is the page from then on
    float widthOf(int pages) const { return static_cast<float>(width * pages); }

    int stripX_ = 0, stripWidth_ = 0;         // +0x12f4, +0x12f8
    int dragFrom_ = 0;                        // +0x12fc
    int dragged_ = -1;                        // +0x1300: the mark the finger came down on
    bool dragBegins_ = false;                 // +0x1304
};

}  // namespace nyan::luca
