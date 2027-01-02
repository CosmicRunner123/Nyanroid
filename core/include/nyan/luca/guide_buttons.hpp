#pragma once

// The row of hints at the edge of a page: the picture of a key and what it does. Each can be tapped or clicked, too.
// Class cGuideButton (Kanon.exe 0x14021f2a0 to 0x140224f00, CARTAGRA.exe 0x1402849d0 and on). A page has one of them as a
// member, adds its hints when it opens, calls update() once a frame and draw() when it draws.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_layout.hpp"

namespace nyan::luca {

// How a game's rows look: what every task holds at +0xc78 to +0xd30 (CARTAGRA.exe +0xbe8 to +0xca0), a copy of cDefine's
// (Kanon.exe 0x1402f3070, CARTAGRA.exe 0x140355d30, LUNARiA.exe 0x1402de920, AIR.exe 0x1402f1e50).
struct GuideStyle {
    struct Offset {
        float x = 0.0f, y = 0.0f;
    };
    int radius = 4;                                       // +0xc78: of the box's corners
    std::array<uint32_t, 2> box{0xffd29600, 0xffd29600};  // +0xc7c: top, bottom
    std::array<uint32_t, 2> over{};                       // +0xc84: a third box over it, alpha 0 = none
    uint32_t text = 0xffffffff;                           // +0xc8c
    std::array<uint32_t, 2> greyBox{0x50d29600, 0x50d29600};        // +0xc98: of one that can't be used now
    std::array<uint32_t, 3> greyText{0x50ffffff, 0x50ffffff, 0};    // +0xca0: text, the "/" between two keys, rings
    uint32_t highlight = 0xf0ffffff;                      // +0xcac: under the mouse, or tapped
    int icons = 0;                                        // +0xcb0: 0 the white pictures, 1 the black ones
    int ringRadius = 4;                                   // +0xcb4
    int lineHeight = 41;                                  // +0xcb8
    int down = 2;                                         // +0xcbc: the row is drawn so much lower
    int margin = 6;                                       // +0xcc0: from the side of the screen
    int iconGap = 8;                                      // +0xcc4: between picture and text
    int touchAbove = 0;                                   // +0xcc8: the place to touch begins so much higher
    int gap = 4;                                          // +0xccc: between two hints
    int shine = 200;                                      // +0xcd0: alpha
    std::array<int, kMostLanguages> size{27, 27, 27};                  // +0xcd4: of the text, by language
    std::array<int, kMostLanguages> leftPad{12, 12, 12};               // +0xce0
    std::array<int, kMostLanguages> rightPad{12, 12, 12};              // +0xcec
    std::array<Offset, kMostLanguages> iconOffset{{{0.0f, 5.0f}, {0.0f, 5.0f}, {0.0f, 5.0f}}};  // +0xcf8
    std::array<Offset, kMostLanguages> textOffset{{{0.0f, 5.0f}, {0.0f, 4.0f}, {0.0f, 5.0f}}};  // +0xd10
    int highlightKind = 4;                                // +0xd28: 0 none, 1 to 3 rings so wide, 4 the box, 5 a line around it
    int bottomMargin = 0;                                 // +0xd30
    int sideMargin = 0;                                   // cDefine +0x5b8 (Kanon.exe 0x141640708): added to `margin`
};
GuideStyle guideStyleFor(LucaGame game);

// Where the exes differ.
struct GuideRules {
    // F5 to F8 have pictures; the others show nothing for them (Kanon.exe 0x140220cc0).
    bool laterFunctionKeys = false;
    // A hint added with one text for all languages and a delay of 0 waits 20 frames, not 1 (CARTAGRA.exe 0x140284f90).
    bool zeroDelayIsLong = false;
    // The outline of 2 around a text is the uneven one (CARTAGRA.exe 0x14014cc10), see StringLook::heavyRight.
    bool padWidthCounts = false;  // a controller's own picture takes the room it needs, not the keyboard picture's
    int padDropsAt1920 = 4;       // how far down it stands on a screen 1920 wide; on others always 1
    bool heavyRight = false;
    // LITBUS_WIN32.exe has an older row: other boxes and distances, no rings, and a press always waits (0x4d0730, 0x4d17a0).
    bool early = false;
};
GuideRules guideRulesFor(LucaGame game);

class GuideButtons : public ObjectLink {
public:
    enum Side { kNone = 0, kLeft = 1, kRight = 2 };
    enum State { kUsable = 0, kHidden = 1, kGrey = 2 };
    using Texts = std::array<std::u16string, kMostLanguages>;  // Japanese, English, Chinese

    explicit GuideButtons(Services& services);

    // The game's, unless the page sets another one before setUp().
    GuideStyle style;
    GuideRules rules;

    // Places the row at the bottom, and takes over the style. Kanon.exe 0x14021f300, CARTAGRA.exe 0x140284980.
    void setUp(Side side, bool argument = true);
    // Adds a hint. `keys`: the actions it stands for (input.hpp): its picture. `delay`: frames between the tap and pressed():
    // 0 becomes 1, below 0 becomes 20. `sound`: a system sound at the tap, 0 = none. `widths`: instead of its own, by language,
    // 0 = its own. Sets the row up at the right if nobody has.
    // Kanon.exe 0x14021f9a0, CARTAGRA.exe 0x140285100.
    void add(int id, uint64_t keys, const Texts& texts, int sound = 0, int delay = 0, const std::array<int, kMostLanguages>& widths = {});
    // One text: the Japanese one, which the other languages fall back to, in its font.
    // Kanon.exe 0x14021f840, CARTAGRA.exe 0x140284f90 (a delay of 0 becomes 20).
    void add(int id, uint64_t keys, std::u16string_view text, int sound = 0, int delay = 0, const std::array<int, kMostLanguages>& widths = {});
    void clear() { entries_.clear(); }
    bool empty() const { return entries_.empty(); }

    // Once a frame, before the page asks pressed(). `enabled` = false: nothing reacts. Kanon.exe 0x14021fe10, CARTAGRA.exe
    // 0x1402855a0.
    void update(bool enabled);
    // It was tapped. Keeps saying so until somebody has asked, and from then on until the next update(). Kanon.exe 0x140220260.
    bool pressed(int id);
    // As if it had been tapped: pressed() says so from the next update() on, without glow and sound. Written out in Kanon.exe
    // 0x14030e820 and 0x14030e6d0 (cOptions).
    void press(int id);
    bool has(int id) const;             // 0x1402202a0
    bool usable(int id) const;          // 0x1402202d0
    void setState(int id, State state); // 0x14021fad0
    bool held() const;                  // the first pointer is down on a usable one; 0x1402201e0
    bool reacting() const { return busy(); }  // a list or page behind it waits until its tap has done its work; 0x140220110
    // Some row of the running task has a hint that glows or counts down, and none that was pressed. 0x140220110.
    static bool anyBusy(const Services& services);
    // One of the task's rows has just been pressed.
    bool anyPressed() const;
    // ---- wanted by others (OptionsMenu::main): update(enabled) of every row of the running task that was set up with
    // `argument` (+0x9ad). Kanon.exe 0x140224fa0, CARTAGRA.exe 0x14028a810.
    static void updateAll(const Services& services, bool enabled);
    // Hint 4 becomes the one for the skip key with this (Japanese) text alone. 0x14021fb00.
    void setSkipText(std::u16string_view text);
    void setColours(uint32_t top, uint32_t bottom);  // 0x14021fc90
    void copyColours(const GuideButtons& from);      // 0x14021fd80
    // ---- wanted by others (SaveLoad::openLook)
    // Text, "/" and rings of the usable ones, box and texts of the grey ones, to be called behind setColours(), which sets the
    // grey box too. Written out in Kanon.exe 0x1403102a0 and its like (+0x974, +0x980, +0x988),
    // CARTAGRA.exe 0x140362e90 and LUNARiA.exe 0x1402fdef0 (Manual).
    void setTextColours(const std::array<uint32_t, 3>& text, const std::array<uint32_t, 2>& greyBox, const std::array<uint32_t, 3>& greyText) {
        text_ = text;
        greyBox_ = greyBox;
        greyText_ = greyText;
    }
    // The same but for the box of the grey ones, which stays. HarmoniaFHD.exe 0x1402e91a0, KOUSAI_TOSHI.exe 0x140353530.
    void setTextColours(const std::array<uint32_t, 3>& text, const std::array<uint32_t, 3>& greyText) { text_ = text, greyText_ = greyText; }
    // The widths of a hint that is there, as add() takes them. LUNARiA.exe 0x14021bd30.
    void setWidths(int id, const std::array<int, kMostLanguages>& widths);
    // Everything a page can paint a row in; CARTAGRA.exe 0x1403baac0 and LUNARiA.exe 0x14034d270 write the fields themselves.
    struct Look {
        std::array<uint32_t, 2> box{}, over{}, shine{};
        std::array<uint32_t, 3> text{};
        std::array<uint32_t, 2> greyBox{};
        std::array<uint32_t, 3> greyText{};
        int radius = 0;
    };
    void setLook(const Look& look);

    // The far end of the row: for a row at the left its right edge. `language` -1 = the current one. Kanon.exe 0x140220300,
    // CARTAGRA.exe 0x140285ab0.
    int extent(int language = -1) const;
    // Kanon.exe 0x140220cc0, CARTAGRA.exe 0x140286530.
    void draw(int alpha);
    // Where a hint was drawn last, without the task's own place; nothing if there is no such hint.
    TouchAreas::Box area(int id) const;

    void unlink() override;

    // ---- what a page may move or change (offsets of Kanon.exe's object)

    Place place;                     // +0x30, +0xc0: the row
    Place shift;                     // +0x150, +0x1e0: added to it
    std::array<Place, kMostLanguages> textPlace;  // +0x270: by language
    std::array<Place, kMostLanguages> iconPlace;  // +0x5d0
    Place padPlace;                  // +0xa48: of a controller's pictures
    std::array<float, kMostLanguages> scale{1.0f, 1.0f, 1.0f};  // +0x944: of the text, by language
    std::array<int, 4> boxChange{};  // +0x994: added to the box: x, y, width, height
    bool skipUpdate = false;         // +0x9ac: leaves out the next update()
    bool mayLeaveScreen = false;     // +0x9ae: else it is cut off at the bottom edge
    bool flatBottom = false;         // +0x9af: the lower corners stay on the screen too
    int highlightKind = 0;           // +0x9b0
    uint32_t highlight = 0;          // +0x9a4
    // Reacts to the finger that comes down instead of a tap (entry +0xbc).
    void setReactsToDown(int id, bool down);
    // A letter's cap, 'A' to 'Z', as the picture of a hint whose keys have none (entry +0x10; nothing in Kanon.exe sets it).
    void setLetter(int id, int letter);

    // The width a text takes instead of its own, nothing for its own (cDefine's hook, Kanon.exe 0x1414ee778 with 0x1402f39e0):
    // `centred` = the text stands in the middle of it. The engine sets it from the texts the exe holds.
    using WidthHook = std::function<int(const GuideButtons& row, const TextFont& font, int language, const Texts& texts, bool& centred)>;
    static WidthHook& widthHook();
    // The hook of the game's cDefine: two of the exe's own texts become as wide as they are in Japanese, one in English and,
    // centred, one in Chinese. Empty for an exe whose code can't be read. Kanon.exe 0x1402f39e0, CARTAGRA.exe 0x140356bf0,
    // LUNARiA.exe 0x1402df2c0, AIR.exe 0x1402f27a0.
    static WidthHook widthHookOf(LucaGame game, const ExeImage& exe);

private:
    struct Entry {
        int id = 0;                  // +0
        uint64_t keys = 0;           // +8
        int letter = 0;              // +0x10
        Texts texts;                 // +0x18
        int state = kUsable;         // +0x90
        TouchAreas::Box area;        // +0x94
        int iconWidth = 0;           // +0xa4
        float glow = 0.0f;           // +0xa8
        int delay = 1;               // +0xac
        int countdown = 0;           // +0xb0
        int pressed = 0;             // +0xb4: 1 now, 2 taken
        int sound = 0;               // +0xb8
        bool onTap = true;           // +0xbc
        bool updated = false;        // +0xbd
        std::array<int, kMostLanguages> widths{}; // +0xc0
    };

    Entry* find(int id);
    const Entry* find(int id) const;
    Entry& append(int id, uint64_t keys, int sound, int delay, const std::array<int, kMostLanguages>& widths);
    const TextFont* font(int language) const;
    // The width of a text with this row's size and scale.
    int measured(const TextFont* font, std::u16string_view text, int language) const;
    int earlyExtent(int language) const;
    void drawEarly(int alpha);
    int pictureWidth(uint64_t keys, bool drawn, const TextFont* font, int language) const;
    // Whether the pointer is in an area of the task that runs. Kanon.exe 0x1402a6a00, 0x140285c60.
    bool inside(const TouchAreas::Box& area, Point point) const;
    bool busy() const { return anyBusy(services_); }
    void drawText(const TextFont* font, float x, float y, int language, uint32_t color, std::u16string_view text, int ring, uint32_t ringColor);

    Services& services_;
    std::vector<Entry> entries_;      // +0x9b8
    int side_ = kNone;                // +0x930
    int icons_ = 0;                   // +0x934
    std::array<int, kMostLanguages> size_{};       // +0x938
    int lineHeight_ = 0;              // +0x950
    int touchAbove_ = 0;              // +0x954
    int clipHeight_ = 0;              // +0x958
    std::array<uint32_t, 2> box_{}, over_{}, shine_{};       // +0x95c, +0x964, +0x96c
    std::array<uint32_t, 3> text_{};                         // +0x974: text, the "/" between two keys, rings
    std::array<uint32_t, 2> greyBox_{};                      // +0x980
    std::array<uint32_t, 3> greyText_{};                     // +0x988
    int radius_ = 0;                  // +0x9a8
    bool argument_ = false;           // +0x9ad
    bool enabled_ = false;            // +0x9b4
};

}  // namespace nyan::luca
