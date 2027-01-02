#include "nyan/luca/tasks/title_menu.hpp"

#include <algorithm>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/ending_list.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/movies.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/scenario_select.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_movie.hpp"

namespace nyan::luca {

namespace {

constexpr double kDialogLeaves = 11.0;   // units a question has been open for before the title takes over (Kanon.exe 0x14031fee3)
constexpr double kDemoWaits = 15000.0;   // milliseconds: 0x1404a56b0

}  // namespace

// Kanon.exe 0x14031c8c0, CARTAGRA.exe 0x140384ae0. (StartEffect's own: Kanon.exe 0x14031f0d0 is its destructor, CARTAGRA.exe
// 0x140388730 and 0x14038a7b0 make and unmake it. Kanon.exe 0x1403233c0, CARTAGRA.exe 0x140390170 copy the list of entries.)
TitleMenu::TitleMenu(Engine& engine)
    : Task(*engine.tasks),
      list(engine),
      back(engine),
      front(engine),
      menuPictures(engine),
      engine_(engine),
      own_(engine) {
    survivesEndAll = true;
    stackSize = 0x100000;
    look_ = titleLookFor(*this);
    startEffect_ = std::make_unique<StartEffect>(*this);
    movie_ = std::make_unique<TitleMovie>(engine, *this);
}

TitleMenu::~TitleMenu() = default;

bool TitleMenu::drawingRender() const { return engine_.canvas->drawingRender(); }

// Kanon.exe 0x14031d020, CARTAGRA.exe 0x1403851a0, LUNARiA.exe 0x14031bce0, AIR.exe 0x14031dcd0. Not here: the fibers ScrSelect and
// LabelSelect and the pages DebugImageView and DebugScriptValEdit, which only the developers' switch reaches.
void TitleMenu::init() {
    own_.resize(width, height);
    firstTime = true;
    tasks().registerTask(*startEffect_, "StartEffect");
    // HarmoniaFHD.exe 0x1403047d0: here, and without the "task::" and the number that the other pages get.
    if (engine_.game == LucaGame::Harmonia) tasks().registerTask(engine_.chapterSelect(), "ChapterSelect");
    addPages();
    tasks().add(*movie_, "TitleMovie");
}

// The order is the one the exe asks for the files in, and a page's name stands in saves.
void TitleMenu::addPages() {
    const LucaGame game = engine_.game;
    if (game == LucaGame::Loopers) {
        // Data: the names among the title's texts in the exe (0x140444720 to 0x140444798), older classes than the others'; it has
        // no page for movies. guess: the order, and that the choice of chapters is the title's child as in LUNARiA.exe. Not
        // checked in LOOPERS.exe.
        struct Page {
            const char *name, *newer;
        };
        for (const Page& page : {Page{"task::SaveLoad", nullptr}, Page{"task::ConfigWin", "task::Options"}, Page{"task::Manual", nullptr},
                                 Page{"task::CGMode", "task::CGGallery"}, Page{"task::MusicMode", "task::Music"},
                                 Page{"task::ChapterSelect", nullptr}}) {
            Task* task = engine_.findTask(page.name);
            if (!task && page.newer) task = engine_.findTask(page.newer);  // the newer class in its place
            if (task) tasks().add(*task, page.name);
        }
        return;
    }
    if (game == LucaGame::SummerPocketsRB)
        if (Task* const records = engine_.findTask("task::RecordList")) tasks().add(*records, "task::RecordList");
    if (game == LucaGame::Air) tasks().add(engine_.scenarioSelect(), "task::ScenarioSelect");
    if (game == LucaGame::SnowGlobe) tasks().add(engine_.chapterSelect(), "task::ChapterSelect");  // 0x140330930
    tasks().add(engine_.saveLoad(), "task::SaveLoad");
    tasks().add(engine_.optionsMenu(), "task::Options");
    if (game == LucaGame::KousaiToshi) tasks().add(engine_.chapterSelect(), "task::ChapterSelect");  // 0x140371a70
    tasks().add(engine_.manual(), "task::Manual");
    tasks().add(engine_.cgGallery(), "task::CGGallery");
    tasks().add(engine_.music(), "task::Music");
    if (game == LucaGame::Cartagra) tasks().add(engine_.endingList(), "task::EndingList");
    tasks().add(engine_.movies(), "task::Movies");
    if (game == LucaGame::Lunaria) tasks().add(engine_.chapterSelect(), "task::ChapterSelect");
}

// Kanon.exe 0x14031d6a0, CARTAGRA.exe 0x140385850, LUNARiA.exe 0x14031c390, AIR.exe 0x14031e3f0. (Two voices, +0xfb00 and +0xfb04, may
// follow while the title itself is used; nothing in the exes sets them.)
void TitleMenu::listFiles(FileList& wanted) { look_->listFiles(wanted); }

// Kanon.exe 0x140313180, CARTAGRA.exe 0x140379170, LUNARiA.exe 0x140321b90, AIR.exe 0x140312b60.
void TitleMenu::queueFiles() {
    Task::queueFiles();
    for (FiberTask* page : children()) page->queueFiles();
}

// Kanon.exe 0x1403131c0, CARTAGRA.exe 0x1403791b0, LUNARiA.exe 0x140321b50, AIR.exe 0x140312ba0.
void TitleMenu::requestFiles() {
    Task::requestFiles();
    for (FiberTask* page : children()) page->requestFiles();
}

// Kanon.exe 0x14031fac0, CARTAGRA.exe 0x14038a830, LUNARiA.exe 0x14031eab0, AIR.exe 0x14031ff00. (It also starts itself, which it is
// already.)
void TitleMenu::onStart() {
    requestFiles();
    shown = itemsShown = false;
    look_->reset();
    takesInput = true;
    tasks().findActive();
}

// Kanon.exe 0x14031fcb0, CARTAGRA.exe 0x14038aa00, LUNARiA.exe 0x14031ec90, AIR.exe 0x1403200f0.
void TitleMenu::beforeFibers() {
    if (hasFocus() && used().decided == ItemSelect::kNothing) engine_.languageIndicator().nextLanguage(true);
    look_->beforeFibers();
    if (step == 1 && retakeLater && static_cast<float>(-height) <= TaskOffsets::of(*this, engine_).y[0].value()) retakePicture(false);
}

// Kanon.exe 0x140322340, CARTAGRA.exe 0x14038d5b0, LUNARiA.exe 0x1403213c0, AIR.exe 0x1403227d0.
void TitleMenu::prepareDraw() {
    if (engine_.script().startedWithParents()) return;
    look_->prepareDraw();
    if (capturedStep && !captureIsMine() && engine_.screen().capture().filled()) keepPicture();
}

// Kanon.exe 0x1403223b0, CARTAGRA.exe 0x14038d680, LUNARiA.exe 0x140321430, AIR.exe 0x140322840. (Their last call draws a short text
// nobody sees, the first time, so that its letters are there.)
void TitleMenu::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown) return;
    if (drawingRender()) {
        deviceThen_ = engine_.input->device;
        itemThen_ = used().pages.empty() ? -1 : used().cursorItem();
    }
    look_->draw();
}

// Kanon.exe 0x140322a00, CARTAGRA.exe 0x14038de70, LUNARiA.exe 0x140321ab0, AIR.exe 0x140322e50.
void TitleMenu::onEnd() {
    dropParts();
    capturedStep.reset();
    if (voiceMayPlay_) {
        engine_.sound->systemVoice(0).stop(0);
        voiceMayPlay_ = false;
    }
    look_->ended();
}

// Kanon.exe 0x140322a90, CARTAGRA.exe 0x14038df10. (It takes back a choice of the developers' LabelSelect alone.)
void TitleMenu::onBackToTitle() {}

// Kanon.exe 0x140322d30, CARTAGRA.exe 0x14038e1e0, LUNARiA.exe 0x140321e60, AIR.exe 0x140323180. As long as a page still slides in
// the title waits with its new picture until it is covered.
void TitleMenu::onLanguageChange() {
    if (step != 1) return;
    if (static_cast<float>(-height) <= TaskOffsets::of(*this, engine_).y[0].value()) {
        retakePicture(false);
    } else {
        retakeLater = true;
    }
}

// Kanon.exe 0x140322ab0, CARTAGRA.exe 0x14038df30, LUNARiA.exe 0x140321be0, AIR.exe 0x140322f00.
void TitleMenu::writeSave(Bytes& out) {
    if (!slotFormatFor(engine_.game).titlePage) return;
    SaveWriter to;
    if (!pageBehind) {
        to.string("");
    } else {
        to.string(pageBehind->name());
        look_->writePlace(to);
    }
    const Bytes bytes = to.take();
    out.insert(out.end(), bytes.begin(), bytes.end());
}

// Kanon.exe 0x140322b60, CARTAGRA.exe 0x14038dfe0, LUNARiA.exe 0x140321c90, AIR.exe 0x140322fb0.
void TitleMenu::readSave(ByteReader& in) {
    if (!slotFormatFor(engine_.game).titlePage) return;
    pageBehind = nullptr;
    const size_t start = in.pos();
    SaveReader from(in.span(in.remaining()));
    const std::string name = from.string();
    if (!name.empty()) {
        for (FiberTask* child : children()) {
            if (child->name() != name) continue;
            pageBehind = dynamic_cast<Task*>(child);
            if (pageBehind) break;
        }
        if (pageBehind) {
            look_->readPlace(from);
        }
    }
    in.seek(start + from.pos());
}

// Kanon.exe 0x140322a70, CARTAGRA.exe 0x14038dee0, LUNARiA.exe 0x140321b20, AIR.exe 0x140322ec0.
void TitleMenu::forgetPlace() { look_->forgetPlace(); }

// Kanon.exe 0x140322d80, CARTAGRA.exe 0x14038e240.
void TitleMenu::dropParts() {
    while (parts.first) parts.first->unlink();
    files.clear(tasks().host().files());
}

void TitleMenu::playMusic() {
    SoundChannel& preview = engine_.sound->effect(0);
    if (preview.busy()) preview.fadeOut(60);
    engine_.scriptSounds().playMusic(look_->musicAfterPages(), 2, 1.0f);
}

void TitleMenu::playTrack(int id, int delayMs) {
    if (id == 0) {
        engine_.scriptSounds().stopMusic(0, true);
        return;
    }
    if (look_->playsItself(id)) return;
    // (The exe asks whether it is one of the tracks the player can choose; the others would only miss the fades.)
    SoundPlayer& sound = *engine_.sound;
    if (sound.effect(0).busy()) sound.effect(0).fadeOut(8);
    SoundChannel& music = sound.music();
    if (music.busy() && music.id() != id) {
        music.load(id);
        music.fadeOutStop(8);
    }
    engine_.scriptSounds().playMusic(id, 2, look_->volumeOf(id), delayMs);
}

// ---- the picture that stands in for the title

bool TitleMenu::captureIsMine() const { return captured_ != 0 && engine_.screen().capture().stamp() == captured_; }

void TitleMenu::nowCaptured() {
    if (!startedWithParents()) return;
    capturedStep = DrawStep::Covered;
    captured_ = engine_.screen().capture().stamp();
}

// CARTAGRA.exe 0x14011fba0, LUNARiA.exe 0x1400c5cc0, AIR.exe 0x1400c5a10 are the same.
void TitleMenu::capture() {
    if (state() != State::Started) return;
    FiberTask* const before = tasks().current();
    tasks().setCurrent(this);
    RenderPicture& shared = engine_.screen().capture();
    shared.begin();
    drawForCapture(DrawStep::Behind);
    drawForCapture(DrawStep::Scene);
    shared.end();
    nowCaptured();
    tasks().setCurrent(before);
}

// The shared picture has been used for something else meanwhile: the copy goes into it.
void TitleMenu::keepPicture() {
    const bool was = shown;
    shown = true;
    FiberTask* const before = tasks().current();
    tasks().setCurrent(nullptr);
    RenderPicture& shared = engine_.screen().capture();
    shared.begin();
    own_.drawPlain();
    shared.end();
    nowCaptured();
    tasks().setCurrent(before);
    shown = was;
}

void TitleMenu::retakePicture(bool onlyIfPointerChanged) {
    if (engine_.script().startedWithParents()) return;
    if (onlyIfPointerChanged) {
        // It is only about the cursor: with a mouse there may be none.
        const bool mouseNow = engine_.input->device == Device::Mouse;
        if (deviceThen_ == Device::Mouse ? (mouseNow && itemThen_ < 0) : (!mouseNow && itemThen_ >= 0)) return;
    }
    if (!paused()) {
        look_->layOut();
        const bool was = shown;
        shown = true;
        TaskOffsets::Fade& down = TaskOffsets::of(*this, engine_).y[0];
        const float offset = down.value();
        down.fader.put(0.0f);
        FiberTask* const before = tasks().current();
        tasks().setCurrent(nullptr);
        prepareDraw();
        RenderPicture& shared = engine_.screen().capture();
        shared.begin();
        draw(DrawStep::Scene);
        shared.end();
        nowCaptured();
        down.fader.put(offset);
        dropParts();
        tasks().setCurrent(before);
        shown = was;
    }
    retakeLater = false;
}

void TitleMenu::standAside(bool waitsAFrame) {
    capture();
    if (waitsAFrame) Fiber::yield();
    own_.begin();
    engine_.screen().capture().drawPlain();
    own_.end();
    shown = false;
}

// ---- MAIN: Kanon.exe 0x14031fdc0, CARTAGRA.exe 0x14038aaa0, LUNARiA.exe 0x14031ed30, AIR.exe 0x140320200

void TitleMenu::main() {
    look_->mainBegins();
    if (step == 0) open();
    used().start();
    for (;;) {
        if (step == 0) {
            chosen = nullptr;
            useList();
            leave();
        }
        if (step == 1) comeBack();
        used().start();
        Fiber::yield();
    }
}

void TitleMenu::open() {
    while (engine_.screen().opening()) Fiber::yield();
    // The question that led here goes with the picture behind it.
    Dialog& dialog = engine_.dialog();
    while (dialog.startedWithParents() && static_cast<int>(engine_.clock->counter() - dialog.openedAt) <= static_cast<int>(kDialogLeaves))
        Fiber::yield();
    look_->startMusic();
    if (pageBehind) {
        // Back to the page a scene was played from, over a title nobody has seen yet.
        step = 1;
        look_->layOut();
        shown = itemsShown = true;
        capture();
        dropParts();
        shown = false;
        chosen = pageBehind;
        pageBehind->startWithMode(1);
        pageBehind = nullptr;
    } else {
        look_->beginning();
        startEffect_->start();
        while (startEffect_->startedWithParents() && startEffect_->stage == 0) Fiber::yield();
        look_->layOut();
        engine_.clock->countNextAsOne();
        look_->laidOut();
        Screen& screen = engine_.screen();
        if (screen.coveringPicture() != TitleLook::kWhite) screen.showPicture(TitleLook::kBlack, 0);
        look_->coverReady();
        engine_.clock->countNextAsOne();
        const auto groundFades = [this] {
            const Image* image = ground.get();
            return image && image->stateNow() != -1 && image->alpha.edgeLength != 0.0f && image->visible;
        };
        while (groundFades()) Fiber::yield();
        while (!screen.takenOver()) Fiber::yield();
        dialog.end();
        look_->opened();
        if (!afterMovie_) voiceMayPlay_ = true;
    }
    engine_.script().noteInput();
    firstTime = false;
}

// The list, until something has been chosen in it.
void TitleMenu::useList() {
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        ItemSelect& now = used();
        if (!startEffect_->done) {
            look_->effectRuns();
            if (ItemSelect::Page* page = now.pageAt(now.page))
                page->cursor.since = engine_.clock->counter() - static_cast<double>(-now.glowLead);
            engine_.script().noteInput();
            continue;
        }
        look_->effectIsOver();
        if (now.decided != ItemSelect::kNothing) {
            look_->deciding();
            if (now.choice().task == &engine_.saveLoad()) engine_.saveLoad().expectLetters();
            else if (engine_.game != LucaGame::LittleBusters && now.choice().task == &engine_.optionsMenu()) engine_.optionsMenu().expectLetters();
            if (startEffect_->startedWithParents()) startEffect_->end();
            while ((now.running || now.inCallback) && now.decided != ItemSelect::kNothing) Fiber::yield();
            if (!now.running && !now.inCallback && look_->leavesFor(now.chosen)) return;
            continue;
        }
        if (savesSystemData) {
            if (engine_.screen().opening()) continue;
            savesSystemData = false;
            engine_.saveDataMan().writeSystemData(true);
            continue;
        }
        const double quiet = engine_.script().sinceInput.elapsed(engine_.clock->now());
        // Not here: the developers' choice of a script or a label (DebugSelect, ScrSelect, LabelSelect) and their check of all
        // scripts in a thread: Kanon.exe 0x140321d80 with 0x140323680, and its report's text, 0x140323800 with 0x140324460,
        // 0x1403247b0, 0x140324b80, 0x140324ee0 and 0x1403252c0 (CARTAGRA.exe 0x14038cf50, 0x14038eb20, 0x14038f480; its
        // StartEffect also prints a number for them, 0x14038e980 with 0x14038ecc0 and what that calls up to 0x140391cf0).
        // The same in LUNARiA.exe: 0x140320e00, the folders the check reads from 0x1403228a0, 0x140322c30 with 0x140323860,
        // 0x140323bc0, 0x140323f90, 0x1403242f0, 0x1403246d0, and 0x140324a60 (does a line of the script list name a label);
        // a list's copy 0x1403225e0. In AIR.exe: 0x140322210, 0x140324140 with 0x140324920, 0x140324ca0, 0x140325070,
        // 0x140325400, 0x1403257e0; two lines for the developers' log, 0x140323b50 and 0x140323cf0 (from 0x140323310); a
        // list's copy 0x140323e90. Letting go of parts and files is 0x140321eb0 in LUNARiA.exe and 0x1403231e0 in AIR.exe
        // (dropParts()); AIR.exe's StartEffect is destroyed by 0x14031f740.
        if (!demo || quiet <= kDemoWaits) continue;
        afterMovie_ = true;
        chosen = movie_.get();
        now.stop();
        return;
    }
}

void TitleMenu::leave() {
    look_->keepPlace();
    const ItemSelect::Choice choice = used().running ? ItemSelect::Choice{} : used().chosen;
    look_->makeRoom(choice);
    takesInput = false;
    tasks().findActive();
    dropParts();
    SoundChannel& voice = engine_.sound->systemVoice(0);
    if (chosen) {
        chosen->start();
    } else if (choice.task == &engine_.script()) {
        startScenario(choice);
    } else {
        if (choice.task && choice.value == kUnset) choice.task->start();
        if (choice.task && choice.value != kUnset) choice.task->startWithMode(choice.value);
        chosen = choice.task;
        if (choice.task) {
            look_->pageOpened(*choice.task);
            if (voice.busy()) voice.fadeOut(16);
        }
    }
    ++step;
}

void TitleMenu::startScenario(const ItemSelect::Choice& choice) {
    SoundChannel& voice = engine_.sound->systemVoice(0);
    if (voice.busy()) voice.fadeOut(60);
    Script& script = engine_.script();
    // (The entries' values are 0, so it always is this.)
    script.startColour = choice.value >= 0 ? choice.value : look_->startColour();
    look_->leaveForScenario();
    chosen = &script;
    const int number = engine_.scriptMachine().scripts().numberOf(utf16ToUtf8(choice.text[0]));
    if (number < 0) return;
    // 0x1414dffc8. (2, a place inside the script and no "from the beginning" come only from the developers' choice of a label or a
    // script: the task of Kanon.exe at +0x7038 is open, or 0x140325690 / 0x140328240 have set +0x5d6d.)
    script.openingAsked = 1;
    script.startAt(number, 0, true);
    look_->scenarioStarted(choice);
}

void TitleMenu::comeBack() {
    if (chosen) look_->pageSlidesIn(*chosen);
    while (chosen && chosen->startedWithParents()) Fiber::yield();
    chosen = nullptr;
    listFiles(files);
    FileLoader& loader = tasks().host().files();
    files.complete(loader);  // the pictures of the other languages, too
    files.request(loader);
    while (files.wait(loader)) Fiber::yield();
    look_->layOut();
    shown = true;
    const int track = look_->music();
    const SoundChannel& music = engine_.sound->music();
    if (music.busy() && music.id() != track) engine_.scriptSounds().stopMusic(8, true);
    playTrack(track);
    takesInput = true;
    tasks().findActive();
    capturedStep.reset();
    while (engine_.screen().opening()) Fiber::yield();
    engine_.sound->music().ownVolume.reset();  // the music page has set it
    step = 0;
}

}  // namespace nyan::luca
