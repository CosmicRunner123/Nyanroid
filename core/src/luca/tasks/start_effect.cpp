#include "nyan/luca/tasks/start_effect.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

StartEffect::StartEffect(TitleMenu& title) : FiberTask(*title.engine().tasks), pictures(title.engine()), title_(title) {}

void StartEffect::main() { title_.look().appear(*this); }

// (Kanon.exe, LUNARiA.exe and AIR.exe also give the list the screen's own record of a picture's six textures, ImageList +0xc8:
// see there.)
void StartEffect::onStart() {
    done = false;
    stage = 0;
    title_.look().effectStarts(*this);
}

void StartEffect::beforeFibers() { title_.look().stepEffect(*this); }

void StartEffect::prepareDraw() { title_.look().prepareEffect(*this); }

void StartEffect::draw(DrawStep step) {
    if (step == DrawStep::Scene) title_.look().drawEffect(*this);
}

void StartEffect::onEnd() {
    pictures.unlink();
    title_.look().effectEnds(*this);
}

}  // namespace nyan::luca
