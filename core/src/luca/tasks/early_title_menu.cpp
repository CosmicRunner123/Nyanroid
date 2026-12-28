// The title of LITBUS_WIN32.exe: early_title_menu.hpp.

#include "nyan/luca/tasks/early_title_menu.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

void EarlyTitleMenu::init() {}

void EarlyTitleMenu::onStart() {
    takesInput = true;
    tasks().findActive();
}

void EarlyTitleMenu::main() {
    for (;;) {
        while (!engine().input->keys.isPressed(bit(Key::Decide)) && !engine().input->pointers.tapped()) Fiber::yield();
        const int number = engine().scriptMachine().scripts().numberOf(engine().exe->string(0x79fb50));
        chosen = &engine().script();
        engine().script().openingAsked = 1;
        takesInput = false;
        tasks().findActive();
        if (number >= 0) engine().script().startAt(number, 0, true);
        while (chosen->startedWithParents()) Fiber::yield();
        takesInput = true;
    }
}

}  // namespace nyan::luca
