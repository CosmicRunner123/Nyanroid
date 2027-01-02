#include "nyan/luca/tasks/extra_base.hpp"

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

namespace {

constexpr int kWhite = 65000;  // pictures of one colour, made by the engine
constexpr int kBlack = 65001;

// What scripts ask to know why they run.
constexpr EngineVar kNoQuickSaves{26005};
constexpr EngineVar kNotToBeSaved{26007};
constexpr EngineVar kPlayedFromPage{26015};
constexpr EngineVar kPlayedThrough{26016};

constexpr double kPause = 20.0;  // frames before the script begins, Kanon.exe 0x1404a59c8

Services& checked(Services& services) {
    if (!services.tasks) fail("Luca System: a page without a task list");
    return services;
}

// Lets the files go that START has asked for, but still knows them. Kanon.exe 0x1400e82b0.
void letGo(const FiberTask& task) {
    FileLoader& loader = task.tasks().host().files();
    for (const FileList::Entry& file : task.files.entries()) loader.release(file.kind, file.id);
}

}  // namespace

ExtraRules extraRulesFor(LucaGame game) {
    ExtraRules rules;
    switch (game) {
        // playScene() is written as Kanon.exe's for the three newer games: nothing in them opens a page that plays one (the titles
        // of HarmoniaFHD.exe, planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe have no endings, scenes or films among the extras).
        case LucaGame::Harmonia:  // 0x1400777f0, 0x140023000
            rules.pictures = {60006, 60009};
            rules.music = -2;
            rules.seenLook = ExtraRules::SeenLook::InBar;
            rules.captionPicture = 60006;
            rules.digitPicture = 60009;
            break;
        case LucaGame::Kanon:
            rules.seenLook = ExtraRules::SeenLook::TwoCaptions;
            rules.captionPicture = 60009;
            rules.digitPicture = 60008;
            rules.englishCaption = true;
            rules.digitsMove = true;
            break;
        case LucaGame::KousaiToshi:  // 0x1400b0480, 0x14004bf10
            rules.pictures = {60249, 60212, 60231, 60233, 60234, 60216, 60230, 60232};
            rules.music = 100020;
            rules.seenLook = ExtraRules::SeenLook::WholeCaption;
            rules.captionPicture = 60234;
            rules.digitPicture = 60232;
            break;
        case LucaGame::Cartagra:  // 0x1400d24d0, 0x14002dec0, 0x14002cad0
            rules.pictures = {60003, 60019, 60016, 60017, 60018, 60021, 0};
            rules.music = -1;
            rules.seenLook = ExtraRules::SeenLook::TopRight;
            rules.captionPicture = rules.digitPicture = 60017;
            rules.wakesLists = true;
            break;
        case LucaGame::Lunaria:  // 0x14007b600, 0x140025280, 0x140023ee0
            rules.pictures = {60014, 60028, 60049, 60029, 60011, 60012, 60013};
            rules.music = 100001;
            rules.seenLook = ExtraRules::SeenLook::LanguageCaption;
            rules.captionPicture = 60029;
            rules.digitPicture = 60011;
            rules.sceneGroups = 9;
            break;
        case LucaGame::SnowGlobe:  // 0x14007fe70, 0x140025810
            rules.pictures = {60003, 60004, 60018};
            rules.music = 100011;
            rules.seenLook = ExtraRules::SeenLook::BesideCaption;
            rules.captionPicture = 64048;
            rules.digitPicture = 64047;
            break;
        case LucaGame::Air:  // 0x140079e10, 0x140023a40, 0x140022420
            rules.pictures = {60027, 60011, 60012, 0, 0, 0, 0};
            rules.music = 0;
            rules.sceneGroups = 9;
            rules.seenLook = ExtraRules::SeenLook::TwoCaptions;
            rules.captionPicture = 60012;
            rules.digitPicture = 60011;
            rules.ownFade = true;
            rules.writesVariable0 = true;
            break;
        case LucaGame::Loopers:  // guess: as LUNARiA.exe. Data: the pictures. Not checked in LOOPERS.exe
            rules.pictures = {60029, 60033, 60034, 60035, 60036, 0, 0};
            rules.music = 100001;
            rules.seenLook = ExtraRules::SeenLook::LanguageCaption;
            rules.captionPicture = rules.digitPicture = 60033;
            rules.seenY = 28;         // Data: the English caption has a piece of the page's edge around it, which lies there
            rules.lastDigitX = 1820;  // Data: the gap between the caption and its % stands 80 further right than in LUNARiA's
            rules.sceneGroups = 9;
            break;
        case LucaGame::SummerPocketsRB:
            // Data: the captions. guess: Kanon.exe's way, without music of its own. Not checked in SummerPocketsRB.exe
            rules.pictures = {};
            rules.music = 0;
            rules.seenLook = ExtraRules::SeenLook::LanguageRows;
            rules.captionPicture = 64057;
            rules.digitPicture = 64060;
            break;
        case LucaGame::LittleBusters:  // not used: it has its own page, early_extra.hpp
        case LucaGame::Unknown:
            rules.pictures = {};
            rules.music = 0;
            break;
    }
    return rules;
}

ExtraBase::ExtraBase(Services& services)
    : Task(*checked(services).tasks), services_(services), rules_(extraRulesFor(services.game)), slide_(services) {}

void ExtraBase::listFiles(FileList& files) {
    // The system menu has them itself.
    if (!stage) fail("Luca System: a page without a stage");
    if (stage->systemMenu().startedWithParents()) return;
    for (const int picture : rules_.pictures) {
        if (picture != 0) files.add(FileKind::Images, picture);
    }
}

void ExtraBase::playMusic(int number) {
    if (!stage) fail("Luca System: a page without a stage");
    if (number == -1) {
        number = rules_.music;
        if (number == -2) number = stage->variable(12013) == 0 ? 100006 : 100002;
        if (number == -1) {
            // CARTAGRA.exe 0x14002dec0: the further the player has got, the later the music.
            const bool first = stage->variable(12003) != 0;
            const bool both = stage->variable(12004) != 0 && stage->variable(12005) != 0;
            number = both ? 100037 : first ? 100026 : 100017;
        }
    }
    stage->playMusic(number);
}

// (With App's debug switch 0x140583b04 the exe always says 100.)
int ExtraBase::percentSeen(int group) {
    const int left = unseen(group);
    const int all = total(group);
    // (LUNARiA.exe 0x14007cb70, CARTAGRA.exe 0x1400d3b00, HarmoniaFHD.exe 0x14007bcb0 and KOUSAI_TOSHI.exe 0x1400b1a90 ask first; the
    // others divide by it.)
    const bool divides = rules_.seenLook == ExtraRules::SeenLook::TwoCaptions || rules_.seenLook == ExtraRules::SeenLook::BesideCaption;
    if (all == 0 && !divides) return left != 0 ? 1 : 0;
    if (all == 0) fail("Luca System: a page's group has nothing in it");  // the exe divides by it
    const int percent = (all - left) * 100 / all;
    return percent == 0 && all != left ? 1 : percent;
}

bool ExtraBase::busy(Fader<int>& fade) const {
    fade.step(services_.motion, services_.motionRules);
    return fade.busy();
}

bool ExtraBase::idle(const Fader<int>& fade) {
    return fade.state == Fader<int>::Off || (fade.state == Fader<int>::Rising && fade.delay != 0.0f);
}

void ExtraBase::rise(Fader<int>& fade, int frames) const {
    fade.put(255);
    if (services_.motionRules.newFadesDropKeep) {
        fade.keep = 0;
        fade.forgetFall();
    }
    fade.rise(frames);
}

void ExtraBase::fall(Fader<int>& fade, int frames) const {
    fade.put(255);
    if (services_.motionRules.newFadesDropKeep) {
        fade.keep = 0;
        fade.forgetFall();
    }
    fade.fall(frames);
}

void ExtraBase::fadeOut(int frames) {
    SoundPlayer& sound = *services_.sound;
    if (!rules_.ownFade) {
        rise(stage->black(), 60);
    } else {
        rise(stage->startColour() == kWhite ? stage->white() : stage->black(), frames);
    }
    sound.music().stop(28);
    for (int i = 0; i < 2; ++i) {
        if (sound.systemVoice(i).busy()) sound.systemVoice(i).fadeOut(28);
    }
    while (busy(stage->black()) || (rules_.ownFade && busy(stage->white())) || sound.music().busy() || sound.systemVoice(0).busy() ||
           sound.systemVoice(1).busy()) {
        Fiber::yield();
    }
}

void ExtraBase::leaveTitle(bool forGood) {
    Task& title = stage->title();
    if (!forGood) {
        for (FiberTask* page : title.children()) {
            for (FiberTask* child : page->children()) child->pause();
            page->pause();
        }
    }
    letGo(title);
    title.pause();
    letGo(*this);
    stage->clearPicture(kBlack);
    services_.loader->cancel();
    while (services_.loader->emptying()) Fiber::yield();  // 0x1400d50e0
}

void ExtraBase::setUpScript(const SceneCall& call) {
    tasks().findActive();
    stage->resetScript();
    if (call.variable != 0 || rules_.writesVariable0) stage->setVariable(call.variable, call.value);
    stage->setVariable(kNoQuickSaves, !call.forGood);
    stage->setVariable(kPlayedFromPage, !call.forGood);
    stage->setVariable(kPlayedThrough, 0);
    stage->setVariable(kNotToBeSaved, !call.mayBeSaved);
    if (call.prepare) call.prepare();
    stage->startScript(call.script, call.label);

    const auto off = [](Fader<int>& fade) {
        if (idle(fade)) return;
        fade.rise(0);  // the next step is of one frame, however long it takes
        fade.delay = fade.secondDelay = 0.0f;
        fade.state = Fader<int>::Off;
    };
    Fader<int>& black = stage->black();
    Fader<int>& white = stage->white();
    if (rules_.ownFade) {
        black.step(services_.motion, services_.motionRules);
        int colour = kBlack;
        if (black.value() == 0) {
            white.step(services_.motion, services_.motionRules);
            colour = white.value() != 0 ? kWhite : stage->startColour();
        }
        stage->clearPicture(colour);
        if (stage->startColour() == kWhite) stage->setBackground(kWhite);
    }
    off(black);
    if (rules_.ownFade) off(white);
}

void ExtraBase::startForGood(bool backToPage) {
    stage->letScriptRun();
    stage->chooseScript(backToPage ? this : nullptr);
    Task& title = stage->title();
    title.end();
    for (FiberTask* page : title.children()) {
        for (FiberTask* child : page->children()) child->end();
        page->end();
    }
    end();
    Fiber::yield();
}

void ExtraBase::waitForScene() {
    const double begun = services_.clock->counter();
    while (services_.clock->counter() - (begun + kPause) < 0.0 && !services_.motion.skipping) Fiber::yield();

    stage->forbidSaving();
    stage->letScriptRun();
    takesInput = false;
    tasks().findActive();
    const bool survived = survivesEndAll;
    survivesEndAll = true;  // the scenario may end all tasks
    while (stage->script().startedWithParents() || stage->backToTitle().startedWithParents()) Fiber::yield();
    survivesEndAll = survived;

    stage->stopRunning();
    stage->stopMusic(0);
    stage->stopEffects();
    for (int i = 0; i < 4; ++i) services_.sound->voice(i).stop();
    takesInput = true;
    tasks().findActive();
    stage->setVariable(kPlayedFromPage, 0);
}

void ExtraBase::clearScene() {
    Fader<int>& black = stage->black();
    if (stage->coveringPicture() == kWhite && idle(black)) {
        // It has ended in white: the title comes out of that.
        stage->initScene(rules_.sceneGroups);
        tasks().endGameTasks();
        stage->clearPicture(kWhite);
        stage->white().put(255);
        if (services_.motionRules.newFadesDropKeep) stage->white().forgetFall();
        return;
    }
    if (idle(black)) rise(black, 30);
    while (busy(black)) Fiber::yield();
    tasks().endGameTasks();
    stage->resetLayers();
    stage->initScene(rules_.sceneGroups);
    stage->commitScene();
}

void ExtraBase::showTitleAgain(int frames) {
    Task& title = stage->title();
    // The exe only waits: what it asked for before stays. The port's loader may have given a file back meanwhile.
    FileLoader& loader = tasks().host().files();
    while (!title.filesLoaded() || !files.allLoaded(loader)) {
        title.requestFiles();
        files.requestOnly(loader);
        Fiber::yield();
    }
    for (FiberTask* page : title.children()) {
        page->resume();
        for (FiberTask* child : page->children()) child->resume();
    }
    afterPlaying();
    title.resume();
    stage->retakeTitle();
    if (rules_.wakesLists) stage->wakeLists(*this);

    Fader<int>& black = stage->black();
    Fader<int>& white = stage->white();
    white.step(services_.motion, services_.motionRules);
    Fader<int>& cover = white.value() == 0 ? black : white;
    cover.delay = 15.0f;
    cover.fall(rules_.ownFade ? frames : 60, services_.motionRules);
    while (busy(black) || busy(white)) Fiber::yield();
}

void ExtraBase::playScene(const SceneCall& call) {
    if (!stage || !services_.sound || !services_.loader || !services_.clock) fail("Luca System: a page can't play a scene");
    scenePlaying_ = true;
    fadeOut(call.fadeFrames);
    leaveTitle(call.forGood);
    setUpScript(call);
    if (call.forGood) startForGood(call.backToPage);  // from here on it is Task's end() that counts
    waitForScene();
    files.requestOnly(tasks().host().files());
    Task& title = stage->title();
    title.requestFiles();
    for (FiberTask* page : title.children()) page->requestFiles();
    clearScene();
    showTitleAgain(call.fadeFrames);
    playMusic(-1);
    scenePlaying_ = false;
}

}  // namespace nyan::luca
