#include "nyan/luca/tasks/back_to_title.hpp"

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

namespace {

constexpr int kBlack = 65001;               // a picture of one colour, made by the engine
constexpr EngineVar kPlayedFromPage{26015};  // set by ExtraBase::playScene()
constexpr int kEffects = 24;
constexpr int kVoices = 4;

Services& checked(Services& services) {
    if (!services.tasks) fail("Luca System: the way back to the title without a task list");
    return services;
}

}  // namespace

BackToTitleRules backToTitleRulesFor(LucaGame game) {
    BackToTitleRules rules;
    // LOOPERS.exe and SummerPocketsRB.exe: guess, as in Kanon.exe (their code can't be read).
    // KOUSAI_TOSHI.exe 0x140200bf0 asks for it as well.
    if (game == LucaGame::Cartagra || game == LucaGame::KousaiToshi) rules.pageVariable = EngineVar{30021};
    // LITBUS_WIN32.exe 0x49d280; it writes the system data on a PC only (0x801c54 == 3).
    if (game == LucaGame::LittleBusters) rules.endsFades = false;
    return rules;
}

BackToTitle::BackToTitle(Services& services)
    : Task(*checked(services).tasks), services_(services), rules_(backToTitleRulesFor(services.game)) {
    survivesEndAll = true;  // Kanon.exe 0x14001a380
}

void BackToTitle::waitForLoader() {
    services_.loader->cancel();
    while (services_.loader->emptying()) Fiber::yield();  // 0x1400d50e0
}

void BackToTitle::ask() {
    using Question = SceneStage::Question;
    Question question = Question::ToPage;
    if (rules_.pageVariable && stage->variable(rules_.pageVariable) != 0) {
        question = Question::ToPageOfVariable;
    } else if (!stage->pageBehind() && stage->variable(kPlayedFromPage) == 0) {
        question = Question::ToTitle;
    }
    stage->ask(question);
    stage->keepDialog(true);
}

// Everything goes dark in half a second, and the scenario is over.
void BackToTitle::leaveScenario() {
    waitForLoader();
    stage->title().requestFiles();
    while (stage->dialogListRuns()) Fiber::yield();

    Fader<int>& black = stage->black();
    black.put(255);
    if (services_.motionRules.newFadesDropKeep) {
        black.keep = 0;
        black.forgetFall();
    }
    black.rise(30);
    SoundPlayer& sound = *services_.sound;
    stage->stopMusic(20);  // LITBUS_WIN32.exe 0x49d44d: 0x432940
    if (rules_.endsFades) {
        // What fades out for good and would take longer than that ends now.
        sound.music().endFade(20);
        for (int i = 0; i < kEffects; ++i) sound.effect(i).endFade(20);
    }
    const auto fading = [&] {
        black.step(services_.motion, services_.motionRules);
        return black.busy();
    };
    while (fading()) Fiber::yield();

    stage->dialog().end();
    stage->stopEffects();
    for (int i = 0; i < kVoices; ++i) sound.voice(i).stop();
    stage->script().end();
    stage->forgetWaysBack();
    waitForLoader();
    stage->dialog().end();
    sound.music().stop();
    tasks().backToTitle();
    stage->forgetMenuPlace();
    stage->messageWindow().end();
}

void BackToTitle::showTitle() {
    Fader<int>& black = stage->black();
    const bool waiting = black.state == Fader<int>::Rising && black.delay != 0.0f;
    if (!stage->pageBehind() && !waiting && black.state != Fader<int>::Off) {
        black.rise(0);  // the next step is of one frame, however long it takes
        black.delay = black.secondDelay = 0.0f;
        black.state = Fader<int>::Off;
    }
    tasks().endAll();
    stage->resetPictures();
    stage->resetLayers();
    Task& title = stage->title();
    title.requestFiles();
    for (FiberTask* page : title.children()) page->requestFiles();
    stage->clearPicture(kBlack);
    // (Here the exe sets a mark, +0xdf8, that nobody reads.)
    if (rules_.savesSystemData && stage->systemDataChanged()) stage->saveSystemData();
}

// The page has waited for this, see ExtraBase::playScene().
void BackToTitle::backToPage() {
    stage->systemMenu().end();
    end();
}

void BackToTitle::main() {
    if (!stage || !services_.sound || !services_.loader) fail("Luca System: the way back to the title without a stage");
    ask();
    while (stage->answer() < 0 || (!stage->dialogLeaves() && dialogOpen())) Fiber::yield();
    if (stage->answer() != 1) {
        stage->keepDialog(false);
        while (dialogOpen()) Fiber::yield();
        return;
    }
    leaveScenario();
    if (stage->variable(kPlayedFromPage) == 0) {
        showTitle();
    } else {
        backToPage();
    }
}

}  // namespace nyan::luca
