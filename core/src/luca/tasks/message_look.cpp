// The message window, what is its game's own: which class a game has, and MessageWin's functions that lead there.
// tasks/message_look.hpp.

#include "nyan/luca/tasks/message_look.hpp"

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/message_win.hpp"

namespace nyan::luca {

MessageLook::MessageLook(MessageWin& window, Engine& engine) : faceMask(engine, 1, 1), win_(window), engine_(engine) {}

std::unique_ptr<MessageLook> makeMessageLook(MessageWin& window, Engine& engine) {
    switch (engine.game) {
    case LucaGame::Kanon: return kanonMessageLook(window, engine);
    case LucaGame::Cartagra: return cartagraMessageLook(window, engine);
    case LucaGame::Lunaria: return lunariaMessageLook(window, engine);
    case LucaGame::Air: return airMessageLook(window, engine);
    // Neither is checked in its exe, whose code can't be read: message_look_kanon.cpp and message_look_loopers.cpp say what they rest on.
    case LucaGame::SummerPocketsRB: return kanonMessageLook(window, engine);
    case LucaGame::Loopers: return loopersMessageLook(window, engine);
    case LucaGame::LittleBusters:  // still to come: the values of LITBUS_WIN32.exe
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
