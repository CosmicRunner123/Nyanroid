#pragma once

// The small pictures every screen of the engine uses, and what is drawn with them: boxes with round corners, frames made
// of nine cells, the pictures of keys and pad buttons, numbers, the sign that the game skips or plays by itself. Kanon.exe
// CommonDefine::InitParts 0x140093c20 (CARTAGRA.exe 0x1400ebfd0, LUNARiA.exe 0x1400939d0, AIR.exe 0x140094090) and the
// functions behind it. The names of the pictures are read from the player's exe.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

// What the exes do differently.
struct PartsRules {
    // Where the exe keeps its pictures of pad buttons, by Steam's numbers of a controller's buttons: 406 picture ids, or 406
    // pointers to names. 0 = it has none. Good for the build whose code was read only (LucaExe::knownBuild).
    uint64_t padPictureIds = 0, padPictureNames = 0;
    // The key without a name (Key::Unnamed) is shown as the pad's A, not as its X. CARTAGRA.exe 0x1400a9fd0.
    bool unnamedKeyIsA = false;
    // The older set of pictures: windows, buttons and five frames with one name each, none of the frames by radius and no
    // numbers, and one sign for both languages. LITBUS_WIN32.exe 0x42e090.
    bool early = false;
};
PartsRules partsRulesFor(LucaGame game);

// The names of the shared pictures, as the player's exe has them: "PARTS/..." strings that lie one behind the other.
struct PartsNames {
    std::string cursor;                              // the mark at the end of a message
    std::string frame, number;                       // with "%03d" for the size
    std::string tabFrame;
    std::string indicator;                           // with "%d%s", or "%s" alone, for width and language
    std::string padSheet;                            // cells with pad buttons
    std::array<std::string, 2> keySheet;             // cells with keys, white and black, for the width of the screen;
                                                     // LOOPERS.exe has no black one ("")
    // Of the older set alone (PartsRules::early), which has none of `frame` and `number`.
    std::array<std::string, 4> windows;
    std::array<std::string, 2> buttons;
    std::array<std::string, 5> frames;
};
// Reads them from any build. Throws nyan::Error if the exe has no such strings.
PartsNames readPartsNames(const ExeImage& exe, int width);
// The same for the older set.
PartsNames readEarlyPartsNames(const ExeImage& exe);

// The controllers whose buttons the exes have pictures for. The exe asks Steam which one it is.
enum class PadKind : uint8_t { None, XboxOne, Xbox360, Ps4, Ps5, Switch, SteamDeck };

class Parts {
public:
    // Reads the names; no picture yet.
    Parts(Services& services, const PartsRules& rules);
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;

    // Opens the pictures; a game without one of them just doesn't show it, as in the exe. Kanon.exe 0x140093c20.
    void load();
    const PartsRules& rules() const { return rules_; }
    const PartsNames& names() const { return names_; }

    // The picture as a whole moves (ImageWorld::shiftX, shiftY; Kanon.exe 0x140b9d680, 0x140b9d67c): pictures go with it.
    const float* sceneShiftX = nullptr;
    const float* sceneShiftY = nullptr;

    // ---- boxes with round corners

    // The sizes there are pictures for: the radius of the corners. In Kanon.exe, CARTAGRA.exe, LUNARiA.exe and AIR.exe; the
    // same numbers lie in SummerPocketsRB.exe. LOOPERS.exe has fewer, and LOOPERS pictures only for 0, 4, 8, 12, 16 and each
    // eighth up to 64: see pictureFor().
    static constexpr std::array<int, 26> kFrameSizes = {0,  2,  3,  4,  6,  8,  12, 16, 20, 24, 28, 30, 32,
                                                        34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 56, 60, 64};
    // Of one colour, of two from top to bottom, or of one per corner: top left, top right, bottom left, bottom right.
    // `style` is the column of the picture: 1 is filled, 2 a shine, others are rings. Radius 0 with style 1 is a plain box.
    // Kanon.exe 0x1400969a0, 0x140097500, 0x140098330.
    void frame(int radius, float x, float y, float w, float h, int style, uint32_t color);
    void frame(int radius, float x, float y, float w, float h, int style, uint32_t top, uint32_t bottom);
    void frame(int radius, float x, float y, float w, float h, int style, const std::array<uint32_t, 4>& corners, int mode = kModeNormal);
    // Of one colour with another draw mode, which some screens of CARTAGRA.exe and LUNARiA.exe ask for.
    void frameWithMode(int mode, int radius, float x, float y, float w, float h, int style, uint32_t color);
    // The same cells from a picture of its own, whose corners are 16 pixels. CARTAGRA.exe 0x1400ef740.
    void frameOf(const TextureRef& picture, float x, float y, float w, float h, uint32_t color);

    // One of the nine cells of such a box, as it is drawn.
    struct Piece {
        std::array<uint32_t, 4> color{};  // top left, top right, bottom left, bottom right
        float x = 0, y = 0, w = 0, h = 0;
        float u = 0, v = 0, sw = 0, sh = 0;
        bool operator==(const Piece&) const = default;
    };
    using Pieces = std::array<Piece, 9>;
    // The arithmetic of the three; atX, atY: where the picture stands (the task's place and the scene's shift). `instead`: the
    // size of the picture that stands in for a missing one, -1 = none is missing.
    static Pieces framePieces(int radius, float x, float y, float w, float h, int style, uint32_t color, float atX, float atY, int instead = -1);
    static Pieces framePieces(int radius, float x, float y, float w, float h, int style, uint32_t top, uint32_t bottom, float atX, float atY,
                              int instead = -1);
    static Pieces framePieces(int radius, float x, float y, float w, float h, int style, const std::array<uint32_t, 4>& corners, float atX,
                              float atY, int instead = -1);
    // The picture for a radius, in kFrameSizes: its own, or the next smaller one, which keeps its corners.
    static int frameIndex(int radius);

    // ---- the frames of the older set (PartsRules::early)

    // Which picture, and how its nine cells lie around the rectangle.
    enum class EarlyFrame : uint8_t {
        Round4,    // LITBUS_WIN32.exe 0x431030, 0x431210: styles 16 pixels apart
        Round8,    // 0x431520: 32 apart
        Round16,   // 0x4316f0, 0x4318c0, 0x431be0: 64 apart
        Window,    // 0x430f00: a notice's
        Cursor,    // 0x430d40: around a chosen line
        LongRow,   // 0x430b70: a row of the options; its middle is always 1110 wide
    };
    // One colour per corner, as frame(); the exe has functions for one colour and for two, too. Those for several colours
    // (0x4318c0, 0x431be0) put Round16 in style 4 two pixels to the right and down: that is left to who calls this.
    void earlyFrame(EarlyFrame which, int style, float x, float y, int w, int h, const std::array<uint32_t, 4>& corners,
                    int mode = kModeNormal);
    static Pieces earlyFramePieces(EarlyFrame which, int style, float x, float y, int w, int h, const std::array<uint32_t, 4>& corners,
                                   float atX, float atY);
    const TextureRef& windowPicture(int index) const { return windows_[size_t(index)]; }
    const TextureRef& buttonPicture(int index) const { return buttons_[size_t(index)]; }
    const TextureRef& earlyFramePicture(int index) const { return earlyFrames_[size_t(index)]; }

    // ---- cells

    // A cell in pixels of its sheet.
    struct Cell {
        int16_t x = 0, y = 0, width = 0, height = 0;
        bool operator==(const Cell&) const = default;
    };

    // A window's frame from any picture of nine cells, the middle ones stretched. It reaches `edge` pixels beyond the
    // rectangle on every side. Kanon.exe 0x140099d80, LUNARiA.exe 0x140099b30, AIR.exe 0x14009a200.
    // `over`: a second colour laid over it, its alpha is the amount (DrawParams::color2): a dialog's mask is its frame in white.
    void windowFrame(const TextureRef& picture, const std::array<Cell, 9>& cells, int edge, int x, int y, int w, int h, int alpha,
                     uint32_t over = 0);
    static Pieces windowPieces(const std::array<Cell, 9>& cells, int edge, int x, int y, int w, int h, int alpha, float atX, float atY);

    // The boxes of LITBUS_WIN32.exe: a white picture with a column of 64 pixels for every style, corners of 24 pixels of which 16
    // lie outside. `corners`: top left, top right, bottom left, bottom right; a side runs from one to the next, a corner has one
    // colour. 0x431be0; 0x4316f0 and 0x4318c0 are the same with one colour and with two.
    static Pieces glassPieces(int x, int y, int w, int h, int style, const std::array<uint32_t, 4>& corners, float atX, float atY);
    // The small one, of one colour: columns of 16 pixels, corners of 6 of which 4 lie outside. 0x431030.
    void smallGlass(const TextureRef& picture, int x, int y, int w, int h, int style, uint32_t colour);
    void glass(const TextureRef& picture, int x, int y, int w, int h, int style, const std::array<uint32_t, 4>& corners);

    // The same with a single row of three cells, left, middle and right: `w` wide and as high as they are. LUNARiA.exe
    // 0x140099da0, for its music page.
    void bar(const TextureRef& picture, const std::array<Cell, 3>& cells, int x, int y, int w, int alpha);

    // ---- keys and pad buttons

    // Sheet 0 has the pad's cells, 1 the keyboard's; style 0 white, 1 black. Kanon.exe 0x140113150, 0x140113640, 0x140114220.
    void key(int sheet, int style, const Cell& cell, float x, float y, int alpha);
    // Where a cell lies on the sheets for a screen this wide. The exes keep the cells for 1280 and make them larger once, when they
    // start, so every cell from their table has to go through this: LUNARiA.exe 0x1400939d0 (0x140523500 to 0x140523768, 0x140523c50).
    static constexpr Cell keyCell(const Cell& cell, int screenWidth) {
        const auto to = [screenWidth](int v) { return static_cast<int16_t>(v * screenWidth / 1280); };
        return {to(cell.x), to(cell.y), to(cell.width), to(cell.height)};
    }

    // A pad is used: its own pictures are shown instead of the sheets' (Kanon.exe [0x140bfb528], a controller Steam knows).
    void setPad(PadKind kind);
    PadKind pad() const { return pad_; }
    bool padPresent() const { return pad_ != PadKind::None; }
    // Where its picture for these keys is to be moved: two of the PlayStation 4's stand a little off.
    struct Shift {
        int x = 0, y = 0;
    };
    Shift padKeyShift(uint64_t keys) const;
    // How wide it is, in whole pixels.
    int padKeyWidth(uint64_t keys);
    void padKey(uint64_t keys, float x, float y, int alpha);
    // The picture for a mask of keys (Key, input.hpp); 0 = there is none. Kanon.exe 0x140058fc0.
    int padPicture(uint64_t keys) const;
    // Which of Steam's buttons it is: a number of k_EInputActionOrigin, 0 = none.
    int padButton(uint64_t keys) const;

    // ---- numbers

    // A number below 100, `size` pixels high, in the middle of x .. x + w. Kanon.exe 0x14009a360.
    static constexpr std::array<int, 7> kNumberSizes = {14, 15, 16, 18, 19, 20, 30};
    void number(int size, int x, int y, int w, unsigned value, uint32_t color);

    // ---- plain shapes

    // A line of one pixel around a rectangle. Kanon.exe 0x1400961b0.
    void outline(float x, float y, float w, float h, uint32_t color) { outline(x, y, w, h, {color, color, color, color}); }
    // Of one colour per corner; the options' pages have it written out (Kanon.exe 0x14004b670).
    void outline(float x, float y, float w, float h, const std::array<uint32_t, 4>& corners);
    // A bar with ends as round as a ball of this radius; w and h are at least the ball's. Kanon.exe 0x140096670 and
    // AIR.exe 0x140096cf0 (always 32), LUNARiA.exe 0x140096400 (always 44), CARTAGRA.exe 0x1400ee860.
    void ball(int radius, float x, float y, float w, float h, uint32_t color);

    // Many plain rectangles in one go. Kanon.exe 0x140096320, 0x140096360, 0x1400964b0, 0x140096610.
    class Rectangles {
    public:
        Rectangles(Canvas& canvas, int count);  // room for so many
        ~Rectangles() { end(); }
        Rectangles(const Rectangles&) = delete;
        Rectangles& operator=(const Rectangles&) = delete;
        void add(float x, float y, float w, float h, uint32_t color) { add(x, y, w, h, {color, color, color, color}); }
        void add(float x, float y, float w, float h, const std::array<uint32_t, 4>& corners);
        void end();

    private:
        Canvas& canvas_;
        int room_ = 0, used_ = 0;  // vertices
        uint32_t offset_ = 0;
    };

    // ---- the sign at the top right: the game skips, plays by itself, and so on

    // One of four rows of cells of a picture per language; which one means what is the message window's business.
    static constexpr int kIndicators = 4;
    // Draws it and lets it go on; `right` moves it. Kanon.exe 0x140119f30 for the pictures 0x140fe0a30, 0x140fe63d0,
    // 0x140febd70 and 0x140ff1710.
    void indicator(int number, Language language, int right, int alpha);
    // Its cell, 0 to 15, and the place it has without `right`.
    struct Indicator {
        TextureRef picture;
        int cellWidth = 0, cellHeight = 0;
        int x = 0, y = 0;
        int first = 0, last = 0, now = 0;  // cells; it goes from first to last and begins again
        double changed = 0.0;              // milliseconds, 0 = never
        double frame = 0.0;                // FrameClock::counter() when it was last drawn; it goes on once in a frame
        Cell shown;                        // what that frame has
        Cell cell() const;
        void step(double time);            // to the next cell when it is time: Kanon.exe 0x14011a930, the part for sheets
        static constexpr int kCellTime = 120;
    };
    const Indicator& indicatorOf(int number, Language language) const { return indicators_[size_t(language)][size_t(number)]; }

    // ---- the pictures themselves
    const TextureRef& cursor() const { return cursor_; }
    const TextureRef& tabFrame() const { return tabFrame_; }
    const TextureRef& framePicture(int index) const { return frames_[size_t(index)]; }
    const TextureRef& numberPicture(int index) const { return numbers_[size_t(index)]; }
    const TextureRef& sheet(int sheet, int style) const { return sheet == 0 ? padSheet_[size_t(style)] : keySheet_[size_t(style)]; }

private:
    struct Chosen {
        const TextureRef& picture;
        int instead;  // its size, if it is not the one frameIndex() names
    };
    Chosen pictureFor(int radius) const;
    bool open(TextureRef& ref, std::string_view name);
    float atX(const TextureRef& ref) const;
    float atY(const TextureRef& ref) const;
    void drawPieces(const TextureRef& ref, std::span<const Piece> pieces, int mode, uint32_t over = 0);
    void drawPart(const TextureRef& ref, float x, float y, float w, float h, float u, float v, float sw, float sh, int alpha,
                  uint32_t color = 0xffffffff);
    const TextureRef& padRef(uint64_t keys);

    Services& services_;
    PartsRules rules_;
    PartsNames names_;
    TextureRef cursor_, tabFrame_;
    std::array<TextureRef, 26> frames_;
    std::array<TextureRef, 7> numbers_;
    std::array<TextureRef, 2> padSheet_, keySheet_;
    std::array<TextureRef, 4> windows_;
    std::array<TextureRef, 2> buttons_;
    std::array<TextureRef, 5> earlyFrames_;
    std::array<std::array<Indicator, kIndicators>, kMostLanguages> indicators_;
    PadKind pad_ = PadKind::None;
    mutable std::unordered_map<int, int> padIds_;  // picture ids by Steam's number
    std::unordered_map<int, TextureRef> padPictures_;
};

}  // namespace nyan::luca
