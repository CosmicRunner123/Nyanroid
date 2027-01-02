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
    case LucaGame::Harmonia: return harmoniaMessageLook(window, engine);
    case LucaGame::Kanon: return kanonMessageLook(window, engine);
    case LucaGame::KousaiToshi: return kousaiMessageLook(window, engine);
    case LucaGame::Cartagra: return cartagraMessageLook(window, engine);
    case LucaGame::Lunaria: return lunariaMessageLook(window, engine);
    case LucaGame::SnowGlobe: return snowGlobeMessageLook(window, engine);
    case LucaGame::Air: return airMessageLook(window, engine);
    // Neither is checked in its exe, whose code can't be read: message_look_kanon.cpp and message_look_loopers.cpp say what they rest on.
    case LucaGame::SummerPocketsRB: return kanonMessageLook(window, engine);
    case LucaGame::Loopers: return loopersMessageLook(window, engine);
    case LucaGame::LittleBusters: return earlyMessageLook(window, engine);
    case LucaGame::Unknown: break;
    }
    fail("Luca System: no message window for an unknown game");
}

void MessageWin::makeLook() { look_->make(); }
void MessageWin::applyTextOptions() {
    look_->applyTextOptions();
    // The exe has the sheets of all sizes made before the first scene (FontStore::load()); here this one is made some rows a
    // frame from now on (FontStore::frame()), so that the frame with the first text need not make it.
    const int language = static_cast<int>(engine_.language);
    engine_.fonts->find(static_cast<int>(texts[language].baseSize), language);
}
void MessageWin::prepareLook() { look_->prepareDraw(); }
void MessageWin::readySign() { look_->readySign(); }
void MessageWin::drawSign(int alpha, bool ends) { look_->drawSign(alpha, ends); }
void MessageWin::drawSignAlone() { look_->drawSignAlone(); }

}  // namespace nyan::luca
