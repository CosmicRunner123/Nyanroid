// The page to save and load: how it looks. Each game has functions of its own for this, outside of the class's own code:
//
//                     Kanon.exe      CARTAGRA.exe   LUNARiA.exe    AIR.exe
//   openLook          0x1403102a0    0x140374570    0x14030f220    0x14030fa70
//   prepareLook       -              0x140375950    0x14030fae0    -              (from slot 3)
//   drawInfo          0x140310ae0    0x140375dc0    0x14030fdd0    0x140310270
//   drawHead          0x140311d10    -              0x140310da0    0x140311380
//   drawFrame         0x140311e60    0x140376e90    0x140310f00    0x1403114f0
//   addTurnButtons    0x140312020    0x140376fe0    0x140311170    0x1403116e0
//   drawMarks         0x140312400    0x140377830    0x140311620    0x140311b90
//   drawTurnButton    0x14007dc70    0x1403784a0    0x14007d6e0    0x14007e5c0
//
// The pictures' names and the texts that are only in the exe are read from the player's exe, by address.
//
// CARTAGRA.exe alone has the player's comments: drawMemo() is 0x140377510, and the ends of 0x140374570, 0x140375950 and
// 0x140375dc0 are placeMemo(), keepMemo() and prepareMemo().

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/nine_cells.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"

namespace nyan::luca {

namespace {

// A picture: by number, or by the address of its name in the exe.
struct Picture {
    int id = 0;
    uint64_t name = 0;
};

// What saving and loading have each for itself.
struct Colours {
    Picture background, empty, frame;
    uint32_t hint = 0, greyBox = 0, greyText = 0;
    uint32_t hintBelow = 0, greyBoxBelow = 0;  // 0 = as above
    uint32_t mark = 0, markBelow = 0, now = 0;
    uint32_t box = 0;    // of the head (where the game draws one)
    uint32_t dots = 0;
    uint32_t light = 0;  // over the place under the cursor, without alpha
    uint32_t strip = 0;  // drawHead(): at the pages' sides
    uint32_t frameTurn = 0xffffffff;  // of the buttons that turn the pages
    uint32_t emptyColour = 0;         // 0 = the picture's own
    uint32_t outline = 0;             // of the place's number; 0 = see Look::outlineInHintColour
    uint32_t boxLight = 0xffffffff;   // of the head's inner box
    uint32_t hintText = 0xffffffff;
    Picture underFrame, row;          // KOUSAI_TOSHI.exe: under the frame; a whole row
};

// The three languages' texts in the exe.
using Addresses = std::array<uint64_t, kMostLanguages>;

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The exes' search for these ignores the case of ASCII letters.
size_t findAnyCase(const std::string& text, const std::string& part, size_t from = 0) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    const auto at = std::search(text.begin() + static_cast<std::ptrdiff_t>(std::min(from, text.size())), text.end(), part.begin(), part.end(),
                                [&](char a, char b) { return lower(a) == lower(b); });
    return at == text.end() && !part.empty() ? std::string::npos : static_cast<size_t>(at - text.begin());
}

void removeAll(std::string& text, const std::string& part) {
    if (part.empty()) return;
    for (size_t at = 0; (at = findAnyCase(text, part, at)) != std::string::npos;) text.erase(at, part.size());
}

// The exes' formatter, as far as their dates need it: %d, %4d, %04d, %s.
struct Value {
    Value(int value) : number(value) {}
    Value(std::string value) : text(std::move(value)) {}
    int number = 0;
    std::string text;
};
std::string formatted(const std::string& format, std::initializer_list<Value> values) {
    std::string result;
    auto value = values.begin();
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%' || i + 1 == format.size()) {
            result += format[i];
            continue;
        }
        size_t at = i + 1;
        const bool zeros = format[at] == '0';
        size_t wide = 0;
        while (at < format.size() && format[at] >= '0' && format[at] <= '9') wide = wide * 10 + static_cast<size_t>(format[at++] - '0');
        if (at == format.size() || (format[at] != 'd' && format[at] != 's') || value == values.end()) fail("Luca System: an unknown format in the exe");
        const std::string one = format[at] == 'd' ? std::to_string(value->number) : value->text;
        if (one.size() < wide) result.append(wide - one.size(), zeros ? '0' : ' ');
        result += one;
        ++value;
        i = at;
    }
    return result;
}

uint32_t withAlpha(int alpha, uint32_t colour) { return static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | (colour & 0xffffff); }

void paint(Image& image, uint32_t colour) { image.color = {colour, colour, colour, colour}; }

void setAlphas(Image& image, uint32_t alpha) {
    for (uint32_t& corner : image.color) corner = (corner & 0xffffff) | alpha << 24;
}

}  // namespace

struct SaveLoad::Look {
    Colours save, load;
    uint32_t nowNumber = 0xffffffff, markNumber = 0xffffffff;
    uint32_t foot = 0;
    uint32_t emptyAlpha = 0;                       // 0 = as it is
    bool hintWidths = false;
    std::array<std::array<int, kMostLanguages>, 3> widths{};    // of the hints 0, 1 and 2
    bool closeAsWide = false;                      // the hint to close is as wide in every language as in the one with the longest word
    Picture quickBackground, underFrame, savedFrame, pen;
    Addresses memoHint{};                          // what stands where a comment is missing

    // drawHead()
    bool strips = true;
    int stripGap = 10, stripWidth = 16, stripMore = 2;

    // addTurnButtons(): the picture is `turnSheet` (by the screen's width) or the one the logic has opened.
    int turnSheet = 0, turnSheet1280 = 0;
    int turnMargin = 6, turnMargin1280 = 6;
    int turnSize = 40;                             // 0 = half the picture's width
    int turnOver = 40;                             // how far down the light one is in the picture
    int turnTop = 0;                               // 0 = by the pages' middle
    int turnRight = 0;                             // how much more is free at the right side
    int turnDown = 0;
    bool turnGlows = false;                        // but as bright as the cursor's glow while no mouse is used
    bool turnTouchMore = false;
    bool turnFaint = false;                        // drawn in one colour, half as strong without the pointer
    bool turnPlain = false;                        // drawn without what moves a picture (0x140113cd0)

    // drawMarks()
    int rowRadius = -1, nowRadius = -1;            // -1 = 8 at 1280, larger on larger screens
    bool rowInFoot = false;                        // the row is as high as the hints' line, whatever the marks are
    int nowLower = 0;                              // the box of this page's mark is so much less high
    int rowDown = 1, rowMore = 0;
    int nowIn = 2, nowDown = 3;
    int numberDown1280 = 2, numberDown = -1;       // against the middle

    // drawFrame()
    enum class Frame { Light, LightAndLine, Pictures, GlowBeneath } frame = Frame::Light;
    int frameOut = 1;
    int framePercent = 100;                        // of the frame's picture
    int frameLight = 32;                           // how strong the light over the place is at most

    // drawInfo(): the head's box.
    bool boxEachTime = true;                       // else prepareLook() has drawn it into infoBox_
    bool hasBox = true;
    int boxX = 0xda, boxAround = 5, boxWidth = 0x40c;
    int dotsSize = 0x1c, dotsDown = 0;
    uint64_t dotsText = 0;
    // Number and date.
    bool rightAligned = false;                     // they end at x = 0x186, and the quick save has no name
    int left = 0x10, down = 5, quickDown = 0x11;
    int middleOf = 0;                              // the number stands in the middle of so much, as the word for the quick save would
    int numberTop = 0, dateTop = 0, timeTop = 0;   // with middleOf
    int dateEnd = 0;                               // a date of less than `dateMost` ends here, the time with it
    int dateMost = 0;
    int timeAcrossEnglish = 74;                    // at 1280
    uint64_t frenchDate = 0, frenchMonths = 0;     // planetarian_SnowGlobe.exe: the day first, in small letters, narrower where it is long
    bool outlineInHintColour = false;              // else the outline of the number is of colour 0, which nobody sees
    int fixedDateSize = 0;                         // 0 = 0x18 at 1280, 0x26 on others
    int fixedNumberSize = 0;                       // 0 = 32 at 1280, larger on larger screens
    uint64_t numberFormat = 0, englishDate = 0, timeFormat = 0, dateFormat = 0, months = 0;
    Addresses quickNames{};
    // Chapter and words.
    int textX = 0xda, chapterSize = 0x1c, chapterDown = 5, wordsDown = 0x29;
    int wordsDownEnglish1920 = 0;                  // 0 = no other
    uint32_t textColour = 0xff000000;
    bool englishChapter = false;                   // the chapter is the English one in every language
    bool alwaysNew = false;                        // the words are laid out in every frame
    uint64_t styledStart = 0, styledStart2 = 0, styledSize = 0, noNewLineTag = 0;

    static Look kanon();
    static Look harmonia();
    static Look snowGlobe();
    static Look air();
    static Look lunaria();
    static Look cartagra();
    static Look summerPockets();
    static Look kousai();
    static Look loopers();
    static Look littleBusters();
};

// Kanon.exe 0x1403102a0 and the functions behind it.
SaveLoad::Look SaveLoad::Look::kanon() {
    Look look;
    look.load = {.background = {0xfa56}, .empty = {0xfa59}, .frame = {0xfa5c}, .hint = 0xffaa6432, .greyBox = 0x80aa6432, .greyText = 0x50ffffff,
                 .mark = 0xffbe7d4b, .markBelow = 0xffbe7d4b, .now = 0xff87461e, .box = 0xff965528, .dots = 0xffbe7d4b, .light = 0xfff5a0, .strip = 0x20c8ffff};
    look.save = {.background = {0xfae9}, .empty = {0xfaec}, .frame = {0xfaed}, .hint = 0xffd29600, .greyBox = 0x80d29600, .greyText = 0x50ffffff,
                 .mark = 0xffd7aa55, .markBelow = 0xffd7aa55, .now = 0xff8c5a00, .box = 0xffd29600, .dots = 0xffd7aa55, .light = 0xfff5a0, .strip = 0x20ffc8c8};
    look.dotsText = 0x14049d420;
    look.numberFormat = 0x14049d4ac, look.englishDate = 0x14049d4b8, look.timeFormat = 0x14049d4c8, look.dateFormat = 0x14049d498;
    look.months = 0x140573ff0;
    look.quickNames = {0x14049bb30, 0x14049bb20, 0x14049bb60};
    look.styledStart = 0x14049d4e8, look.styledSize = 0x14049d4d8, look.noNewLineTag = 0x14049d518;
    return look;
}

// HarmoniaFHD.exe 0x1402f6830 and the functions behind it (0x1402f7400, 0x1402f7960, 0x1402f89c0, 0x1402f8b10, 0x1402f8d10, 0x1402f90e0).
SaveLoad::Look SaveLoad::Look::harmonia() {
    constexpr auto at = [](uint64_t address) { return ExeImage::kHere | address; };
    Look look;
    look.load = {.background = {0xfa64}, .empty = {0xfa67}, .frame = {0xfa6a}, .hint = 0xff965a0f, .greyBox = 0x8085491b, .greyText = 0x50ffffff,
                 .mark = 0xffb48c5a, .markBelow = 0xffd7b982, .now = 0xff965a0f, .box = 0xff965a0f, .dots = 0xffd7b982, .light = 0xfff5a0,
                 .strip = 0x20c8ffff};
    look.save = {.background = {0xfafe}, .empty = {0xfb01}, .frame = {0xfb02}, .hint = 0xff5028a5, .greyBox = 0x805028a5, .greyText = 0x50ffffff,
                 .mark = 0xff8269be, .markBelow = 0xff9691c8, .now = 0xff5028a5, .box = 0xff5028a5, .dots = 0xff9691c8, .light = 0xb4b4ff,
                 .strip = 0x20ffc8c8};
    look.hintWidths = look.closeAsWide = true;
    look.widths = {{{0xb3, 0xb3, 0}, {0xb0, 0xb0, 0}, {}}};
    look.stripGap = 42, look.stripWidth = 24, look.stripMore = 2;
    look.turnMargin = look.turnMargin1280 = 48, look.turnRight = -3, look.turnSize = 60, look.turnOver = 60, look.turnTop = 606;
    look.rowInFoot = true, look.rowDown = 0, look.nowIn = 3, look.nowDown = 6, look.nowLower = 4, look.numberDown1280 = look.numberDown = 1;
    look.frameOut = 2;
    look.boxEachTime = false, look.boxX = 374, look.boxAround = 25, look.boxWidth = 1488, look.dotsSize = 38, look.dotsDown = 64;
    look.dotsText = at(0x140484880);
    look.outlineInHintColour = true;
    look.middleOf = 374, look.numberTop = 31, look.dateTop = 90, look.timeTop = 140, look.dateEnd = 340, look.dateMost = 324;
    look.numberFormat = at(0x140484944), look.englishDate = at(0x1404849b0), look.timeFormat = at(0x140484958), look.dateFormat = at(0x140484968);
    look.months = at(0x140559c80);
    look.quickNames = {at(0x140483070), at(0x1404830a0), at(0x140483090)};
    look.textX = 378, look.chapterSize = 38, look.chapterDown = 26, look.wordsDown = 78;
    look.styledStart = at(0x140484980), look.styledSize = at(0x1404849c8), look.noNewLineTag = at(0x1404849bc);
    return look;
}

// planetarian_SnowGlobe.exe 0x14031eaa0 and the functions behind it (0x14031f320, 0x140320720, 0x140320880, 0x140320a60, 0x140321220,
// 0x140321fe0).
SaveLoad::Look SaveLoad::Look::snowGlobe() {
    constexpr auto at = [](uint64_t address) { return ExeImage::kHere | address; };
    Look look;
    look.load = {.background = {0, at(0x1404ac7c0)}, .empty = {0, at(0x1404ac7a8)}, .frame = {0xfa5e}, .hint = 0xffffd269, .greyBox = 0x50ffd269,
                 .greyText = 0x80ffffff, .hintBelow = 0xffaa7300, .greyBoxBelow = 0x50aa7300, .mark = 0x64c82832, .markBelow = 0x50e6505a,
                 .now = 0xffff323c, .box = 0x50c8323c, .dots = 0xffc8323c, .light = 0xe1ffff, .strip = 0x10c8ffff, .emptyColour = 0xffc8323c,
                 .outline = 0xffbe7878, .boxLight = 0xb4fff0f0};
    look.save = {.background = {0, at(0x1404ac7d8)}, .empty = {0, at(0x1404ac7a8)}, .frame = {0xfa5e}, .hint = 0xffffd269, .greyBox = 0x50ffd269,
                 .greyText = 0x80ffffff, .hintBelow = 0xffaa7300, .greyBoxBelow = 0x50aa7300, .mark = 0x648200c8, .markBelow = 0x50aa50e1,
                 .now = 0xff8200a7, .box = 0x508200e6, .dots = 0xff8200e6, .light = 0x7d9bff, .strip = 0x10ffc8c8, .emptyColour = 0xff8200c8,
                 .outline = 0xffa06ed2, .boxLight = 0xb4f0f0ff};
    look.stripGap = 10, look.stripWidth = 16, look.stripMore = 1;
    look.turnSheet = 0, look.turnMargin = look.turnMargin1280 = 0, look.turnSize = 0, look.turnOver = 0, look.turnDown = 2;
    look.turnFaint = look.turnGlows = true;
    look.rowRadius = 0, look.nowRadius = 18, look.rowDown = 1, look.nowIn = 2, look.nowDown = 3, look.numberDown1280 = look.numberDown = 2;
    look.frameOut = 0, look.framePercent = 60, look.frameLight = 40;
    look.boxX = 218, look.boxAround = 5, look.boxWidth = 1020, look.dotsSize = 30, look.dotsText = at(0x1404ac8b0);
    look.timeAcrossEnglish = 78;
    look.numberFormat = at(0x1404ac934), look.englishDate = at(0x1404ac978), look.timeFormat = at(0x1404ac940), look.dateFormat = at(0x1404ac950);
    look.months = at(0x140584ee0), look.frenchDate = at(0x1404ac968), look.frenchMonths = at(0x140584e80);
    look.quickNames = {at(0x1404aa468), at(0x1404aa458), at(0x1404ac928), at(0x1404aa480), at(0x1404aa4c0)};
    look.textX = 218, look.chapterSize = 30, look.chapterDown = 5, look.wordsDown = 43;
    return look;
}

// AIR.exe 0x14030fa70 and the functions behind it.
SaveLoad::Look SaveLoad::Look::air() {
    Look look = kanon();
    look.load = {.background = {0xfa56}, .empty = {0xfa59}, .frame = {0xfa5c}, .hint = 0xffc8785f, .greyBox = 0x80c8785f, .greyText = 0x50ffffff,
                 .mark = 0xffe1a08c, .markBelow = 0xffe1a08c, .now = 0xffc3644b, .box = 0xffc8785f, .dots = 0xffe1a08c, .light = 0xfff5a0, .strip = 0x20c8ffff};
    look.save = {.background = {0xfaea}, .empty = {0xfaed}, .frame = {0xfaee}, .hint = 0xffe1a54b, .greyBox = 0x80e1a54b, .greyText = 0x50ffffff,
                 .mark = 0xffdcaf69, .markBelow = 0xffdcaf69, .now = 0xffcd8200, .box = 0xffe1a54b, .dots = 0xffdcaf69, .light = 0xfff5a0, .strip = 0x20ffc8c8};
    look.dotsText = 0x140495850;
    look.numberFormat = 0x140495844, look.englishDate = 0x140495918, look.timeFormat = 0x1404958c0, look.dateFormat = 0x1404958d0;
    look.months = 0x14056dcd0;
    look.quickNames = {0x140493f68, 0x140493f98, 0x140493f88};
    look.styledStart = 0x1404958e8, look.styledSize = 0x140495930, look.noNewLineTag = 0x140495924;
    return look;
}

// LUNARiA.exe 0x14030f220 and the functions behind it.
SaveLoad::Look SaveLoad::Look::lunaria() {
    Look look;
    look.load = {.background = {0, 0x14049b248}, .empty = {0, 0x14049b288}, .frame = {0, 0x14049b258}, .hint = 0xffd7462d, .greyBox = 0x3cd7462d,
                 .greyText = 0x3cffffff, .mark = 0xfffabe7d, .markBelow = 0xfff0aa64, .now = 0xffd7462d, .box = 0xffe69646, .dots = 0xffe69646,
                 .light = 0xfff5a0, .strip = 0x10c8ffff};
    look.save = {.background = {0, 0x14049b2b8}, .empty = {0, 0x14049b2a0}, .frame = {0, 0x14049b270}, .hint = 0xff4b2dcd, .greyBox = 0x3c4b2dcd,
                 .greyText = 0x3cffffff, .mark = 0xffaa91ff, .markBelow = 0xff9678ff, .now = 0xff4b2dcd, .box = 0xff6941ff, .dots = 0xff6941ff,
                 .light = 0xb4b4ff, .strip = 0x10ffc8c8};
    look.foot = 0xffffffff;
    look.emptyAlpha = 0xff;
    look.hintWidths = true;
    look.widths = {{{0xb3, 0xb3, 0}, {0xb0, 0xb0, 0}, {0xa8, 0xa8, 0}}};
    look.stripGap = 15, look.stripWidth = 24, look.stripMore = 1;
    look.turnMargin = 0x1b, look.turnMargin1280 = 0xc, look.turnSize = 0, look.turnOver = 0x3c, look.turnTouchMore = true, look.turnPlain = true;
    look.rowRadius = 4, look.nowRadius = 12, look.rowDown = 0, look.rowMore = 4, look.nowIn = 3, look.nowDown = 3;
    look.numberDown1280 = look.numberDown = 0;
    look.frame = Frame::LightAndLine, look.frameOut = 2;
    look.boxEachTime = false, look.boxX = 0x174, look.boxAround = 8, look.boxWidth = 0x5c8, look.dotsSize = 0x28, look.dotsText = 0x14049b2d0;
    look.left = 0x18, look.down = 8, look.quickDown = 20;
    look.outlineInHintColour = true;
    look.numberFormat = 0x14049b38c, look.englishDate = 0x14049b3f8, look.timeFormat = 0x14049b3a0, look.dateFormat = 0x14049b3b0;
    look.months = 0x140575a70;
    look.quickNames = {0x1404999d8, 0x140499a08, 0x1404999f8};
    look.textX = 0x174, look.chapterSize = 0x28, look.chapterDown = 8, look.wordsDown = 0x3c;
    look.englishChapter = true;
    look.styledStart = 0x14049b3c8, look.styledSize = 0x14049b410, look.noNewLineTag = 0x14049b404;
    return look;
}

// CARTAGRA.exe 0x140374570 and the functions behind it.
SaveLoad::Look SaveLoad::Look::cartagra() {
    Look look;
    look.load = {.background = {0, 0x14050d400}, .empty = {0, 0x14050d3b8}, .frame = {0, 0x14050d3a0}, .hint = 0xff583c3c, .greyBox = 0x3c583c3c,
                 .greyText = 0x3cffffff, .mark = 0xc8000000, .markBelow = 0xc8000000, .now = 0xff583c3c, .frameTurn = 0xff783c3c};
    // (The grey box of the page to save is of another colour than its hints: exe.)
    look.save = {.background = {0, 0x14050d410}, .empty = {0, 0x14050d3b8}, .frame = {0, 0x14050d3a0}, .hint = 0xff222251, .greyBox = 0x3c4e345d,
                 .greyText = 0x3cffffff, .mark = 0xc8000000, .markBelow = 0xc8000000, .now = 0xff222251, .frameTurn = 0xff1e1e96};
    look.markNumber = 0xffa0a0a0;
    look.foot = 0xff191919;
    look.emptyAlpha = 0x80;
    look.quickBackground = {0, 0x14050d3f0}, look.underFrame = {0, 0x14050d388}, look.savedFrame = {0, 0x14050d3d0};
    look.pen = {0, 0x14050d420}, look.memoHint = {0x1404f9bb0, 0x1404f9bd0, 0x1404f9bf0};
    look.strips = false;
    look.turnSheet = 0xf817, look.turnSheet1280 = 0xf810;
    look.turnMargin = 0x12, look.turnMargin1280 = 0xc, look.turnSize = 0, look.turnOver = 0, look.turnFaint = true;
    look.nowRadius = 12, look.nowIn = 3, look.nowDown = 4;
    look.numberDown1280 = look.numberDown = 1;
    look.frame = Frame::Pictures, look.frameOut = 0xb;
    look.hasBox = false;
    look.rightAligned = true, look.fixedDateSize = 0x25, look.fixedNumberSize = 0x28;
    look.numberFormat = 0x14050d4c4, look.englishDate = 0x14050d530, look.timeFormat = 0x14050d4d8, look.dateFormat = 0x14050d4e8;
    look.months = 0x1405a1a70;
    look.textX = 0x1a6, look.chapterSize = 0x28, look.chapterDown = 8, look.wordsDown = 0x3c, look.wordsDownEnglish1920 = 0x48;
    look.textColour = 0xffffffff;
    look.alwaysNew = true;
    look.styledStart = 0x14050d500, look.styledSize = 0x14050d548, look.noNewLineTag = 0x14050d53c, look.styledStart2 = 0x14050d564;
    return look;
}

// KOUSAI_TOSHI.exe 0x140364390 and the functions behind it (0x140365340, 0x140365600, 0x140366310).
SaveLoad::Look SaveLoad::Look::kousai() {
    constexpr auto at = [](uint64_t address) { return ExeImage::kHere | address; };
    Look look;
    look.load = {.background = {0xf893}, .frame = {0xf89a}, .hint = 0xff805040, .greyBox = 0x3c805040, .greyText = 0x3c000000,
                 .mark = 0xffb98552, .markBelow = 0xffb98552, .now = 0xffc49a00, .hintText = 0xff000000, .underFrame = {0xf899}, .row = {0xf896}};
    look.save = {.background = {0xf92c}, .frame = {0xf931}, .hint = 0xff4e345d, .greyBox = 0x3c4e345d, .greyText = 0x3c000000,
                 .mark = 0xff9652b9, .markBelow = 0xff9652b9, .now = 0xff282dc3, .hintText = 0xff000000, .underFrame = {0xf930}, .row = {0xf92f}};
    look.markNumber = 0xff000000;
    look.strips = look.hasBox = false;
    look.frame = Frame::GlowBeneath;
    look.timeFormat = at(0x14050eee0), look.dateFormat = at(0x14050eed0), look.englishDate = at(0x14050eef8), look.months = at(0x14059fa30);
    return look;
}

// SummerPocketsRB.exe, whose code can't be read: not checked in SummerPocketsRB.exe. Data: the pictures and texts, by their names and
// words in its plain sections. fitted: the colours, from those pictures. guess: the shape is Kanon.exe's, the places LUNARiA.exe's,
// whose screen is as large.
SaveLoad::Look SaveLoad::Look::summerPockets() {
    Look look = lunaria();
    look.load = {.background = {0, 0x1406fca40}, .empty = {0, 0x1406fca28}, .frame = {0, 0x1406fca10}, .hint = 0xfff08250, .greyBox = 0x80f08250,
                 .greyText = 0x50ffffff, .mark = 0xfff0aa82, .markBelow = 0xfff0aa82, .now = 0xffd2643c, .box = 0xfff08250, .dots = 0xfff0aa82,
                 .light = 0xfff5a0, .strip = 0x20c8ffff};
    look.save = {.background = {0, 0x1406fca90}, .empty = {0, 0x1406fca78}, .frame = {0, 0x1406fca50}, .hint = 0xff8250e6, .greyBox = 0x808250e6,
                 .greyText = 0x50ffffff, .mark = 0xffaa8cf0, .markBelow = 0xffaa8cf0, .now = 0xff6432c8, .box = 0xff8250e6, .dots = 0xffaa8cf0,
                 .light = 0xb4b4ff, .strip = 0x20ffc8c8};
    look.frame = Frame::Light, look.frameOut = 4;  // Data: the frame's picture is 8 larger than a save's
    look.englishChapter = false;
    look.dotsText = 0x1406fcb10;
    look.numberFormat = 0x1406fcb9c, look.englishDate = 0x1406fcba8, look.timeFormat = 0x1406fcbb8, look.dateFormat = 0x1406fcb88;
    look.months = 0x1407feab0;
    look.quickNames = {0x1406fae58, 0x1406fae48, 0x1406fae88};
    look.styledStart = 0x1406fcbd8, look.styledSize = 0x1406fcbc8, look.noNewLineTag = 0x1406fcc08;
    return look;
}

// LOOPERS.exe, whose code can't be read: not checked in LOOPERS.exe. Data: the pictures (their names are not in its plain sections, so
// they go by number) and the texts. fitted: the colours, from the pictures. guess: the rest is LUNARiA.exe's.
SaveLoad::Look SaveLoad::Look::loopers() {
    Look look = lunaria();
    look.load = {.background = {63532}, .empty = {63533}, .frame = {63534}, .hint = 0xff202020, .greyBox = 0x3c202020,
                 .greyText = 0x3cffffff, .mark = 0xff303030, .markBelow = 0xff303030, .now = 0xff8200d2, .box = 0xff303030, .dots = 0xff505050,
                 .light = 0xffffff, .strip = 0x10ffffff, .frameTurn = 0xffffffff};
    look.save = look.load;
    look.save.background = {63663}, look.save.empty = {63664}, look.save.frame = {63665};
    look.foot = 0xff202020;
    look.turnOver = 0, look.turnFaint = true, look.turnPlain = false;  // Data: the arrows have one look only
    look.englishChapter = false;
    look.dotsText = 0;
    look.numberFormat = 0x140443ddc, look.englishDate = 0x140443e28, look.timeFormat = 0x140443df0, look.dateFormat = 0x140443e00;
    look.months = 0x1406f4cc0;
    look.quickNames = {0x140441188, 0x1404411b8, 0x1404411a8};
    look.styledStart = look.styledStart2 = look.styledSize = look.noNewLineTag = 0;
    return look;
}

// LITBUS_WIN32.exe 0x4a3150, 0x534ca0; the rest is in save_load_glass.cpp and save_load_early.cpp.
SaveLoad::Look SaveLoad::Look::littleBusters() {
    Look look;
    look.load = {.background = {0xfa2f}, .empty = {0xfa30}, .hint = 0xffff5a28, .greyBox = 0xffff5a28, .greyText = 0x50ffffff};
    look.save = {.background = {0xfa50}, .empty = {0xfa51}, .hint = 0xff1e82ff, .greyBox = 0xff1e82ff, .greyText = 0x50ffffff};
    look.emptyAlpha = 0x73;
    return look;
}

const SaveLoad::Look& SaveLoad::look() const {
    static const Look kanon = Look::kanon(), air = Look::air(), lunaria = Look::lunaria(), cartagra = Look::cartagra(),
                      summerPockets = Look::summerPockets(), loopers = Look::loopers(),
                      littleBusters = Look::littleBusters(), harmonia = Look::harmonia(), snowGlobe = Look::snowGlobe(), kousai = Look::kousai();
    switch (rules_.look) {
        case SaveLoadRules::Look::LittleBusters: return littleBusters;
        case SaveLoadRules::Look::SummerPockets: return summerPockets;
        case SaveLoadRules::Look::Loopers: return loopers;
        case SaveLoadRules::Look::Air: return air;
        case SaveLoadRules::Look::Harmonia: return harmonia;
        case SaveLoadRules::Look::SnowGlobe: return snowGlobe;
        case SaveLoadRules::Look::Kousai: return kousai;
        case SaveLoadRules::Look::Lunaria: return lunaria;
        case SaveLoadRules::Look::Cartagra: return cartagra;
        case SaveLoadRules::Look::Kanon: break;
    }
    return kanon;
}

// A text of the exe, by its address.
std::string SaveLoad::exeText(uint64_t address) const {
    if (address == 0) return {};
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: the save page's texts can't be read from this build of the exe");
    return engine_.exe->string(address);
}

// Kanon.exe 0x1403102a0, CARTAGRA.exe 0x140374570, LUNARiA.exe 0x14030f220, AIR.exe 0x14030fa70. The exes have it all written
// out for the modes 1 and 3 and once more for 0.
void SaveLoad::openLook() {
    const Look& look = this->look();
    const Colours& colours = mode() == kSave ? look.save : look.load;
    const auto open = [this](const Picture& picture) {
        if (picture.id != 0) return track(images_.open(picture.id));
        if (picture.name != 0) return track(images_.open(exeName(picture.name, width)));
        return PicturePointer<Image>();
    };
    const auto openOwn = [this](Image& image, const Picture& picture) {
        if (picture.id != 0) {
            image.open(picture.id);
        } else if (picture.name != 0) {
            if (const auto id = engine_.files->find(FileKind::Images, exeName(picture.name, 0))) image.open(*id);
        }
    };

    leftHints_.setUp(GuideButtons::kLeft, true);
    rightHints_.setUp(GuideButtons::kRight, true);
    rightHints_.add(kCloseHint, 0x4000, text(FixedText::HintClose), 0, -1);
    leftHints_.add(kDeleteHint, 0x20000000000, text(FixedText::HintDelete), 4, -1);
    leftHints_.add(kNewestHint, 0x400000000, text(FixedText::HintLatest), 4, -1);
    if (look.hintWidths) {
        leftHints_.setWidths(kDeleteHint, look.widths[kDeleteHint]);
        leftHints_.setWidths(kNewestHint, look.widths[kNewestHint]);
        std::array<int, kMostLanguages> close = look.widths[kCloseHint];
        if (look.closeAsWide) {
            const std::array<std::u16string, kMostLanguages> words = text(FixedText::HintClose);
            int widest = 0;
            for (int i = 0; i < languageCount(engine_.game); ++i) {
                const int size = engine_.style->guide.size[static_cast<size_t>(i)];
                const TextFont* const font = engine_.fonts->find(size);
                if (font) widest = std::max(widest, size + engine_.fonts->width(*font, static_cast<float>(size), words[static_cast<size_t>(i)], i));
            }
            close.fill(widest);
        }
        rightHints_.setWidths(kCloseHint, close);
    }

    background_ = open(colours.background);
    if (Image* picture = background_.get()) picture->show(0);
    background2_ = open(look.quickBackground);
    empty_ = open(colours.empty);
    if (Image* picture = empty_.get(); picture && look.emptyAlpha != 0) setAlphas(*picture, look.emptyAlpha);
    if (Image* picture = empty_.get(); picture && colours.emptyColour != 0) paint(*picture, colours.emptyColour);
    savedFrame_ = open(look.savedFrame);
    openOwn(frame_, colours.frame);
    openOwn(underFrame_, rows() ? colours.underFrame : look.underFrame);
    if (rows()) {
        // (Seven more pictures are made there, +0x51a8 to +0x52f8, and drawn with every row, but nothing ever opens them.)
        row_ = open(colours.row);
        rowNumbers_ = open({0xf9d4});
        rowQuick_ = open({0xf8a1});
        plate_ = open({0xf8ce});  // in 0x1403ac9a0
    }

    leftHints_.setColours(colours.hint, colours.hintBelow != 0 ? colours.hintBelow : colours.hint);
    leftHints_.setTextColours({colours.hintText, colours.hintText, 0}, {colours.greyBox, colours.greyBoxBelow != 0 ? colours.greyBoxBelow : colours.greyBox}, {colours.greyText, colours.greyText, 0});
    rightHints_.copyColours(leftHints_);
    markColour_ = colours.mark;
    markColourBelow_ = colours.markBelow;
    nowColour_ = colours.now;
    nowNumber_ = look.nowNumber;
    markNumber_ = look.markNumber;
    footColour_ = look.foot;
    infoBoxFor_ = -1;
    if (memo_) {
        openOwn(pen_, look.pen);
        placeMemo();
    }
}

// ---- the comments ----

namespace {

constexpr int kMemoWidth = 0x59c, kMemoHeight = 0x2b;
constexpr int kMemoSize = 34, kMemoHintSize = 28;  // 0x1405184ec, 0x1405184d0
constexpr uint32_t kMemoColour = 0xffbebebe;       // (0xff808080 on a Steam Deck, where it can't be written)

// As the exe compares them: without the case of the letters A to Z, so that a comment changed in nothing else stays as it was.
bool sameButForCase(std::u16string_view a, std::u16string_view b) {
    const auto low = [](char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char16_t x, char16_t y) { return low(x) == low(y); });
}

}  // namespace

// The end of CARTAGRA.exe 0x140374570. Not in mode 3, which shows no page.
void SaveLoad::placeMemo() {
    memoOf_ = -1;
    if (mode() == kQuickLoad) return;
    const auto language = static_cast<size_t>(engine_.language);
    const size_t own = language < int(kMostLanguages) ? language : 0;
    const int x = 4 * width / 0x500, y = 7 * width / 0x500 + (textSize_[own] + lineSpacing_[own] + 9) * 3;
    memo_->place = {x + 0x1d0, y, kMemoWidth, kMemoHeight};
    memo_->touchArea = {x + 0x1a2, y, kMemoWidth, kMemoHeight};
    memo_->maxBytes = 0x7e;
    memo_->start();
    memo_->clear();
}

// CARTAGRA.exe 0x140375950, its second half: what the player has written goes to the save.
void SaveLoad::keepMemo() {
    if (memoOf_ < 0 || !memo_->takeChanged()) return;
    const std::u16string text = utf8ToUtf16(memo_->text());
    if (!sameButForCase(text, save(memoOf_).info().comment)) engine_.saveDataMan().setComment(memoOf_, text);
}

// In CARTAGRA.exe 0x140375dc0. The picture of the pen has two halves, the lower one for while it writes.
void SaveLoad::prepareMemo(int number, bool shown) {
    pen_.setPlace(0x1ab, 0xa2);
    const int half = pen_.canvasHeight() / 2;
    pen_.setSource(0.0f, writing() ? static_cast<float>(half) : 0.0f, static_cast<float>(pen_.canvasWidth()), static_cast<float>(half));
    if (!shown) {
        memo_->clear();
        memoOf_ = -1;
        return;
    }
    memo_->setText(utf16ToUtf8(save(number).info().comment));
    memo_->keyCode = 0x4e;
    memoOf_ = number;
}

// CARTAGRA.exe 0x140377510. The exe has the comment and the hints written by Windows (DirectWrite, 0x1400a8080) with fonts of
// Windows, chosen by its language: "Arial", "Microsoft YaHei" or the Japanese one at 0x14050d458.
// fitted: the game's own font in the same sizes, in the middle of the line, where the exe's stand to within two pixels.
void SaveLoad::drawMemo() {
    if (!memo_) return;
    // A device without a field is the exe's Steam Deck: the pen half as strong, and no hint.
    const bool can = memo_->field != nullptr;
    setAlphas(pen_, can ? 0xff : 0x80);
    pen_.drawPlain(0xff);
    if (writing() || memoOf_ < 0) return;
    std::u16string text = save(memoOf_).info().comment;
    int size = kMemoSize;
    if (text.empty()) {
        if (!can || !engine_.exe || !identifyExe(*engine_.exe).knownBuild) return;
        const auto language = static_cast<size_t>(engine_.language);
        text = exeTexts(*engine_.exe, look().memoHint)[language < int(kMostLanguages) ? language : 0];
        size = kMemoHintSize;
    }
    const TextFont* const font = engine_.fonts->find(size);
    if (!font) return;
    engine_.fonts->draw(*font, static_cast<float>(memo_->place.x), static_cast<float>(memo_->place.y + (kMemoHeight - size) / 2),
                        static_cast<float>(size), can ? kMemoColour : 0xff808080, text);
}

// From slot 3: LUNARiA.exe 0x14030fae0 draws the head's box once into a picture of its own; CARTAGRA.exe 0x140375950 has
// another background for the page of the quick save. (LUNARiA.exe does it in mode 2 as well, where nothing of it is seen.)
void SaveLoad::prepareLook() {
    if (!shown_) return;
    const Look& look = this->look();
    const Colours& colours = mode() == kSave ? look.save : look.load;
    if (!look.boxEachTime && (headHeight_ != infoBoxFor_ || !infoBox_.filled())) {
        infoBox_.resize(width, headHeight_);
        infoBox_.begin(true);
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(headHeight_), colours.box, kModeNormal);
        drawInfoBox(0);
        infoBox_.end(true);
        infoBox_.visible = true;
        infoBoxFor_ = headHeight_;
    }
    if (look.quickBackground.name != 0 && mode() != kSave && !list_.pages.empty()) {
        const bool quick = list_.choice().value2 >= rules_.quick();
        Image* const on = (quick ? background2_ : background_).get();
        Image* const off = (quick ? background_ : background2_).get();
        if (on) on->show(0);
        if (off && off->visible) {
            if (off->leavesAtEnd) {
                off->drop();
            } else {
                off->hide();
            }
        }
    }
    if (memo_) keepMemo();
}

// The light box for the words with its dots, in Kanon.exe 0x140310ae0, AIR.exe 0x140310270 and LUNARiA.exe 0x14030fae0.
void SaveLoad::drawInfoBox(int top) {
    const Look& look = this->look();
    const Colours& colours = mode() == kSave ? look.save : look.load;
    const float x = static_cast<float>(look.boxX), y = static_cast<float>(top + look.boxAround);
    const float w = static_cast<float>(look.boxWidth + 8 * width / 0x500), h = static_cast<float>(headHeight_ - 2 * look.boxAround);
    engine_.parts->frame(4, x, y, w, h, 0, 0x64ffffff);
    engine_.parts->frame(4, x, y, w, h, 1, colours.boxLight);
    if (const TextFont* font = engine_.fonts->find(look.dotsSize)) {
        const int down = look.dotsDown != 0 ? look.dotsDown : look.boxAround + look.dotsSize;  // 0x21; LUNARiA.exe 0x30
        engine_.fonts->draw(*font, static_cast<float>(look.boxX + 4 * width / 0x500), static_cast<float>(top + down - 3 * width / 0x500),
                            static_cast<float>(look.dotsSize), colours.dots, utf8ToUtf16(exeText(look.dotsText)));
    }
}

// Kanon.exe 0x140312020, CARTAGRA.exe 0x140376fe0, LUNARiA.exe 0x140311170, AIR.exe 0x1403116e0: the two buttons that turn the
// pages, their middle at `y`.
void SaveLoad::addTurnButtons(int y) {
    const Look& look = this->look();
    if (rows()) {
        // KOUSAI_TOSHI.exe 0x140365600: a picture for each.
        std::vector<ItemSelect::ItemSource> buttons(2);
        for (size_t i = 0; i < 2; ++i) {
            Image* const picture = images_.open((mode() == kSave ? 0xf933 : 0xf89e) + static_cast<int>(i));
            if (picture) picture->textures[0].dropMargins(false);
            ItemSelect::ItemSource& source = buttons[i];
            source.used = true;
            source.x = i == 0 ? 0x18 : 0x730, source.y = y - (i == 0 ? 0x68 : 0x70);
            source.normal = source.over = picture;
            source.normalCut = source.overCut = {0, 0, 0x38, static_cast<int16_t>(i == 0 ? 0x40 : 0x48)};
            source.value = source.value2 = kUnset;
        }
        list_.setTurnButtons(buttons);
        turnButtons_.clear();
        for (ItemSelect::Item& button : list_.turnButtons) {
            button.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor& cursor) { drawTurnButton(item, cursor); };
            turnButtons_.push_back(&button);
        }
        return;
    }
    Image* const sheet = look.turnSheet != 0 ? images_.open(width == 0x500 ? look.turnSheet1280 : look.turnSheet) : turns_.get();
    if (!sheet) return;
    const int size = look.turnSize != 0 ? look.turnSize : static_cast<int>(sheet->width) / 2;
    const int margin = width == 0x500 ? look.turnMargin1280 : look.turnMargin;
    const int top = look.turnTop != 0 ? look.turnTop : (look.turnSize != 0 ? y - 0x13 : y - size / 2) + look.turnDown;
    const auto s = static_cast<int16_t>(size), over = static_cast<int16_t>(look.turnOver);
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& source = buttons[i];
        const auto from = static_cast<int16_t>(i == 0 ? 0 : size);
        source.used = true;
        source.x = i == 0 ? margin : width - size - margin - look.turnRight;
        source.y = top;
        source.normal = source.over = sheet;
        source.normalCut = {from, 0, s, s};
        source.overCut = {from, over, s, s};
        source.value = source.value2 = kUnset;
    }
    list_.setTurnButtons(buttons);
    turnButtons_.clear();
    for (ItemSelect::Item& button : list_.turnButtons) {
        button.draw = [this](ItemSelect::Item& item, ItemSelect::Cursor& cursor) { drawTurnButton(item, cursor); };
        if (look.turnTouchMore) {
            // (The exe stores whole numbers here.)
            button.circle = {0, 0, 0};
            button.touchX = static_cast<float>(static_cast<int>(button.x) + 10);
            button.touchY = static_cast<float>(static_cast<int>(button.y) + 0x10);
            button.touchW = static_cast<float>(static_cast<int>(button.width) + 10);
            button.touchH = static_cast<float>(static_cast<int>(button.height) + 0x10);
        }
        turnButtons_.push_back(&button);
    }
}

// Kanon.exe 0x140312400, CARTAGRA.exe 0x140377830, LUNARiA.exe 0x140311620, AIR.exe 0x140311b90: the row of marks for the pages,
// with their numbers. (CARTAGRA.exe takes the 18th number for the 16th mark; there are never so many.)
void SaveLoad::drawMarks(int current, int count, int x, int y, int w, int h, float at, int markWidth) {
    if (mode() == kQuickLoad) return;
    const Look& look = this->look();
    if (rows()) {
        // KOUSAI_TOSHI.exe 0x140366310: a plate, a box on this page's mark, and a number on every fifth one. (The plate takes the
        // task's place twice: exe.)
        const FiberTask* const task = tasks().current();
        const int besideX = task ? static_cast<int>(task->x()) : 0, besideY = task ? static_cast<int>(task->y()) : 0;
        if (Image* plate = plate_.get()) drawNineCells(engine_, *plate, 0xffffffff, x + besideX, y - 2 + besideY, w, h + 1, {0, 20, 40, 60}, {0, 16, 34, 50});
        engine_.parts->frame(0, at + 7.0f, static_cast<float>(y + 5), static_cast<float>(markWidth - 14), static_cast<float>(h - 13), 1, nowColour_);
        Image* const cells = numbers_.get();
        if (!cells) return;
        for (int i = 0; i < count; ++i) {
            const int own = cells->canvasWidth(), cell = cells->canvasHeight() / 7;
            const int which = i == 0 ? 1 : i == 20 ? 6 : i % 5 == 4 && i < 20 ? i / 5 + 2 : 0;
            // 4, 9, 14 and 19 have the cells 2 to 5; the others that of a mark without a number.
            cells->setPart(static_cast<float>((markWidth / 2 - own / 2) + i * w / count + x), static_cast<float>((h + 1 - cell) / 2 + y - 2), 0.0f,
                           static_cast<float>(which * cell), own, cell);
            paint(*cells, i == current ? nowNumber_ : markNumber_);
            cells->drawRect();
        }
        return;
    }
    const int radius = 8 * width / 0x500;
    if (look.rowInFoot) h = engine_.style->guide.lineHeight, y = height - h;  // HarmoniaFHD.exe 0x1402f90e0
    const int top = y + look.rowDown;
    const auto number = [](int value) { return static_cast<float>(value); };
    engine_.parts->frame(look.rowRadius >= 0 ? look.rowRadius : radius, number(x), number(top), number(w), number(h + look.rowMore), 1, markColour_,
                         markColourBelow_);
    engine_.parts->frame(look.nowRadius >= 0 ? look.nowRadius : radius, at + number(look.nowIn), number(y + look.nowDown),
                         number(markWidth - 2 * look.nowIn), number(h - 2 * look.nowIn - look.nowLower), 1, nowColour_);
    Image* const numbers = numbers_.get();
    if (!numbers) return;
    // Data: the sheet has 0 to 10 and Q below each other; the newer builds of SummerPocketsRB.exe have 1 to 15, A and Q. (Their code
    // can't be read: that they have more pages is not done here.)
    const bool newer = identifyExe(*engine_.exe).newerPictures;
    const int sheetRows = newer ? 17 : 12;
    for (int i = 0; i < count; ++i) {
        const int own = numbers->canvasWidth(), cell = numbers->canvasHeight() / sheetRows;
        const int row = !newer ? i + 1 : i < 10 ? i : 16;
        const int numberTop = (h - cell) / 2 + y + (width == 0x500 ? look.numberDown1280 : look.numberDown);
        numbers->setPart(number((markWidth / 2 - own / 2) + i * w / count + x), number(numberTop), 0.0f, number(row * cell), own, cell);
        paint(*numbers, i == current ? nowNumber_ : markNumber_);
        numbers->drawRect();
    }
}

// Kanon.exe 0x14007dc70, CARTAGRA.exe 0x1403784a0, LUNARiA.exe 0x14007d6e0, AIR.exe 0x14007e5c0: light while the pointer is on
// it, or a finger is held on it.
void SaveLoad::drawTurnButton(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const Look& look = this->look();
    bool light = item.touched;
    const ItemSelect* const list = item.page ? &item.page->list : item.list;
    const Pointers& pointers = engine_.input->pointers;
    if (!light && (!list || list->inFront()) && pointers.down()) {
        const Point at = pointers[0].position;
        const float left = item.touchFrom.x + this->x(), top = item.touchFrom.y + this->y();
        light = !(at.x < left) && !(item.touchSize.x + left <= at.x) && !(at.y < top) && at.y < item.touchSize.y + top;
    }
    if (rows()) {  // KOUSAI_TOSHI.exe 0x140366770
        if (light) {
            if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
        }
        if (!item.normal) return;
        paint(*item.normal, 0xffffffff);
        item.normal->drawRect();
        return;
    }
    if (look.turnFaint) {
        // The glow under the cursor stays at its beginning meanwhile.
        const bool glows = look.turnGlows && !light && engine_.input->device != Device::Mouse;
        const int faint = glows ? list_.glow(cursor) : 0x80;
        ItemSelect::Page* const page = list_.pageAt(list_.page);
        if (page && !glows) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
        if (!item.normal) return;
        paint(*item.normal, (mode() == kSave ? look.save : look.load).frameTurn);
        item.normal->drawPlain(light ? 0xff : faint);
        return;
    }
    Image* const picture = light ? item.over : item.normal;
    if (!picture) return;
    if (look.turnPlain) {
        picture->drawRect();
    } else {
        picture->draw(0xff);
    }
}

// Kanon.exe 0x140311d10, LUNARiA.exe 0x140310da0, AIR.exe 0x140311380: a strip at both sides of the pages that takes
// a little light away and fades to the outside.
void SaveLoad::drawHead(int x) {
    const Look& look = this->look();
    if (!look.strips) return;
    const GuideStyle& guide = engine_.style->guide;
    const uint32_t colour = (mode() == kSave ? look.save : look.load).strip;
    const float top = static_cast<float>(headHeight_), wide = static_cast<float>(look.stripWidth);
    const float high = static_cast<float>(height - headHeight_ - guide.bottomMargin - guide.lineHeight + look.stripMore);
    const int inner = x - look.stripGap;
    engine_.canvas->fillRectAtTask(static_cast<float>(inner - look.stripWidth), top, wide, high, std::array<uint32_t, 4>{0, colour, 0, colour}, kModeSubtract);
    engine_.canvas->fillRectAtTask(static_cast<float>(width - inner), top, wide, high, std::array<uint32_t, 4>{colour, 0, colour, 0}, kModeSubtract);
}

// Kanon.exe 0x140310ae0, CARTAGRA.exe 0x140375dc0, LUNARiA.exe 0x14030fdd0, AIR.exe 0x140310270: what is known of a place, in the
// head: its number, the date, the chapter and the words of the save. `known` false: while it is being written.
void SaveLoad::drawInfo(int number, bool known) {
    if (rules_.look == SaveLoadRules::Look::LittleBusters) return drawInfoEarly(number, known);
    if (rows()) return setRowTexts();
    const Look& look = this->look();
    const Colours& colours = mode() == kSave ? look.save : look.load;
    FontStore& fonts = *engine_.fonts;
    const int language = static_cast<int>(engine_.language);
    const auto own = static_cast<size_t>(language < int(kMostLanguages) ? language : 0);
    const bool english = engine_.language == Language::English;
    const auto real = [](int value) { return static_cast<float>(value); };
    // CARTAGRA.exe and LUNARiA.exe leave the head at the top of the page.
    const int top = look.hasBox && look.boxEachTime ? engine_.style->taskD2c : 0;

    oneLine_.baseSize = textSize_[own];
    oneLine_.baseSpacing = letterSpacing_[own];
    words_.baseSize = textSize_[own];
    words_.baseSpacing = letterSpacing_[own];
    words_.lineSpacing = lineSpacing_[own];
    words_.alphaColours = true;
    words_.noSizeTag = true;
    words_.afterMark = static_cast<int8_t>(engine_.style->afterMark);

    if (look.hasBox) {
        if (look.boxEachTime) {
            engine_.canvas->fillRectAtTask(0.0f, real(top), real(width), real(headHeight_), colours.box, kModeNormal);
            drawInfoBox(top);
        } else {
            infoBox_.drawPlain(0xb2);
        }
    }

    const uint32_t outline = colours.outline != 0 ? colours.outline : look.outlineInHintColour ? colours.hint : 0;
    const auto draw = [&](float x, float y, int size, const std::u16string& text, uint32_t colour) {
        if (const TextFont* font = fonts.find(size)) fonts.draw(*font, x, y, real(size), colour, text);
    };
    const auto drawOutlined = [&](float x, float y, int size, const std::u16string& text) {
        const TextFont* const font = fonts.find(size);
        if (!font) return;
        if (outline != 0) fonts.drawOutline(*font, x, y, StringLook::plain(real(size), outline), text, 2);
        fonts.draw(*font, x, y, real(size), 0xffffffff, text);
    };
    const auto widthOf = [&](int size, const std::u16string& text) {
        const TextFont* const font = fonts.find(size);
        return font ? fonts.width(*font, real(size), text) : 0;
    };
    constexpr int kRightEnd = 0x186;

    Image* const picture = known && written(number) ? pictures_[static_cast<size_t>(number)].get() : nullptr;
    const bool shown = picture && picture->stateNow() != -1;
    if (memo_) prepareMemo(number, shown);

    // ---- the number
    std::array<std::u16string, kMostLanguages> names;
    for (size_t i = 0; i < names.size(); ++i) names[i] = utf8ToUtf16(exeText(look.quickNames[i]));
    if (look.middleOf != 0) {
        // HarmoniaFHD.exe: every number begins where the Japanese word for the quick save does.
        const int left = (look.middleOf - widthOf(46, names[0])) / 2;
        const int which = number < rules_.quick() ? -1 : languageWithText(names, language);
        if (number < rules_.quick())
            drawOutlined(real(left), real(look.numberTop), 32 * width / 0x500, utf8ToUtf16(formatted(exeText(look.numberFormat), {number})));
        else if (which >= 0)
            drawOutlined(real(left), real(look.numberTop), width == 0x500 ? 27 : 46, names[static_cast<size_t>(which)]);
    } else if (look.rightAligned) {
        if (number < rules_.quick()) {
            const std::u16string text = utf8ToUtf16(formatted(exeText(look.numberFormat), {number}));
            draw(real(kRightEnd - widthOf(look.fixedNumberSize, text)), real(20 * width / 0x500 + 8), look.fixedNumberSize, text, 0xffffffff);
        }
    } else if (number < rules_.quick()) {
        drawOutlined(real(look.left), real(8 * width / 0x500 + look.down + top), 32 * width / 0x500,
                     utf8ToUtf16(formatted(exeText(look.numberFormat), {number})));
    } else {
        const int which = languageWithText(names, language);
        if (which >= 0) drawOutlined(real(look.left), real(top + look.quickDown), width == 0x500 ? 0x1b : 0x28, names[static_cast<size_t>(which)]);
    }

    if (!known || !written(number)) {
        wordsOf_ = -1;
        return;
    }
    if (!shown) {
        if (look.alwaysNew) wordsOf_ = -1;
        return;
    }
    const SaveInfo& info = save(number).info();

    // ---- the date
    const SaveDate& date = info.date;
    std::u16string day;
    const bool french = look.frenchDate != 0 && language == static_cast<int>(Language::French);
    if (french) {
        const unsigned month = static_cast<unsigned>(date.month) - 1u;
        const std::string name = exeText(engine_.exe->pointer(look.frenchMonths + 8u * static_cast<uint64_t>(month > 11u ? 0u : month)));
        day = utf8ToUtf16(formatted(exeText(look.frenchDate), {date.day, name, date.year}));
    } else if (english) {
        const unsigned month = static_cast<unsigned>(date.month) - 1u;
        const std::string format = exeText(look.englishDate);  // (fails for an unknown build, before the table is read)
        const std::string name = exeText(engine_.exe->pointer(look.months + engine_.exe->pointerSize() * static_cast<uint64_t>(month > 11u ? 0u : month)));
        day = utf8ToUtf16(formatted(format, {name, date.day, date.year}));
    } else {
        day = utf8ToUtf16(formatted(exeText(look.dateFormat), {date.year, date.month, date.day}));
    }
    const std::u16string time = utf8ToUtf16(formatted(exeText(look.timeFormat), {date.hour, date.minute, date.second}));
    if (french) {
        // At most 200 pixels wide, by making the letters narrower.
        constexpr int kSize = 24;
        const int down = 56 * width / 0x500 + look.down + top;
        if (const TextFont* const font = fonts.find(kSize)) {
            StringLook narrow = StringLook::plain(real(kSize), 0xffffffff);
            narrow.width = 200.0f * real(kSize) / std::max(200.0f, real(widthOf(kSize, day)));
            fonts.draw(*font, 10.0f, real(down), narrow, day);
        }
        draw(real(205 - widthOf(kSize, time)), real(down + 32), kSize, time, 0xffffffff);
    } else if (look.dateEnd != 0) {
        const int size = width == 0x500 ? 0x18 : 0x26, wide = widthOf(size, day);
        const int left = wide < look.dateMost ? look.dateEnd - wide : look.left;
        draw(real(left), real(look.dateTop), size, day, 0xffffffff);
        draw(real(left + wide - widthOf(size, time)), real(look.timeTop), size, time, 0xffffffff);
    } else if (look.rightAligned) {
        const int size = look.fixedDateSize;
        draw(real(kRightEnd - widthOf(size, day)), 125.0f, size, day, 0xffffffff);
        draw(real(kRightEnd - widthOf(size, time)), real(32 * width / 0x500 + 0x7d), size, time, 0xffffffff);
    } else {
        const int size = width == 0x500 ? 0x18 : 0x26;
        const int down = 56 * width / 0x500 + look.down + top;
        draw(real(look.left), real(down), size, day, 0xffffffff);
        const int across = english ? look.timeAcrossEnglish * width / 0x500 : widthOf(size, day) - widthOf(size, time);
        draw(real(across + look.left), real(32 * width / 0x500 + down), size, time, 0xffffffff);
    }

    // ---- the chapter
    {
        // LUNARiA.exe sets the language to English for this one line.
        const int spoken = look.englishChapter ? 1 : std::min(language, languageCount(engine_.game) - 1);
        const Language before = engine_.language;
        if (look.englishChapter) fonts.setLanguage(spoken);
        const int down = 7 * width / 0x500 + look.chapterDown + top - (spoken == 1 ? 1 : 0);
        draw(real(look.textX + 4 * width / 0x500), real(down), look.chapterSize, 
             utf8ToUtf16(info.pages[static_cast<size_t>(spoken)].chapter), look.textColour);
        if (look.englishChapter) fonts.setLanguage(static_cast<int>(before));
    }

    // ---- the words
    words_.baseColour = look.textColour;
    if (number != wordsOf_ || language != wordsLanguage_) {
        words_.clear();
        words_.language = language;
        std::string text = info.pages[static_cast<size_t>(std::min(language, languageCount(engine_.game) - 1))].text;
        // One speaker's lines are smaller in the script; here they are as large as all the others, and in one piece.
        if (const std::string start = exeText(look.styledStart); findAnyCase(text, start) == 0) {
            removeAll(text, exeText(look.styledSize));
            removeAll(text, exeText(look.noNewLineTag));
        }
        words_.size = words_.baseSize;
        const bool space = words_.newLineTagIsSpace;
        if (look.styledStart2 != 0 && contains(text, exeText(look.styledStart2))) words_.newLineTagIsSpace = false;
        words_.setText(utf8ToUtf16(text), -1);
        words_.newLineTagIsSpace = space;
        wordsLanguage_ = language;
        words_.x = 4 * width / 0x500 + look.textX;
        words_.y = 10 * width / 0x500 + look.wordsDown + top;
        if (look.wordsDownEnglish1920 != 0 && english && width == 0x780) words_.y = look.wordsDownEnglish1920;
    }
    words_.draw(0xff);
    wordsOf_ = look.alwaysNew ? -1 : number;
}

// Kanon.exe 0x140311e60, CARTAGRA.exe 0x140376e90, LUNARiA.exe 0x140310f00, AIR.exe 0x1403114f0: the frame around the place under
// the cursor, so bright.
void SaveLoad::drawFrame(int x, int y, int alpha) {
    if (rules_.look == SaveLoadRules::Look::LittleBusters) return drawFrameEarly(x, y, alpha);
    if (writing() && !list_.pages.empty()) {  // CARTAGRA.exe: it stands still at its brightest
        if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() + static_cast<double>(list_.glowLead);
    }
    if ((!hasFocus() && !writing()) || asking()) return;
    const Look& look = this->look();
    const Colours& colours = mode() == kSave ? look.save : look.load;
    const int wide = engine_.style->thumbnailWidth, high = engine_.style->thumbnailHeight;
    const auto real = [](int value) { return static_cast<float>(value); };
    const int left = x - look.frameOut, top = y - look.frameOut;
    switch (look.frame) {
        case Look::Frame::Light:
            frame_.setPlace(left, top);
            frame_.drawPlain(alpha * look.framePercent / 100);
            engine_.canvas->fillRectAtTask(real(left), real(top), real(wide + 2 * look.frameOut), real(high + 2 * look.frameOut),
                                           withAlpha(alpha * look.frameLight / 0xff, colours.light), kModeAdd);
            return;
        case Look::Frame::LightAndLine:
            engine_.canvas->fillRectAtTask(real(x), real(y), real(wide), real(high), withAlpha(alpha * 16 / 0xff, colours.light), kModeAdd);
            engine_.parts->frame(0, real(x), real(y), real(wide), real(high), 9, withAlpha(alpha, 0xffffff));
            frame_.setPlace(left, top);
            frame_.drawPlain(0xff);
            return;
        case Look::Frame::Pictures:
            // Not while the pages slide or a mark is held.
            if (list_.pagesSlide() || list_.marks.pressed >= 0) return;
            underFrame_.setPlace(left, top);
            underFrame_.drawRect();
            frame_.setPlace(left, top);
            frame_.drawPlain(alpha);
            return;
        case Look::Frame::GlowBeneath:  // KOUSAI_TOSHI.exe 0x140365340
            if (list_.pagesSlide() || list_.marks.pressed >= 0) return;
            underFrame_.setPlace(x - 0x191, y - 0x42);
            underFrame_.drawPlain(alpha);
            frame_.setPlace(x - 0x191, y - 0x42);
            frame_.drawPlain(0xff);
            return;
    }
}

// ---- the rows of KOUSAI_TOSHI.exe ----

// 0x1403651d0.
void SaveLoad::setRowTexts() {
    constexpr int kWordsSize = 38;  // +0xd84, the same in every language
    const int language = static_cast<int>(engine_.language);
    const auto own = static_cast<size_t>(language < int(kMostLanguages) ? language : 0);
    oneLine_.baseSize = textSize_[own];
    oneLine_.baseSpacing = letterSpacing_[own];
    words_.baseSize = kWordsSize;
    words_.baseSpacing = letterSpacing_[own];
    words_.lineSpacing = lineSpacing_[own];
    for (Text* text : {&oneLine_, &words_}) {
        text->alphaColours = true;
        text->noSizeTag = true;
        text->afterMark = static_cast<int8_t>(engine_.style->afterMark);
    }
}

// 0x1403afe80, a place: the row, the date, the time, the chapter, the words, the number, and the save's picture, unless drawChosenPicture()
// has drawn that.
void SaveLoad::drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const Look& look = this->look();
    const int number = item.choice.value2;
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const auto real = [](int value) { return static_cast<float>(value); };
    const auto from = [](float picture, int place) { return static_cast<int>(picture + static_cast<float>(place)); };
    // The pictures are as large as the screen, with everything where it is in the first row.
    if (Image* row = row_.get()) {
        const bool first = item.index == 0;
        row->drawStrip(0xff, real(static_cast<int>(row->drawX()) + left - 346), real(from(row->drawY(), top) - (first ? 9 : 7)), 0.0f, first ? 46.0f : 48.0f, 0x780,
                       first ? 0xbd : 0xbb);
    }
    if (stateOf(number) == SaveState::Valid) {
        const SaveInfo& info = save(number).info();
        const SaveDate& date = info.date;
        constexpr int kSize = 38;
        const auto draw = [&](int x, const std::string& text) {
            if (const TextFont* font = engine_.fonts->find(kSize)) engine_.fonts->draw(*font, real(left + x), real(top + 6), real(kSize), 0xff000000, utf8ToUtf16(text));
        };
        if (engine_.language == Language::English) {
            const unsigned month = static_cast<unsigned>(date.month) - 1u;
            const std::string format = exeText(look.englishDate);  // (fails for an unknown build, before the table is read)
            const std::string name = exeText(engine_.exe->pointer(look.months + 8u * static_cast<uint64_t>(month > 11u ? 0u : month)));
            draw(759, formatted(format, {name, date.day, date.year}));
        } else {
            draw(814, formatted(exeText(look.dateFormat), {date.year, date.month, date.day}));
        }
        draw(1080, formatted(exeText(look.timeFormat), {date.hour, date.minute}));

        const int language = static_cast<int>(engine_.language);
        const SaveInfo::Page& page = info.pages[static_cast<size_t>(std::min(language, 2))];
        const auto write = [&](Text& text, const std::string& words, int down) {
            text.clear();
            text.baseColour = 0xff000000;
            text.language = language;
            text.size = text.baseSize;
            text.setText(utf8ToUtf16(words), -1);
            text.x = left + 358, text.y = top + down;
            text.draw(0xff);
        };
        write(oneLine_, page.chapter, 60);
        write(words_, page.text, 117);
    }
    if (number == rules_.quick()) {
        if (Image* quick = rowQuick_.get())
            quick->drawStrip(0xff, real(static_cast<int>(quick->drawX() + real(left) - 346.0f)), real(static_cast<int>(quick->drawY() + real(top) - 55.0f)), quick->sourceX,
                             quick->sourceY, static_cast<int>(quick->width), static_cast<int>(quick->height));
    } else if (Image* digits = rowNumbers_.get()) {
        const int wide = digits->canvasWidth() / 10, high = digits->canvasHeight();
        const int x = from(digits->drawX(), left) - 18, y = from(digits->drawY(), top) + 77;
        const std::array<int, 3> places{number / 100 % 10, number / 10 % 10, number % 10};
        for (int i = 0; i < 3; ++i) digits->drawStrip(0xff, real(x + i * wide), real(y), real(places[static_cast<size_t>(i)] * wide), 0.0f, wide, high);
    }
    const bool chosen = item.index == cursor.item;
    if (chosen && !list_.pagesSlide() && stateOf(number) == SaveState::Valid) return;
    const int x = left + rules_.pictureX, y = top + rules_.pictureY;
    if (Image* picture = pictures_[static_cast<size_t>(number)].get()) {
        picture->setPlace(x, y);
        picture->drawRect();
    }
    if (stateOf(number) == SaveState::Broken) drawBroken(x, y);
    if (chosen) drawFrame(x, y, list_.glow(cursor));
}

// 0x140365450.
void SaveLoad::drawChosenPicture(const ItemSelect::Item& item) {
    if (!item.page || item.index != item.page->cursor.item) return;
    const int number = item.choice.value2;
    const int x = static_cast<int>(item.x) + rules_.pictureX, y = static_cast<int>(item.y) + rules_.pictureY;
    if (Image* picture = pictures_[static_cast<size_t>(number)].get()) {
        picture->setPlace(x, y);
        picture->drawRect();
    }
    if (stateOf(number) == SaveState::Broken) drawBroken(x, y);
    drawFrame(x, y, list_.glow(item.page->cursor));
}

// In 0x1403b2ad0: pages that slide go under the sides of the page, which were kept in a picture, and fade out at their edges.
void SaveLoad::drawSides() {
    constexpr float kLeft = 293.0f, kRight = 1627.0f, kFade = 8.0f;
    const float high = static_cast<float>(height - footHeight_);
    const auto part = [&](float x, float w, const std::array<uint32_t, 4>& corners) {
        sides_.setPart(x, 0.0f, x, 0.0f, w, high);
        sides_.params.color = corners;
        sides_.draw(255);
    };
    constexpr uint32_t kSolid = 0xffffffff, kClear = 0x00ffffff;
    part(0.0f, kLeft, {kSolid, kSolid, kSolid, kSolid});
    part(kRight, kLeft, {kSolid, kSolid, kSolid, kSolid});
    part(kLeft, kFade, {kSolid, kClear, kSolid, kClear});
    part(kRight - kFade, kFade, {kClear, kSolid, kClear, kSolid});
}

}  // namespace nyan::luca
