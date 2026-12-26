// The message window, what is its game's own: which class a game has, and MessageWin's functions that lead there.
// tasks/message_look.hpp.

#include "nyan/luca/tasks/message_look.hpp"

#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/message_win.hpp"

namespace nyan::luca {

MessageLook::MessageLook(MessageWin& window, Engine& engine) : faceMask(engine, 1, 1), win_(window), engine_(engine) {}

namespace {

// Stands in for a window that isn't ported: whatever needs it fails and says what is missing.
class MissingMessageLook final : public MessageLook {
public:
    MissingMessageLook(MessageWin& window, Engine& engine, const char* what) : MessageLook(window, engine), what_(what) {}
    void make() override { missing(); }
    void applyTextOptions() override { missing(); }
    int textX() override { missing(); }
    int textY() override { missing(); }
    void prepareDraw() override { missing(); }
    int drawWindow(int, int) override { missing(); }
    bool drawSwipeSign() override { missing(); }
    void readySign() override { missing(); }
    void drawSign(int, bool) override { missing(); }
    void drawSignAlone() override { missing(); }

private:
    [[noreturn]] void missing() const { fail(std::string("Luca System: ") + what_); }
    const char* what_;
};

}  // namespace

std::unique_ptr<MessageLook> makeMessageLook(MessageWin& window, Engine& engine) {
    switch (engine.game) {
    case LucaGame::Kanon: return kanonMessageLook(window, engine);
    // TODO: CARTAGRA.exe's own window: make 0x1403bc1a0 with the buttons' bar 0x1403bf790, 0x1403c01f0, 0x1403c0960, 0x1403c0b90,
    // applyTextOptions 0x1403bce10, textX 0x1403bd630, prepareDraw 0x1403bd790 with the box 0x1403be7a0, drawWindow 0x1403bdfd0 with
    // 0x1403bf710, drawSwipeSign 0x1403bec80, readySign 0x1403bf2e0, drawSign 0x1403bf4a0.
    case LucaGame::Cartagra:
        return std::make_unique<MissingMessageLook>(window, engine, "the look of CARTAGRA.exe's message window (0x1403bc1a0 to 0x1403c1a00) is not ported");
    case LucaGame::Lunaria: return lunariaMessageLook(window, engine);
    case LucaGame::Air: return airMessageLook(window, engine);
    // TODO: the looks of these two are in code that can't be read (not checked in LOOPERS.exe, SummerPocketsRB.exe). Another game's look
    // would ask for that game's pictures, so there is none.
    case LucaGame::Loopers: return std::make_unique<MissingMessageLook>(window, engine, "the look of LOOPERS.exe's message window is not known");
    case LucaGame::SummerPocketsRB:
        return std::make_unique<MissingMessageLook>(window, engine, "the look of SummerPocketsRB.exe's message window is not known");
    case LucaGame::Unknown: break;
    }
    fail("Luca System: no message window for an unknown game");
}

void MessageWin::makeLook() { look_->make(); }
void MessageWin::applyTextOptions() { look_->applyTextOptions(); }
void MessageWin::prepareLook() { look_->prepareDraw(); }
void MessageWin::readySign() { look_->readySign(); }
void MessageWin::drawSign(int alpha, bool ends) { look_->drawSign(alpha, ends); }
void MessageWin::drawSignAlone() { look_->drawSignAlone(); }

}  // namespace nyan::luca
