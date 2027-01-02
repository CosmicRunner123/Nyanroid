#include "nyan/luca/tasks/title_look.hpp"

#include <utility>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

TitleLook::TitleLook(TitleMenu& title) : title_(title), engine_(title.engine()) {}

void TitleLook::yield() const { Fiber::yield(); }

int32_t TitleLook::variable(int32_t number) const { return engine_.script().variable(number); }

std::u16string TitleLook::firstScript() const {
    return utf8ToUtf16(engine_.scriptMachine().scripts().nameOf(1));
}

bool TitleLook::fading(const Image* image) {
    return image != nullptr && image->stateNow() != -1 && image->alpha.edgeLength != 0.0f && image->visible;
}

void TitleLook::startMusic() { title_.playTrack(music()); }

void TitleLook::keepPlace() { title_.place = title_.list.where(); }

// Kanon.exe 0x140322a70, LUNARiA.exe 0x140321b20, AIR.exe 0x140322ec0: the next opening is like the first one, too.
// (CARTAGRA.exe 0x14038dee0 only forgets the places.)
void TitleLook::forgetPlace() {
    title_.firstTime = true;
    title_.place.page = title_.place.item = 0;
}

void TitleLook::setPlace(int page, int item) {
    title_.place.page = page;
    title_.place.item = item;
}

void TitleLook::writePlace(SaveWriter& out) {
    ItemSelect& list = title_.list;
    out.u8(static_cast<uint32_t>(list.page));
    out.u8(static_cast<uint32_t>(list.pages.empty() ? -1 : list.cursorItem()));
}

void TitleLook::readPlace(SaveReader& in) {
    const int page = in.i8();
    setPlace(page, in.i8());
}

void TitleLook::coverReady() {
    StartEffect& effect = title_.startEffect();
    if (effect.startedWithParents() && effect.stage == 1) effect.stage = 2;
}

void TitleLook::opened() {
    if (title_.startEffect().startedWithParents()) title_.shown = title_.itemsShown = true;
}

void TitleLook::drawEffect(StartEffect& effect) { effect.pictures.draw(); }

// The list may look as if it could be used, but it begins anew in every frame.
void TitleLook::effectRuns() { title_.list.begins = true; }

void TitleLook::makeRoom(const ItemSelect::Choice&) { title_.standAside(); }

// In Kanon.exe 0x14031f200 and 0x140322df0.
void TitleLook::colourFadeOff(Fader<int>& fade) {
    const bool waits = fade.state == Fader<int>::Rising && fade.delay != 0.0f;
    if (!waits && fade.state != Fader<int>::Off) fade.switchOff();
}

void TitleLook::colourFadesOff() {
    colourFadeOff(engine_.app().blackOver());
    colourFadeOff(engine_.app().whiteOver());
}

bool TitleLook::underFinger(const ItemSelect::Item& button) const {
    const Pointers& pointers = engine_.input->pointers;
    if (!pointers.down()) return false;
    const FiberTask* task = engine_.tasks->current();
    const float left = button.touchFrom.x + (task ? task->x() : 0.0f), top = button.touchFrom.y + (task ? task->y() : 0.0f);
    const Point at = pointers[0].position;
    return left <= at.x && at.x < button.touchSize.x + left && top <= at.y && at.y < button.touchSize.y + top;
}

ItemSelect::Item& TitleLook::add(ItemSelect::Page& page, const Image* sheet, const Entry& entry) {
    ItemSelect::Item& item = page.add(entry.x, entry.y, sheet, entry.normal, nullptr, entry.over, nullptr, entry.pressed);
    item.choice.task = entry.task;
    item.choice.value = entry.value;
    item.choice.value2 = kUnset;
    item.choice.text[0] = entry.text;
    item.choice.text[1].clear();
    item.sound = item.soundAfter = 0;
    return item;
}

std::unique_ptr<TitleLook> titleLookFor(TitleMenu& title) {
    switch (title.engine().game) {
        case LucaGame::KousaiToshi: return kousaiTitleLook(title);
        case LucaGame::Cartagra: return cartagraTitleLook(title);
        case LucaGame::Lunaria: return lunariaTitleLook(title);
        case LucaGame::SnowGlobe: return planetTitleLook(title);
        case LucaGame::Air: return airTitleLook(title);
        case LucaGame::Loopers: return loopersTitleLook(title);
        case LucaGame::SummerPocketsRB: return summerPocketsTitleLook(title);
        case LucaGame::Harmonia: return harmoniaTitleLook(title);
        case LucaGame::Kanon:
        case LucaGame::LittleBusters:  // still to come: the values of LITBUS_WIN32.exe
        case LucaGame::Unknown: break;
    }
    return kanonTitleLook(title);
}

}  // namespace nyan::luca
