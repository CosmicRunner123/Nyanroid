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
    case LucaGame::Cartagra: return cartagraMessageLook(window, engine);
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
