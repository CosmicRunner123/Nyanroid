#include "nyan/luca/tasks/exit.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {
constexpr double kFadeUnits = 30.0;  // Kanon.exe 0x1404a5578, CARTAGRA.exe 0x140518238
constexpr double kFull = 255.0;      // Kanon.exe 0x1404a5618, CARTAGRA.exe 0x1405182f0
}  // namespace

ExitRules exitRulesFor(LucaGame game) {
    constexpr auto at = [](uint64_t address) { return ExeImage::kHere | address; };
    ExitRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402b2ab0
            rules.question = {at(0x14047e0a0), at(0x14047e078), at(0x14047e0c8)};
            rules.unsavedQuestion = {at(0x14047df90), at(0x14047e030), at(0x14047dff0)};
            break;
        case LucaGame::Kanon:  // 0x1402d14e0
            rules.question = {0x1404967e0, 0x140496858, 0x140496840};
            rules.unsavedQuestion = {0x140496780, 0x140496730, 0x140496808};
            break;
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x14030bff0
            rules.question = {at(0x1405031d0), at(0x140503248), at(0x140503230)};
            rules.unsavedQuestion = {at(0x140503170), at(0x140503120), at(0x1405031f8)};
            rules.plainNeverCool = true;
            break;
        case LucaGame::Cartagra:  // 0x1403344a0
            rules.question = {0x140506830, 0x140506808, 0x140506858};
            rules.offersSave = true;
            rules.saveQuestion = {0x140506780, 0, 0};  // these are in Japanese alone, but for the last
            rules.save = {0x1405067f8, 0, 0};
            rules.dontSave = {0x140506760, 0, 0};
            rules.cancel = {0x1404f91e4, 0, 0};
            rules.narrowButton = 215;
            rules.narrowStep = 265;
            break;
        case LucaGame::Lunaria:  // 0x1402b2960
            rules.question = {0x140492000, 0x140492078, 0x140492060};
            rules.unsavedQuestion = {0x140491fa0, 0x140491f50, 0x140492028};
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x1402d8a40
            rules.question = {at(0x1404a2ff8), at(0x1404a3088), at(0x1404a3058), at(0x1404a30c8), at(0x1404a30b0)};
            rules.unsavedQuestion = {at(0x1404a2f00), at(0x1404a2eb0), at(0x1404a2fa0), at(0x1404a2f60), at(0x1404a3020)};
            break;
        case LucaGame::Air:  // 0x1402d03f0
            rules.question = {0x14048ec10, 0x14048ebe8, 0x14048ec38};
            rules.unsavedQuestion = {0x14048eb00, 0x14048eba0, 0x14048eb60};
            break;
        case LucaGame::LittleBusters:  // LITBUS_WIN32.exe 0x50d5f0
            rules.question = rules.unsavedQuestion = {0x799e44, 0x799e1c, 0};
            rules.sound = 2;
            rules.fades = false;
            break;
        // Data: Kanon.exe's texts, each once in both exes. guess: asked as there; not checked in LOOPERS.exe, not checked in
        // SummerPocketsRB.exe.
        case LucaGame::Loopers:
            rules.question = {0x140439b20, 0x140439b48, 0x140439b70};
            rules.unsavedQuestion = {0x140439a40, 0x140439aa0, 0x140439ae8};
            break;
        case LucaGame::SummerPocketsRB:
            rules.question = {0x1406f2280, 0x1406f2258, 0x1406f22a8};
            rules.unsavedQuestion = {0x1406f2170, 0x1406f2210, 0x1406f21d0};
            break;
        default: break;
    }
    return rules;
}

Exit::Exit(Engine& engine) : Task(*engine.tasks), engine_(engine), rules_(exitRulesFor(engine.game)) {}

void Exit::init() { survivesEndAll = true; }

// Neither the skip key nor the automatic mode does anything meanwhile.
void Exit::beforeFibers() {
    engine_.input->keys.ctrlOff = 2;
    engine_.script().noteInput();
}

void Exit::onStart() {
    takesInput = true;
    tasks().findActive();
}

void Exit::resetFields() { engine_.script().noteRunModeOver(); }

bool Exit::unsaved() {
    Script& script = engine_.script();
    const Context& context = script.context();
    if (!script.startedWithParents() || script.openingFade != 0) return false;
    if (script.history.count > 0) return true;
    // The first message, a choice or a line of the log is on show, and it isn't over.
    const bool shows = context.hasTextNumber || context.command() == static_cast<int>(Op::SELECT) ||
                       context.command() == static_cast<int>(Op::LOG_END) || script.stateReady;
    return !context.notAtEnd && shows && context.marks.undo;
}

bool Exit::mayQuit() {
    const bool canSave = unsaved() && engine_.script().variable(kVarNoQuickSave) == 0;
    Dialog& dialog = engine_.dialog3();
    dialog.shadeAtOnce(engine_.style->pageShade);
    if (rules_.offersSave) {
        // CARTAGRA.exe also looks whether its list of endings is open; the scenario doesn't run then.
        if (canSave && engine_.options->askToSaveOnExit != 0) return askToSave(dialog);
    }
    dialog.buttonWidth = engine_.dialog().buttonWidth;
    dialog.buttonStep = engine_.dialog().buttonStep;
    const bool plain = !canSave || rules_.offersSave;
    if (plain && rules_.plainNeverCool) dialog.neverCool = true;
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, plain ? rules_.question : rules_.unsavedQuestion));
    while (dialog.open()) Fiber::yield();
    return dialog.answer == 1;
}

// Only with a config.dat that has the option: no page of the game sets it.
bool Exit::askToSave(Dialog& dialog) {
    dialog.buttonWidth = rules_.narrowButton;
    dialog.buttonStep = rules_.narrowStep;
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, rules_.saveQuestion));
    dialog.list.clearPages();
    dialog.firstItem = 0;
    dialog.list.addPage();
    dialog.addButton(exeTexts(*engine_.exe, rules_.save));
    dialog.addButton(exeTexts(*engine_.exe, rules_.dontSave));
    dialog.addButton(exeTexts(*engine_.exe, rules_.cancel));
    while (dialog.open()) Fiber::yield();
    if (dialog.answer == 1) {
        quickSave();
        return true;
    }
    return dialog.answer == 2;
}

void Exit::quickSave() {
    Script& script = engine_.script();
    const Context& context = script.context();
    const bool shows = context.hasTextNumber || context.command() == static_cast<int>(Op::SELECT) ||
                       context.command() == static_cast<int>(Op::LOG_END);
    // Nothing is on show that could be saved: the message before it is.
    if (context.notAtEnd || !shows || !context.marks.undo) script.goBack(true);
    engine_.images->lookingAtCg = false;  // the window isn't hidden any more
    SaveDataMan& saves = engine_.saveDataMan();
    saves.quickSave(false);  // only CARTAGRA.exe comes here
    while (saves.startedWithParents()) Fiber::yield();
    engine_.app().writeSettings();
}

void Exit::useInput() {
    engine_.input->keys.use(engine_.input->keys.held);
    engine_.input->mouse.useAll();
    engine_.input->mouse.ignorePosition = true;
}

// Not here: the run counter that ends the threads (0x140572b68), leaving the full screen, and the start of autorun.exe if it lies
// beside the game. The exe makes the whole window transparent; here black comes over the picture as fast.
void Exit::main() {
    if (rules_.sound > 0) engine_.sound->playSystem(rules_.sound);
    if (mode() != kWithoutQuestion && !mayQuit()) return;
    if (!rules_.fades) {
        useInput();
        engine_.host->quit();
        return;
    }

    Fader<int>& black = engine_.app().blackOver();
    useInput();
    double passed = 0.0;
    for (bool first = true; passed < kFadeUnits; first = false) {
        if (!first) Fiber::yield();
        useInput();
        passed += engine_.clock->units();
        const int window = static_cast<int>(kFull - passed * kFull / kFadeUnits) & 0xff;  // as opaque as this
        black.put(255 - window);
    }
    useInput();
    black.put(255);
    if (engine_.systemMenu().startedWithParents()) engine_.systemMenu().end();
    engine_.host->quit();
}

}  // namespace nyan::luca
