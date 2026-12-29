#pragma once

#include <array>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/cs2/asset_index.hpp"

namespace nyan::cs2 {

struct IRect {
    int32_t x = 0, y = 0, w = 0, h = 0;
};

// Screen layout of one message-window style (`view 1 <style>`), derived from the
// game's window theme XML, its FE script (`#OBJECT` tables, `str layout ...`) and
// the window image's frame positions, so text and faces sit where the original puts them.
struct WindowLayout {
    std::string image;            // window image, e.g. "sys_mwnd"
    std::string script;           // window FE script without extension (empty: not loadable, no window)
    std::string images[3];        // img00..img02 without extension
    std::string imageNames[3];    // the same as the XML has them, what $str900..$str902 hold: a script compares one
                                  // with a full file name (sengokux.exe's game: which of its two looks it has)
    std::string logScript;        // message log screen script (<log>), images in $str910..$str912
    std::string logImages[3];
    std::string selectScript;     // choice screen script (<fselect>), images in $str920..$str923
    std::string selectImages[4];
    // The window's extra buttons (<btn><exN><script>, Amakano 2's graph.fes): the window sends
    // request 100 + N and sscript opens that script over the paused story ("ex btn").
    std::string extraScripts[4];
    std::string extraImages[4][4];  // <btn><exN><img00..03>: $str910..913 for its screen
    // Scripts that run beside the window (<exN><script> under the style itself: Nekopara's touch
    // mode paw): loaded and shown with it, told its MES_* messages.
    std::string sideScripts[4];
    std::string windowPlane;      // the script's top-level window plane object
    std::string facePlane;        // the plane of the script's `face` DIFIMAGE (empty: no such object)
    // Window-image frames drawn as the window background, back to front (e.g. band + vines).
    // The first one takes the user's window opacity.
    std::vector<int32_t> backgroundFrames;
    int32_t originX = 0, originY = 0;  // top-left of the window plane on screen
    int32_t posX = 0, posY = 0;        // MES_POS's position (Game::placeWindowLayouts)
    std::string textObject = "str";    // the object MES_SETSTRING appends the message to
    IRect text;                   // message text box (screen coordinates; of no size: the text is not seen)
    IRect name;                   // speaker name box
    // Text styling from `str layout`: font sizes for the five \fs levels, margins, colours.
    int32_t fontSizes[5] = {18, 20, 20, 25, 28};
    int32_t nameSize = 22;
    int32_t marginTop = 8, marginRight = 48;
    int32_t lineSpacing = 8;
    int32_t rubySize = 0;  // `str layout rsize`: ruby space reserved above each line
    int32_t rubySizes[5] = {10, 10, 10, 10, 10};  // and the ruby's size at each level (as `size`)
    int32_t rubyOffset = 0;                       // `str layout ruby n`: the ruby n pixels lower
    int32_t moveX = -1;    // `str layout move <x> <y>`: space after each character (-1: not given)
    int32_t moveY = -1;    // and the gap between lines
    int32_t indent = 0;    // `str layout indent 1`: lines hang under a message's opening bracket
    // Face window: `fw` image at (x, y) is anchored at (faceX + x, faceY + y), clipped to faceClip.
    int32_t faceX = 0, faceY = 0;
    IRect faceClip;
    // MES_SETFACE's `face[\0] attr <id> a b` + `base $a $b`: the face image is anchored at its frame's
    // attribute point <id> (the face's centre) rather than its base point. -1: the base point.
    int32_t faceAttr = -1;
    bool nameImage = false;  // the window shows the speaker's name as an image (`IMAGE name`), not text
    // The window has a name string (`STRING name`) for the speaker's name. The engine never draws the
    // name itself: windows without one show it their own way or not at all (Nekopara's meswnd shows
    // an image per speaker, `nameimg settbl`, nametable.csv's ids; its `str_name` lines name no
    // object and do nothing).
    bool nameText = false;
    // The name string is of no size (its frames are not in the window image), so it shows nothing.
    bool nameHidden = false;
    // The face plane's mask image frame: it multiplies the faces' alpha by its own inside its
    // rectangle (faceMaskRect, window coordinates as faceClip), and leaves the plane beside it alone.
    IRect faceMaskRect;
    std::string faceMask;
    int32_t faceMaskId = -1;
    // Novel (NVL) windows: the text object is an NVSTRING, which keeps the page's messages one under
    // another, each speaker's name right-aligned in a column of `DIV` pixels at the left of the text
    // box and the text after it, `marginLeft` further on.
    bool novel = false;
    bool returnBreaks = false;  // an NVSTRING8, whose lines end at `\r` too (YukikoiMelt.exe 0x5f2860)
    int32_t nameColumn = 0;
    int32_t marginLeft = 0;
};

// Where the window's parts the renderer draws itself go among the window script's planes: the face
// plane's, the name string's and the message string's priorities (INT32_MAX: no such object) and
// their places in the script (for equal priorities). The engine draws FE planes and string planes in
// one list by depth, an FE plane's being its PRI (Nekopara cs2.exe 0x65cca0, list 0x67b800 sorted
// by 0x678ee0, equal ones in their order; grisaia.exe's comparator 0x52f600 is the same).
struct WindowOrder {
    int32_t face = std::numeric_limits<int32_t>::max(), name = std::numeric_limits<int32_t>::max(),
            text = std::numeric_limits<int32_t>::max();
    int32_t faceIndex = -1, nameIndex = -1, textIndex = -1;
};

// The window's parts the renderer draws, back to front, each with the priority up to which the
// script's quads go under it. Equal priorities keep the script's order; a part the script has no
// object for goes in the old place, just under the text (name, then faces).
struct WindowStep {
    enum Kind { Name, Faces, Text } kind;
    int32_t pri;
};
std::array<WindowStep, 3> windowSteps(const WindowOrder& order);

struct WindowTheme {
    std::map<std::string, WindowLayout> styles;  // by style name
    // The style's layout; none for a style the theme lacks (the engine then has no window).
    const WindowLayout* find(const std::string& style) const;
};

// Decompresses an FE script (.fes) to its Shift-JIS source text.
std::string decodeFes(ByteSpan file);
// The same before its lines are brought to one encoding (they may be UTF-8).
Bytes unpackFes(ByteSpan file);

// Loads the message window theme (meswnd*.xml) for a game with the given virtual screen size.
// file: the theme's XML (adv.xml's sysstr/wndtheme names the string variable that holds it); without one, or
// when it is no theme, the first XML that is.
WindowTheme loadWindowTheme(const AssetIndex& assets, int32_t screenWidth, int32_t screenHeight, const std::string& file = {});

}  // namespace nyan::cs2
