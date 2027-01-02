#pragma once

// What makes one game's message window its own: the window's pictures and frames, where the text stands, the sign "go on", the
// arrows of a swipe that skips. In the exes these are functions behind the game's own title (Kanon.exe 0x1403505e0 to 0x140354000,
// CARTAGRA.exe 0x1403bc1a0 to 0x1403c1b10, LUNARiA.exe 0x14034eab0 to 0x1403516a0, AIR.exe 0x14034fb80 to 0x140353810); here
// each game has a class for them (message_look_<game>.cpp). MessageWin's own drawing (Kanon.exe 0x1401d99f0) calls them.

#include <memory>

#include "nyan/luca/image.hpp"
#include "nyan/luca/render_picture.hpp"

namespace nyan::luca {

class Engine;
class MessageWin;

class MessageLook {
public:
    MessageLook(MessageWin& window, Engine& engine);
    virtual ~MessageLook() = default;
    MessageLook(const MessageLook&) = delete;
    MessageLook& operator=(const MessageLook&) = delete;

    // The end of the window's slot 11: the pictures, the buttons, the pages it can open.
    // Kanon.exe 0x1403505e0, CARTAGRA.exe 0x1403bc1a0, LUNARiA.exe 0x14034eab0, AIR.exe 0x14034fb80.
    virtual void make() = 0;
    // The texts' sizes and places for MessageWin::pageMode; slot 14, and MAIN whenever the page mode changes.
    // Kanon.exe 0x140351f80, CARTAGRA.exe 0x1403bce10, LUNARiA.exe 0x14034f1e0, AIR.exe 0x1403502a0.
    virtual void applyTextOptions() = 0;
    // Where the text begins on the screen, the window's own shift (MessageWin::placeX, placeY) not counted.
    // Kanon.exe 0x1403525d0, CARTAGRA.exe 0x1403bd630, LUNARiA.exe 0x14034f800, AIR.exe 0x1403507f0.
    virtual int textX() = 0;
    // Kanon.exe 0x140352670, LUNARiA.exe 0x14034f8a0, AIR.exe 0x1403508a0; CARTAGRA.exe has it written out.
    virtual int textY() = 0;
    // The end of the window's slot 3. CARTAGRA.exe 0x1403bd790, LUNARiA.exe 0x14034f920; the other two have nothing there.
    virtual void prepareDraw() {}
    // Draws the window itself, moved by so much, with its buttons. Returns how opaque it is, 0 to 255: the text follows it.
    // Kanon.exe 0x140352700, CARTAGRA.exe 0x1403bdfd0, LUNARiA.exe 0x14034fb30, AIR.exe 0x140350940.
    virtual int drawWindow(int x, int y) = 0;
    // What lies on the faces. guess: LOOPERS.exe's alone has something there (message_look_loopers.cpp).
    virtual void drawOnFaces(int) {}
    // The arrows that run over the screen while a swipe skips or goes back. True (and MessageWin::swipeSignDrawn): they were
    // drawn. Kanon.exe 0x140352e90, CARTAGRA.exe 0x1403bec80, LUNARiA.exe 0x140350690, AIR.exe 0x140352630.
    virtual bool drawSwipeSign() = 0;
    // The sign "go on" begins anew. Kanon.exe 0x140353570, CARTAGRA.exe 0x1403bf2e0, LUNARiA.exe 0x140350d90, AIR.exe 0x140352c40.
    virtual void readySign() = 0;
    // `ends`: the block ends with this message. Kanon.exe 0x140353620, CARTAGRA.exe 0x1403bf4a0, LUNARiA.exe 0x140350e80,
    // AIR.exe 0x140352df0.
    virtual void drawSign(int alpha, bool ends) = 0;
    // The script has put the text somewhere else on the screen, so that the window isn't drawn. Only in CARTAGRA.exe (+0x666c4,
    // +0x666d0): MessageButtons asks.
    virtual bool textHasOwnPlace() const { return false; }
    // The sign in the message window's usual place, for LogVoice (its slot 18, Kanon.exe 0x1401bb170).
    virtual void drawSignAlone() = 0;
    // The game's own mark while messages go on by themselves; false: it has the one all of them have.
    virtual bool drawAutoMark() { return false; }

    // The mask of the faces, a fifth of the screen wide: Kanon.exe +0x3e090, CARTAGRA.exe +0x62130, LUNARiA.exe +0x38588.
    RenderPicture faceMask;

protected:
    MessageWin& win_;
    Engine& engine_;
};

std::unique_ptr<MessageLook> makeMessageLook(MessageWin& window, Engine& engine);

std::unique_ptr<MessageLook> kanonMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> cartagraMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> kousaiMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> harmoniaMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> snowGlobeMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> lunariaMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> loopersMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> airMessageLook(MessageWin& window, Engine& engine);
std::unique_ptr<MessageLook> earlyMessageLook(MessageWin& window, Engine& engine);  // LITBUS_WIN32.exe

}  // namespace nyan::luca
